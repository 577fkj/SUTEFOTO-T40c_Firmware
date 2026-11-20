// 广播包与扫描响应的内容（纯逻辑）：设备名的生成与两段数据的打包。
#include "ble/ble_adv.h"
#include <stdio.h>

char    adv_name[16] = "ST40CRGB-123456";   // @0x18034AF8[16]
uint8_t adv_data[28] = {                    // @0x18034ADC[28]：SDK 例程 ble_uart_server 留下的初值
    0x05, 0x09, 'u', 'a', 'r', 't', 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
};
uint8_t scan_rsp_data[31];

// 广播与扫描响应按首个提交 8118dbf 的格式打包。
static const uint8_t adv_uuid_complete[2] = { 0x12, 0x18 };
static const uint8_t adv_uuid_more[4] = { 0xE0, 0xFF, 0xE7, 0xFE };
static const char adv_manu[16] = "SUTU_RGBLED_40C";

void ble_adv_fill(ble_adv_pack_fn pack, const uint8_t *addr, uint8_t *adv_len, uint8_t *rsp_len)
{
    snprintf(adv_name, sizeof adv_name, "ST40CRGB-%02X%02X%02X", addr[0], addr[1], addr[2]);
    uint8_t *end = pack(adv_data, 3,
                        0x03, adv_uuid_complete, (int)sizeof adv_uuid_complete,
                        0x02, adv_uuid_more, (int)sizeof adv_uuid_more,
                        0xFF, adv_manu, (int)sizeof adv_manu);
    *adv_len = (uint8_t)(end - adv_data);
    end = pack(scan_rsp_data, 1, 0x08, adv_name, (int)sizeof adv_name);
    *rsp_len = (uint8_t)(end - scan_rsp_data);
}
