#pragma once
// FFE1 应用协议的帧格式（F35）：帧头帧尾、命令码、校验和、16 位字段的字节序转换。纯逻辑，可在主机上编译。
// 帧：FA <cmd> … <chk> 8A，chk 是从 cmd 起到 chk 前一个字节的 8 位累加和。各命令的语义在 app/ble_cmd.h。
#include <stdint.h>

#define BLE_PROTO_HEAD      0xFA    // 帧头：ble_cmd_parse 0x18043D9E
#define BLE_PROTO_TAIL      0x8A    // 帧尾：0x18043DA4

// 命令码（帧的第 2 个字节）。查询：ble_cmd_parse 0x18043DAA–0x18043DC2；设置：ble_cmd_set_handle 0x1803DAF8–0x1803DB04
#define BLE_CMD_STATUS      0x01    // 查询状态（电量、模式）
#define BLE_CMD_GET_CCT     0x02    // 查询 CCT 参数
#define BLE_CMD_GET_HSI     0x03    // 查询 HSI 参数
#define BLE_CMD_GET_RGBCW   0x04    // 查询 RGBCW 参数
#define BLE_CMD_GET_FX      0x05    // 查询特效参数
#define BLE_CMD_SET_CCT     0x06    // 设置 CCT
#define BLE_CMD_SET_HSI     0x07    // 设置 HSI
#define BLE_CMD_SET_RGBCW   0x08    // 设置 RGBCW
#define BLE_CMD_SET_FX      0x09    // 设置特效
#define BLE_CMD_CAPS        0x20    // 查询能力（色温范围）
#define BLE_CMD_ENTER_OTA   0x2D    // 沿用 Recovery 进入操作码；APP 保存后重启进入 Recovery。

// 帧的校验和（0x18049BFC；它没有返回指令，直接落进循环体 0x18049C00，两段合起来是一个函数）。
// 返回 frame[1] … frame[len − 3] 的 8 位累加和：整帧去掉帧头、校验字节、帧尾之后的 len − 3 个字节。
// frame：整帧的起始（帧头）；校验字节与帧尾的位置不读，可以还没填。
// len：整帧的字节数。INT_MIN + 3 ≤ len ≤ 3（减法不溢出）时返回 0；极端负长度见 B51。
// 原版缺陷 B51：见 TODO.md §9
uint8_t proto_checksum(const uint8_t *frame, int len);

// 交换 16 位数的高低字节（0x18041674）：返回 (v >> 8) | (v << 8) 的低 16 位。
// 应答帧里的 16 位字段是大端：调用者把换过的结果按小端写进帧（先低字节后高字节），帧里就是高字节在前。
uint16_t byteswap16(uint16_t v);

// 两个字节拼成 16 位数（0x18041C38）：返回 hi × 256 + lo。设置命令里的色温、色相是大端，hi 是先收到的那个字节。
uint16_t bytes_to_u16_be(uint8_t hi, uint8_t lo);
