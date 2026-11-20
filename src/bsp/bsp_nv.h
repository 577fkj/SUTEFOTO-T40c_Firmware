#pragma once
// 非易失存储：tinyfs 根目录（SDK 的 ROOT_DIR，原固件 root_dir_ptr RAM 0x11E8）下的记录读写与落盘。
// 原固件应用侧的调用点只有 light_param_read_flash 0x1804813C 与 light_param_save 0x180486D8（记录号 0x3FA，60 字节的 light_state）；
// 记录号与长度由调用者给，不在这一层定义。tinyfs 的语义以官方 linkedsemi-doc/src/sdk/module/tinyfs/tinyfs.md 为准。
#include <stdint.h>

// = tinyfs_read(ROOT_DIR, record, data, len)。*len 调用前填缓冲区大小（原固件填 60），返回后是 tinyfs 写回的长度。
// 返回 tinyfs 的错误码，0 = 成功。原固件的调用点：0x1804813C。
uint8_t bsp_nv_read(uint16_t record, uint8_t *data, uint16_t *len);

// = tinyfs_write(ROOT_DIR, record, data, len)。返回值同上。原固件的调用点：0x180486D8，写完紧接着调 tinyfs_write_through()。
uint8_t bsp_nv_write(uint16_t record, uint8_t *data, uint16_t len);

// = tinyfs_write_through()：把 tinyfs 缓存里的内容写进 flash。原固件的调用点：0x180486D8。
void bsp_nv_write_through(void);
