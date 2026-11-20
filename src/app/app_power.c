// 初始状态与开关机编排；解锁输入与开机动画仍由 P10/P9 执行。
#include "app/app_power.h"
#include "recovery/boot/bsp_boot.h"
#include "app/input.h"
#include "app/light/light_output.h"
#include "app/light/thermal.h"
#include "app/power/power_mgr.h"
#include "app/ui/ui.h"
#include "app/ui/ui_screens.h"
#include "bsp/bsp_gpio.h"
#include "bsp/bsp_sys.h"
#include "config/app_config.h"
#include "config/board_config.h"
#include "drivers/lcd/lcd_gfx.h"
#include "drivers/pd/pd_link.h"

static uint32_t unlock_started_ms;
int32_t g_boot_state; // 原 RAM 0x148C，初值 0。
// 原 RAM 仅写状态，初值 0；volatile 保留原固件的写入。
static volatile uint32_t power_state_119c;
static volatile uint32_t power_state_1490;

void app_boot_transition(int32_t state)
{
    g_boot_state = state;
}

// 原固件 0x1803A448。
void app_state_init(void)
{
    (void)light_param_load();
    ui_title_redraw = 0;
    g_save_flag = 2;
    ui_force_redraw = 1;
    g_pd_in_mode = 1;
    bsp_gpio_clr(PIN_LCD_BL);
    pd_rx_flag = 1;
    ui_charge_redraw = 1;
    power_state_1490 = 0;
    g_light_updated = 1;
}

// 原固件 0x1803F0D4。
void app_power_on(void)
{
    // Read once, after the power-key hold and before the unlock display.
    if (bsp_gpio_read(PIN_KEY_MODE) == KEY_ACTIVE_LEVEL && bsp_boot_request_recovery()) {
        bsp_sys_reset(FW_RESET_REQUEST);
        return;
    }
    (void)light_param_load();
    g_ntc_comp_coef = NTC_COMP_COEF_INITIAL;
    ui_charge_redraw = 1;
    g_bri_max = LIGHT_BRI_MAX;
    int mode = light_param_get(LIGHT_P_MODE);
    if (mode == LIGHT_MODE_SET || mode == LIGHT_MODE_INF)
        light_param_set(LIGHT_P_MODE, LIGHT_MODE_CCT);
    light_state.set_state_a = light_state.set_state_b = 0;
    lcd_clear_all();
    ui_show_unlock();
    bsp_gpio_set(PIN_LCD_BL);
    input_unlock_count = 0;
    unlock_started_ms = bsp_sys_tick_ms();
    power_state_previous = -1;
    pd_rx_flag = 1;
    g_limit_mode = 0;
    ui_title_redraw = 1;
    power_state_119c = 0;
    g_pd_in_mode = 1;
}

// 原固件 0x1803F3FC。
void app_power_off(void)
{
    light_state.power_on = 0;
    light_state.batt_estimate = g_battery_estimate_pct;
    (void)light_param_save();
    // 原版缺陷 B11：关机清零补偿，再开机不恢复；见 TODO.md §9。
    g_ntc_comp_coef = 0.0f;
    g_limit_mode = 1;
    lcd_clear_all();
    pwm_channel_write(9, 0); // 关灯，同时按现有温度及功率阈值刷新风扇。
    pd_rx_flag = 1;
    bsp_gpio_clr(PIN_LCD_BL);
    if (pd_uart_status() < 0x11u)
        bsp_gpio_clr(PIN_PWR_HOLD);
    ui_charge_redraw = 1;
    power_state_previous = -1;
}

// 原固件 0x1803F45C：解锁超时，不走 P11 低功率保存路径。
void app_shutdown(void)
{
    lcd_clear_all();
    light_state.power_on = 0;
    // 原版缺陷 B11：此路径同样清零补偿且不恢复；见 TODO.md §9。
    g_ntc_comp_coef = 0.0f;
    g_limit_mode = 1;
    bsp_gpio_clr(PIN_PD_EN);
    pwm_channel_write(9, 0);
    bsp_gpio_clr(PIN_LCD_BL);
    pd_rx_flag = 1;
    bsp_gpio_clr(PIN_PWR_HOLD);
    ui_charge_redraw = 1;
    power_state_previous = -1;
    app_boot_transition(APP_BOOT_READY);
}

void app_boot_poll(void)
{
    if (g_boot_state == 1 && (uint32_t)(bsp_sys_tick_ms() - unlock_started_ms) >= BOOT_UNLOCK_TIMEOUT_MS) {
        input_unlock_count = 0;
        app_shutdown();
    }
}
