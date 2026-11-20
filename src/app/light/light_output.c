// 灯光输出：标定、渐变、风扇与白光低温补偿，硬件操作复用 LED 驱动。
#include "app/light/light_output.h"
#include <math.h>
#include <string.h>
#include "app/light/light_tables.h"
#include "app/light/thermal.h"
#include "app/power/power_mgr.h"
#include "config/app_config.h"
#include "drivers/led/led_pwm.h"
#include "drivers/ntc/ntc.h"
#include "bsp/bsp_sys.h"

float pwm_smooth[LED_CH_NUM];       // RAM 0x9708
int16_t pwm_target[LED_CH_NUM];     // RAM 0x9730
int32_t g_pwm_init_pending = 1;     // 首次初始化前，独立输出任务不得访问 PWM。
int32_t g_light_updated;            // RAM 0x149C
// 原版缺陷 B11：见 TODO.md §9；关机流程清零后，输出级不恢复补偿。
float g_ntc_comp_coef = NTC_COMP_COEF_INITIAL;
static uint8_t light_snapshot[0x38] __attribute__((used)); // RAM 0x973C，保留原 56 字节快照
static float pwm_ramp_start[LED_CH_NUM];
static uint32_t pwm_ramp_started_ms[LED_CH_NUM];

static void light_smoothing_reset(void)
{
    memset(pwm_smooth, 0, sizeof pwm_smooth);
    memset(pwm_target, 0, sizeof pwm_target);
    memset(pwm_ramp_start, 0, sizeof pwm_ramp_start);
    memset(pwm_ramp_started_ms, 0, sizeof pwm_ramp_started_ms);
}

// 0x1803519A：原 __aeabi_fmul，保留次正规数的隐含位、下溢归零与逐位舍入。
static float output_float_multiply(float left, float right)
{
    uint32_t a, b;
    memcpy(&a, &left, sizeof a);
    memcpy(&b, &right, sizeof b);
    if ((a << 1) == 0 || (b << 1) == 0)
        return 0.0f;
    uint64_t product = (uint64_t)((a & UINT32_C(0x007FFFFF)) | UINT32_C(0x00800000)) *
                      ((b & UINT32_C(0x007FFFFF)) | UINT32_C(0x00800000));
    uint32_t significand = (uint32_t)(product >> 16) | ((product & UINT64_C(0xFFFF)) != 0);
    int exponent = (int)((a >> 23) & 0xFFu) + (int)((b >> 23) & 0xFFu) - 127;
    if ((significand & UINT32_C(0x80000000)) == 0) {
        significand <<= 1;
        exponent--;
    }
    uint32_t result = 0;
    if (exponent >= 0) {
        result = (((uint32_t)exponent << 24) + (significand >> 7) + 1u) >> 1;
        if ((significand & 0xFFu) == 0x80u)
            result &= ~UINT32_C(1);
    }
    result |= (a ^ b) & UINT32_C(0x80000000);
    float value;
    memcpy(&value, &result, sizeof value);
    return value;
}

// 0x18035660：原 ARM 的逻辑移位允许整数溢出回绕，并将 NaN/Inf 转成 0。
static int32_t output_counts_from_float(float counts)
{
    uint32_t bits;
    memcpy(&bits, &counts, sizeof bits);
    unsigned exponent = (bits >> 23) & 0xFFu;
    if (exponent < 127u || exponent >= 182u)
        return 0;
    uint32_t magnitude = (bits & UINT32_C(0x007FFFFF)) | UINT32_C(0x00800000);
    if (exponent <= 150u)
        magnitude >>= 150u - exponent;
    else
        magnitude <<= exponent - 150u;
    if (bits >> 31)
        magnitude = 0u - magnitude;
    int32_t result;
    memcpy(&result, &magnitude, sizeof result);
    return result;
}

static void light_output_all_off(void)
{
    led_pwm_all_off();
    light_smoothing_reset();
}

// 0x180453C8
int light_update(const light_state_t *snapshot)
{
    if (g_pwm_init_pending == 1) {
        int nonzero;
        if (light_param_get(LIGHT_P_MODE) == LIGHT_MODE_RGBCW) {
            nonzero = light_param_get(LIGHT_P_R) > 0 ||
                      light_param_get(LIGHT_P_G) > 0 ||
                      light_param_get(LIGHT_P_B) > 0 ||
                      light_param_get(LIGHT_P_W) > 0 ||
                      light_param_get(LIGHT_P_C) > 0;
        } else {
            nonzero = light_param_get(LIGHT_P_BRI) > 0;
        }
        if (nonzero) {
            led_pwm_init();
            g_pwm_init_pending = 0;
        }
        led_pwm_fan_write(g_limit_mode != 0 ? 0.0f :
                          output_float_multiply(fan_duty_from_temp(g_temp_c), (float)PWM_PERIOD));
    }
    int16_t previous_mode;
    memcpy(&previous_mode, light_snapshot, sizeof previous_mode);
    int mode = light_param_get(LIGHT_P_MODE);
    if (previous_mode != mode) {
        if (mode == LIGHT_MODE_FX) {
            light_output_all_off();
        } else if (mode == LIGHT_MODE_CCT || mode == LIGHT_MODE_HSI || mode == LIGHT_MODE_RGBCW) {
            light_smoothing_reset();
        }
    }
    memcpy(light_snapshot, snapshot, sizeof light_snapshot);
    switch (mode) {
    case LIGHT_MODE_CCT:
        if (light_calc_cct())
            light_apply_channels();
        else
            light_output_all_off();
        break;
    case LIGHT_MODE_HSI:
        if (light_calc_hsi())
            light_apply_channels();
        else
            light_output_all_off();
        break;
    case LIGHT_MODE_RGBCW:
        light_calc_rgbw();
        light_apply_channels();
        break;
    case LIGHT_MODE_SET:
    case LIGHT_MODE_INF:
        light_output_all_off();
        break;
    default:
        break;
    }
    g_light_updated = 1;
    return 1;
}

// 0x18042F04
void light_apply_channels(void)
{
    bool hsi = light_param_get(LIGHT_P_MODE) == LIGHT_MODE_HSI;
    for (int ch = 0; ch < LED_CH_NUM; ch++) {
        // 原版缺陷 B04：见 TODO.md §9；表外行为由 P4 的查表函数保留。
        float counts = output_float_multiply(led_curve_lookup(ch, light_ch[ch]), (float)PWM_PERIOD);
        // 原 ARM __aeabi_f2iz 对 NaN/Inf 返回 0，避免主机浮点转整数的未定义行为。
        int target = (int16_t)output_counts_from_float(counts);
        if (hsi && light_ch[ch] > 0.0f) {
            // 首个非零标定点以下不能保证点亮各色灯珠，单个计数不足以保持混色。
            int minimum = (int)ceilf(led_curve_y[ch][1] * PWM_PERIOD);
            if (target < minimum)
                target = minimum;
        }
        pwm_channel_smooth_write(ch, target);
    }
}

// 0x18042F40
void light_apply_channels_now(void)
{
    for (int ch = 0; ch < LED_CH_NUM; ch++) {
        // 原版缺陷 B04：见 TODO.md §9；原内联公式与 led_curve_lookup 相同。
        float counts = output_float_multiply(led_curve_lookup(ch, light_ch[ch]), (float)PWM_PERIOD);
        // 原版缺陷 B08：见 TODO.md §9；全黑归一化返回五个 +0，最终直接 PWM 全为 0。
        pwm_channel_write(ch, (int16_t)output_counts_from_float(counts));
    }
}

static void pwm_channel_output(int ch, float counts);

static float pwm_channel_compensate(int ch, int counts)
{
    if (get_power_on() == 0 || (ch != LED_CH_CW && ch != LED_CH_WW))
        return (float)counts;
    int param;
    if (light_param_get(LIGHT_P_MODE) == LIGHT_MODE_RGBCW)
        param = ch == LED_CH_CW ? LIGHT_P_C : LIGHT_P_W;
    else if (light_param_get(LIGHT_P_MODE) == LIGHT_MODE_CCT)
        param = LIGHT_P_BRI;
    else
        return (float)counts;
    double level = counts > 0 ? (double)light_param_get(param) * 0.01 : 0.0;
    float compensation = output_float_multiply((float)((int32_t)ntc_raw_clamped() - NTC_COMP_RAW_MIN), g_ntc_comp_coef);
    return (float)((double)counts + (double)compensation * level);
}

static void pwm_channel_ramp_update(int ch, uint32_t now)
{
    uint32_t elapsed = now - pwm_ramp_started_ms[ch];
    if (elapsed >= LIGHT_PWM_RAMP_MS) {
        pwm_smooth[ch] = (float)pwm_target[ch];
    } else {
        float progress = (float)elapsed / (float)LIGHT_PWM_RAMP_MS;
        pwm_smooth[ch] = pwm_ramp_start[ch] + ((float)pwm_target[ch] - pwm_ramp_start[ch]) * progress;
    }
}

// 0x1804961C
void pwm_channel_smooth_write(int ch, int target_counts)
{
    if ((unsigned)ch >= LED_CH_NUM)
        return;
    // 补偿属于最终目标，也必须渐变，不能在渐变之后随参数立即跳变。
    int16_t target = (int16_t)output_counts_from_float(pwm_channel_compensate(ch, target_counts));
    uint32_t now = bsp_sys_tick_ms();
    // 先推进旧目标，再续接新目标；连续输入不能反复把进度重置为零。
    pwm_channel_ramp_update(ch, now);
    if (pwm_target[ch] != target) {
        // 新目标从当前实际输出续接；同一次更新不先跳 50%，反向也不回闪。
        pwm_ramp_start[ch] = pwm_smooth[ch];
        pwm_ramp_started_ms[ch] = now;
        pwm_target[ch] = target;
    }
    pwm_channel_output(ch, (int)pwm_smooth[ch]);
}

void light_output_tick(void)
{
    int mode = light_param_get(LIGHT_P_MODE);
    if (get_power_on() == 0 || g_pwm_init_pending != 0 ||
        (mode != LIGHT_MODE_CCT && mode != LIGHT_MODE_HSI && mode != LIGHT_MODE_RGBCW))
        return;
    int16_t applied_mode;
    memcpy(&applied_mode, light_snapshot, sizeof applied_mode);
    if (mode != applied_mode)
        return;
    // 长按灭灯会先清参数、直接关 PWM；不能在 UI 发布新目标前重新输出旧目标。
    bool off = mode == LIGHT_MODE_RGBCW ?
        !(light_param_get(LIGHT_P_R) || light_param_get(LIGHT_P_G) ||
          light_param_get(LIGHT_P_B) || light_param_get(LIGHT_P_C) || light_param_get(LIGHT_P_W)) :
        light_param_get(LIGHT_P_BRI) == 0;
    if (off) {
        light_output_all_off();
        return;
    }
    uint32_t now = bsp_sys_tick_ms();
    for (int ch = 0; ch < LED_CH_NUM; ++ch) {
        pwm_channel_ramp_update(ch, now);
        pwm_channel_output(ch, (int)pwm_smooth[ch]);
    }
}

// 0x18048B0C
static void pwm_channel_output(int ch, float counts)
{
    if (get_power_on() == 0) {
        led_pwm_fan_write(g_power_w <= FAN_OFF_POWER_MAX_W && g_temp_c < FAN_OFF_TEMP_LIMIT_C ?
                          0.0f : FAN_CHARGE_COUNTS);
        light_output_all_off();
        return;
    }
    // 原版缺陷 B49：见 TODO.md §9；温度 >85 的整数返回位型仍按原软浮点相乘。
    led_pwm_fan_write(g_limit_mode != 0 ? 0.0f :
                      output_float_multiply(fan_duty_from_temp(g_temp_c), (float)PWM_PERIOD));
    if (light_param_get(LIGHT_P_MODE) == LIGHT_MODE_SET ||
        light_param_get(LIGHT_P_MODE) == LIGHT_MODE_INF) {
        light_output_all_off();
        return;
    }
    if ((unsigned)ch < LED_CH_NUM)
        led_pwm_write((uint8_t)ch, counts);
}

void pwm_channel_write(int ch, int counts)
{
    float output = pwm_channel_compensate(ch, counts);
    if ((unsigned)ch < LED_CH_NUM) {
        pwm_smooth[ch] = pwm_ramp_start[ch] = output;
        pwm_target[ch] = (int16_t)output_counts_from_float(output);
        pwm_ramp_started_ms[ch] = bsp_sys_tick_ms();
    }
    pwm_channel_output(ch, output);
}
