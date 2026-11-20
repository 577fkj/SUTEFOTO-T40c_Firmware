#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "config/board_config.h"
#include "app/light/light_param.c"
#include "app/light/thermal.c"
#include "app/ui/ui_assets.c"
#include "app/ui/ui.c"
int32_t g_boot_state, input_cursor, input_cursor_rgb, battery_low_count, g_pd_in_mode;
void app_boot_transition(int32_t state) { g_boot_state = state; }
pd_measurements_t pd_measurements;
uint8_t pd_rx_frame[PD_RX_FRAME_LEN];
static uint8_t complete_frame[PD_RX_FRAME_LEN];
static uint32_t frame_age;
uint32_t pd_uart_snapshot(uint8_t rx[PD_RX_FRAME_LEN], uint32_t *age)
{ memcpy(rx, complete_frame, sizeof complete_frame); *age = frame_age; return 1; }
char ui_value_text[20];
static uint32_t now;
static unsigned manage_calls, page_calls, clear_calls, text_calls, last_y, inf_measurement_calls;
static unsigned title_calls;
static uint8_t low_head, low_status;
static uint16_t low_voltage;
static bool capture_rgb;
static unsigned panel_mask, text_mask;
static uint16_t panel_color[5], text_color[5];
static const uint8_t *panel_bitmap[5];
static char rgb_text[5][4];
uint32_t bsp_sys_tick_ms(void) { return now; }
power_display_t battery_power_manage(void)
{ ++manage_calls; return (power_display_t){.percent = -1, .bars = -1}; }
void ui_power_refresh(power_display_t display) { assert(display.percent == -1 && display.bars == -1); }
void ntc_temp_update(void) {}
bool battery_low_voltage_step(uint8_t h, uint8_t s, uint16_t v, int32_t *c)
{ low_head = h; low_status = s; low_voltage = v; (void)c; return false; }
void app_power_off(void) { light_state.power_on = 0; }
void bsp_pwm_fan_init(void) {}
void ui_show_boot_animation(void) {}
void ui_status_bar_draw(void) {}
void ui_status_invalidate(void) {}
void ui_page_draw(const light_state_t *state) { assert(state == &light_state); ++page_calls; }
void ui_page_inf_measurements_draw(void) { ++inf_measurement_calls; }
void lcd_clear_body(void) { ++clear_calls; }
void lcd_show_string(uint16_t x, uint16_t y, const char *s, uint8_t size, uint16_t fg, uint16_t bg)
{
    assert(x + strlen(s) * (size / 2u) <= LCD_WIDTH);
    assert(y >= LCD_BODY_Y && y + size <= LCD_HEIGHT);
    (void)size; (void)bg; ++text_calls; last_y = y;
    if (capture_rgb && y == 30 && x >= 4 && (x - 4) % 32 == 0 && (x - 4) / 32 < 5) {
        unsigned i = (x - 4) / 32;
        assert(strlen(s) == 3);
        strcpy(rgb_text[i], s); text_color[i] = fg; text_mask |= 1u << i;
    }
}
void lcd_draw_bitmap(uint8_t x, uint8_t y, uint16_t w, uint16_t h, uint16_t fg, uint16_t bg, const uint8_t *data)
{
    assert(x + w <= LCD_WIDTH && y + h <= LCD_HEIGHT);
    assert(data == ui_bmp_title_bar || data == ui_bmp_title_tab);
    assert(y == 0 && h == LCD_BODY_Y);
    ++title_calls;
    (void)fg; (void)bg;
}
void ui_panel_draw(uint8_t x, uint16_t width, uint16_t color, const uint8_t *bitmap)
{
    assert(x + width <= LCD_WIDTH && 19 >= LCD_BODY_Y && 19 + 61 <= LCD_HEIGHT);
    if (capture_rgb && width == 32 && x % 32 == 0 && x / 32 < 5) {
        unsigned i = x / 32;
        panel_bitmap[i] = bitmap; panel_color[i] = color; panel_mask |= 1u << i;
    }
}
void ui_show_fx_name(uint16_t x, uint16_t y, uint32_t i, uint16_t bg, uint8_t size)
{ (void)x; (void)y; (void)i; (void)bg; (void)size; }
static void check_rgb_cursor_panels(void)
{
    static const uint8_t *const bitmaps[] = {
        ui_bmp_panel_r, ui_bmp_panel_g, ui_bmp_panel_b, ui_bmp_panel_c, ui_bmp_panel_w
    };
    light_state.mode = LIGHT_MODE_RGBCW; light_state.cursor = 4;
    light_state.r = 1; light_state.g = 2; light_state.b = 3; light_state.c = 4; light_state.w = 5;
    ui_refresh(&light_state);
    capture_rgb = true;
    for (int mute = 0; mute < 2; ++mute)
    for (int cursor = 0; cursor < 5; ++cursor) {
        g_limit_mode = mute; light_state.cursor = (int16_t)cursor;
        panel_mask = text_mask = 0;
        ui_refresh(&light_state);
        assert(panel_mask == 31 && text_mask == 31);
        for (int i = 0; i < 5; ++i) {
            assert(panel_bitmap[i] == bitmaps[i]);
            assert(panel_color[i] == (i == cursor ? 0x7FFF : 0x0A94));
            assert(text_color[i] == (mute && i == cursor ? 0xF800 : 0xFFFF));
            assert(rgb_text[i][0] == ' ' && rgb_text[i][1] == ' ' && rgb_text[i][2] == '1' + i);
        }
        panel_mask = text_mask = 0;
        ui_refresh(&light_state);
        assert(!panel_mask && !text_mask);
    }
    light_state.cursor = 5;
    ui_refresh(&light_state);
    assert(!panel_mask && !text_mask);
    capture_rgb = false;
}

int main(void)
{
    light_param_default(); light_state.power_on = 1;
    ui_title_redraw = 1;
    ui_refresh(&light_state);
    // 原厂语义：battery_power_manage / ntc_temp_update 每轮无条件调用；
    // UART 心跳由 pd_task 单任务驱动，这里只消费快照并管理电源状态。
    assert(manage_calls == 1 && clear_calls == 1 && title_calls == 2);
    unsigned texts = text_calls; unsigned pages = page_calls;
    for (now = 10; now < 300; now += 10) ui_refresh(&light_state);
    // 显示刷新仍按 300ms 节流：无变化时文本/整页调用次数不增。
    assert(text_calls == texts && page_calls == pages);
    assert(manage_calls == 30); // 每轮都调用电源管理（初始 1 + 循环 29 轮）
    ++light_state.brightness; ui_refresh(&light_state); assert(last_y == 30 && manage_calls == 31);
    light_state.cursor = 2; ui_refresh(&light_state); assert(manage_calls == 32);
    pages = page_calls; light_state.cursor = 1; ui_refresh(&light_state); assert(page_calls == pages);
    assert(manage_calls == 33);
    assert(clear_calls == 1); // 光标切换只更新面板，不整页重绘。
    now = 310; pd_rx_frame[0] = PD_FRAME_HEAD; pd_rx_frame[24] = PD_FRAME_TAIL;
    ui_refresh(&light_state); assert(manage_calls == 34);
    pd_measurements.battery_raw_mv = 7258;
    ui_refresh(&light_state); assert(manage_calls == 35);
    now = 320;
    ui_refresh(&light_state); assert(manage_calls == 36);
    ui_refresh(&light_state); assert(manage_calls == 37);
    light_state.mode = LIGHT_MODE_INF;
    ui_refresh(&light_state);
    assert(inf_measurement_calls == 0); // 整页入口已经绘制两项，本周期不重复刷新。
    now = 330;
    ui_refresh(&light_state);
    assert(inf_measurement_calls == 0);
    now = 610;
    ui_refresh(&light_state);
    assert(inf_measurement_calls == 1); // 停留 INF 页时按 300ms 采样周期刷新。
    complete_frame[0] = PD_FRAME_HEAD; complete_frame[1] = 2;
    complete_frame[8] = 0x1D; complete_frame[9] = 0x4C; // 7500 mV
    pd_rx_frame[1] = 0x11;
    pd_measurements.battery_raw_mv = 5500;
    now += 300;
    ui_refresh(&light_state);
    assert(low_head == PD_FRAME_HEAD && low_status == 2 && low_voltage == 7500);
    frame_age = PD_VALID_FRAME_TIMEOUT_MS + 1u;
    now += 300;
    ui_refresh(&light_state);
    assert(low_head == 0 && low_status == 3);
    check_rgb_cursor_panels();
    puts("ui_refresh_check: per-round power manage (PD heartbeat), telemetry-cadenced display, INF measurements, value coordinates and cursor repaint passed");
}
