// 主机自检：FFE1 帧格式与 16 位字段的字节序转换。
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "ble/ble_proto.c"

#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))

int main(void)
{
    // proto_checksum：只加 frame[1] … frame[len − 3]
    static const struct { int len; uint8_t frame[14]; uint8_t want; } sum[] = {
        {  4, { 0xFA, 0x01, 0x01, 0x8A }, 0x01 },                                               // 查询帧
        {  5, { 0xFA, 0x06, 0x01, 0x00, 0x8A }, 0x07 },                                         // 设置命令的应答帧
        { 14, { 0xFA, 0x01, 0, 0, 0, 0x4D, 0x81, 0x02, 0x01, 0, 0, 0, 0x00, 0x8A }, 0xD2 },     // 状态帧
        // 帧头、校验字节、帧尾换成别的值，结果不变
        {  5, { 0x55, 0x06, 0x01, 0xFF, 0x55 }, 0x07 },
        { 14, { 0x00, 0x01, 0, 0, 0, 0x4D, 0x81, 0x02, 0x01, 0, 0, 0, 0xFF, 0x00 }, 0xD2 },
        // 累加超过 255 回绕：0xF0 + 0x20 + 0x05 = 0x115
        {  6, { 0xFA, 0xF0, 0x20, 0x05, 0x00, 0x8A }, 0x15 },
    };
    for (int i = 0; i < COUNT(sum); i++)
        assert(proto_checksum(sum[i].frame, sum[i].len) == sum[i].want);

    // 全 0xFF 的 19 字节：16 × 0xFF = 0xFF0 回绕成 0xF0；INT_MIN + 3 ≤ len ≤ 3 时不累加（排除 B51 的减法溢出）
    static const int short_len[] = { 3, 2, 1, 0, -1, -1000 };
    uint8_t ff[19];
    memset(ff, 0xFF, sizeof ff);
    assert(proto_checksum(ff, 19) == 0xF0);
    for (int i = 0; i < COUNT(short_len); i++)
        assert(proto_checksum(ff, short_len[i]) == 0);

    // byteswap16：2800、10000 是能力应答里的色温上下限（ble_cmd_parse 0x18043DD8–0x18043DEC）
    static const uint16_t swap[][2] = {
        { 2800, 0xF00A }, { 10000, 0x1027 }, { 0x0000, 0x0000 }, { 0x00FF, 0xFF00 }, { 0x8001, 0x0180 }, { 0xFFFF, 0xFFFF },
    };
    for (int i = 0; i < COUNT(swap); i++)
        assert(byteswap16(swap[i][0]) == swap[i][1]);

    // bytes_to_u16_be
    static const struct { uint8_t hi, lo; uint16_t want; } be[] = {
        { 0x15, 0xE0, 5600 }, { 0xFF, 0xFF, 65535 }, { 0x00, 0x00, 0 }, { 0x01, 0x00, 256 }, { 0x00, 0xFF, 255 }, { 0x80, 0x01, 0x8001 },
    };
    for (int i = 0; i < COUNT(be); i++)
        assert(bytes_to_u16_be(be[i].hi, be[i].lo) == be[i].want);

    puts("ble_proto_check 通过");
    return 0;
}
