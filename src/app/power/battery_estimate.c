#include "app/power/battery_estimate.h"
#include "app/light/light_tables.h"
#include <math.h>
#include <string.h>

battery_estimator_t battery_estimator = {
    .charging_percent = -1.0f,
    .previous_direction = -1,
    .last_saved_percent = -1,
};
battery_bars_t battery_bars = { .stable_bars = 4 };
int32_t battery_low_count;

// 原版直接比较IEEE-754位型，保留负零、次正规数及NaN的分支行为。
static uint32_t battery_float_bits(float value)
{
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

static int32_t battery_float_signed(float value)
{
    int32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

// 0x1803519A：滤波权重非零；原乘法在电压为±0时直接返回+0（0x180351A4→0x18035204）。
static float battery_filter_term(float voltage_v, float weight)
{
    return voltage_v == 0.0f ? 0.0f : voltage_v * weight;
}

// 0x180449F4：降序20点放电曲线。
float battery_curve_discharge(float voltage_v)
{
    for (unsigned i = 0; i < BATT_DIS_POINTS - 1; ++i) {
        float lower_v = batt_dis_volt[i + 1];
        if (voltage_v <= batt_dis_volt[i] && lower_v <= voltage_v) {
            float fraction = (voltage_v - lower_v) / (batt_dis_volt[i] - lower_v);
            float difference = batt_dis_pct[i] - batt_dis_pct[i + 1];
            return difference * fraction + batt_dis_pct[i + 1];
        }
    }
    return battery_float_signed(voltage_v) < battery_float_signed(batt_dis_volt[0])
         ? 0.0f : BATT_ESTIMATE_MAX_PCT;
}

// 0x18044A70：按第二参数的无符号窗口选择两套充电表。
float battery_curve_charge(float voltage_v, int bus_mv)
{
    bool low_bus = (uint32_t)bus_mv - BATT_LOWBUS_CURVE_MIN_MV
                 < BATT_LOWBUS_CURVE_END_MV - BATT_LOWBUS_CURVE_MIN_MV;
    const float *volts = low_bus ? batt_chg_lowbus_volt : batt_chg_volt;
    const float *percents = low_bus ? batt_chg_lowbus_pct : batt_chg_pct;
    unsigned count = low_bus ? BATT_CHG_LOWBUS_POINTS : BATT_CHG_POINTS;
    for (unsigned i = 0; i < count - 1; ++i) {
        if (volts[i] <= voltage_v && voltage_v <= volts[i + 1]) {
            float fraction = (voltage_v - volts[i]) / (volts[i + 1] - volts[i]);
            float difference = percents[i + 1] - percents[i];
            return difference * fraction + percents[i];
        }
    }
    int32_t bits = battery_float_signed(voltage_v);
    return bits >= battery_float_signed(volts[0])
        && bits > battery_float_signed(volts[count - 1]) ? BATT_ESTIMATE_MAX_PCT : 0.0f;
}

// 0x18042CA4：开机滤波与亮度补偿，无单向或步长约束。
float battery_percent_estimate(float voltage_v, uint8_t charging, int brightness_pct)
{
    if (battery_float_signed(battery_estimator.on_voltage_v) < INT32_C(0x3F800000))
        battery_estimator.on_voltage_v = voltage_v;
    float old_v = battery_filter_term(battery_estimator.on_voltage_v, BATT_ON_FILTER_OLD);
    float new_v = battery_filter_term(voltage_v, BATT_ON_FILTER_NEW);
    battery_estimator.on_voltage_v = new_v + old_v;
    float compensation;
    if (charging) {
        compensation = brightness_pct <= 0 ? 0.0f : BATT_ON_CHG_COMP_V;
        if (brightness_pct > 0 && brightness_pct < 100)
            compensation = ((float)brightness_pct / BATT_ESTIMATE_MAX_PCT) * compensation;
    } else {
        compensation = brightness_pct >= 100 ? 0.0f : BATT_ON_DIS_COMP_V;
        if (brightness_pct > 0 && brightness_pct < 100)
            compensation = (1.0f - (float)brightness_pct / BATT_ESTIMATE_MAX_PCT) * compensation;
    }
    float compensated_v = compensation + battery_estimator.on_voltage_v;
    float percent = charging ? battery_curve_charge(compensated_v, brightness_pct)
                             : battery_curve_discharge(compensated_v);
    if (battery_float_signed(percent) > battery_float_signed(BATT_ESTIMATE_MAX_PCT))
        percent = BATT_ESTIMATE_MAX_PCT;
    else if (battery_float_bits(percent) >= UINT32_C(0x80800000))
        percent = 0.0f;
    battery_estimator.on_percent = percent;
    return percent;
}

// 0x18042AEC初始化段：加载和纠偏保存由管理单元在相同位置执行。
bool battery_charge_seed(float voltage_v, int bus_mv, float saved_percent)
{
    float curve = battery_curve_charge(voltage_v, bus_mv);
    battery_estimator.charging_percent = saved_percent;
    if (battery_float_bits(saved_percent) >= UINT32_C(0x80800000)
        || battery_float_signed(saved_percent) > battery_float_signed(BATT_ESTIMATE_MAX_PCT))
        battery_estimator.charging_percent = curve;
    bool corrected = fabsf(battery_estimator.charging_percent - curve) > BATT_CHARGE_SEED_DIFF_PCT;
    if (corrected)
        battery_estimator.charging_percent = curve;
    battery_estimator.charge_loaded = 1;
    return corrected;
}

// 0x18042AEC滤波段；原版缺陷 B01：见 TODO.md §9，调用方仍按分数与旧整数比较保存。
float battery_percent_estimate_chg(float voltage_v, float current_a, uint8_t charging, int bus_mv)
{
    if (battery_float_signed(battery_estimator.charging_voltage_v) < INT32_C(0x3F800000))
        battery_estimator.charging_voltage_v = voltage_v;
    float old_v = battery_filter_term(battery_estimator.charging_voltage_v, BATT_OFF_FILTER_OLD);
    float new_v = battery_filter_term(voltage_v, BATT_OFF_FILTER_NEW);
    float filtered_v = new_v + old_v;
    battery_estimator.charging_voltage_v = filtered_v;
    float ir_v = current_a * BATT_INTERNAL_RESISTANCE_OHM;
    float compensated_v = charging ? filtered_v - ir_v : ir_v + filtered_v;
    bool changed = battery_estimator.previous_direction != -1
                && charging != battery_estimator.previous_direction;
    battery_estimator.previous_direction = charging;
    if (changed)
        battery_estimator.hold_after_change = 1;
    float percent = charging ? battery_curve_charge(compensated_v, bus_mv)
                             : battery_curve_discharge(compensated_v);
    if (battery_estimator.hold_after_change) {
        if (fabsf(percent - battery_estimator.charging_percent) <= BATT_DIRECTION_HOLD_PCT)
            battery_estimator.hold_after_change = 0;
        else
            percent = battery_estimator.charging_percent;
    }
    float delta = percent - battery_estimator.charging_percent;
    if (!changed) {
        if (charging ? battery_float_bits(delta) >= UINT32_C(0x80800000)
                     : battery_float_signed(delta) >= INT32_C(0x00800000))
            delta = 0.0f;
    }
    if (delta > BATT_ESTIMATE_STEP_PCT)
        delta = BATT_ESTIMATE_STEP_PCT;
    if (delta < -BATT_ESTIMATE_STEP_PCT)
        delta = -BATT_ESTIMATE_STEP_PCT;
    // 0x180350E8：右操作数为±0时原soft-float直接返回左操作数，保留负零。
    if (delta != 0.0f)
        battery_estimator.charging_percent += delta;
    float result = battery_estimator.charging_percent;
    if (battery_float_signed(result) > battery_float_signed(BATT_ESTIMATE_MAX_PCT)
        || battery_float_bits(result) == battery_float_bits(BATT_ESTIMATE_MAX_PCT))
        result = BATT_CHARGE_ESTIMATE_CAP_PCT;
    else if (battery_float_bits(result) >= UINT32_C(0x80800000))
        result = 0.0f;
    battery_estimator.charging_percent = result;
    return result;
}

// 0x18043370格数分支：格数迟滞和充放电的显示闪烁。
int battery_bars_update(int voltage_mv, uint8_t charging, uint32_t seconds)
{
    int32_t h = battery_bars.hysteresis;
    if (charging) {
        if ((uint32_t)voltage_mv - BATT_VALID_MIN_MV >= BATT_VALID_END_MV - BATT_VALID_MIN_MV)
            return battery_bars.stable_bars;
        if (voltage_mv > BATT_CHG_BAR3_MV && h < 3)
            battery_bars.stable_bars = h = 3;
        if (voltage_mv > BATT_CHG_BAR2_MV) {
            if (h < 2)
                battery_bars.stable_bars = h = 2;
        } else if (voltage_mv > BATT_CHG_BAR1_MV) {
            if (h < 1)
                battery_bars.stable_bars = h = 1;
        } else if (voltage_mv < BATT_CHG_BAR1_MV && h < 0) {
            battery_bars.stable_bars = h = 0;
        }
        battery_bars.hysteresis = h;
        return (int)(seconds % (UINT32_C(5) - (uint32_t)h) + (uint32_t)h);
    }
    if ((uint32_t)voltage_mv - (BATT_CHG_BAR2_MV + 1)
        < BATT_VALID_END_MV - (BATT_CHG_BAR2_MV + 1) && h != 2 && h != 1)
        h = 3;
    else if (voltage_mv > BATT_DIS_BAR2_MV && (uint32_t)h >= 2u)
        h = 2;
    else if (voltage_mv >= BATT_DIS_BAR1_MV && h != 0)
        h = 1;
    else
        h = 0;
    battery_bars.hysteresis = h;
    return h > 0 && !(seconds & 1u) ? h - 1 : h;
}

// 0x18043370，0x1804350C–0x1804354C：实际功率小于等于满电功率才进入满电分支。
bool battery_is_full(int voltage_mv, float power_w, int brightness_pct)
{
    if ((uint32_t)voltage_mv - BATT_FULL_MIN_MV >= BATT_VALID_END_MV - BATT_FULL_MIN_MV)
        return false;
    double power = (double)brightness_pct * BATT_FULL_POWER_BRI_W;
    power *= BATT_FULL_POWER_EFFICIENCY;
    power += BATT_FULL_POWER_BASE_W;
    return (double)power_w <= power;
}

// 0x18043370，表0x18053120：四个半开保存窗口。
int battery_save_window(int voltage_mv)
{
    for (unsigned i = 0; i < BATT_SAVE_WINDOWS; ++i)
        if (battery_save_windows[i][0] <= voltage_mv && voltage_mv < battery_save_windows[i][1])
            return (int)i;
    return -1;
}

// 0x18043370，0x1804372E/0x180437E8：两组严格充满条件，共用uint8计数。
uint8_t battery_charge_complete_step(int voltage_mv, float power_w, float estimate_pct,
                                     uint8_t *counter, uint8_t *done)
{
    bool accepted = (battery_float_signed(power_w) < battery_float_signed(BATT_COMPLETE_POWER1_W)
                     && voltage_mv > BATT_COMPLETE_VOLTAGE1_MV
                     && battery_float_signed(estimate_pct) > battery_float_signed(BATT_COMPLETE_PERCENT1))
                 || (battery_float_signed(power_w) < battery_float_signed(BATT_COMPLETE_POWER2_W)
                     && voltage_mv > BATT_COMPLETE_VOLTAGE2_MV
                     && battery_float_signed(estimate_pct) > battery_float_signed(BATT_COMPLETE_PERCENT2));
    if (!accepted) {
        *counter = 0;
        return BATTERY_CHARGE_REJECTED;
    }
    *counter = (uint8_t)(*counter + 1u);
    if (*counter > BATT_COMPLETE_COUNT)
        *done = 1;
    return *done ? BATTERY_CHARGE_COMPLETE : BATTERY_CHARGE_WAITING;
}

// 0x1803DDC0，0x1803DEB0–0x1803DEE2：保留不合格帧计数，合格帧窗外清零。
bool battery_low_voltage_step(uint8_t head, uint8_t status, uint16_t raw_voltage_mv, int32_t *counter)
{
    if (head != 0xA5u || status >= 3u)
        return false;
    if ((uint32_t)raw_voltage_mv - BATT_LOW_SHUTDOWN_MIN_MV
        >= BATT_LOW_SHUTDOWN_END_MV - BATT_LOW_SHUTDOWN_MIN_MV) {
        *counter = 0;
        return false;
    }
    *counter = (int32_t)((uint32_t)*counter + 1u);
    return *counter > BATT_LOW_SHUTDOWN_ROUNDS;
}
