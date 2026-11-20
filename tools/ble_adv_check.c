// 主机自检：名称、广播及扫描响应的期望字节取自首个提交 8118dbf。
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "ble/ble_adv.c"

// 与原固件（SDK）的 adv_data_pack 0x180364FC 等价：每组取 3 个可变参数（类型、数据指针、长度），
// 写成 [长度 + 1][类型][数据]；长度、长度 + 1 都截成 8 位（0x18036532、0x18036536）。
static uint8_t *pack(uint8_t *buf, uint8_t field_nums, ...)
{
    va_list ap;
    va_start(ap, field_nums);
    for (int i = 0; i != field_nums; i++) {
        int type = va_arg(ap, int);
        const void *data = va_arg(ap, const void *);
        int len = va_arg(ap, int);
        uint8_t n = (uint8_t)(len + 1);
        buf[0] = n;
        buf[1] = (uint8_t)type;
        memcpy(buf + 2, data, (uint8_t)len);
        buf += n + 1;
    }
    va_end(ap);
    return buf;
}

int main(void)
{
    static const uint8_t adv_want[28] = {
        0x03, 0x03, 0x12, 0x18,
        0x05, 0x02, 0xE0, 0xFF, 0xE7, 0xFE,
        0x11, 0xFF, 'S', 'U', 'T', 'U', '_', 'R', 'G', 'B', 'L', 'E', 'D', '_', '4', '0', 'C', 0,
    };
    static const uint8_t adv_init[28] = { 0x05, 0x09, 'u', 'a', 'r', 't' };
    static const uint8_t zero[31] = {0};
    static const uint8_t address1[6] = { 0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC };
    static const uint8_t address2[6] = { 0xAB, 0x0C, 0xEF, 0x11, 0x22, 0x33 };
    uint8_t adv_len = 0, rsp_len = 0;

    assert(!memcmp(adv_name, "ST40CRGB-123456", sizeof adv_name));
    assert(!memcmp(adv_data, adv_init, sizeof adv_data));
    assert(!memcmp(scan_rsp_data, zero, sizeof scan_rsp_data));

    ble_adv_fill(pack, address1, &adv_len, &rsp_len);
    assert(!memcmp(adv_name, "ST40CRGB-123456", sizeof adv_name));
    assert(adv_len == sizeof adv_want && !memcmp(adv_data, adv_want, sizeof adv_want));
    assert(adv_len + 3 <= 31); // SDK 为可发现广播另加 3 字节 Flags。
    assert(rsp_len == 18 && !memcmp(scan_rsp_data, "\x11\x08" "ST40CRGB-123456", 18));
    assert(!memcmp(scan_rsp_data + rsp_len, zero, sizeof scan_rsp_data - rsp_len));

    adv_len = rsp_len = 0;
    ble_adv_fill(pack, address2, &adv_len, &rsp_len);
    assert(!memcmp(adv_name, "ST40CRGB-AB0CEF", sizeof adv_name));
    assert(adv_len == sizeof adv_want && !memcmp(adv_data, adv_want, sizeof adv_want));
    assert(rsp_len == 18 && !memcmp(scan_rsp_data, "\x11\x08" "ST40CRGB-AB0CEF", 18));
    assert(!memcmp(scan_rsp_data + rsp_len, zero, sizeof scan_rsp_data - rsp_len));
    puts("ble_adv_check: initial-commit name, advertisement and scan response passed");
}
