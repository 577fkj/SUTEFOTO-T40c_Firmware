// 按原固件生成下一特效段，保留随机余数、分支内缩放和半字截断。
#include "app/light/fx.h"
#include "app/light/light_calc.h"
#include <string.h>

static int32_t last_index;  // 原 RAM 0x1450，初值 0。
static int32_t step;        // 原 RAM 0x144C，初值 0。

// 原固件 0x18048DF4：完整特效号比较，速度变化不重置段计数。
int32_t fx_next_segment(int fx_index, fx_seg_t *out, int32_t factor, fx_rand_fn rand)
{
    fx_time_factor = (uint32_t)(factor < 1 ? 1 : factor > 45 ? 45 : factor);
    const fx_seg_t *table = NULL;
    uint32_t table_bytes = 0;
    uint16_t time, level, white, repeat;
    uint8_t level_a;
    int32_t white_base;

    if (last_index != fx_index) {
        step = 0;
        last_index = fx_index;
    }
    switch (fx_index) {
    case 1: table = fx_tbl_1; table_bytes = sizeof(fx_tbl_1); break;
    case 2: table = fx_tbl_2; table_bytes = sizeof(fx_tbl_2); break;
    case 3: table = fx_tbl_3; table_bytes = sizeof(fx_tbl_3); break;
    case 5: table = fx_tbl_5; table_bytes = sizeof(fx_tbl_5); break;
    case 10: table = fx_tbl_10; break;
    case 11: table = fx_tbl_11; break;
    case 12: table = fx_tbl_12; break;
    case 13: table = fx_tbl_13; table_bytes = sizeof(fx_tbl_13); break;
    case 14: table = fx_tbl_14; table_bytes = sizeof(fx_tbl_14); break;
    case 15: table = fx_tbl_15; table_bytes = sizeof(fx_tbl_15); break;
    case 16: table = fx_tbl_16; table_bytes = sizeof(fx_tbl_16); break;
    case 17: table = fx_tbl_17; table_bytes = sizeof(fx_tbl_17); break;
    case 18:
        step %= 2;
        table = fx_tbl_18; table_bytes = sizeof(fx_tbl_18); break;
    case 21:
        step %= 2;
        table = fx_tbl_21; table_bytes = sizeof(fx_tbl_21); break;
    case 24: table = fx_tbl_24; break;
    case 25: table = fx_tbl_25; break;
    case 26: table = fx_tbl_26; break;
    case 27: table = fx_tbl_27; break;
    case 28: table = fx_tbl_28; break;
    case 29: table = fx_tbl_29; break;
    case 30: table = fx_tbl_30; break;
    case 31: table = fx_tbl_31; break;
    case 32: table = fx_tbl_32; break;
    case 34: table = fx_tbl_34; break;
    case 35: table = fx_tbl_35; table_bytes = sizeof(fx_tbl_35); break;
    case 4:
        time = (uint16_t)((uint32_t)rand() % 2000 + 200);
        level = (uint16_t)((uint32_t)rand() % 100 + 100);
        fx_seg_fill(out, (int16_t)time, 0, 255, (uint8_t)level,
                    0, 255, 0, 255, 0);
        break;
    case 6:
        step %= 2;
        if (step != 0) {
            time = (uint16_t)((uint32_t)rand() % 20 + 30);
            fx_seg_fill_rep(out, (int16_t)time, time >> 2, 150, 0,
                            0, 65280, 0, 65280, 8, 5);
        } else {
            time = (uint16_t)((uint32_t)rand() % 5000 + 1000);
            fx_seg_fill(out, (int16_t)time, 0, 255, 255,
                        0, 65280, 0, 65280, 7);
        }
        break;
    case 7:
        time = (uint16_t)((uint32_t)rand() % 2000 + 500);
        level = (uint16_t)((uint32_t)rand() % 100 + 100);
        white_base = ((uint32_t)rand() % 100 + 55) * 256;
        white = (uint16_t)(white_base + (uint32_t)rand() % 200 + 55);
        fx_seg_fill(out, (int16_t)time, 0, (uint8_t)level, (uint8_t)level,
                    0, white, 0, white, 7);
        break;
    case 8:
        step %= 360;
        fx_seg_fill(out, 50, 0, 255, 0, light_hue_color(step), 0,
                    light_hue_color(step), 0, 7);
        break;
    case 9:
        level = (uint16_t)((uint32_t)rand() % 100 + 100);
        step %= 2;
        if (step != 0) {
            time = (uint16_t)((uint32_t)rand() % 500 + 300);
            fx_seg_fill(out, (int16_t)time, 0, (uint8_t)level, 0,
                        0, 65280, level, 65280, 7);
        } else {
            fx_seg_fill_rep(out, 200, 0, 255, (uint8_t)level,
                            0, 65280, 0, 65280, 3, 1);
        }
        break;
    case 19:
        time = (uint16_t)(100 * ((uint32_t)rand() % 5 + 1));
        step %= 36;
        fx_seg_fill(out, (int16_t)time, 0, 255, 255,
                    light_hue_color(10 * step % 360), 0,
                    light_hue_color(10 * (step + 1) % 360), 0, 5);
        break;
    case 20:
        time = (uint16_t)((uint32_t)rand() % 2000 + 200);
        level = (uint16_t)((uint32_t)rand() % 100 + 100);
        fx_seg_fill(out, (int16_t)time, 0, 255, (uint8_t)level,
                    UINT32_C(0xFFFFAA00), 0, UINT32_C(0xFFFFAA00), 0, 0);
        break;
    case 22:
    case 23:
        // 原版缺陷 B79：见 TODO.md §9；0x18049246/0x1804929E 的负随机余数可使 repeat=0，整段跳过。
        repeat = (uint16_t)((uint32_t)rand() % 4 + 3);
        time = (uint16_t)((uint32_t)rand() % 20 + 70);
        step %= 2;
        level_a = 255;
        if (step != 0) {
            repeat = 1;
            level_a = 60;
            time = (uint16_t)(time + 1500);
        }
        white = fx_index == 22 ? 65280 : 255;
        fx_seg_fill_rep(out, (int16_t)time, 0, level_a, 60,
                        0, white, 0, white, 5, (uint8_t)repeat);
        break;
    default:
        step %= 3;
        if (step == 0) {
            fx_seg_fill_rep(out, 2000, 200, 255, 0,
                            0, 65280, 0, 65280, 8, 1);
        } else if (step == 1) {
            fx_seg_fill_rep(out, 100, 20, 255, 0,
                            0, 65280, 0, 65280, 8, 4);
        } else {
            fx_seg_fill(out, 1000, 0, 0, 0, 0, 255, 0, 255, 7);
        }
        break;
    }
    if (table_bytes != 0) {
        fx_seg_from_table(out, table, table_bytes, &step);
    } else if (table != NULL) {
        memcpy(out, table, sizeof(*out));
    }
    if (out->time_ms <= 0) out->time_ms = 1;
    if (out->repeat == 0) out->repeat = 1;
    step = (int32_t)((uint32_t)step + 1U);
    return step;
}
