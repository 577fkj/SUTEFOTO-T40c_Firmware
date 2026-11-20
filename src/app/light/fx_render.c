// 特效颜色和电平计算，输出总功率随亮度线性变化。
#include "app/light/fx.h"
#include <math.h>

void fx_normalize_power(float level)
{
    float sum = 0;
    for (int ch = 0; ch < LED_CH_NUM; ++ch) {
        if (!isfinite(light_ch[ch]) || light_ch[ch] < 0) light_ch[ch] = 0;
        sum += light_ch[ch];
    }
    float scale = isfinite(level) && level > 0 && isfinite(sum) && sum > 0 ?
                  (level > 1 ? 1 : level) / sum : 0;
    for (int ch = 0; ch < LED_CH_NUM; ++ch) light_ch[ch] *= scale;
}

void fx_render(const fx_seg_t *seg, uint32_t elapsed_ms, float brightness, fx_rand_fn rand)
{
    (void)rand;
    uint32_t period = fx_duration_ms(seg);
    float phase = (float)(elapsed_ms % period) / (float)period;
    float a = seg->level_a / 255.0f, b = seg->level_b / 255.0f;
    float wave;
    switch (seg->type) {
    case 0: wave = (1.0f - cosf(phase * 6.283185307f)) * .5f; break;
    case 1: wave = sinf(phase * 1.570796327f); break;
    case 2: wave = cosf(phase * 1.570796327f); break;
    case 3: wave = 1 - sinf(phase * 1.570796327f); break;
    case 4: wave = 1 - cosf(phase * 1.570796327f); break;
    case 5: wave = phase; break;
    case 6: wave = 1 - phase; break;
    case 7: wave = 1; break;
    case 8: wave = elapsed_ms % period < (uint32_t)seg->var_ms * fx_time_factor / 2u ? 1 : 0; break;
    case 9: wave = (1.0f + cosf(phase * 6.283185307f)) * .5f; break;
    default: wave = 0; a = b = 0; break;
    }
    float level = (b + (a - b) * wave) * brightness * .5f;
    uint8_t ca[LED_CH_NUM] = {(uint8_t)(seg->rgb_a >> 16), (uint8_t)(seg->rgb_a >> 8),
        (uint8_t)seg->rgb_a, (uint8_t)(seg->white_a >> 8), (uint8_t)seg->white_a};
    uint8_t cb[LED_CH_NUM] = {(uint8_t)(seg->rgb_b >> 16), (uint8_t)(seg->rgb_b >> 8),
        (uint8_t)seg->rgb_b, (uint8_t)(seg->white_b >> 8), (uint8_t)seg->white_b};
    for (int ch = 0; ch < LED_CH_NUM; ++ch)
        light_ch[ch] = seg->type == 7 ? ca[ch] : ca[ch] + (cb[ch] - ca[ch]) * phase;
    fx_normalize_power(level);
}
