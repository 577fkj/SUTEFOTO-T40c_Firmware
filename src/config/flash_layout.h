#pragma once

#define FW_FLASH_BASE       0x18000000u
#define FW_APP_BASE         0x18034000u
#define FW_APP_SIZE         0x36000u
#define FW_BOOT_BASE        0x1806A000u
#define FW_BOOT_SIZE        0x2000u
#define FW_RECOVERY_BASE    0x1806C000u
#define FW_RECOVERY_SIZE    0x10000u
#define FW_EMBEDDED_BASE    0x1805A000u
#define FW_STORAGE_BASE     0x1807C000u
#define FW_SETTINGS_BASE    0x1807F000u
#define FW_SECTOR_SIZE      4096u
#define FW_PAGE_SIZE        256u
#define FW_RECOVERY_MAGIC   0x56434552u
#define FW_BOOT_MAGIC       0x544F4F42u
#define FW_FORMAT           1u
#define FW_RESET_SYNC       0x52454353u
#define FW_RESET_REQUEST    0x52454351u

_Static_assert(FW_APP_BASE + FW_APP_SIZE == FW_BOOT_BASE, "APP boundary");
_Static_assert(FW_BOOT_BASE + FW_BOOT_SIZE == FW_RECOVERY_BASE, "journal boundary");
_Static_assert(FW_RECOVERY_BASE + FW_RECOVERY_SIZE == FW_STORAGE_BASE, "Recovery boundary");
_Static_assert(FW_EMBEDDED_BASE + FW_RECOVERY_SIZE == FW_BOOT_BASE, "embedded boundary");
