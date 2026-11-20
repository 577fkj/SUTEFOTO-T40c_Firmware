// 电池电源编排，保留原帧校验、采样与持久化顺序。
#include "app/power/power_mgr.h"
#include "app/app_power.h"
#include "app/app_tasks.h"
#include "bsp/bsp_gpio.h"
#include "bsp/bsp_sys.h"
#include "drivers/pd/pd_link.h"

int32_t g_power_w;
int32_t g_pd_in_mode = 1;
float g_power_frac_w;
float g_battery_estimate_pct;
uint8_t power_charge_complete;
uint8_t pd_external_present;
uint8_t pd_fast_charge_active;
static uint8_t pd_disconnect_count, charge_complete_count;
static uint8_t charge_active_state, charge_activate_count, charge_deactivate_count;
static uint32_t last_frame_sequence, last_frame_ms;
power_mgr_debug_t power_mgr_debug;
int32_t power_state_previous = -1;
static uint32_t battery_preview_started_ms;
static bool battery_preview_active;

power_display_t power_mgr_show_battery(void)
{
    battery_preview_started_ms = bsp_sys_tick_ms();
    battery_preview_active = true;
    power_idle_ticks = 0;
    bsp_gpio_set(PIN_PWR_HOLD);
    return (power_display_t){.percent = light_param_get(LIGHT_P_BATT_PCT), .bars = -1,
        .redraw_charge = true, .preview_only = true, .backlight_on = true};
}

// 首次连接须达到正常输入电压；确认连接后才容忍协商低谷，避免唤醒残压触发充电页。
static bool input_from_frame(const uint8_t rx[PD_RX_FRAME_LEN], uint16_t min_mv)
{
    const uint16_t bus_mv = (uint16_t)((uint16_t)rx[2] << 8 | rx[3]);
    return bus_mv >= min_mv;
}

static void power_estimate_on(uint8_t charging)
{
    const int brightness = light_param_get(LIGHT_P_BRI);
    const float voltage_v = (float)((double)battery_voltage_get() * 0.001);
    g_battery_estimate_pct = battery_percent_estimate(voltage_v, charging, brightness);
}

static void power_estimate_off(bool charging)
{
    const float current_a = (float)((double)battery_current_get() * 0.001);
    const float voltage_v = (float)((double)battery_voltage_get() * 0.001);
    const int bus_mv = pd_measurements.bus_mv;
    if (!battery_estimator.charge_loaded) {
        // 首帧使用实测电压，避免从过时的关机记录逐点追赶。
        battery_estimator.charging_voltage_v = voltage_v;
        battery_estimator.previous_direction = -1;
        battery_estimator.hold_after_change = 0;
        float drop_v = current_a * BATT_INTERNAL_RESISTANCE_OHM;
        if (charging)
            (void)battery_charge_seed(voltage_v - drop_v, bus_mv, -1.0f);
        else {
            battery_estimator.charging_percent = battery_curve_discharge(voltage_v + drop_v);
            battery_estimator.charge_loaded = 1;
        }
    }
    g_battery_estimate_pct = battery_percent_estimate_chg(voltage_v, current_a, charging, bus_mv);
    const int32_t percent = (int32_t)g_battery_estimate_pct;
    light_state.batt_estimate = (float)percent;
    if (battery_estimator.last_saved_percent != percent && light_param_save() == 0)
        battery_estimator.last_saved_percent = percent;
}

power_display_t battery_power_manage(void)
{
    power_display_t display = {.percent = -1, .bars = -1};
    if (g_boot_state != 0)
        return display;

    if (light_state.power_on == 1)
        battery_preview_active = false;
    bool battery_preview = light_state.power_on == 0 && battery_preview_active;
    bool battery_preview_expired = false;
    if (battery_preview &&
        (uint32_t)(bsp_sys_tick_ms() - battery_preview_started_ms) >= POWER_OFF_DISPLAY_MS) {
        battery_preview_active = false;
        battery_preview = false;
        battery_preview_expired = true;
    }

    // 用户主动切换 USB-C IN/OUT 时立即更新连接态；帧抖动仍走 3 轮去抖。
    static int32_t managed_mode = 1;
    const bool mode_changed = g_pd_in_mode != managed_mode;
    managed_mode = g_pd_in_mode;

    uint8_t rx[PD_RX_FRAME_LEN];
    uint32_t frame_age_ms;
    const uint32_t frame_sequence = pd_uart_snapshot(rx, &frame_age_ms);
    const bool new_frame = frame_sequence != last_frame_sequence;
    const bool valid_frame = frame_sequence != 0 &&
                             frame_age_ms <= PD_VALID_FRAME_TIMEOUT_MS &&
                             rx[0] == PD_FRAME_HEAD &&
                             rx[PD_RX_FRAME_LEN - 1] == PD_FRAME_TAIL;
    if (valid_frame)
        pd_uart_decode_frame(rx, g_pd_in_mode, &pd_measurements);
    // 连接须连续 3 个独立的正常输入电压帧，协商低谷只维持已确认连接；
    // pd_external_present 是双向去抖后的稳定状态。
    // 瞬时掉线不做任何视觉反馈——原固件对掉线不清屏、不关背光，等空闲关机统一收尾，
    // 垃圾帧/协商抖动因此不会在屏幕上放大成「一闪一闪」。
    static uint8_t connect_count;
    if (valid_frame && new_frame) {
        const uint32_t frame_ms = bsp_sys_tick_ms() - frame_age_ms;
        // UI 长时间未消费帧后，不能用旧连接态接受唤醒残压。
        if (last_frame_sequence != 0 && (uint32_t)(frame_ms - last_frame_ms) > PD_VALID_FRAME_TIMEOUT_MS) {
            pd_external_present = connect_count = pd_disconnect_count = 0;
            battery_estimator.charge_loaded = 0;
        }
        last_frame_ms = frame_ms;
    }
    last_frame_sequence = frame_sequence;
    const uint16_t input_min_mv = pd_external_present ? PD_BUS_HOLD_MIN_MV : PD_BUS_CONNECTED_MIN_MV;
    const bool frame_input = valid_frame && input_from_frame(rx, input_min_mv);
    if (frame_input) {
        pd_disconnect_count = 0;
        // UI 刷新快于 UART；同一帧只能计入一次连接/断连确认。
        if (!pd_external_present && new_frame && ++connect_count >= PD_EXTERNAL_DISCONNECT_ROUNDS) {
            connect_count = 0;
            pd_external_present = 1;
            if (light_state.power_on == 0)
                display.redraw_charge = true; // 确认连接时重画充电圆环，之后只刷数字。
        }
    } else {
        connect_count = 0;
        if (pd_external_present &&
            (mode_changed || ((new_frame || !valid_frame) &&
                             ++pd_disconnect_count >= PD_EXTERNAL_DISCONNECT_ROUNDS))) {
            pd_disconnect_count = 0;
            pd_external_present = 0;
            battery_estimator.charge_loaded = 0;
            power_charge_complete = charge_complete_count = 0;
        }
    }
    pd_fast_charge_active = valid_frame &&
        (rx[1] == 0x11 || rx[1] == 0x21 || rx[1] == 0x41 || rx[1] == 0x81);
    power_mgr_debug.status = rx[1];
    power_mgr_debug.input = frame_input;
    power_mgr_debug.connect_count = connect_count;
    power_mgr_debug.disconnect_count = pd_disconnect_count;
    power_mgr_debug.bus_mv = (uint16_t)((uint16_t)rx[2] << 8 | rx[3]);
    // 方向按 USB-C IN/OUT 区分：输出模式下母线由本机驱动，母线兜底也会令
    // pd_external_present 置位，但不能按充电估计。
    const bool input_connected = pd_external_present && g_pd_in_mode == 1;
    const bool input_present = input_connected && frame_input;
    if (!input_connected) {
        charge_complete_count = 0;
        power_charge_complete = 0;
        if (g_pd_in_mode != 1 || (!pd_external_present && !frame_input)) {
            charge_active_state = 0;
            charge_activate_count = 0;
            charge_deactivate_count = 0;
        }
    }
    const bool output_active = valid_frame && g_pd_in_mode == 0 &&
                               rx[2] > PD_BUS_EXTERNAL_HIGH_BYTE;
    // 预览退回仅电量时清除 In/Out 和功率；不能只重画百分比而留下旧数据。
    display.preview_only = battery_preview && !input_present && !output_active;
    display.input = input_present;
    if (battery_preview_expired && !pd_external_present && !output_active) {
        bsp_gpio_clr(PIN_LCD_BL);
        bsp_gpio_clr(PIN_PWR_HOLD);
        return display;
    }
    const bool idle_disconnected = light_state.power_on == 0 && !battery_preview &&
                                   !pd_external_present && !frame_input && !output_active;
    // 已断连的关机路径也要继续更新残压功率，包括 0V 帧。否则断连前最后一次
    // 功率可能高于 POWER_IDLE_MAX_W，BSTIM 会反复清空 idle，屏幕永不超时。
    // 仍连接时的 0V 协商帧保持原行为，不清空充电页正在显示的功率。
    if (valid_frame && (pd_measurements.bus_mv > 0 || idle_disconnected))
        power_calc_watts();
    // 无连接且空闲时即使 UART 没有完整帧，也必须能完成正常断电收尾。
    if (idle_disconnected) {
        if (power_idle_ticks > POWER_IDLE_SHUTDOWN_TICKS) {
            g_pd_in_mode = 1;
            bsp_gpio_clr(PIN_LCD_BL);
            bsp_gpio_clr(PIN_PWR_HOLD);
            battery_estimator.charge_loaded = 0;
            display.redraw_charge = true;
        }
        return display;
    }
    if (!valid_frame)
        return display;

    // 充电估计同样按独立帧去抖，UI 重读不能把一帧状态扩展成三次证据。
    const bool charge_evidence = frame_input && g_pd_in_mode == 1 &&
        (pd_fast_charge_active ||
         (pd_measurements.bus_mv > 0 && g_power_frac_w >= PD_CHARGE_ACTIVE_MIN_W));
    if (new_frame) {
        if (charge_evidence) {
            charge_deactivate_count = 0;
            if (!charge_active_state && ++charge_activate_count >= PD_EXTERNAL_DISCONNECT_ROUNDS) {
                charge_active_state = 1;
                charge_activate_count = 0;
            }
        } else {
            charge_activate_count = 0;
            if (charge_active_state && ++charge_deactivate_count >= PD_EXTERNAL_DISCONNECT_ROUNDS) {
                charge_active_state = 0;
                charge_deactivate_count = 0;
            }
        }
    }
    const bool charge_active = input_connected && charge_active_state;
    power_mgr_debug.fast_charge = pd_fast_charge_active;
    power_mgr_debug.charge_active = charge_active;

    const bool valid_voltage = pd_measurements.battery_mv >= BATT_VALID_MIN_MV &&
                               pd_measurements.battery_mv < BATT_VALID_END_MV;
    if (valid_voltage && new_frame)
        battery_sample_push((float)pd_measurements.battery_mv, (float)pd_measurements.battery_ma);
    const int32_t voltage_mv = (int32_t)battery_voltage_get();
    if (light_state.power_on == 1) {
        battery_estimator.charge_loaded = 0;
        // 开机路径每轮拉高电源保持与背光：PD 重新协商短暂跌落母线时
        // 不掉电、不灭屏，电量图标得以持续刷新。
        bsp_gpio_set(PIN_PWR_HOLD);
        bsp_gpio_set(PIN_LCD_BL);
        if (!valid_voltage)
            return display;
        if (new_frame)
            power_estimate_on(charge_active);
        int percent = (int)g_battery_estimate_pct;
        int bars = (percent + 24) / 25;
        if (charge_active) {
            if (voltage_mv >= BATT_FULL_MIN_MV && voltage_mv < BATT_VALID_END_MV &&
                battery_is_full(voltage_mv, g_power_frac_w, light_param_get(LIGHT_P_BRI))) {
                percent = 100;
                bars = 4;
            } else {
                bars = battery_bars_update(voltage_mv, 1, bsp_sys_tick_ms() / 1000u);
            }
        }
        light_param_set(LIGHT_P_BATT_PCT, percent);
        light_param_set(LIGHT_P_BATT_BARS, bars);
        display.bars = bars;
        return display;
    }
    if (!input_present && !output_active && !battery_preview)
        return display;
    bsp_gpio_set(PIN_PWR_HOLD);
    if (valid_voltage) {
        if (new_frame)
            power_estimate_off(charge_active);
        if (new_frame && charge_active && !power_charge_complete)
            (void)battery_charge_complete_step(voltage_mv, g_power_frac_w,
                g_battery_estimate_pct, &charge_complete_count, &power_charge_complete);
        int percent = power_charge_complete ? 100 : (int)g_battery_estimate_pct;
        light_param_set(LIGHT_P_BATT_PCT, percent);
        display.percent = percent;
    } else {
        charge_complete_count = 0;
    }
    if (!battery_preview || input_present || output_active) {
        display.watts = g_power_w;
        display.show_power = true;
    }
    display.backlight_on = true;
    return display;
}
