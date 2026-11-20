// Two-sector append journal: never erase the only committed boot record.
#include "bsp_boot.h"
#include "bsp/bsp_sys.h"
#include <stddef.h>
#include <string.h>
#include "spi_flash.h"
#include "ota_settings.h"
#include "tinycrypt/sha256.h"
#include "uECC.h"

extern const uint8_t fotas_pub_key[64];

static void hash_bytes(const void *data, uint32_t size, uint8_t digest[32])
{
    struct tc_sha256_state_struct hash;
    tc_sha256_init(&hash);
    tc_sha256_update(&hash, data, size);
    tc_sha256_final(digest, &hash);
}

void bsp_boot_hash(uint32_t address, uint32_t size, uint8_t digest[32])
{
    struct tc_sha256_state_struct hash;
    uint8_t page[FW_PAGE_SIZE];
    tc_sha256_init(&hash);
    while (size) {
        uint16_t n = size > sizeof page ? sizeof page : size;
        spi_flash_multi_io_read(address - FW_FLASH_BASE, page, n);
        tc_sha256_update(&hash, page, n);
        address += n;
        size -= n;
        bsp_sys_wdt_feed();
    }
    tc_sha256_final(digest, &hash);
}

static bool record_valid(const struct boot_record *record)
{
    uint8_t digest[32];
    if (record->magic != FW_BOOT_MAGIC || record->format != FW_FORMAT)
        return false;
    hash_bytes(record, offsetof(struct boot_record, checksum), digest);
    return memcmp(digest, record->checksum, sizeof digest) == 0;
}

static uint32_t latest(struct boot_record *record)
{
    uint32_t found = 0;
    struct boot_record candidate;
    memset(record, 0, sizeof *record);
    for (uint32_t addr = FW_BOOT_BASE; addr < FW_RECOVERY_BASE; addr += FW_PAGE_SIZE) {
        spi_flash_multi_io_read(addr - FW_FLASH_BASE, (uint8_t *)&candidate, sizeof candidate);
        if (record_valid(&candidate) && (!found || (int32_t)(candidate.sequence - record->sequence) > 0)) {
            *record = candidate;
            found = addr;
        }
        bsp_sys_wdt_feed();
    }
    return found;
}

bool bsp_boot_load(struct boot_record *record) { return latest(record) != 0; }

bool bsp_boot_store(struct boot_record *record)
{
    struct boot_record previous, check;
    uint32_t last = latest(&previous), dest = 0;
    uint32_t sector = last ? last & ~(FW_SECTOR_SIZE - 1u) : FW_BOOT_BASE;
    for (uint32_t addr = last ? last + FW_PAGE_SIZE : sector;
         addr < sector + FW_SECTOR_SIZE; addr += FW_PAGE_SIZE) {
        spi_flash_multi_io_read(addr - FW_FLASH_BASE, (uint8_t *)&check, sizeof check);
        const uint8_t *bytes = (const uint8_t *)&check;
        unsigned i = 0;
        while (i < sizeof check && bytes[i] == 0xff) ++i;
        if (i == sizeof check) { dest = addr; break; }
    }
    if (!dest) {
        dest = sector == FW_BOOT_BASE ? sector + FW_SECTOR_SIZE : FW_BOOT_BASE;
        spi_flash_sector_erase(dest - FW_FLASH_BASE);
    }
    record->magic = FW_BOOT_MAGIC;
    record->format = FW_FORMAT;
    record->sequence = previous.sequence + 1u;
    hash_bytes(record, offsetof(struct boot_record, checksum), record->checksum);
    spi_flash_multi_io_page_program(dest - FW_FLASH_BASE, (uint8_t *)record, sizeof *record);
    spi_flash_multi_io_read(dest - FW_FLASH_BASE, (uint8_t *)&check, sizeof check);
    return memcmp(record, &check, sizeof check) == 0 && record_valid(&check);
}

bool bsp_boot_vectors_valid(uint32_t address, uint32_t size)
{
    uint32_t vectors[2];
    if (size < 192u) return false;
    spi_flash_multi_io_read(address - FW_FLASH_BASE, (uint8_t *)vectors, sizeof vectors);
    return vectors[0] > 0 && vectors[0] <= 0xc000u && (vectors[0] & 7u) == 0 &&
           (vectors[1] & 1u) && (vectors[1] & ~1u) >= address &&
           (vectors[1] & ~1u) - address < size;
}

bool bsp_boot_verify_app(const struct boot_record *record)
{
    uint8_t digest[32];
    if (record->app_size != FW_APP_SIZE || (record->flags & BOOT_UPDATING) ||
        !bsp_boot_vectors_valid(FW_APP_BASE, FW_EMBEDDED_BASE - FW_APP_BASE))
        return false;
    bsp_boot_hash(FW_APP_BASE, record->app_size, digest);
    return memcmp(digest, record->app_digest, sizeof digest) == 0 &&
           uECC_verify(fotas_pub_key, digest, sizeof digest, record->app_signature, uECC_secp256r1()) == 1;
}

enum boot_reason bsp_boot_decide(bool mode_key, bool watchdog)
{
    struct boot_record record;
    bool valid = bsp_boot_load(&record);
    if ((record.flags & BOOT_PANIC) || ((record.flags & BOOT_RUNNING) && watchdog)) {
        if (record.failures < 3) ++record.failures;
    }
    record.flags &= ~(BOOT_RUNNING | BOOT_PANIC);
    if (valid && !bsp_boot_store(&record)) return BOOT_STORAGE_ERROR;
    if (mode_key) return BOOT_MODE_KEY;
    if (record.flags & BOOT_REQUEST) return BOOT_REQUESTED;
    if (record.flags & BOOT_UPDATING) return BOOT_INTERRUPTED;
    if (record.failures >= 3) return BOOT_FAULT_LIMIT;
    if (!valid || record.app_size != FW_APP_SIZE ||
        !bsp_boot_vectors_valid(FW_APP_BASE, FW_EMBEDDED_BASE - FW_APP_BASE))
        return BOOT_APP_INVALID;
    return BOOT_NORMAL;
}

bool bsp_boot_mark_running(void)
{
    struct boot_record record;
    if (!bsp_boot_load(&record)) return false;
    if (record.flags & BOOT_RUNNING) return true;
    record.flags |= BOOT_RUNNING;
    return bsp_boot_store(&record);
}

static bool change_flags(uint32_t set, uint32_t clear, bool clear_faults)
{
    struct boot_record record;
    bsp_boot_load(&record);
    record.flags = (record.flags | set) & ~clear;
    if (clear_faults) record.failures = 0;
    return bsp_boot_store(&record);
}

bool bsp_boot_maintenance(void) { return change_flags(0, BOOT_RUNNING | BOOT_PANIC, false); }
bool bsp_boot_request_recovery(void)
{ return change_flags(BOOT_REQUEST, BOOT_RUNNING | BOOT_PANIC, false); }
void bsp_boot_note_panic(void)
{
    struct boot_record record;
    if (bsp_boot_load(&record) && (record.flags & BOOT_RUNNING)) {
        record.flags |= BOOT_PANIC;
        (void)bsp_boot_store(&record);
    }
}
bool bsp_boot_manual_exit(void)
{ return change_flags(0, BOOT_REQUEST | BOOT_RUNNING | BOOT_PANIC, true); }

bool bsp_boot_copy_cleanup(void)
{
    struct fota_copy_info info;
    if (ota_copy_info_get(&info)) return false;
    // A completed SBL copy leaves an invalid record. Never overwrite its APP source while active.
    uint8_t page[FW_PAGE_SIZE];
    bool dirty = false;
    for (unsigned off = 0; off < FW_SECTOR_SIZE; off += sizeof page) {
        spi_flash_multi_io_read(FW_SETTINGS_BASE - FW_FLASH_BASE + off, page, sizeof page);
        for (unsigned i = 0; i < sizeof page; ++i) dirty |= page[i] != 0xff;
    }
    if (!dirty) return true;
    ota_settings_erase();
    for (unsigned off = 0; off < FW_SECTOR_SIZE; off += sizeof page) {
        spi_flash_multi_io_read(FW_SETTINGS_BASE - FW_FLASH_BASE + off, page, sizeof page);
        for (unsigned i = 0; i < sizeof page; ++i) if (page[i] != 0xff) return false;
    }
    return true;
}

bool bsp_boot_begin_ota(void)
{
    return bsp_boot_copy_cleanup() && change_flags(BOOT_UPDATING, BOOT_RUNNING | BOOT_PANIC, false);
}

bool bsp_boot_commit_app(uint32_t size, const uint8_t digest[32], const uint8_t signature[64])
{
    struct boot_record record;
    bsp_boot_load(&record);
    record.app_size = size;
    memcpy(record.app_digest, digest, 32);
    memcpy(record.app_signature, signature, 64);
    record.flags &= ~(BOOT_UPDATING | BOOT_REQUEST | BOOT_RUNNING | BOOT_PANIC);
    if (!bsp_boot_verify_app(&record) || !bsp_boot_recovery_valid(FW_EMBEDDED_BASE)) return false;
    record.failures = 0;
    return bsp_boot_store(&record);
}

static bool recovery_manifest_header_valid(const struct recovery_manifest *manifest)
{
    return manifest->magic == FW_RECOVERY_MAGIC && manifest->format == FW_FORMAT &&
           manifest->image_size == FW_RECOVERY_SIZE && manifest->payload_size >= 192u &&
           manifest->payload_size <= FW_RECOVERY_SIZE - FW_PAGE_SIZE;
}

bool bsp_boot_recovery_version_matches(void)
{
    struct recovery_manifest source, target;
    spi_flash_multi_io_read(FW_EMBEDDED_BASE - FW_FLASH_BASE + FW_RECOVERY_SIZE - FW_PAGE_SIZE,
                           (uint8_t *)&source, sizeof source);
    spi_flash_multi_io_read(FW_RECOVERY_BASE - FW_FLASH_BASE + FW_RECOVERY_SIZE - FW_PAGE_SIZE,
                           (uint8_t *)&target, sizeof target);
    return recovery_manifest_header_valid(&source) && recovery_manifest_header_valid(&target) &&
           source.version == target.version;
}

bool bsp_boot_recovery_valid(uint32_t address)
{
    struct recovery_manifest manifest;
    uint8_t digest[32], metadata[FW_PAGE_SIZE];
    if (address != FW_EMBEDDED_BASE && address != FW_RECOVERY_BASE) return false;
    spi_flash_multi_io_read(address - FW_FLASH_BASE + FW_RECOVERY_SIZE - FW_PAGE_SIZE,
                            metadata, sizeof metadata);
    memcpy(&manifest, metadata, sizeof manifest);
    for (unsigned i = sizeof manifest; i < sizeof metadata; ++i)
        if (metadata[i] != 0xff) return false;
    if (!recovery_manifest_header_valid(&manifest)) return false;
    hash_bytes(&manifest, offsetof(struct recovery_manifest, checksum), digest);
    if (memcmp(digest, manifest.checksum, 32)) return false;
    uint32_t vectors[2];
    spi_flash_multi_io_read(address - FW_FLASH_BASE, (uint8_t *)vectors, sizeof vectors);
    if (!vectors[0] || vectors[0] > 0xc000u || (vectors[0] & 7u) || !(vectors[1] & 1u) ||
        (vectors[1] & ~1u) < FW_RECOVERY_BASE ||
        (vectors[1] & ~1u) - FW_RECOVERY_BASE >= manifest.payload_size) return false;
    bsp_boot_hash(address, FW_RECOVERY_SIZE - FW_PAGE_SIZE, digest);
    return memcmp(digest, manifest.digest, 32) == 0;
}

bool bsp_boot_recovery_matches(void)
{
    uint8_t source[FW_PAGE_SIZE], target[FW_PAGE_SIZE];
    for (unsigned off = 0; off < FW_RECOVERY_SIZE; off += sizeof source) {
        spi_flash_multi_io_read(FW_EMBEDDED_BASE - FW_FLASH_BASE + off, source, sizeof source);
        spi_flash_multi_io_read(FW_RECOVERY_BASE - FW_FLASH_BASE + off, target, sizeof target);
        if (memcmp(source, target, sizeof source)) return false;
        bsp_sys_wdt_feed();
    }
    return true;
}

static enum boot_sync_error sync_error;

enum boot_sync_error bsp_boot_sync_error(void) { return sync_error; }

static bool sync_failed(enum boot_sync_error error)
{
    sync_error = error;
    return false;
}

bool bsp_boot_sync_recovery(void (*progress)(unsigned))
{
    uint8_t page[FW_PAGE_SIZE], check[FW_PAGE_SIZE];
    struct fota_copy_info info = { FW_EMBEDDED_BASE, FW_RECOVERY_BASE, FW_RECOVERY_SIZE }, readback;
    sync_error = BOOT_SYNC_OK;
    if (bsp_boot_recovery_version_matches()) return true;
    if (!bsp_boot_recovery_valid(FW_EMBEDDED_BASE)) return sync_failed(BOOT_SYNC_SOURCE);
    if (!bsp_boot_maintenance() || !bsp_boot_copy_cleanup()) return sync_failed(BOOT_SYNC_STORAGE);
    ota_copy_info_set(&info);
    if (!ota_copy_info_get(&readback) || memcmp(&info, &readback, sizeof info))
        return sync_failed(BOOT_SYNC_RECORD);
    // From this point the SBL owns recovery after any reset; leave its record intact on failure.
    for (unsigned off = 0; off < FW_RECOVERY_SIZE; off += sizeof page) {
        spi_flash_multi_io_read(FW_EMBEDDED_BASE - FW_FLASH_BASE + off, page, sizeof page);
        if (off % FW_SECTOR_SIZE == 0)
            spi_flash_sector_erase(FW_RECOVERY_BASE - FW_FLASH_BASE + off);
        spi_flash_multi_io_page_program(FW_RECOVERY_BASE - FW_FLASH_BASE + off, page, sizeof page);
        spi_flash_multi_io_read(FW_RECOVERY_BASE - FW_FLASH_BASE + off, check, sizeof check);
        if (memcmp(page, check, sizeof page)) return sync_failed(BOOT_SYNC_WRITE);
        bsp_sys_wdt_feed();
        progress((off + sizeof page) * 100u / FW_RECOVERY_SIZE);
    }
    if (!bsp_boot_recovery_matches() || !bsp_boot_recovery_valid(FW_RECOVERY_BASE))
        return sync_failed(BOOT_SYNC_VERIFY);
    ota_copy_done_set();
    if (ota_copy_info_get(&readback) || !bsp_boot_copy_cleanup()) return sync_failed(BOOT_SYNC_CLEANUP);
    return true;
}
