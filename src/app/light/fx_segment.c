// 特效段填充、整段查表复制与速度倍率，保留原固件的字段位宽和填充字节。
#include "app/light/fx.h"
#include <string.h>

// 原固件 0x18048DA4：按原顺序写字段，不改 +6/+7/+14/+15。
void fx_seg_fill(fx_seg_t *out, int16_t time_ms, uint16_t var_ms, uint8_t level_a, uint8_t level_b,
                 uint32_t rgb_a, uint16_t white_a, uint32_t rgb_b, uint16_t white_b, uint8_t type)
{
    out->time_ms = time_ms;
    out->var_ms = var_ms;
    out->rgb_a = rgb_a;
    out->rgb_b = rgb_b;
    out->white_a = white_a;
    out->white_b = white_b;
    out->type = type;
    out->level_a = level_a;
    out->level_b = level_b;
    out->repeat = 1;
}

// 原固件 0x18048DCA：先普通填充，再覆盖重复数。
void fx_seg_fill_rep(fx_seg_t *out, int16_t time_ms, uint16_t var_ms, uint8_t level_a, uint8_t level_b,
                     uint32_t rgb_a, uint16_t white_a, uint32_t rgb_b, uint16_t white_b, uint8_t type, uint8_t repeat)
{
    fx_seg_fill(out, time_ms, var_ms, level_a, level_b, rgb_a, white_a, rgb_b, white_b, type);
    out->repeat = repeat;
}

// 原固件 0x18041BEC：无符号取模后写回，不递增；复制全部 24 字节。
void fx_seg_from_table(fx_seg_t *out, const fx_seg_t *table, uint32_t table_bytes, int32_t *step)
{
    uint32_t index = (uint32_t)*step % (table_bytes / 24u);
    *step = (int32_t)index;
    memcpy(out, &table[index], 24u);
}

// 原固件 0x18049734：参数读取由任务完成，本函数沿用 P4 原始倍率表。
int32_t fx_speed_factor(int speed)
{
    if (speed < 1) {
        speed = 1;
    } else if (speed > 10) {
        speed = 10;
    }
    return fx_speed_tbl[10 - speed];
}

uint32_t fx_time_factor = 2;
uint32_t fx_duration_ms(const fx_seg_t *seg)
{
    uint32_t ms = seg->time_ms > 0 ? (uint32_t)seg->time_ms * fx_time_factor / 2u : 0;
    return ms ? ms : 1;
}
