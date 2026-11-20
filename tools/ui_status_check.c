#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "config/board_config.h"
#include "app/light/light_param.c"
#include "app/light/thermal.c"
#include "app/ui/ui_assets.c"
#include "app/ui/ui_status.c"
int32_t g_power_w, g_pd_in_mode, ble_connected;
volatile uint8_t ble_enabled = 1;
uint8_t pd_rx_frame[PD_RX_FRAME_LEN];
static uint8_t frame_status;
uint8_t pd_uart_status(void) { return frame_status; }
uint8_t pd_external_present;
power_mgr_debug_t power_mgr_debug;
pd_measurements_t pd_measurements;
char ui_power_text[20];
static char last[32];
static char log[8][32];
static uint16_t log_x[8], log_y[8];
static unsigned log_n;
static int power_y = -1, inout_y = -1;
static unsigned draw_calls, battery_calls;
static uint16_t bt_color, battery_color;
static int temp_x = -1, temp_clear_x = -1;
static const uint8_t *battery_bitmap;
void lcd_show_string(uint16_t x, uint16_t y, const char *s, uint8_t size, uint16_t fg, uint16_t bg)
{
    ++draw_calls;
    (void)x; (void)size; (void)fg; (void)bg;
    assert(x + strlen(s) * (size / 2u) <= LCD_WIDTH && y + size <= LCD_HEIGHT);
    if (bg == 0x0A94) assert(y + size <= LCD_BODY_Y);
    assert(strlen(s) < sizeof last); strcpy(last, s);
    if (log_n < 8) {
        strcpy(log[log_n], s);
        log_x[log_n] = x;
        log_y[log_n] = y;
    }
    ++log_n;
}
void lcd_draw_bitmap(uint8_t x, uint8_t y, uint16_t w, uint16_t h, uint16_t fg, uint16_t bg, const uint8_t *data)
{
    ++draw_calls;
    (void)x; (void)w; (void)h; (void)bg;
    assert(x + w <= LCD_WIDTH && y + h <= LCD_HEIGHT);
    if (data == ui_bmp_bt || data == ui_bmp_temp)
        assert(y == 2 && y + h <= LCD_BODY_Y);
    if (data == ui_bmp_mute) assert(y == 1 && y + h <= LCD_BODY_Y);
    if (data == ui_bmp_bt) bt_color = fg;
    if (data == ui_bmp_power) power_y = y;
    if (data == ui_bmp_inout) inout_y = y;
    if (data == ui_bmp_temp) {
        if (fg == 0x0A94 && bg == 0x0A94) temp_clear_x = x;
        else temp_x = x;
    }
    if (x == 140 && y == 5) {
        assert(w == 16 && h == 8 && y + h <= LCD_BODY_Y);
        ++battery_calls;
        battery_color = fg;
        battery_bitmap = data;
    }
}
void bsp_pwm_fan_init(void) {}
void pwm_channel_write(int ch, int counts) { (void)ch; (void)counts; }
int main(void)
{
    light_param_default(); light_state.power_on = 1;
    pd_rx_frame[0] = PD_FRAME_HEAD; pd_rx_frame[24] = PD_FRAME_TAIL; pd_rx_frame[1] = 0x12;
    frame_status = 0x12;
    g_power_w = 37; g_pd_in_mode = 0; light_state.brightness = 100;
    ui_show_inout_power(); assert(!strcmp(last, "OUT:37W ") && g_power_w == 37 && log_y[0] == 2);
    pd_rx_frame[1] = 0;
    ui_show_inout_power(); assert(!strcmp(last, "OUT:37W "));
    g_pd_in_mode = pd_external_present = 1;
    power_mgr_debug.input = 1;
    ui_show_inout_power(); assert(!strcmp(last, "IN :37W "));
    ui_status_bar_draw(); assert(bt_color == 0xFFFF);
    assert(battery_calls == 0);
    g_temp_c = 50; ui_show_temperature(g_temp_c); assert(temp_x == 115);
    ble_connected = 1; ui_status_bar_draw(); assert(bt_color == 0x001F);
    ble_enabled = 0; ui_status_bar_draw();
    assert(bt_color == 0x0A94 && temp_x == 127 && temp_clear_x == 115);
    ble_enabled = 1; ui_status_bar_draw(); assert(temp_x == 115 && temp_clear_x == 127);
    unsigned old = draw_calls;
    pd_rx_frame[1] = 2; ui_show_inout_power(); assert(draw_calls == old);
    pd_external_present = 0; ui_show_inout_power(); assert(!strcmp(last, "        "));
    pd_rx_frame[1] = 0x11; pd_rx_frame[24] = 0; ui_show_inout_power(); assert(!strcmp(last, "        "));
    // 锁存连接尚未完成三轮断连时，本轮已无输入证据，也不能继续显示 IN:0W。
    g_pd_in_mode = pd_external_present = 1;
    power_mgr_debug.input = 0;
    g_power_w = 0;
    ui_show_inout_power(); assert(!strcmp(last, "        "));
    power_mgr_debug.input = 1;
    ui_show_inout_power(); assert(!strcmp(last, "IN : 0W "));
    old = draw_calls; ui_status_bar_draw(); assert(draw_calls == old);
    ui_status_invalidate(); ui_status_bar_draw(); assert(draw_calls > old);
    lcd_show_battery_icon(2, 0);
    assert(battery_calls == 1 && battery_bitmap == ui_bmp_batt2 && battery_color == 0xFFE0);
    lcd_show_battery_icon(5, 0);
    lcd_show_battery_icon(2, 2);
    assert(battery_calls == 1);
    ui_status_invalidate(); ui_status_bar_draw();
    assert(battery_calls == 2 && battery_bitmap == ui_bmp_batt2 && battery_color == 0xFFE0);
    old = draw_calls; ui_status_bar_draw(); assert(draw_calls == old);
    lcd_show_battery_icon(4, 1);
    ui_status_invalidate(); ui_status_bar_draw();
    assert(battery_calls == 4 && battery_bitmap == ui_bmp_batt4 && battery_color == 0x07E0);
    // 充电信息页：上排功率/输入输出，下排电压/电流。
    pd_measurements.bus_mv = 20000; pd_measurements.bus_ma = 1500;
    log_n = 0;
    ui_show_power("In ", 30);
    assert(log_n == 4 && !strcmp(log[0], "30w") && !strcmp(log[1], "In ") &&
           !strcmp(log[2], "20.0V") && !strcmp(log[3], " 1.5A"));
    assert(power_y == 6 && inout_y == 6 && log_y[0] == 26 && log_y[1] == 26 &&
           log_y[2] == 56 && log_y[3] == 56);
    pd_measurements.bus_mv = 5000; pd_measurements.bus_ma = 50;
    log_n = 0;
    ui_show_power("Out", 5);
    assert(log_n == 4 && !strcmp(log[0], " 5w") && !strcmp(log[1], "Out") &&
           !strcmp(log[2], " 5.0V") && !strcmp(log[3], " 0.0A"));
    puts("ui_status_check: visible status, port watts, Bluetooth and battery redraw passed");
}
