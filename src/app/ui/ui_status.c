// 状态栏、电池与功率显示。
#include "ui_status.h"
#include "ui_assets.h"
#include "ui_screens.h"
#include "app/light/light_param.h"
#include "app/light/light_output.h"
#include "app/light/thermal.h"
#include "app/power/power_mgr.h"
#include "ble/ble_uart_svc.h"
#include "bsp/bsp_pwm.h"
#include "config/app_config.h"
#include "drivers/lcd/lcd_gfx.h"
#include "drivers/lcd/lcd_st7735.h"
#include "drivers/pd/pd_link.h"
#include <stdio.h>
#include <string.h>

static int status_dirty = 1, previous_bt = -1, previous_mute = -1;
static int32_t previous_battery_bars = -1, previous_battery_charging;
static char previous_power[20];
void ui_status_invalidate(void) { status_dirty = 1; previous_bt = previous_mute = -1; previous_power[0] = 0; }

// 状态栏缓存失效或对应状态变化时重画。
void ui_status_bar_draw(void)
{
    if (status_dirty) {
        if (previous_battery_bars >= 0)
            lcd_show_battery_icon(previous_battery_bars, previous_battery_charging);
    }
    ui_show_inout_power();
    int bt = !ble_enabled ? 0 : ble_connected ? 2 : 1;
    if (bt != previous_bt) {
        lcd_draw_bitmap(127, 2, 8, 16, bt == 0 ? 0x0A94 : bt == 2 ? 0x001F : 0xFFFF, 0x0A94, ui_bmp_bt);
        previous_bt = bt;
        // 蓝牙关闭后温度占用原蓝牙位置；必须在蓝牙底色之后重画，避免被擦掉。
        ui_show_temperature(g_temp_c);
    }
    status_dirty = 0;
}

// 0x1803CEFC：switch8 比较完整 32 位格数，非法格数或充电状态不画。
void lcd_show_battery_icon(int32_t bars, int32_t charging)
{
    if (charging != 0 && charging != 1)
        return;
    const uint8_t *bitmap;
    switch (bars) {
    case 0: bitmap = ui_bmp_batt0; break;
    case 1: bitmap = ui_bmp_batt1; break;
    case 2: bitmap = ui_bmp_batt2; break;
    case 3: bitmap = ui_bmp_batt3; break;
    case 4: bitmap = ui_bmp_batt4; break;
    default: return;
    }
    previous_battery_bars = bars;
    previous_battery_charging = charging;
    uint16_t color = 0x07E0;
    if (charging == 0 && bars < 3)
        color = bars == 0 ? 0xF800 : 0xFFE0;
    lcd_draw_bitmap(140, 5, 16, 8, color, 0x0A94, bitmap);
}

// ntc_temp_update 0x1804704A–0x18047082：只复用 P4 颜色判断，不查温度、不关机。
void ui_show_temperature(uint8_t temp_c)
{
    static int previous_x = -1;
    uint16_t color;
    if (get_power_on() == 0 || !thermal_icon_color(temp_c, &color))
        return;
    const int x = ble_enabled ? 115 : 127;
    if (previous_x >= 0 && previous_x != x)
        lcd_draw_bitmap((uint8_t)previous_x, 2, 8, 16, 0x0A94, 0x0A94, ui_bmp_temp);
    lcd_draw_bitmap((uint8_t)x, 2, 8, 16, color, 0x0A94, ui_bmp_temp);
    previous_x = x;
}

// 充电信息页：上排功率/输入输出，下排电压/电流。
// 电压/电流取母线测量 pd_measurements.bus_mv/bus_ma，与功率同源，均保留 1 位小数；
// 复用原 RAM 0x9648 文本缓冲。四行文字与 V/I 格式化各共用一段代码以省应用区空间。
static __attribute__((noinline)) void ui_charge_text(uint16_t x, uint16_t y, const char *s)
{
    lcd_show_string(x, y, s, 16, 0xFFFF, 0);
}

static __attribute__((noinline)) void ui_show_bus_line(uint16_t x, uint16_t y, unsigned milli, const char *unit)
{
    const unsigned tenths = milli / 100u;
    // 不带尾随空格：5 字符（"20.0V"/" 5.0V"）40px，落在各自列内，不换行、不挤屏。
    sprintf(ui_power_text, "%2u.%u%s", tenths / 10u, tenths % 10u, unit);
    ui_charge_text(x, y, ui_power_text);
}

void ui_show_power(const char *direction, int32_t watts)
{
    int y = 6;
    lcd_draw_bitmap(80, y, 16, 16, 0xFFFF, 0, ui_bmp_power);
    lcd_draw_bitmap(128, y, 16, 16, 0xFFFF, 0, ui_bmp_inout);

    y += 20;
    sprintf(ui_power_text, "%2dw", (int)watts);
    ui_charge_text(76, y, ui_power_text);
    ui_charge_text(124, y, direction);

    y += 30;
    ui_show_bus_line(68, y, pd_measurements.bus_mv, "V");
    ui_show_bus_line(116, y, pd_measurements.bus_ma, "A");
}

// 0x180493E8：调用方判断静音状态，此处无条件画图。
void ui_show_limit_icon(void)
{
    lcd_draw_bitmap(95, 1, 16, 16, 0xF800, 0x0A94, ui_bmp_mute);
}

// 0x18049410：只在开机标志恰好为 1 时刷新；高功率跳过文字但仍画静音图标。
void ui_show_inout_power(void)
{
    if (light_state.power_on != 1)
        return;
    uint8_t status = pd_uart_status();
    // IN 需要稳定连接态和本轮有效输入证据同时成立。仅看 pd_external_present
    // 会在无母线电压的去抖/帧超时窗口继续显示 IN:0W。
    bool connected = g_pd_in_mode == 1 ? pd_external_present && power_mgr_debug.input :
        (status == 0x12 || status == 0x22 || status == 0x42 || status == 0x82);
    int watts = g_power_w < 0 ? 0 : g_power_w > 99 ? 99 : (int)g_power_w;
    snprintf(ui_power_text, sizeof ui_power_text, "%s:%2dW ", g_pd_in_mode ? "IN " : "OUT", watts);
    const char *text = connected ? ui_power_text : "        ";
    if (strcmp(previous_power, text)) {
        lcd_show_string(43, 2, text, 12, 0xFFFF, 0x0A94);
        strcpy(previous_power, text);
    }
    if (previous_mute != g_limit_mode) {
        lcd_draw_bitmap(95, 1, 16, 16, g_limit_mode ? 0xF800 : 0x0A94, 0x0A94, ui_bmp_mute);
        previous_mute = g_limit_mode;
    }
}

// 0x180446FC：通道 9 仍触发 P5 风扇刷新与关机灭灯，不能省掉。
void ui_show_inout_fan(int32_t watts, const char *direction)
{
    bsp_pwm_fan_init();
    pwm_channel_write(9, 0);
    ui_show_power(direction, watts);
}
