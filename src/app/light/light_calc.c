// CCT / HSI / RGBCW 通道计算、功率归一化与标定曲线查表（纯逻辑）。
#include "app/light/light_calc.h"
#include <math.h>
#include <stdint.h>
#include "app/light/light_param.h"
#include "app/light/light_tables.h"

float light_ch[LED_CH_NUM];

// 0x18044B60
float interp_linear(float x0, float y0, float x1, float y1, float x)
{
    return (y1 - y0) * (x - x0) / (x1 - x0) + y0;
}

// 0x18041368
float led_curve_lookup(int ch, float v)
{
    if (ch < 0 || ch >= LED_CH_NUM || !isfinite(v) || v <= 0.0f)
        return 0.0f;
    if (v >= 1.0f)
        return led_curve_y[ch][LED_CURVE_POINTS - 1];
    const float *x = &led_curve_x[0][0] + ch * LED_CURVE_POINTS;
    const float *y = &led_curve_y[0][0] + ch * LED_CURVE_POINTS;
    int lo = 0;
    for (int hi = 1; hi < LED_CURVE_POINTS; ++hi) {
        // 原始采样有重复、倒序 X；跨过整组异常节点插值，不能在同一 X 上切换 Y。
        if (hi < LED_CURVE_POINTS - 1 &&
            (x[hi] <= x[hi - 1] || x[hi] >= x[hi + 1]))
            continue;
        if (x[hi] <= x[lo])
            continue;
        if (v <= x[hi])
            return interp_linear(x[lo], y[lo], x[hi], y[hi], v);
        lo = hi;
    }
    return y[LED_CURVE_POINTS - 1];
}

// 0x18041900。色温 cct（K）处的冷白比例：lo、hi 分别取自相邻两个亮度档的表。
static void cct_ratio_lookup(float cct, int brightness, float *lo, float *hi)
{
    const float *tbl_lo, *tbl_hi;
    float k100 = cct / 100.0f;
    int i = 0;
    while (i + 1 < CCT_POINTS - 1 && cct_tbl_k100[i + 1] < k100)
        i++;
    if (brightness > 75.0f) {
        tbl_lo = cct_ratio_75;
        tbl_hi = cct_ratio_100;
    } else if (brightness > 50.0f) {
        tbl_lo = cct_ratio_50;
        tbl_hi = cct_ratio_75;
    } else if (brightness > 30.0f) {
        tbl_lo = cct_ratio_30;
        tbl_hi = cct_ratio_50;
    } else if (brightness > 10.0f) {
        tbl_lo = cct_ratio_10;
        tbl_hi = cct_ratio_30;
    } else {
        tbl_lo = cct_ratio_10;
        tbl_hi = cct_ratio_10;
    }
    *hi = interp_linear(cct_tbl_k100[i], tbl_hi[i], cct_tbl_k100[i + 1], tbl_hi[i + 1], k100);
    *lo = interp_linear(cct_tbl_k100[i], tbl_lo[i], cct_tbl_k100[i + 1], tbl_lo[i + 1], k100);
}

// 0x18041A54
bool light_calc_cct(void)
{
    int bri = light_param_get(LIGHT_P_BRI);
    float lo, hi, k;
    if (bri == 0)
        return false;
    cct_ratio_lookup((float)light_param_get(LIGHT_P_CCT), bri, &lo, &hi);
    if (bri > 75)
        k = interp_linear(75.0f, lo, 100.0f, hi, (float)bri);
    else if (bri > 50)
        k = interp_linear(50.0f, lo, 75.0f, hi, (float)bri);
    else if (bri > 30)
        k = interp_linear(30.0f, lo, 50.0f, hi, (float)bri);
    else if (bri > 10)
        k = interp_linear(10.0f, lo, 30.0f, hi, (float)bri);
    else
        k = lo;

    float b = (float)(bri / 100.0);
    float gm = (float)(light_param_get(LIGHT_P_GM) / 10.0);
    float amp = (float)(b * 0.2);
    if (gm < 0.0f) {            // 负向偏移加绿
        light_ch[LED_CH_R] = 0.0f;
        light_ch[LED_CH_G] = -gm * amp;
    } else {                    // 正向偏移加红
        light_ch[LED_CH_R] = gm * amp;
        light_ch[LED_CH_G] = 0.0f;
    }
    light_ch[LED_CH_B] = 0.0f;
    float w = b - light_ch[LED_CH_R] - light_ch[LED_CH_G];
    if (w < 0.0f)
        w = 0.0f;
    light_ch[LED_CH_WW] = (1.0f - k) * w;
    light_ch[LED_CH_CW] = k * w;
    return true;
}

// 六个 60° 色相区间线性插值，不量化到 8 位查表值。
static void hue_to_rgb(int hue, float *r, float *g, float *b)
{
    hue = (hue % 360 + 360) % 360;
    float x = (float)(hue % 60) / 60.0f;
    switch (hue / 60) {
    case 0: *r = 1; *g = x; *b = 0; break;
    case 1: *r = 1 - x; *g = 1; *b = 0; break;
    case 2: *r = 0; *g = 1; *b = x; break;
    case 3: *r = 0; *g = 1 - x; *b = 1; break;
    case 4: *r = x; *g = 0; *b = 1; break;
    default: *r = 1; *g = 0; *b = 1 - x; break;
    }
}

uint32_t light_hue_color(int hue)
{
    float r, g, b;
    hue_to_rgb(hue, &r, &g, &b);
    return ((uint32_t)(r * 255.0f + .5f) << 16) |
           ((uint32_t)(g * 255.0f + .5f) << 8) | (uint32_t)(b * 255.0f + .5f);
}

// 0x180495E8：1 − cos(x·π/2)，是原固件颜色映射的一部分，不能在线性插值后省略。
static float ease_one_minus_cos(float x)
{
    return (float)(1.0 - cos(x * 3.1415926 / 2));
}

// 0x18045224：把 ease_one_minus_cos 连做 n 次；每次按原固件先转成 float 再算。
static double apply_n_times(double x, int n)
{
    for (int i = 0; i < n; i++)
        x = ease_one_minus_cos((float)x);
    return x;
}

// HSI 严格使用首版原始色相表和 8 位量化；无表 light_hue_color 仅供特效使用。
static void hsi_to_rgbw(int hue, int sat, float *r, float *g, float *b, float *w)
{
    if (sat == 0) {
        *w = 100.0f;
        *r = 0.0f;
        *g = 0.0f;
        *b = 0.0f;
        return;
    }
    if (hue < 0)
        hue = 0;
    else if (hue > HUE_POINTS - 1)
        hue = HUE_POINTS - 1;
    uint32_t rgb = hue_rgb_tbl[hue];
    float fr = (float)(((rgb >> 16) & 0xFF) / 255.0);
    float fg = (float)(((rgb >> 8) & 0xFF) / 255.0);
    float fb = (float)((rgb & 0xFF) / 255.0);
    switch (hue / 60) {
    case 0:
    case 3:
        fg = (float)apply_n_times(fg, 2);
        break;
    case 1:
    case 4:
        fr = (float)apply_n_times(fr, 2);
        break;
    case 2:
    case 5:
        fb = (float)apply_n_times(fb, 2);
        break;
    }
    *r = fr;
    *g = fg;
    *b = fb;
    *w = (float)((fr + fg + fb) * (float)(100 - sat) / (float)sat / (sat * 0.19 + 1.0));
}

// 0x180472D4
void light_normalize_power(float level)
{
    float scale = isfinite(level) && level > 0 ? (level > 1 ? 1 : level) : 0;
    float sum = 0.0f;
    for (int i = 0; i < LED_CH_NUM; i++)
        sum = sum + light_ch[i];
    for (int i = 0; i < LED_CH_NUM; i++)
        light_ch[i] = isfinite(sum) && sum > 0 ? scale * light_ch[i] / sum : 0;
}

// 0x18044894
bool light_calc_hsi(void)
{
    int bri = light_param_get(LIGHT_P_BRI);
    float w;
    if (bri == 0)
        return false;
    hsi_to_rgbw(light_param_get(LIGHT_P_HUE), light_param_get(LIGHT_P_SAT),
                &light_ch[LED_CH_R], &light_ch[LED_CH_G], &light_ch[LED_CH_B], &w);
    light_ch[LED_CH_CW] = w;
    light_ch[LED_CH_WW] = (float)(w * 0.26);
    // 首版 HSI 的 1% 偏置位于非线性通道标定之前，也会影响最终混色，需一并保留。
    float level = (float)(bri / 100.0 * 0.85);
    light_normalize_power((float)(level * 0.99 + 0.01));
    return true;
}

// 0x180465D4：value 是 0–100 的参数值，sum 是五路之和；总和超过 100 时按总和分摊。
static void light_set_channel_percent(int ch, int value, int sum, float scale)
{
    double level = sum > 100 ? (double)value / sum : value * 0.01;
    light_ch[ch] = (float)(level * scale);
}

// 0x18048600
void light_calc_rgbw(void)
{
    int r = light_param_get(LIGHT_P_R);
    int g = light_param_get(LIGHT_P_G);
    int b = light_param_get(LIGHT_P_B);
    int c = light_param_get(LIGHT_P_C);
    int w = light_param_get(LIGHT_P_W);
    int sum = r + g + b + c + w;
    light_set_channel_percent(LED_CH_R, r, sum, 1.0f);
    light_set_channel_percent(LED_CH_G, g, sum, 1.0f);
    light_set_channel_percent(LED_CH_B, b, sum, 1.0f);
    light_set_channel_percent(LED_CH_CW, c, sum, 0.95f);
    light_set_channel_percent(LED_CH_WW, w, sum, 0.95f);
}
