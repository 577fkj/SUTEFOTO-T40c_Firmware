#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "config/flash_layout.h"

enum {
    BOOT_REQUEST = 1u, BOOT_UPDATING = 2u, BOOT_RUNNING = 4u, BOOT_PANIC = 8u,
};
enum boot_reason {
    BOOT_NORMAL, BOOT_MODE_KEY, BOOT_REQUESTED, BOOT_APP_INVALID,
    BOOT_INTERRUPTED, BOOT_FAULT_LIMIT, BOOT_STORAGE_ERROR,
};
struct boot_record {
    uint32_t magic, format, sequence, flags, failures, app_size;
    uint8_t app_digest[32], app_signature[64];
    uint8_t reserved[104];
    uint8_t checksum[32];
};
struct recovery_manifest {
    uint32_t magic, format, version, image_size, payload_size;
    uint8_t digest[32], checksum[32];
};
enum boot_sync_error {
    BOOT_SYNC_OK, BOOT_SYNC_SOURCE, BOOT_SYNC_STORAGE,
    BOOT_SYNC_RECORD, BOOT_SYNC_WRITE, BOOT_SYNC_VERIFY, BOOT_SYNC_CLEANUP,
};
_Static_assert(sizeof(struct boot_record) == FW_PAGE_SIZE, "journal page");
_Static_assert(sizeof(struct recovery_manifest) <= FW_PAGE_SIZE, "manifest page");

bool bsp_boot_load(struct boot_record *record);
bool bsp_boot_store(struct boot_record *record);
bool bsp_boot_verify_app(const struct boot_record *record);
enum boot_reason bsp_boot_decide(bool mode_key, bool watchdog);
bool bsp_boot_begin_ota(void);
bool bsp_boot_commit_app(uint32_t size, const uint8_t digest[32], const uint8_t signature[64]);
bool bsp_boot_manual_exit(void);
bool bsp_boot_mark_running(void);
bool bsp_boot_request_recovery(void);
void bsp_boot_note_panic(void);
bool bsp_boot_maintenance(void);
bool bsp_boot_copy_cleanup(void);
bool bsp_boot_recovery_version_matches(void);
bool bsp_boot_recovery_valid(uint32_t address);
bool bsp_boot_recovery_matches(void);
bool bsp_boot_sync_recovery(void (*progress)(unsigned));
enum boot_sync_error bsp_boot_sync_error(void);
bool bsp_boot_vectors_valid(uint32_t address, uint32_t size);
void bsp_boot_hash(uint32_t address, uint32_t size, uint8_t digest[32]);

bool bsp_boot_watchdog_reset(void);
void bsp_boot_jump_app(void);
bool bsp_boot_jump_recovery(void);
