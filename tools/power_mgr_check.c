#include <assert.h>
#include <stdio.h>
#include <string.h>
#define INC_FREERTOS_H
#define INC_TASK_H
void vTaskSuspendAll(void) {}
int xTaskResumeAll(void) { return 1; }
#include "app/light/light_param.c"
#include "app/light/light_tables.c"
#include "app/power/battery.c"
#include "app/power/battery_estimate.c"
#include "app/power/pd_frame.c"
#include "app/power/power_mgr.c"
#include "app/ui/ui_power.c"

uint8_t pd_rx_frame[PD_RX_FRAME_LEN], pd_tx_frame[PD_TX_FRAME_LEN];
volatile uint32_t pd_rx_flag;
volatile int32_t power_idle_ticks;
int32_t g_boot_state, ui_charge_redraw;
static bool backlight, hold;
static unsigned sends, saves, clears;
static int save_error;
static int shown_percent = -1, shown_watts = -1, icon_bars = -1, icon_charging = -1;
static bool shown_input;
static bool power_info_on_screen;

static uint32_t now = 1000;
static uint32_t tick_step_ms;
uint32_t bsp_sys_tick_ms(void)
{ uint32_t value = now; now += tick_step_ms; return value; }
uint32_t bsp_sys_enter_critical(void) { return 0; }
void bsp_sys_exit_critical(uint32_t state) { (void)state; }
uint8_t pd_link_send(void) { ++sends; return 0; }
int light_param_save(void) { ++saves; return save_error; }
void bsp_gpio_set(uint8_t pin)
{
    if (pin == PIN_LCD_BL) backlight = true;
    else { assert(pin == PIN_PWR_HOLD); hold = true; }
}
void bsp_gpio_clr(uint8_t pin)
{
    if (pin == PIN_LCD_BL) backlight = false;
    else { assert(pin == PIN_PWR_HOLD); hold = false; }
}
void lcd_show_battery_icon(int32_t bars, int32_t charging)
{ icon_bars = bars; icon_charging = charging; }
void lcd_clear_all(void) { ++clears; }
void lcd_show_charge_percent(int32_t percent)
{
    if (ui_charge_redraw) power_info_on_screen = false;
    shown_percent = percent;
    shown_watts = -1;
}
void ui_show_inout_fan(int32_t watts, const char *direction)
{
    shown_input = strcmp(direction, "In ") == 0;
    assert(shown_input || strcmp(direction, "Out") == 0);
    shown_watts = watts;
    power_info_on_screen = true;
}

static void manage(void) { ui_power_refresh(battery_power_manage()); }
static void show_battery(void) { ui_power_refresh(power_mgr_show_battery()); }

static void frame(uint8_t status, uint16_t bus_mv, uint16_t bus_ma, uint16_t batt_mv)
{
    pd_rx_frame[0] = PD_FRAME_HEAD;
    pd_rx_frame[PD_RX_FRAME_LEN - 1] = PD_FRAME_TAIL;
    pd_rx_frame[1] = status;
    pd_rx_frame[2] = (uint8_t)(bus_mv >> 8); pd_rx_frame[3] = (uint8_t)bus_mv;
    pd_rx_frame[4] = (uint8_t)(bus_ma >> 8); pd_rx_frame[5] = (uint8_t)bus_ma;
    pd_rx_frame[8] = (uint8_t)(batt_mv >> 8); pd_rx_frame[9] = (uint8_t)batt_mv;
    // pd_task 发布完整帧，由 UI 电源管理器消费、解码。
    pd_uart_on_frame();
}

static void manage_frames(unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        pd_uart_on_frame();
        manage();
    }
}

static void check_save_retry(void)
{
    memset(&battery_samples, 0, sizeof battery_samples);
    battery_sample_push(7500.0f, 0.0f);
    battery_estimator.charge_loaded = 0;
    battery_estimator.last_saved_percent = -1;
    const unsigned before = saves;
    save_error = 1;
    power_estimate_off(false);
    assert(saves == before + 1 && battery_estimator.last_saved_percent == -1);
    save_error = 0;
    power_estimate_off(false);
    assert(saves == before + 2 && battery_estimator.last_saved_percent == (int32_t)g_battery_estimate_pct);
    assert(light_state.batt_estimate == (float)battery_estimator.last_saved_percent);
    power_estimate_off(false);
    assert(saves == before + 2);
    const battery_estimator_t saved_estimator = battery_estimator;
    battery_estimator.charging_percent += 5.0f;
    save_error = 1;
    power_estimate_off(false);
    assert(saves == before + 3 && battery_estimator.last_saved_percent == saved_estimator.last_saved_percent);
    assert(light_state.batt_estimate != (float)saved_estimator.last_saved_percent);
    battery_estimator = saved_estimator;
    save_error = 0;
    power_estimate_off(false);
    assert(saves == before + 3 && light_state.batt_estimate == (float)battery_estimator.last_saved_percent);
}

static void check_frame_consumed_once(void)
{
    light_param_default();
    light_state.power_on = 1;
    g_pd_in_mode = 1;
    now += PD_VALID_FRAME_TIMEOUT_MS + 1u;
    battery_samples = (battery_samples_t){0};
    for (unsigned i = 0; i < BATT_SAMPLE_COUNT; ++i)
        battery_sample_push(7000, 0);
    frame(2, 0, 0, 8400);
    manage();
    const uint32_t index = battery_samples.write_index;
    const battery_estimator_t on_estimator = battery_estimator;
    for (unsigned i = 0; i < 6; ++i) {
        now += 40;
        manage();
    }
    assert(battery_samples.write_index == index && battery_voltage_get() == 7000);
    assert(memcmp(&battery_estimator, &on_estimator, sizeof on_estimator) == 0);

    light_state.power_on = 0;
    pd_external_present = charge_active_state = 1;
    power_charge_complete = charge_complete_count = 0;
    battery_samples = (battery_samples_t){0};
    battery_estimator.charge_loaded = 1;
    battery_estimator.charging_percent = 99;
    battery_estimator.charging_voltage_v = 8.4f;
    battery_estimator.previous_direction = 1;
    battery_estimator.hold_after_change = 0;
    frame(0x21, 12000, 400, 8400);
    manage();
    const battery_estimator_t off_estimator = battery_estimator;
    for (unsigned i = 0; i < BATT_COMPLETE_COUNT; ++i) {
        now += 40;
        manage();
    }
    assert(battery_samples.count == 1 && charge_complete_count == 1 && !power_charge_complete);
    assert(memcmp(&battery_estimator, &off_estimator, sizeof off_estimator) == 0);
    manage_frames(BATT_COMPLETE_COUNT);
    assert(power_charge_complete);
}

int main(void)
{
    light_param_default();
    // 启动/唤醒时的一帧母线电压不能被 UI 重复读取成三帧连接证据。
    frame(0x11, 5000, 0, 0);
    for (unsigned i = 0; i < 2 * PD_EXTERNAL_DISCONNECT_ROUNDS; ++i)
        manage();
    assert(!pd_external_present && !backlight && !hold && shown_watts == -1);
    assert(!charge_active_state && charge_activate_count == 1);
    // 零散高电压不能跨越低电压帧累计成一次连接。
    frame(2, 0, 0, 0);
    manage();
    for (unsigned i = 0; i < 2 * PD_EXTERNAL_DISCONNECT_ROUNDS; ++i) {
        frame(0x11, 5000, 30, 0);
        manage();
        assert(!pd_external_present);
        frame(0x11, 3175, 30, 0);
        manage();
        assert(!pd_external_present && !backlight && !hold && !power_info_on_screen);
    }
    // 唤醒时的一帧高电压后，即使连续收到残压和 PD 状态，也不能确认充电器连接。
    static const uint16_t residual_bus[] = {2000, 2400, 3175, PD_BUS_CONNECTED_MIN_MV - 1u};
    static const uint8_t residual_status[] = {0, 0x11, 0x21, 0x41, 0x81};
    for (unsigned s = 0; s < sizeof residual_status / sizeof residual_status[0]; ++s) {
        for (unsigned v = 0; v < sizeof residual_bus / sizeof residual_bus[0]; ++v) {
            frame(residual_status[s], residual_bus[v], 30, 0);
            manage_frames(2 * PD_EXTERNAL_DISCONNECT_ROUNDS);
            assert(!pd_external_present && !power_mgr_debug.input);
            assert(!backlight && !hold && shown_watts == -1);
        }
    }
    now += PD_VALID_FRAME_TIMEOUT_MS + 1u;
    manage();

    light_state.power_on = 1;
    g_pd_in_mode = 1;
    manage();
    // 发送完全由 pd_task 驱动；电源管理器只消费完整帧快照。
    assert(sends == 0 && battery_samples.count == 0 && icon_bars == -1);
    // 输入判据（状态字节或母线兜底、垃圾帧隔离）由下方各 battery_power_manage
    // 场景覆盖：5 V 母线兜底、PD 充电器 9 V、协商期状态抖动等。
    frame(2, 0, 0, 0);
    manage();
    assert(battery_samples.count == 0 && icon_bars == -1);
    frame(2, 0, 0, 7258);
    manage();
    assert(battery_samples.count == 1 && battery_voltage_get() == 7258);
    assert(light_state.batt_percent > 0 && light_state.batt_percent < 100 && icon_charging == 0);

    light_state.power_on = 0;
    light_state.batt_estimate = 95;
    power_idle_ticks = POWER_IDLE_SHUTDOWN_TICKS + 1;
    battery_samples = (battery_samples_t){0};
    frame(0x11, 5000, 2000, 7250);
    // 连接需连续 3 轮检出（原厂 0x1804342C）；协商期空闲计数超阈值也不断电。
    manage_frames(PD_EXTERNAL_DISCONNECT_ROUNDS);
    assert(pd_external_present && backlight && hold);
    assert(shown_input && shown_percent == 20 && shown_watts == 10 && saves == 1);
    frame(2, 0, 0, 7250);
    manage();
    assert(pd_external_present && backlight && shown_watts == 10 && g_power_w == 10);
    frame(0x11, 5000, 0, 7250);
    manage_frames(260);
    assert(pd_external_present && backlight && shown_watts == 0 && saves == 1);

    power_idle_ticks = 0; // 充电中功率 > 阈值，idle 已清零（真实时序）
    // 实机拔电在 1.875V * 40mA = 0.075W 时完成断连，随后关机分支提前返回。
    // 这个残压功率高于 0.04W，若后续 0V 帧不刷新，idle 会永远为 0、无法息屏。
    frame(2, 1875, 40, 7250);
    manage_frames(PD_EXTERNAL_DISCONNECT_ROUNDS - 1);
    assert(backlight && pd_external_present);
    // 重读这帧不能加快断连；第三个独立帧到达后才清稳定态。
    manage();
    assert(pd_external_present);
    manage_frames(1);
    // 原厂对瞬时掉线没有任何视觉反馈：断连不清屏、不关背光、不拉低电源保持，
    // 空闲关机统一收尾。清屏+关背光正是把协商抖动放大成「一闪一闪」的放大器。
    assert(backlight && hold && clears == 0);
    assert(!pd_external_present && !battery_estimator.charge_loaded);
    assert(g_power_frac_w > POWER_IDLE_MAX_W);

    frame(2, 0, 0, 7250);
    manage();
    assert(backlight && hold && g_power_frac_w == 0.0f && g_power_w == 0);
    // 真正拔电且空闲超时仍按原厂断电收尾（只是不再清屏）。
    power_idle_ticks = POWER_IDLE_SHUTDOWN_TICKS + 1;
    manage();
    assert(!backlight && !hold && clears == 0);
    power_idle_ticks = 0;

    battery_samples = (battery_samples_t){0};
    pd_external_present = 1; // 充满用例不重复验证连接去抖
    frame(0x21, 12000, 400, 8400);
    manage_frames(BATT_COMPLETE_COUNT);
    assert(shown_percent == 99 && shown_watts == 4 && !power_charge_complete);
    // 充电估计先经过 3 轮激活确认，再累计原厂的充满判定帧数。
    manage_frames(PD_EXTERNAL_DISCONNECT_ROUNDS);
    assert(shown_percent == 100 && shown_watts == 4 && power_charge_complete && backlight);

    g_pd_in_mode = 0;
    light_state.power_on = 1;
    frame(0x12, 5000, 1000, 7500);
    manage();
    // 输出模式：稳定连接状态保留，但方向和电量图标均不得显示为充电。
    assert(pd_external_present && !power_charge_complete && icon_charging == 0);
    light_state.power_on = 0;
    power_idle_ticks = 0;
    manage();
    assert(backlight && hold && !shown_input && shown_watts == 5);

    // 回归：关机插电，状态字节尚非 0x11 但母线已上 5 V。
    // 旧判据只认四个状态字节会漏检，关机分支反复断电，表现为插电无反应。
    g_pd_in_mode = 1;
    light_state.power_on = 0;
    power_idle_ticks = 0;
    pd_external_present = 0;
    ui_charge_redraw = 0;
    shown_percent = -1;
    shown_watts = -1;
    shown_input = false;
    backlight = hold = false;
    frame(2, 5000, 1000, 7250);
    manage_frames(PD_EXTERNAL_DISCONNECT_ROUNDS);
    assert(pd_external_present && backlight && hold && shown_input);
    assert(shown_percent >= 0 && shown_percent <= 100 && shown_watts == 5);
    assert(ui_charge_redraw == 1);

    // 回归：充电中单帧抖动不得清屏、关背光、重画圆环或把功率拉回 0。
    clears = 0;
    ui_charge_redraw = 0;
    backlight = hold = true;
    shown_watts = -1;
    frame(0x12, 5000, 2000, 7250); // 输出状态被排除，但母线仍 5 V
    manage();
    assert(pd_external_present && backlight && hold && clears == 0 && ui_charge_redraw == 0);
    assert(g_power_w == 10 && shown_watts == 10);
    frame(2, 0, 0, 7250);          // 状态帧：母线为 0，不覆写功率
    manage();
    assert(pd_external_present && backlight && clears == 0 && ui_charge_redraw == 0);
    assert(g_power_w == 10 && shown_watts == 10);
    frame(0x11, 5000, 2000, 7250); // 恢复有效输入帧
    manage();
    assert(g_power_w == 10 && shown_watts == 10);

    // 回归：PD 充电器协商 9 V（状态 0x22、母线 0x23）须按外部输入处理；
    // 状态在 0x21/0x22 间抖动不得断连、清屏、关背光或把功率拉回 0
    // （开机功率闪烁 / 关机充电信息闪烁 / 插电无反应的根因）。
    g_pd_in_mode = 1;
    light_state.power_on = 0;
    power_idle_ticks = 0;
    pd_external_present = 0;
    power_charge_complete = 0;
    ui_charge_redraw = 0;
    shown_percent = -1;
    shown_watts = -1;
    shown_input = false;
    backlight = hold = false;
    clears = 0;
    frame(0x22, 9000, 1500, 7250);
    manage_frames(PD_EXTERNAL_DISCONNECT_ROUNDS);
    assert(pd_external_present && backlight && hold && shown_input);
    assert(g_power_w == 13 && shown_watts == 13);
    assert(shown_percent >= 0 && shown_percent <= 100);
    assert(ui_charge_redraw == 1);
    frame(0x21, 9000, 1500, 7250);
    manage();
    frame(0x22, 9000, 1500, 7250);
    manage();
    assert(pd_external_present && backlight && hold);
    assert(clears == 0 && ui_charge_redraw == 1 && g_power_w == 13 && shown_watts == 13);
    // 关机 + PD 充电器时开机：输入态稳定，图标按充电方向刷新，电源保持拉高。
    light_state.power_on = 1;
    frame(0x22, 9000, 1500, 7500);
    manage();
    assert(pd_external_present && hold && backlight && icon_charging == 1 && icon_bars >= 0);

    // 首次协商电压不稳定时等待，连续三个正常电压帧后才确认连接。
    now = 1000;
    light_state.power_on = 0;
    g_pd_in_mode = 1;
    pd_external_present = 0;
    power_idle_ticks = 0;
    static const uint16_t negotiation_bus[] = {5400, 3400, 2600, 4800, 3050, 5400};
    for (unsigned round = 0; round < 3; ++round) {
        for (unsigned i = 0; i < sizeof negotiation_bus / sizeof negotiation_bus[0]; ++i) {
            frame(0, negotiation_bus[i], 40, 8100);
            manage();
            assert(!pd_external_present);
        }
    }
    frame(0, 5400, 40, 8100);
    manage_frames(PD_EXTERNAL_DISCONNECT_ROUNDS);
    assert(pd_external_present && shown_input && backlight && hold);
    // 确认连接后仍容忍协商低谷，微小功率不切入充电电量曲线。
    frame(0, 2400, 40, 8100);
    manage_frames(PD_EXTERNAL_DISCONNECT_ROUNDS);
    assert(pd_external_present && power_mgr_debug.input);
    assert(!pd_fast_charge_active && !power_mgr_debug.charge_active);

    // 插拔残压中偶发的一帧 PD 状态或高功率，不得立即切换充电估计。
    frame(0x21, 7600, 20, 8100);
    manage();
    assert(pd_external_present && !power_mgr_debug.charge_active);
    for (unsigned i = 0; i < 2 * PD_EXTERNAL_DISCONNECT_ROUNDS; ++i) {
        manage();
        assert(pd_external_present && !power_mgr_debug.charge_active);
    }
    frame(0x01, 3175, 30, 8100);
    manage();
    assert(pd_external_present && !power_mgr_debug.charge_active);

    // 没有新完整帧时不能永久沿用最后一帧；超时后按正常去抖退出连接。
    now += PD_VALID_FRAME_TIMEOUT_MS + 1u;
    for (unsigned i = 0; i < PD_EXTERNAL_DISCONNECT_ROUNDS; ++i)
        manage();
    assert(!pd_external_present && !power_mgr_debug.input);

    // 未插线但电源板仍上报 PD 状态：0 V / 0 mA 绝不能凭状态字节建立连接，
    // 否则关机充电页和开机顶部 IN:0W 会同时误显示。
    light_state.power_on = 0;
    g_boot_state = 0;
    g_pd_in_mode = 1;
    pd_external_present = 0;
    power_idle_ticks = 0;
    backlight = hold = false;
    shown_watts = -1;
    shown_input = false;
    frame(0x11, 0, 0, 8000);
    for (unsigned i = 0; i < 2 * PD_EXTERNAL_DISCONNECT_ROUNDS; ++i)
        manage();
    assert(!pd_external_present && !power_mgr_debug.input && !backlight && !hold);
    assert(!shown_input && shown_watts == -1 && g_power_w == 0);

    // 开机后持续收到残压帧，顶部电量图标也不得显示充电状态。
    light_state.power_on = 1;
    frame(0x11, 3175, 30, 8000);
    manage_frames(2 * PD_EXTERNAL_DISCONNECT_ROUNDS);
    assert(!pd_external_present && !power_mgr_debug.input && icon_charging == 0);
    light_state.power_on = 0;

    // 关机短按：无外部供电时也立即显示电量，5 秒前不受空闲断电计数影响，到点熄灭。
    now = 20000;
    power_idle_ticks = POWER_IDLE_SHUTDOWN_TICKS + 1;
    shown_percent = -1;
    backlight = false;
    power_display_t preview = power_mgr_show_battery();
    assert(hold && !backlight && shown_percent == -1);
    assert(preview.redraw_charge && preview.preview_only && preview.backlight_on);
    ui_power_refresh(preview);
    assert(backlight && hold && ui_charge_redraw == 1 && shown_percent >= 0);
    manage_frames(2 * PD_EXTERNAL_DISCONNECT_ROUNDS);
    assert(!pd_external_present && shown_watts == -1);
    now += POWER_OFF_DISPLAY_MS - 1;
    manage();
    assert(backlight && hold && shown_percent >= 0 && shown_watts == -1);
    now++;
    manage();
    assert(!backlight && !hold);

    // 已插线时，5 秒预览结束只退出预览状态，不得关闭正常充电信息页。
    frame(0x11, 5000, 1000, 7500);
    g_pd_in_mode = 1;
    manage_frames(PD_EXTERNAL_DISCONNECT_ROUNDS);
    assert(pd_external_present);
    show_battery();
    for (unsigned elapsed = 100; elapsed <= POWER_OFF_DISPLAY_MS; elapsed += 100) {
        now += 100;
        frame(0x11, 5000, 1000, 7500);
        manage();
    }
    assert(backlight && hold && shown_input && shown_watts == 5);

    // 电量预览期间拔线：只清除一次充电数据，随后无通信也不能残留 In/W。
    show_battery();
    frame(0x11, 5000, 1000, 7500);
    manage();
    assert(power_info_on_screen);
    ui_charge_redraw = 0;
    frame(2, 0, 0, 7500);
    manage();
    assert(backlight && hold && !power_info_on_screen);
    ui_charge_redraw = 0;
    manage();
    assert(!ui_charge_redraw && !power_info_on_screen);
    now += PD_VALID_FRAME_TIMEOUT_MS + 1u;
    manage();
    assert(backlight && hold && !power_info_on_screen);
    now += POWER_OFF_DISPLAY_MS;
    manage();
    assert(!backlight && !hold);

    // 长时间无通信后醒来，旧连接态也不能让残压帧点亮充电页。
    now += 30u * 60u * 1000u;
    power_idle_ticks = 0;
    backlight = hold = false;
    shown_percent = shown_watts = -1;
    frame(0x11, 3175, 30, 7500);
    manage();
    assert(!backlight && !hold && shown_percent == -1 && shown_watts == -1);
    manage_frames(PD_EXTERNAL_DISCONNECT_ROUNDS);
    assert(!pd_external_present);

    // 首次连接阈值含下限且仍须三个独立帧，零电流的充满/待机输入也能识别。
    frame(2, PD_BUS_CONNECTED_MIN_MV, 0, 7500);
    manage_frames(PD_EXTERNAL_DISCONNECT_ROUNDS - 1u);
    assert(!pd_external_present && !backlight && !hold);
    manage_frames(1);
    assert(pd_external_present && power_mgr_debug.input && backlight && hold && shown_input);
    frame(2, PD_BUS_HOLD_MIN_MV, 0, 7500);
    manage_frames(2 * PD_EXTERNAL_DISCONNECT_ROUNDS);
    assert(pd_external_present && power_mgr_debug.input);
    frame(2, PD_BUS_HOLD_MIN_MV - 1u, 0, 7500);
    manage_frames(PD_EXTERNAL_DISCONNECT_ROUNDS);
    assert(!pd_external_present && !power_mgr_debug.input);
    frame(0x11, 3175, 30, 7500);
    manage_frames(2 * PD_EXTERNAL_DISCONNECT_ROUNDS);
    assert(!pd_external_present && !power_mgr_debug.input);

    // 跨毫秒计数回绕仍保持有效连接，真正超过帧超时后则重新确认。
    now = UINT32_MAX - 100u;
    frame(2, 5000, 0, 7500);
    manage_frames(PD_EXTERNAL_DISCONNECT_ROUNDS);
    assert(pd_external_present);
    now += 200u;
    frame(2, PD_BUS_HOLD_MIN_MV, 0, 7500);
    manage();
    assert(pd_external_present && power_mgr_debug.input);
    // 两次时钟读取之间经过 1 ms 后，重读同一快照不能误判通信中断。
    tick_step_ms = 1;
    frame(2, PD_BUS_HOLD_MIN_MV, 0, 7500);
    manage();
    tick_step_ms = 0;
    manage();
    assert(pd_external_present && power_mgr_debug.input);
    now += PD_VALID_FRAME_TIMEOUT_MS + 1u;
    frame(0x11, 3175, 30, 7500);
    manage();
    assert(!pd_external_present && !power_mgr_debug.input);
    check_save_retry();
    check_frame_consumed_once();
    puts("power_mgr_check: charge management, timed battery preview and failed-save retry passed");
}
