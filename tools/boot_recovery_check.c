#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "recovery/boot/bsp_boot.c"
#include "recovery/ota/pub_key.c"
#include "../sdk/module/settings/inflash_settings.c"
#include "../sdk/module/settings/ota_settings.c"

static uint8_t flash[0x80000], baseline[0x80000], changed[0x80000];
static jmp_buf power_lost;
static unsigned mutations, cut_at, cut_phase, recoveries, bytes_read;
static bool fail_program, manifests_only, app_vectors_only;
static unsigned app_bytes_read;

void bsp_sys_wdt_feed(void) {}
void memcpy32(uint32_t *dest, const uint32_t *src, uint32_t words) { memcpy(dest, src, words * 4u); }
void ls_assert(const char *expr, const char *file, int line)
{ fprintf(stderr, "%s:%d: %s\n", file, line, expr); abort(); }
uint32_t get_ota_settings_offset(void) { return 0x7ff00; }

static void read_flash(uint32_t offset, uint8_t *data, uint16_t length)
{
    assert(offset <= sizeof flash && length <= sizeof flash - offset);
    uint32_t app_start = FW_APP_BASE - FW_FLASH_BASE;
    uint32_t app_end = FW_EMBEDDED_BASE - FW_FLASH_BASE;
    if (offset < app_end && offset + length > app_start) {
        assert(!app_vectors_only || (offset == app_start && length == 8));
        app_bytes_read += length;
    }
    if (manifests_only) {
        assert(length == sizeof(struct recovery_manifest));
        assert(offset == FW_EMBEDDED_BASE - FW_FLASH_BASE + FW_RECOVERY_SIZE - FW_PAGE_SIZE ||
               offset == FW_RECOVERY_BASE - FW_FLASH_BASE + FW_RECOVERY_SIZE - FW_PAGE_SIZE);
    }
    bytes_read += length;
    memcpy(data, flash + offset, length);
}
void spi_flash_multi_io_read(uint32_t offset, uint8_t *data, uint16_t length) { read_flash(offset, data, length); }
void spi_flash_quad_io_read(uint32_t offset, uint8_t *data, uint16_t length) { read_flash(offset, data, length); }

static void mutate(uint32_t offset, const uint8_t *data, unsigned size)
{
    assert((offset >= 0x6a000 && offset + size <= 0x7c000) ||
           (offset >= 0x7f000 && offset + size <= 0x80000));
    ++mutations;
    bool cut = cut_at == mutations;
    if (cut && cut_phase == 0) longjmp(power_lost, 1);
    if (fail_program && data && offset == FW_RECOVERY_BASE - FW_FLASH_BASE) return;
    unsigned count = cut && cut_phase == 1 ? size / 2u : size;
    for (unsigned i = 0; i < count; ++i) {
        if (data) flash[offset + i] &= data[i];
        else flash[offset + i] = 0xff;
    }
    if (cut) longjmp(power_lost, 1);
}
void spi_flash_sector_erase(uint32_t offset) { mutate(offset & ~4095u, NULL, 4096); }
void spi_flash_multi_io_page_program(uint32_t offset, uint8_t *data, uint16_t length)
{
    assert(length && (offset & 255u) + length <= 256);
    mutate(offset, data, length);
}
void spi_flash_quad_page_program(uint32_t offset, uint8_t *data, uint16_t length)
{ spi_flash_multi_io_page_program(offset, data, length); }

#define FLASH_BASE_ADDR FW_FLASH_BASE
#include "sbl_copy.inc"

static void progress(unsigned percent)
{
    assert(percent <= 100);
}

static void reset_fixture(const uint8_t *source)
{
    memcpy(flash, source, sizeof flash);
    mutations = cut_at = bytes_read = app_bytes_read = 0;
    fail_program = manifests_only = app_vectors_only = false;
}

static void check_version_fast_path(void)
{
    bytes_read = 0;
    manifests_only = true;
    assert(bsp_boot_recovery_version_matches());
    assert(bytes_read == 2u * sizeof(struct recovery_manifest));
    bytes_read = 0;
    assert(bsp_boot_sync_recovery(progress) && mutations == 0);
    assert(bytes_read == 2u * sizeof(struct recovery_manifest));
    manifests_only = false;
}

static void alter_embedded(unsigned version)
{
    struct recovery_manifest manifest;
    unsigned offset = FW_EMBEDDED_BASE - FW_FLASH_BASE + FW_RECOVERY_SIZE - FW_PAGE_SIZE;
    memcpy(&manifest, flash + offset, sizeof manifest);
    manifest.version = version;
    hash_bytes(&manifest, offsetof(struct recovery_manifest, checksum), manifest.checksum);
    memcpy(flash + offset, &manifest, sizeof manifest);
}

static void sbl_resume(void)
{
    struct fota_copy_info info;
    if (ota_copy_info_get(&info)) {
        assert(info.fw_copy_src_addr == FW_EMBEDDED_BASE && info.fw_copy_dst_addr == FW_RECOVERY_BASE &&
               info.fw_copy_size == FW_RECOVERY_SIZE);
        fw_copy(info.fw_copy_src_addr, info.fw_copy_dst_addr, info.fw_copy_size);
        ota_copy_done_set();
    }
}

static void assert_protected(const uint8_t *source)
{
    assert(!memcmp(flash, source, 0x6a000));
    assert(!memcmp(flash + 0x7c000, source + 0x7c000, 0x3000));
}

static void check_sync_cuts(void)
{
    reset_fixture(baseline);
    alter_embedded(2);
    memcpy(changed, flash, sizeof changed);
    assert(bsp_boot_sync_recovery(progress));
    unsigned operations = mutations;
    assert(bsp_boot_recovery_matches() && bsp_boot_recovery_valid(FW_RECOVERY_BASE));
    for (unsigned phase = 0; phase < 3; ++phase) {
        for (unsigned step = 1; step <= operations; ++step) {
            reset_fixture(changed);
            cut_at = step; cut_phase = phase;
            if (!setjmp(power_lost)) (void)bsp_boot_sync_recovery(progress);
            cut_at = 0;
            sbl_resume();
            assert(bsp_boot_recovery_valid(FW_RECOVERY_BASE));
            assert_protected(changed);
            assert(bsp_boot_copy_cleanup());
            assert(bsp_boot_sync_recovery(progress));
            assert(bsp_boot_recovery_matches());
            ++recoveries;
        }
    }
    reset_fixture(changed);
    fail_program = true;
    assert(!bsp_boot_sync_recovery(progress));
    assert(bsp_boot_sync_error() == BOOT_SYNC_WRITE);
    assert(!bsp_boot_begin_ota()); // Never destroy the SBL's recovery source.
    fail_program = false;
    sbl_resume();
    assert(bsp_boot_recovery_matches());
    // Interrupt the SBL itself at every erase, page write and record invalidation.
    reset_fixture(changed);
    struct fota_copy_info info = {FW_EMBEDDED_BASE, FW_RECOVERY_BASE, FW_RECOVERY_SIZE};
    ota_copy_info_set(&info);
    memcpy(changed, flash, sizeof changed);
    mutations = 0; sbl_resume(); operations = mutations;
    for (unsigned phase = 0; phase < 3; ++phase) {
        for (unsigned step = 1; step <= operations; ++step) {
            reset_fixture(changed); cut_at = step; cut_phase = phase;
            if (!setjmp(power_lost)) sbl_resume();
            cut_at = 0; sbl_resume();
            assert(bsp_boot_recovery_valid(FW_RECOVERY_BASE) && bsp_boot_recovery_matches());
            assert_protected(changed);
            ++recoveries;
        }
    }
    reset_fixture(changed);
    cut_at = 17; cut_phase = 1;
    if (!setjmp(power_lost)) sbl_resume();
    cut_at = mutations + 37;
    if (!setjmp(power_lost)) sbl_resume();
    cut_at = 0;
    sbl_resume();
    assert(bsp_boot_recovery_matches() && bsp_boot_recovery_valid(FW_RECOVERY_BASE));
    recoveries += 2;
}

static void check_boot_and_journal(void)
{
    reset_fixture(baseline);
    struct boot_record record;
    assert(bsp_boot_load(&record));
    bytes_read = 0;
    assert(bsp_boot_verify_app(&record));
    assert(bytes_read == FW_APP_SIZE + 8u); // Signed APP covers the embedded REC once.
    uint8_t bad_digest[32], bad_signature[64];
    memcpy(bad_digest, record.app_digest, sizeof bad_digest);
    memcpy(bad_signature, record.app_signature, sizeof bad_signature);
    bad_digest[0] ^= 1;
    assert(!bsp_boot_commit_app(record.app_size, bad_digest, record.app_signature));
    bad_signature[0] ^= 1;
    assert(!bsp_boot_commit_app(record.app_size, record.app_digest, bad_signature));

    // Startup accepts the journaled image identity without reading its payload or checking its signature.
    reset_fixture(baseline);
    assert(bsp_boot_load(&record));
    record.app_digest[0] ^= 1;
    record.app_signature[0] ^= 1;
    assert(bsp_boot_store(&record));
    app_vectors_only = true;
    bytes_read = app_bytes_read = 0;
    assert(bsp_boot_decide(false, false) == BOOT_NORMAL);
    assert(app_bytes_read == 8);
    app_vectors_only = false;

    reset_fixture(baseline);
    assert(bsp_boot_load(&record));
    assert(bsp_boot_decide(false, false) == BOOT_NORMAL);
    for (unsigned count = 1; count <= 3; ++count) {
        assert(bsp_boot_mark_running());
        enum boot_reason reason = bsp_boot_decide(false, true);
        assert(reason == (count < 3 ? BOOT_NORMAL : BOOT_FAULT_LIMIT));
        assert(bsp_boot_load(&record) && record.failures == count);
        assert(bsp_boot_decide(false, false) == reason);
        assert(bsp_boot_load(&record) && record.failures == count);
    }
    assert(bsp_boot_manual_exit());
    assert(bsp_boot_load(&record) && !record.failures);
    assert(bsp_boot_request_recovery() && bsp_boot_decide(false, false) == BOOT_REQUESTED);
    assert(bsp_boot_manual_exit() && bsp_boot_decide(true, false) == BOOT_MODE_KEY);
    assert(bsp_boot_mark_running()); bsp_boot_note_panic();
    assert(bsp_boot_decide(false, true) == BOOT_NORMAL);
    assert(bsp_boot_load(&record) && record.failures == 1); // Panic + watchdog counts once.
    assert(bsp_boot_maintenance() && bsp_boot_decide(false, true) == BOOT_NORMAL);
    assert(bsp_boot_load(&record) && record.failures == 1);
    assert(bsp_boot_begin_ota());
    flash[FW_APP_BASE - FW_FLASH_BASE + 500] ^= 1;
    assert(bsp_boot_decide(false, false) == BOOT_INTERRUPTED);
    assert(!bsp_boot_commit_app(record.app_size, record.app_digest, record.app_signature));
    flash[FW_APP_BASE - FW_FLASH_BASE + 500] ^= 1;
    assert(bsp_boot_commit_app(record.app_size, record.app_digest, record.app_signature));
    assert(bsp_boot_load(&record) && !record.failures && !record.flags);
    flash[FW_APP_BASE - FW_FLASH_BASE] ^= 1; // Invalid initial stack pointer is still rejected at startup.
    assert(bsp_boot_decide(false, false) == BOOT_APP_INVALID);

    // Exercise rollover in both directions, including torn erases/programs.
    for (unsigned rollover = 0; rollover < 2; ++rollover) {
        reset_fixture(baseline);
        for (unsigned i = 0; i < 15 + 16 * rollover; ++i) {
            bsp_boot_load(&record); record.failures = 2; assert(bsp_boot_store(&record));
        }
        memcpy(changed, flash, sizeof changed);
        for (unsigned phase = 0; phase < 3; ++phase) {
            for (unsigned step = 1; step <= 2; ++step) {
                reset_fixture(changed); bsp_boot_load(&record); record.failures = 3;
                cut_at = step; cut_phase = phase;
                if (!setjmp(power_lost)) (void)bsp_boot_store(&record);
                cut_at = 0;
                assert(bsp_boot_load(&record) && (record.failures == 2 || record.failures == 3));
            }
        }
    }
}

int main(int argc, char **argv)
{
    assert(argc == 3);
    FILE *file = fopen(argv[1], "rb"); assert(file);
    assert(fread(baseline, 1, sizeof baseline, file) == sizeof baseline); fclose(file);
    reset_fixture(baseline);
    assert(bsp_boot_recovery_valid(FW_EMBEDDED_BASE));
    check_version_fast_path();
    alter_embedded(0); // Rollback is synchronized, not rejected as an older version.
    assert(bsp_boot_sync_recovery(progress) && bsp_boot_recovery_matches());
    assert(bsp_boot_sync_error() == BOOT_SYNC_OK);
    reset_fixture(baseline);
    flash[FW_RECOVERY_BASE - FW_FLASH_BASE + 200] ^= 1;
    check_version_fast_path(); // Same version deliberately skips REC content validation.
    assert(!bsp_boot_recovery_matches());
    reset_fixture(baseline);
    flash[FW_EMBEDDED_BASE - FW_FLASH_BASE + 200] ^= 1;
    check_version_fast_path();
    alter_embedded(2);
    assert(!bsp_boot_sync_recovery(progress) && mutations == 0);
    assert(bsp_boot_sync_error() == BOOT_SYNC_SOURCE);
    for (unsigned field = 0; field < 5; ++field) {
        if (field == 2) continue; // Every uint32 version, including zero, is supported.
        reset_fixture(baseline);
        memset(flash + FW_RECOVERY_BASE - FW_FLASH_BASE + FW_RECOVERY_SIZE - FW_PAGE_SIZE + field * 4u, 0, 4);
        assert(!bsp_boot_recovery_version_matches() && mutations == 0);
        assert(bsp_boot_sync_recovery(progress) && bsp_boot_recovery_matches());
    }
    check_sync_cuts();
    check_boot_and_journal();
    file = fopen(argv[2], "rb"); assert(file);
    assert(fread(changed, 1, sizeof changed, file) == sizeof changed); fclose(file);
    reset_fixture(changed);
    struct boot_record record;
    assert(bsp_boot_load(&record) && bsp_boot_verify_app(&record));
    assert(!bsp_boot_recovery_valid(FW_EMBEDDED_BASE));
    assert(!bsp_boot_commit_app(record.app_size, record.app_digest, record.app_signature) && mutations == 0);
    printf("boot_recovery_check: manifest-only same-version reads, signed invalid REC rejection, %u APP/SBL flash interruptions, journal, boot decisions and version rollback passed\n", recoveries);
    return 0;
}
