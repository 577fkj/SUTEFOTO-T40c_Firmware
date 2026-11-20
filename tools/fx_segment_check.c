// 段字段期望由原固件 strh/str/strb 推出；倍率取自 dump 0x180552F0。
#include <assert.h>
#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "app/light/light_tables.c"
#include "app/light/fx_segment.c"

_Static_assert(sizeof(fx_seg_t) == 24 && offsetof(fx_seg_t, time_ms) == 0 &&
               offsetof(fx_seg_t, var_ms) == 2 && offsetof(fx_seg_t, level_a) == 4 &&
               offsetof(fx_seg_t, level_b) == 5 && offsetof(fx_seg_t, rgb_a) == 8 &&
               offsetof(fx_seg_t, white_a) == 12 && offsetof(fx_seg_t, rgb_b) == 16 &&
               offsetof(fx_seg_t, white_b) == 20 && offsetof(fx_seg_t, type) == 22 &&
               offsetof(fx_seg_t, repeat) == 23, "原固件的 24 字节段布局");
_Static_assert(_Generic(((fx_seg_t *)0)->time_ms, int16_t: 1, default: 0), "time_ms 必须有符号");
_Static_assert(_Generic(((fx_seg_t *)0)->var_ms, uint16_t: 1, default: 0), "var_ms 必须无符号");

int main(void)
{
    // 0x18048DA4 的逐字段写入；四个初始 padding 字节不能变化。
    uint8_t expected[24] = {
        0x00, 0x80, 0xff, 0xff, 0xff, 0x80, 0xa6, 0xa7,
        0x98, 0xba, 0xdc, 0xfe, 0xe1, 0xf0, 0xae, 0xaf,
        0xef, 0xcd, 0xab, 0x89, 0x7f, 0x80, 0xfe, 0x01
    };
    fx_seg_t out;
    memset(&out, 0xa5, sizeof(out));
    unsigned char *raw = (unsigned char *)&out;
    raw[6] = 0xa6;
    raw[7] = 0xa7;
    raw[14] = 0xae;
    raw[15] = 0xaf;
    fx_seg_fill(&out, INT16_MIN, UINT16_MAX, 0xff, 0x80,
                0xfedcba98u, 0xf0e1, 0x89abcdefu, 0x807f, 0xfe);
    assert(memcmp(&out, expected, sizeof(out)) == 0);
    assert(out.time_ms == -32768 && out.var_ms == 65535 && out.repeat == 1);

    // 0x18048DCA 接受整个 uint8_t 范围，包括零次重复。
    const uint8_t repeats[] = {0, 1, 255};
    expected[0] = 0xff;
    expected[1] = 0x7f;
    for (size_t i = 0; i < sizeof(repeats); ++i) {
        expected[23] = repeats[i];
        fx_seg_fill_rep(&out, INT16_MAX, UINT16_MAX, 0xff, 0x80,
                        0xfedcba98u, 0xf0e1, 0x89abcdefu, 0x807f, 0xfe, repeats[i]);
        assert(memcmp(&out, expected, sizeof(out)) == 0);
    }
    fx_seg_fill(&out, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    assert(out.repeat == 1 && raw[6] == 0xa6 && raw[7] == 0xa7 && raw[14] == 0xae && raw[15] == 0xaf);

    // 0x18041BEC 用字节数除 24，再按 uint32_t 取模；这些余数由原指令推出。
    fx_seg_t table[3];
    unsigned char *table_raw = (unsigned char *)table;
    for (size_t i = 0; i < sizeof(table); ++i) {
        table_raw[i] = (unsigned char)(0x20u + i);
    }
    const struct { int32_t input; int32_t expected; } steps[] = {
        {0, 0}, {1, 1}, {2, 2}, {3, 0}, {4, 1}, {8, 2},
        {-1, 0}, {-2, 2}, {INT32_MIN, 2}, {INT32_MAX, 1}
    };
    for (size_t i = 0; i < sizeof(steps) / sizeof(steps[0]); ++i) {
        int32_t step = steps[i].input;
        memset(&out, 0xff, sizeof(out));
        fx_seg_from_table(&out, table, (uint32_t)sizeof(table), &step);
        assert(step == steps[i].expected);
        assert(memcmp(&out, &table[steps[i].expected], sizeof(out)) == 0);
        fx_seg_from_table(&out, table, (uint32_t)sizeof(table), &step);
        assert(step == steps[i].expected);
        assert(memcmp(&out, &table[steps[i].expected], sizeof(out)) == 0);
    }

    // dump 0x180552F0 的十个 int32_t，按 0x18049734 的 10-speed 下标读取。
    const int32_t factors[] = {1, 2, 3, 5, 7, 10, 14, 20, 30, 45};
    for (int i = 0; i < 10; ++i) {
        assert(fx_speed_factor(10 - i) == factors[i]);
    }
    assert(fx_speed_factor(INT_MIN) == 45 && fx_speed_factor(-1) == 45 && fx_speed_factor(0) == 45);
    assert(fx_speed_factor(11) == 1 && fx_speed_factor(INT_MAX) == 1);
    puts("fx_segment_check: layout, padding, repeat, unsigned modulo and speed OK");
    return 0;
}
