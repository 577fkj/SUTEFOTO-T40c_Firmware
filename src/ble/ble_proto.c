// FFE1 帧格式的纯逻辑：校验和、16 位字段的字节序转换。
#include "ble/ble_proto.h"

// 0x18049BFC + 0x18049C00：前者只有 r3 = frame、r0 = 0 两条指令，没有返回，落进后者的循环。
// 下标与 len − 3 的比较是有符号的（0x18049C14 blt）；每加一个字节就截成 8 位（0x18049C0E uxtb）。
// 原版缺陷 B51：见 TODO.md §9
uint8_t proto_checksum(const uint8_t *frame, int len)
{
    if (!frame || len < 3) return 0;
    uint8_t sum = 0;
    for (int i = 0; i < len - 3; i++)
        sum += frame[i + 1];
    return sum;
}

// 0x18041674
uint16_t byteswap16(uint16_t v)
{
    return (uint16_t)((v >> 8) | (v << 8));
}

// 0x18041C38
uint16_t bytes_to_u16_be(uint8_t hi, uint8_t lo)
{
    return (uint16_t)((hi << 8) + lo);
}
