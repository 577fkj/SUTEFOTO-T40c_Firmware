#pragma once
// 广播包与扫描响应的内容（纯逻辑，不包含协议栈头文件，可在主机上编译）：设备名的生成与两段数据的打包。
// 这是原固件 start_adv 0x18049B04 里与协议栈无关的那一段；取地址、开始广播在 ble/ble_app.c。
#include <stdint.h>

// 定义在 ble_adv.c。
extern char    adv_name[16];        // 设备名 "ST40CRGB-XXYYZZ" 连结尾 0 共 16 字节，扫描响应与 GAP 设备名共用；
                                    // 初值 "ST40CRGB-123456"，保留原固件 0x117C 的 16 字节缓冲
extern uint8_t adv_data[28];        // 广播包；初值 05 09 'u' 'a' 'r' 't' 其余 0（.data 镜像 0x18034ADC，开播前被覆盖）：原固件 0x1160
extern uint8_t scan_rsp_data[31];   // 扫描响应，初值全 0：原固件 0x1925

// SDK adv_data_pack 的类型（module/ble/ls_ble.h）：可变参数按「类型、数据指针、长度」三个一组，共 field_nums 组；
// 每组在 buf 里写成 [长度 + 1][类型][数据]，返回写完后的位置。固件里传 adv_data_pack，主机自检里传等价的实现。
typedef uint8_t *(*ble_adv_pack_fn)(uint8_t *buf, uint8_t field_nums, ...);

// 生成设备名并打包广播包、扫描响应（基于 start_adv 的 0x18049B36–0x18049B92）。依次：
//   adv_name      = snprintf(..., "ST40CRGB-%02X%02X%02X", addr[0], addr[1], addr[2])（六位大写十六进制后缀）
//   adv_data      = pack 3 组：0x03 + {12 18}（0x1804CDE8）、0x02 + {E0 FF E7 FE}（0x1138，.data 镜像 0x18034AB4）、
//                   0xFF + "SUTU_RGBLED_40C" 连结尾 0 共 16 字节（0x18049BA4）；共 28 字节。
//   scan_rsp_data = pack 1 组：0x08 + adv_name 16 字节 = 11 08 "ST40CRGB-XXYYZZ" 00，共 18 字节。
// addr：dev_manager_get_identity_bdaddr 给出的 6 字节地址，只用前 3 字节。
// *adv_len、*rsp_len：两段的长度（pack 的返回值减去缓冲首地址，截成 8 位）。
void ble_adv_fill(ble_adv_pack_fn pack, const uint8_t *addr, uint8_t *adv_len, uint8_t *rsp_len);
