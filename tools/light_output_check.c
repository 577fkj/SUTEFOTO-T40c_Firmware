// 输出级回归测试：检查输出位型和调用顺序，硬件使用 LED/NTC 替身。
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "app/light/light_tables.c"
#include "app/light/light_param.c"
#include "app/light/light_calc.c"
#include "app/light/thermal.c"
#include "app/light/light_output.c"

int32_t g_power_w;
static uint16_t raw_ntc;
static uint32_t mock_now;
static int ntc_reads;
static struct { int ch; float counts; } events[64];
static int event_count;
enum { EVENT_INIT = -2, EVENT_FAN = -1 };

uint32_t bsp_sys_tick_ms(void) { return mock_now; }

static uint32_t bits(float v)
{
    uint32_t u;
    memcpy(&u, &v, sizeof u);
    return u;
}

static float value(uint32_t u)
{
    float v;
    memcpy(&v, &u, sizeof v);
    return v;
}

static void record(int ch, float counts)
{
    assert(event_count < (int)(sizeof events / sizeof events[0]));
    events[event_count].ch = ch;
    events[event_count++].counts = counts;
}

void led_pwm_init(void) { record(EVENT_INIT, 0.0f); }
void led_pwm_fan_write(float counts) { record(EVENT_FAN, counts); }
void led_pwm_write(uint8_t ch, float counts) { record(ch, counts); }
void led_pwm_all_off(void)
{
    for (int ch = 0; ch < LED_CH_NUM; ch++)
        led_pwm_write((uint8_t)ch, 0.0f);
}
uint16_t ntc_raw_clamped(void)
{
    ntc_reads++;
    return raw_ntc < NTC_COMP_RAW_MIN ? NTC_COMP_RAW_MIN : raw_ntc;
}

static void reset(void)
{
    memset(&light_state, 0, sizeof light_state);
    memset(pwm_smooth, 0, sizeof pwm_smooth);
    memset(pwm_target, 0, sizeof pwm_target);
    memset(pwm_ramp_start, 0, sizeof pwm_ramp_start);
    memset(pwm_ramp_started_ms, 0, sizeof pwm_ramp_started_ms);
    memset(light_ch, 0, sizeof light_ch);
    light_state.mode = LIGHT_MODE_FX;
    light_state.power_on = 1;
    light_state.brightness = 100;
    light_state.cct = 5600;
    light_state.hue = 300;
    light_state.sat = 100;
    light_state.w = light_state.c = 100;
    g_pwm_init_pending = g_light_updated = 0;
    g_ntc_comp_coef = value(0x3DCCCCCD);
    g_temp_c = 40;
    g_limit_mode = g_power_w = 0;
    raw_ntc = 2680;
    mock_now = 1000;
    event_count = ntc_reads = 0;
}

// 时间渐变：目标变化不跳变，200 ms 到位；反向续接并覆盖毫秒回绕。
static void check_smooth(void)
{
    // 0x18035660：原f2iz超范围回绕，特殊值为0（不是GCC的饱和/未定义转换）。
    static const struct { uint32_t input, output; } conversions[] = {
        {0x3F800000,0x00000001}, {0x4EFFFFFF,0x7FFFFF80},
        {0x4F000000,0x80000000}, {0x4F000001,0x80000100},
        {0xCF000000,0x80000000}, {0xCF000001,0x7FFFFF00},
        {0x7F7FFFFF,0}, {0xFF7FFFFF,0}, {0x7FC00000,0},
        {0xFFC00000,0}, {0x7F800000,0}, {0xFF800000,0},
    };
    for (size_t i = 0; i < sizeof conversions / sizeof conversions[0]; i++)
        assert((uint32_t)output_counts_from_float(value(conversions[i].input)) == conversions[i].output);

    for (int ch = 0; ch < LED_CH_NUM; ++ch) {
        reset();
        pwm_channel_write(ch, 1500);
        event_count = 0;
        pwm_channel_smooth_write(ch, 0);
        assert(pwm_smooth[ch] == 1500 && events[1].counts == 1500);
        mock_now += LIGHT_PWM_RAMP_MS / 4;
        pwm_channel_smooth_write(ch, 0);
        assert(pwm_smooth[ch] == 1125 && events[3].counts == 1125);
        mock_now += LIGHT_PWM_RAMP_MS / 4;
        pwm_channel_smooth_write(ch, 0);
        assert(pwm_smooth[ch] == 750 && events[5].counts == 750);

        // 下降途中反向：目标变化当下仍输出 750，随后向新目标上升。
        pwm_channel_smooth_write(ch, 1000);
        assert(pwm_smooth[ch] == 750 && events[7].counts == 750);
        mock_now += LIGHT_PWM_RAMP_MS / 2;
        pwm_channel_smooth_write(ch, 1000);
        assert(pwm_smooth[ch] == 875 && events[9].counts == 875);
        mock_now += LIGHT_PWM_RAMP_MS / 2;
        pwm_channel_smooth_write(ch, 1000);
        assert(pwm_smooth[ch] == 1000 && events[11].counts == 1000);

        pwm_channel_write(ch, 1000);
        mock_now = UINT32_MAX - LIGHT_PWM_RAMP_MS / 2;
        pwm_channel_smooth_write(ch, 0);
        assert(pwm_smooth[ch] == 1000);
        mock_now += LIGHT_PWM_RAMP_MS;
        pwm_channel_smooth_write(ch, 0);
        assert(pwm_smooth[ch] == 0);
        event_count = 0;
        pwm_channel_smooth_write(LED_CH_NUM, 100);
        assert(event_count == 0);
    }
}

// 0x18048B0C：TIM_SetCompare4 总在 LED 之前；CCT 用参数4，RGBCW CW/WW分别用16/15。
static void check_policy(void)
{
    static const struct {
        int ch, counts, mode, bri, on, temp, limit, power, raw, c, w;
        uint32_t fan, led;
        int writes, reads;
    } rows[] = {
        {3,1000,0x81,100,1,40,0, 0,2680,100,100,0x4391599A,0x4484A000,1,1},
        {4,1000,0x81,100,1,40,0, 0,2000,100,100,0x4391599A,0x447A0000,1,1},
        {3,1000,0x84, 93,1,40,0, 0,2680, 25, 75,0x4391599A,0x447DD000,1,1},
        {4,1000,0x84, 93,1,40,0, 0,2680, 25, 75,0x4391599A,0x4482B800,1,1},
        {3,1000,0x83,100,1,40,0, 0,2680,100,100,0x4391599A,0x447A0000,1,0},
        {0,-123,0x82,100,1,72,0, 0,2680,100,100,0x449C7E56,0xC2F60000,1,0},
        {2, 123,0x82,100,1,84,1, 0,2680,100,100,0x00000000,0x42F60000,1,0},
        {0,1000,0x82,100,1,85,0, 0,2680,100,100,0x44E31C00,0x447A0000,1,0},
        {0,1000,0x82,100,1,86,0, 0,2680,100,100,0x44F24000,0x447A0000,1,0},
        {0,1000,0x82,100,1,255,0,0,2680,100,100,0x44F24000,0x447A0000,1,0},
        {1, 123,0x85,100,1,40,0, 0,2680,100,100,0x4391599A,0x00000000,5,0},
        {1, 123,0x86,100,1,40,0, 0,2680,100,100,0x4391599A,0x00000000,5,0},
        {3, 123,0x81,100,0,44,0,21,2680,100,100,0x00000000,0x00000000,5,0},
        {4, 123,0x81,100,0,45,1,21,2680,100,100,0x43C1CCCD,0x00000000,5,0},
        {0, 123,0x82,100,0,44,1,22,2680,100,100,0x43C1CCCD,0x00000000,5,0},
        {0, 123,0x82,100,0,44,0,-1,2680,100,100,0x00000000,0x00000000,5,0},
        {5, 123,0x82,100,1,40,0, 0,2680,100,100,0x4391599A,0x00000000,0,0},
        {9, 123,0x82,100,0,40,0, 0,2680,100,100,0x00000000,0x00000000,5,0},
        {-1,123,0x82,100,1,40,0, 0,2680,100,100,0x4391599A,0x00000000,0,0},
        {256,123,0x82,100,1,40,0,0,2680,100,100,0x4391599A,0x00000000,0,0},
    };
    for (size_t i = 0; i < sizeof rows / sizeof rows[0]; i++) {
        reset();
        light_state.mode = (int16_t)rows[i].mode;
        light_state.brightness = (int16_t)rows[i].bri;
        light_state.power_on = rows[i].on;
        light_state.c = (int16_t)rows[i].c;
        light_state.w = (int16_t)rows[i].w;
        g_temp_c = (uint8_t)rows[i].temp;
        g_limit_mode = rows[i].limit;
        g_power_w = rows[i].power;
        raw_ntc = (uint16_t)rows[i].raw;
        for (int ch = 0; ch < LED_CH_NUM; ++ch) {
            pwm_smooth[ch] = 123.5f;
            pwm_target[ch] = 456;
        }
        pwm_channel_write(rows[i].ch, rows[i].counts);
        assert(event_count == 1 + rows[i].writes && events[0].ch == EVENT_FAN);
        assert(bits(events[0].counts) == rows[i].fan && ntc_reads == rows[i].reads);
        for (int j = 0; j < rows[i].writes; j++) {
            assert(events[j + 1].ch == (rows[i].writes == 5 ? j : rows[i].ch));
            assert(bits(events[j + 1].counts) == rows[i].led);
        }
        for (int ch = 0; ch < LED_CH_NUM; ++ch) {
            float smooth = rows[i].writes == LED_CH_NUM ? 0 :
                           rows[i].ch == ch ? value(rows[i].led) : 123.5f;
            int target = rows[i].writes == LED_CH_NUM ? 0 :
                         rows[i].ch == ch ? output_counts_from_float(smooth) : 456;
            assert(pwm_smooth[ch] == smooth && pwm_target[ch] == target);
        }
    }
    reset();
    light_state.mode = LIGHT_MODE_CCT;
    // B11：模拟app_power_off在0x1803F3FC清补偿，重开和输出都不恢复。
    g_ntc_comp_coef = 0.0f;
    pwm_channel_write(3, 1000);
    assert(events[1].counts == 1000.0f && g_ntc_comp_coef == 0.0f);
}

// 0x18042F04/0x18042F40：五路标定目标、逐路输出、直接输出同步渐变起点。
static void check_pipeline(void)
{
    static const float input[][5] = {
        {0,0,0,0,0}, {1,1,1,1,1}, {.1f,.2f,.3f,.4f,.5f}, {1.0001f,2,10,98,1.5f},
    };
    static const int16_t target[][5] = {
        {0,0,0,0,0}, {220,395,639,1453,1453}, {21,98,198,600,755}, {220,395,639,1453,1453},
    };
    static const int smooth_mid[5] = {10,49,99,300,377};
    for (size_t i = 0; i < sizeof input / sizeof input[0]; i++) {
        reset();
        memcpy(light_ch, input[i], sizeof light_ch);
        for (int ch = 0; ch < LED_CH_NUM; ch++)
            pwm_smooth[ch] = 123.5f;
        light_apply_channels_now();
        assert(event_count == 10);
        for (int ch = 0; ch < LED_CH_NUM; ch++) {
            assert(pwm_target[ch] == target[i][ch] && pwm_smooth[ch] == target[i][ch]);
            assert(events[2 * ch].ch == EVENT_FAN && events[2 * ch + 1].ch == ch);
            assert(events[2 * ch + 1].counts == target[i][ch]);
        }
        raw_ntc = NTC_COMP_RAW_MIN;
        light_param_set(LIGHT_P_MODE, LIGHT_MODE_CCT);
        light_param_set(LIGHT_P_BRI, 1);
        event_count = 0;
        light_update(&light_state);
        mock_now += LIGHT_PWM_RAMP_MS;
        event_count = 0;
        light_update(&light_state);
        assert(event_count == 2 * LED_CH_NUM);
        for (int ch = 0; ch < LED_CH_NUM; ++ch) {
            assert(pwm_smooth[ch] == pwm_target[ch]);
            assert(events[2 * ch + 1].counts == pwm_target[ch]);
        }
    }
    reset();
    memcpy(light_ch, input[2], sizeof light_ch);
    light_apply_channels();
    for (int ch = 0; ch < LED_CH_NUM; ch++) {
        assert(pwm_target[ch] == target[2][ch]);
        assert(events[2 * ch + 1].ch == ch && events[2 * ch + 1].counts == 0.0f);
    }
    mock_now += LIGHT_PWM_RAMP_MS / 2;
    event_count = 0;
    light_apply_channels();
    for (int ch = 0; ch < LED_CH_NUM; ch++)
        assert(events[2 * ch + 1].counts == smooth_mid[ch]);
    // B08：原ARM软浮点NaN算式的最终整数为0；普通全黑及异常全黑都不加提前返回。
    for (int direct = 0; direct < 2; direct++) {
        reset();
        for (int ch = 0; ch < LED_CH_NUM; ch++)
            light_ch[ch] = value(0x7FC00000);
        if (direct)
            light_apply_channels_now();
        else
            light_apply_channels();
        assert(event_count == 10);
        for (int ch = 0; ch < LED_CH_NUM; ch++)
            assert(pwm_target[ch] == 0 && events[2 * ch + 1].counts == 0.0f);
    }
}

// 0x180453C8：pending只认1、首个非零初始化一次、快照固定56字节、返回/标志恒1。
static void check_update(void)
{
    light_state_t snapshot = {0};
    snapshot.mode = LIGHT_MODE_FX;
    memcpy(light_snapshot, &snapshot, sizeof light_snapshot);
    reset();
    light_state.brightness = 0;
    g_pwm_init_pending = 1;
    assert(light_update(&snapshot) == 1 && g_light_updated == 1 && g_pwm_init_pending == 1);
    assert(event_count == 1 && events[0].ch == EVENT_FAN && bits(events[0].counts) == 0x4391599A);
    assert(memcmp(light_snapshot, &snapshot, 0x38) == 0 && light_state.mode == LIGHT_MODE_FX);
    event_count = 0;
    g_temp_c = 255;
    assert(light_update(&snapshot) == 1 && g_light_updated == 1 && g_pwm_init_pending == 1);
    assert(event_count == 1 && events[0].ch == EVENT_FAN && bits(events[0].counts) == 0x44F24000);
    g_temp_c = 40;
    event_count = 0;
    light_state.brightness = 1;
    g_limit_mode = 1;
    light_update(&snapshot);
    assert(g_pwm_init_pending == 0 && event_count == 2 && events[0].ch == EVENT_INIT);
    assert(events[1].ch == EVENT_FAN && events[1].counts == 0.0f);
    event_count = 0;
    light_update(&snapshot);
    assert(event_count == 0);
    g_pwm_init_pending = 2;
    light_update(&snapshot);
    assert(event_count == 0 && g_pwm_init_pending == 2);

    static const struct { int mode, bri, c; int16_t target[5]; int output[5]; } rows[] = {
        
        {0x84,0,16,{0,0,0,200,0},{0,0,0,0,0}},
        {0x84,0,0,{0,0,0,0,0},{0,0,0,0,0}},
    };
    for (size_t i = 0; i < sizeof rows / sizeof rows[0]; i++) {
        reset();
        raw_ntc = 2070;
        light_state.mode = (int16_t)rows[i].mode;
        light_state.brightness = (int16_t)rows[i].bri;
        light_state.w = 0;
        light_state.c = (int16_t)rows[i].c;
        g_pwm_init_pending = 1;
        assert(light_update(&snapshot) == 1 && g_light_updated == 1);
        int start = rows[i].bri != 0 || rows[i].c != 0 ? 2 : 1;
        assert(g_pwm_init_pending == (start == 2 ? 0 : 1));
        assert(event_count == start + 10 && events[start - 1].ch == EVENT_FAN);
        if (start == 2)
            assert(events[0].ch == EVENT_INIT);
        for (int ch = 0; ch < LED_CH_NUM; ch++) {
            assert(pwm_target[ch] == rows[i].target[ch]);
            assert(events[start + 2 * ch].ch == EVENT_FAN);
            assert(events[start + 2 * ch + 1].ch == ch);
            assert(events[start + 2 * ch + 1].counts == rows[i].output[ch]);
        }
    }
    for (int mode = LIGHT_MODE_CCT; mode <= LIGHT_MODE_HSI; mode += 2) {
        reset();
        light_state.mode = (int16_t)mode;
        light_state.brightness = 0;
        for (int ch = 0; ch < LED_CH_NUM; ch++) {
            pwm_target[ch] = 456;
            pwm_smooth[ch] = light_ch[ch] = 123.5f;
        }
        light_update(&snapshot);
        assert(event_count == 5 && g_light_updated == 1);
        for (int ch = 0; ch < LED_CH_NUM; ch++) {
            assert(events[ch].ch == ch && events[ch].counts == 0.0f);
            assert(pwm_smooth[ch] == 0 && pwm_target[ch] == 0 && light_ch[ch] == 123.5f);
        }
    }
    reset();
    light_state.mode = LIGHT_MODE_INF;
    g_pwm_init_pending = 0;
    light_update(&snapshot);
    assert(event_count == LED_CH_NUM);
    for (int ch = 0; ch < LED_CH_NUM; ++ch)
        assert(events[ch].ch == ch && events[ch].counts == 0);
}

static void check_zero_restart(void)
{
    static const int modes[] = {LIGHT_MODE_CCT, LIGHT_MODE_HSI};
    for (size_t i = 0; i < sizeof modes / sizeof modes[0]; ++i) {
        reset();
        raw_ntc = NTC_COMP_RAW_MIN;
        light_param_set(LIGHT_P_MODE, modes[i]);
        light_param_set(LIGHT_P_BRI, 50);
        for (int step = 0; step < 16; ++step) {
            event_count = 0;
            light_update(&light_state);
            mock_now += 20;
        }
        int lit = 0;
        for (int ch = 0; ch < LED_CH_NUM; ++ch)
            lit += pwm_smooth[ch] > 0;
        assert(lit > 0);

        light_param_set(LIGHT_P_BRI, 0);
        event_count = 0;
        light_update(&light_state);
        assert(event_count == LED_CH_NUM);
        for (int ch = 0; ch < LED_CH_NUM; ++ch) {
            assert(events[ch].ch == ch && events[ch].counts == 0);
            assert(pwm_smooth[ch] == 0 && pwm_target[ch] == 0);
        }

        param_inc_limited(&light_state.brightness, 100, 0, 0, 1);
        assert(light_param_get(LIGHT_P_BRI) == 1);
        for (int step = 0; step < 16; ++step) {
            float previous[LED_CH_NUM];
            memcpy(previous, pwm_smooth, sizeof previous);
            event_count = 0;
            light_update(&light_state);
            mock_now += 20;
            assert(event_count == 2 * LED_CH_NUM);
            for (int ch = 0; ch < LED_CH_NUM; ++ch) {
                if (step == 0)
                    assert(pwm_smooth[ch] == 0);
                assert(pwm_smooth[ch] >= previous[ch] && pwm_smooth[ch] <= pwm_target[ch]);
                assert(events[2 * ch + 1].ch == ch);
                assert(events[2 * ch + 1].counts == (int)pwm_smooth[ch]);
            }
        }
        lit = 0;
        for (int ch = 0; ch < LED_CH_NUM; ++ch) {
            assert(pwm_smooth[ch] == pwm_target[ch]);
            lit += pwm_target[ch] > 0;
        }
        assert(lit > 0);
    }
}

static void check_mode_switches(void)
{
    static const int modes[] = {LIGHT_MODE_SET, LIGHT_MODE_INF, LIGHT_MODE_FX};
    for (size_t i = 0; i < sizeof modes / sizeof modes[0]; ++i) {
        reset();
        raw_ntc = NTC_COMP_RAW_MIN;
        light_param_set(LIGHT_P_MODE, LIGHT_MODE_CCT);
        light_param_set(LIGHT_P_BRI, 50);
        light_update(&light_state);

        light_param_set(LIGHT_P_MODE, modes[i]);
        event_count = 0;
        light_update(&light_state);
        assert(event_count == LED_CH_NUM);
        for (int ch = 0; ch < LED_CH_NUM; ++ch) {
            assert(events[ch].ch == ch && events[ch].counts == 0);
            assert(pwm_smooth[ch] == 0 && pwm_target[ch] == 0);
        }

        light_param_set(LIGHT_P_MODE, LIGHT_MODE_HSI);
        light_param_set(LIGHT_P_BRI, 1);
        event_count = 0;
        light_update(&light_state);
        assert(event_count == 2 * LED_CH_NUM);
        for (int ch = 0; ch < LED_CH_NUM; ++ch) {
            assert(pwm_smooth[ch] == 0);
            assert(events[2 * ch + 1].counts == (int)pwm_smooth[ch]);
        }
    }
}

static void check_mode_switch_resets_smoothing(void)
{
    reset();
    raw_ntc = NTC_COMP_RAW_MIN;
    light_param_set(LIGHT_P_MODE, LIGHT_MODE_CCT);
    light_param_set(LIGHT_P_BRI, 50);
    for (int step = 0; step < 16; ++step) {
        event_count = 0;
        light_update(&light_state);
        mock_now += 20;
    }
    assert(pwm_smooth[LED_CH_CW] > 0 || pwm_smooth[LED_CH_WW] > 0);

    light_param_set(LIGHT_P_MODE, LIGHT_MODE_HSI);
    light_param_set(LIGHT_P_HUE, 307);
    light_param_set(LIGHT_P_SAT, 100);
    event_count = 0;
    light_update(&light_state);
    assert(pwm_target[LED_CH_CW] == 0 && pwm_target[LED_CH_WW] == 0);
    assert(pwm_smooth[LED_CH_CW] == 0 && pwm_smooth[LED_CH_WW] == 0);
    for (int ch = 0; ch < LED_CH_NUM; ++ch)
        assert(pwm_smooth[ch] == 0);
}

static void check_hsi_low_brightness(void)
{
    for (int hue = 0; hue < 360; ++hue) {
        reset();
        light_param_set(LIGHT_P_MODE, LIGHT_MODE_HSI);
        light_param_set(LIGHT_P_HUE, hue);
        light_param_set(LIGHT_P_SAT, 100);
        for (int bri = 0; bri <= 100; ++bri) {
            light_param_set(LIGHT_P_BRI, bri);
            event_count = 0;
            light_update(&light_state);
            mock_now += LIGHT_PWM_RAMP_MS;
            event_count = 0;
            light_output_tick();
            for (int ch = 0; ch < LED_CH_NUM; ++ch) {
                int expected = 0;
                if (bri && light_ch[ch] > 0.0f) {
                    expected = (int)(led_curve_lookup(ch, light_ch[ch]) * PWM_PERIOD);
                    int minimum = (int)ceilf(led_curve_y[ch][1] * PWM_PERIOD);
                    if (expected < minimum)
                        expected = minimum;
                }
                assert(pwm_target[ch] == expected && pwm_smooth[ch] == expected);
                assert(events[bri ? 2 * ch + 1 : ch].counts == expected);
            }
        }
    }
}

static void check_continuous_retarget(void)
{
    reset();
    for (int step = 1; step <= 20; ++step) {
        float previous = pwm_smooth[LED_CH_R];
        event_count = 0;
        pwm_channel_smooth_write(LED_CH_R, step * 10);
        assert(pwm_target[LED_CH_R] == step * 10);
        if (step > 1)
            assert(pwm_smooth[LED_CH_R] > previous);
        assert(pwm_smooth[LED_CH_R] < pwm_target[LED_CH_R]);
        mock_now += 20;
    }
    mock_now += LIGHT_PWM_RAMP_MS;
    event_count = 0;
    pwm_channel_smooth_write(LED_CH_R, 200);
    assert(pwm_smooth[LED_CH_R] == 200);
}

static void check_compensation_transition(void)
{
    reset();
    light_state.mode = LIGHT_MODE_CCT;
    light_state.brightness = 10;
    pwm_channel_write(LED_CH_CW, 100);
    float previous = events[1].counts;
    light_state.brightness = 100;
    event_count = 0;
    pwm_channel_smooth_write(LED_CH_CW, 100);
    assert(fabsf(events[1].counts - previous) < 1.0f);
    mock_now += LIGHT_PWM_RAMP_MS;
    event_count = 0;
    pwm_channel_smooth_write(LED_CH_CW, 100);
    assert(fabsf(events[1].counts - 161.0f) < 1.0f);
}

static void check_independent_output_tick(void)
{
    reset();
    light_state.mode = LIGHT_MODE_CCT;
    light_state.brightness = 50;
    light_update(&light_state);
    for (unsigned elapsed = 10; elapsed <= LIGHT_PWM_RAMP_MS; elapsed += 10) {
        float previous[LED_CH_NUM];
        memcpy(previous, pwm_smooth, sizeof previous);
        mock_now += 10;
        event_count = 0;
        light_output_tick();
        assert(event_count == 2 * LED_CH_NUM);
        for (int ch = 0; ch < LED_CH_NUM; ++ch) {
            assert(pwm_smooth[ch] >= previous[ch] && pwm_smooth[ch] <= pwm_target[ch]);
            assert(events[2 * ch + 1].counts == (int)pwm_smooth[ch]);
        }
    }
    for (int ch = 0; ch < LED_CH_NUM; ++ch)
        assert(pwm_smooth[ch] == pwm_target[ch]);

    event_count = 0;
    light_state.mode = LIGHT_MODE_HSI;
    light_output_tick(); // 模式的新目标尚未发布，不得重放 CCT 目标。
    assert(event_count == 0);
    light_state.mode = LIGHT_MODE_CCT;
    light_state.brightness = 0;
    event_count = 0;
    light_output_tick();
    assert(event_count == LED_CH_NUM);
    for (int ch = 0; ch < LED_CH_NUM; ++ch)
        assert(events[ch].counts == 0 && pwm_target[ch] == 0 && pwm_smooth[ch] == 0);

    event_count = 0;
    g_pwm_init_pending = 1;
    light_output_tick();
    g_pwm_init_pending = 0;
    light_state.mode = LIGHT_MODE_FX;
    light_output_tick();
    light_state.mode = LIGHT_MODE_SET;
    light_output_tick();
    light_state.mode = LIGHT_MODE_INF;
    light_output_tick();
    light_state.mode = LIGHT_MODE_CCT;
    light_state.power_on = 0;
    light_output_tick();
    assert(event_count == 0);

    reset();
    light_state.mode = LIGHT_MODE_RGBCW;
    light_state.c = 50;
    light_state.w = 0;
    light_update(&light_state);
    mock_now += LIGHT_PWM_RAMP_MS;
    event_count = 0;
    light_output_tick();
    assert(pwm_smooth[LED_CH_CW] > 0);
    light_state.c = 0;
    event_count = 0;
    light_output_tick();
    assert(event_count == LED_CH_NUM);
    for (int ch = 0; ch < LED_CH_NUM; ++ch)
        assert(events[ch].counts == 0 && pwm_target[ch] == 0 && pwm_smooth[ch] == 0);
}

int main(void)
{
    assert(g_pwm_init_pending == 1);
    check_continuous_retarget();
    check_compensation_transition();
    check_independent_output_tick();
    assert(bits(g_ntc_comp_coef) == 0x3DCCCCCD);
    assert(sizeof pwm_target == 10 && sizeof pwm_smooth == 20 && sizeof light_snapshot == 0x38);
    reset();
    light_state.mode = LIGHT_MODE_CCT;
    pwm_channel_write(LED_CH_CW, 0);
    assert(events[1].counts == 0); // 零通道不能被温度补偿重新点亮。
    check_zero_restart();
    check_smooth();
    check_policy();
    check_pipeline();
    check_update();
    check_mode_switches();
    check_mode_switch_resets_smoothing();
    check_hsi_low_brightness();
    puts("light_output_check: PASS (original vectors, continuous retarget, compensated ramps, independent ticks, zero restart and mode switches)");
    return 0;
}
