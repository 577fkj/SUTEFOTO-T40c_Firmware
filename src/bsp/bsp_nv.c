// 非易失存储：tinyfs 根目录下记录的读、写、落盘，都是对 SDK tinyfs 的单行转发。接口见 bsp_nv.h。
#include "bsp_nv.h"
#include "tinyfs.h"

// 原固件没有单独的函数：= light_param_read_flash 0x1804813C 里 0x1804814E 处对 tinyfs_read 0x1804A494 的调用。
uint8_t bsp_nv_read(uint16_t record, uint8_t *data, uint16_t *len)
{
    return tinyfs_read(ROOT_DIR, record, data, len);
}

// 原固件没有单独的函数：= light_param_save 0x180486D8 里 0x180486E4 处对 tinyfs_write 0x1804A550 的调用。
uint8_t bsp_nv_write(uint16_t record, uint8_t *data, uint16_t len)
{
    return tinyfs_write(ROOT_DIR, record, data, len);
}

// 原固件没有单独的函数：= light_param_save 0x180486D8 里 0x180486EA 处对 tinyfs_write_through 0x1804A5E4 的调用。
// tinyfs_write_through 的返回值（补齐到整页的字节数）原固件不用。
void bsp_nv_write_through(void)
{
    tinyfs_write_through();
}
