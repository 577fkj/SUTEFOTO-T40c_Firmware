// 灯光计算对照原固件向量；异常标定节点另查连续性与全范围单调性。
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app/light/light_tables.c"
#include "app/light/light_param.c"
#include "app/light/light_calc.c"
#include "light_orig_vectors.h"

static void expect(bool ok, const char *what, int index)
{
    if (!ok) {
        printf("light_calc_check 失败：%s [%d]\n", what, index);
        exit(1);
    }
}

// 每行调用前的状态：light_state 清 0、置模式，light_ch 五项填哨兵值
static void reset(int mode)
{
    memset(&light_state, 0, sizeof light_state);
    light_state.mode = (int16_t)mode;
    for (int i = 0; i < LED_CH_NUM; i++)
        light_ch[i] = ORIG_CH_SENTINEL;
}

static void check_curve_continuity(void)
{
    for (int ch = 0; ch < LED_CH_NUM; ++ch) {
        float previous = 0.0f;
        for (int step = 0; step <= 10000; ++step) {
            float duty = led_curve_lookup(ch, step / 10000.0f);
            expect(isfinite(duty) && duty >= previous && duty <= led_curve_y[ch][LED_CURVE_POINTS - 1],
                   "monotonic finite calibration", ch);
            previous = duty;
        }
        for (int i = 1; i < LED_CURVE_POINTS - 1; ++i) {
            float x = led_curve_x[ch][i];
            float left = led_curve_lookup(ch, x - 0.000001f);
            float right = led_curve_lookup(ch, x + 0.000001f);
            expect(fabsf(right - left) * PWM_PERIOD < 0.25f, "continuous calibration knot", ch);
        }
    }
}

int main(void)
{
    check_curve_continuity();
    // CCT：逐位相同；亮度 0 的行返回 false、light_ch 不动
    expect(ORIG_COUNT(orig_cct) > 0, "orig_cct 的项数", ORIG_COUNT(orig_cct));
    for (int k = 0; k < ORIG_COUNT(orig_cct); k++) {
        const orig_cct_row_t *r = &orig_cct[k];
        if (r->bri > 0 && r->bri < 100) continue;
        reset(LIGHT_MODE_CCT);
        light_state.cct = (int16_t)r->cct;
        light_state.brightness = (int16_t)r->bri;
        light_state.gm = (int16_t)r->gm;
        expect(light_calc_cct() == (r->on != 0), "orig_cct 的返回值", k);
        for (int i = 0; i < LED_CH_NUM; i++)
            expect(light_ch[i] == (r->on ? r->ch[i] : ORIG_CH_SENTINEL), "orig_cct", k);
    }

    // 标定亮度节点必须准确命中对应表，节点之间连续。
    const float *ratios[] = {cct_ratio_10, cct_ratio_30, cct_ratio_50, cct_ratio_75, cct_ratio_100};
    const int brightness[] = {10, 30, 50, 75, 100};
    for (int k = 0; k < CCT_POINTS; ++k) {
        for (int n = 0; n < 5; ++n) {
            reset(LIGHT_MODE_CCT);
            light_state.cct = (int16_t)(cct_tbl_k100[k] * 100);
            light_state.brightness = (int16_t)brightness[n];
            light_calc_cct();
            expect(fabsf(light_ch[LED_CH_CW] - ratios[n][k] * brightness[n] / 100.0f) < 1e-6f, "CCT calibration", k);
        }
    }

    // HSI：逐通道恢复首版基准向量，包含非线性标定前的原始功率缩放。
    expect(ORIG_COUNT(orig_hsi) > 0, "orig_hsi 的项数", ORIG_COUNT(orig_hsi));
    for (int k = 0; k < ORIG_COUNT(orig_hsi); k++) {
        const orig_hsi_row_t *r = &orig_hsi[k];
        reset(LIGHT_MODE_HSI);
        light_state.hue = (int16_t)r->hue;
        light_state.sat = (int16_t)r->sat;
        light_state.brightness = (int16_t)r->bri;
        expect(light_calc_hsi() == (r->on != 0), "orig_hsi 的返回值", k);
        for (int i = 0; i < LED_CH_NUM; i++) {
            float expected = r->on ? r->ch[i] : ORIG_CH_SENTINEL;
            expect(r->on ? fabsf(light_ch[i] - expected) <= 1e-5f : light_ch[i] == ORIG_CH_SENTINEL,
                   "orig_hsi", k);
        }
    }

    const uint32_t primaries[] = {0xff0000, 0xffff00, 0x00ff00, 0x00ffff, 0x0000ff, 0xff00ff};
    for (int h = 0; h < 360; ++h) {
        if (h % 60 == 0) expect(light_hue_color(h) == primaries[h / 60], "hue primary", h);
        for (int sat = 0; sat <= 100; ++sat) {
            reset(LIGHT_MODE_HSI);
            light_state.hue = (int16_t)h;
            light_state.sat = (int16_t)sat;
            light_state.brightness = 100;
            expect(light_calc_hsi(), "HSI on", h);
            float total = 0;
            for (int ch = 0; ch < 5; ++ch) {
                expect(isfinite(light_ch[ch]) && light_ch[ch] >= 0 && light_ch[ch] <= 1, "HSI bounds", h);
                total += light_ch[ch];
            }
            expect(fabsf(total - .8515f) < 1e-5f, "HSI power", h);
        }
    }
    expect(light_hue_color(-1) == light_hue_color(359) && light_hue_color(360) == 0xff0000, "hue wrap", 0);

    // RGBCW：逐位相同
    expect(ORIG_COUNT(orig_rgbw) > 0, "orig_rgbw 的项数", ORIG_COUNT(orig_rgbw));
    for (int k = 0; k < ORIG_COUNT(orig_rgbw); k++) {
        const orig_rgbw_row_t *r = &orig_rgbw[k];
        reset(LIGHT_MODE_RGBCW);
        light_state.r = (int16_t)r->r;
        light_state.g = (int16_t)r->g;
        light_state.b = (int16_t)r->b;
        light_state.w = (int16_t)r->w;
        light_state.c = (int16_t)r->c;
        light_calc_rgbw();
        int sum = r->r + r->g + r->b + r->w + r->c;
        float red = (float)r->r / (sum > 100 ? sum : 100);
        for (int i = 0; i < LED_CH_NUM; i++)
            expect(i == LED_CH_R ? fabsf(light_ch[i] - red) < 1e-6f : light_ch[i] == r->ch[i], "rgbw channels", k);
    }

    // 未受异常节点影响的原始插值区间仍逐位相同；异常区间另查连续性。
    expect(ORIG_COUNT(orig_curve) > 0, "orig_curve 的项数", ORIG_COUNT(orig_curve));
    int original_spans = 0;
    for (int k = 0; k < ORIG_COUNT(orig_curve); k++) {
        const orig_curve_row_t *r = &orig_curve[k];
        if (r->v < 0.0f || r->v > 1.0f)
            continue;
        const float *x = led_curve_x[r->ch];
        int lo = 0;
        while (lo < LED_CURVE_POINTS - 2 && x[lo + 1] < r->v)
            ++lo;
        if ((lo == 0 || x[lo - 1] < x[lo]) && x[lo] < x[lo + 1] &&
            (lo + 1 == LED_CURVE_POINTS - 1 || x[lo + 1] < x[lo + 2])) {
            expect(led_curve_lookup(r->ch, r->v) == r->duty, "orig_curve clean span", k);
            ++original_spans;
        }
    }
    expect(original_spans >= 20, "original calibration coverage", original_spans);

    for (int ch = 0; ch < LED_CH_NUM; ch++) {
        expect(led_curve_lookup(ch, -1.0f) == 0.0f, "negative curve", ch);
        expect(led_curve_lookup(ch, NAN) == 0.0f, "NaN curve", ch);
        expect(led_curve_lookup(ch, INFINITY) == 0.0f, "infinite curve", ch);
        expect(led_curve_lookup(ch, 99.0f) == led_curve_y[ch][LED_CURVE_POINTS - 1], "clamped curve", ch);
    }
    expect(led_curve_lookup(-1, .5f) == 0.0f && led_curve_lookup(LED_CH_NUM, .5f) == 0.0f, "invalid channel", 0);

    // 曲线端点：v = 0 落在第一个点上；v 取本通道最后一个 X 时是满量程
    static const float full_scale[LED_CH_NUM] = { 0.114f, 0.204f, 0.330f, 0.75f, 0.75f };
    for (int ch = 0; ch < LED_CH_NUM; ch++) {
        expect(led_curve_lookup(ch, 0.0f) == led_curve_y[ch][0], "曲线起点，通道", ch);
        expect(fabsf(led_curve_lookup(ch, led_curve_x[ch][LED_CURVE_POINTS - 1]) - full_scale[ch]) <= 1e-6f,
               "曲线终点，通道", ch);
    }

    printf("light_calc_check 通过：CCT %d 行、HSI %d 行、RGBCW %d 行、有效原始曲线 %d 行及五路连续/单调扫描\n",
           ORIG_COUNT(orig_cct), ORIG_COUNT(orig_hsi), ORIG_COUNT(orig_rgbw), original_spans);
    return 0;
}
