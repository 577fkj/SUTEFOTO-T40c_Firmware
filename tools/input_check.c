volatile unsigned char ble_enabled = 1;
// 输入行为回归：模式、参数、长按灭灯与电源。
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "app/light/light_param.c"
#include "app/input_helpers.c"
#include "app/input.c"
#include "app/ui/ui_assets.c"
int32_t g_light_updated = 1, g_boot_state, g_limit_mode, g_bri_max = 100;
int32_t g_pd_in_mode = 1, ui_title_redraw, ui_charge_redraw;
uint8_t ui_force_redraw;
volatile uint32_t pd_rx_flag;
volatile int32_t power_idle_ticks;
uint8_t power_charge_complete;
uint8_t pd_external_present;
volatile uint8_t encoder_mult_a = 1, encoder_mult_b = 1;
static unsigned off_calls;
static unsigned power_on_calls, battery_preview_calls;
static uint32_t gpio_set_mask;
static uint8_t gpio_ops[8], gpio_op_count;
static uint8_t trace_gpio;
static int mode_key_pressed;
uint32_t bsp_sys_tick_ms(void) { return 100; }
uint8_t bsp_gpio_read(uint8_t pin)
{ assert(pin == PIN_KEY_MODE); return mode_key_pressed ? KEY_ACTIVE_LEVEL : !KEY_ACTIVE_LEVEL; }
void bsp_gpio_set(uint8_t pin)
{ gpio_set_mask |= UINT32_C(1) << pin; if (trace_gpio) gpio_ops[gpio_op_count++] = pin; }
void bsp_gpio_clr(uint8_t pin)
{ if (trace_gpio) gpio_ops[gpio_op_count++] = (uint8_t)(pin | 0x80u); }
void app_power_on(void) { assert(g_boot_state == 1 && pd_external_present == 0); ++power_on_calls; }
void app_boot_transition(int32_t state) { g_boot_state = state; }
power_display_t power_mgr_show_battery(void)
{ ++battery_preview_calls; return (power_display_t){.percent = -1, .bars = -1}; }
void ui_power_refresh(power_display_t display) { assert(display.percent == -1 && display.bars == -1); }
void app_power_off(void) { light_state.power_on = 0; }
void led_pwm_all_off(void) { ++off_calls; }
void lcd_clear_all(void) {}
void lcd_fill(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2, uint16_t c)
{ (void)x1; (void)y1; (void)x2; (void)y2; (void)c; }
void lcd_draw_bitmap(uint8_t x, uint8_t y, uint16_t w, uint16_t h, uint16_t fg, uint16_t bg, const uint8_t *data)
{ (void)x; (void)y; (void)w; (void)h; (void)fg; (void)bg; (void)data; }
void lcd_show_string(uint16_t x, uint16_t y, const char *s, uint8_t size, uint16_t fg, uint16_t bg)
{ (void)x; (void)y; (void)s; (void)size; (void)fg; (void)bg; }
void app_event_encoder_cursor(uint8_t id)
{
    if (light_state.mode == LIGHT_MODE_SET || light_state.mode == LIGHT_MODE_INF || light_state.mode == LIGHT_MODE_RGBCW) return;
    if (id == EVT_ID_ENC_A && light_state.cursor == 0) light_state.cursor = 1;
    if (id == EVT_ID_ENC_B) light_state.cursor = 0;
}
static void send(uint8_t id, uint8_t code)
{
    app_event_t item = {UI_EVT_INPUT, id, code};
    assert(key_event_handle(item) == 2);
}
static void check_b_encoder_channels(void)
{
    g_boot_state = 0; g_bri_max = 100;
    for (int mode = LIGHT_MODE_CCT; mode <= LIGHT_MODE_INF; ++mode)
    for (int cursor = -1; cursor <= 5; ++cursor)
    for (int mute = 0; mute < 2; ++mute)
    for (int inc = 0; inc < 2; ++inc)
    for (int mult = 1; mult <= 10; mult += 9)
    for (int level = 0; level <= 100; level += 25) {
        light_param_default(); light_state.power_on = 1;
        light_state.mode = (int16_t)mode; light_state.cursor = (int16_t)cursor;
        light_state.brightness = light_state.r = light_state.g = light_state.b =
            light_state.c = light_state.w = (int16_t)level;
        g_limit_mode = mute; encoder_mult_b = (uint8_t)mult;
        light_state_t expected = light_state;
        int16_t *target = NULL;
        if (mode == LIGHT_MODE_RGBCW) {
            int16_t *channels[] = {&expected.r, &expected.g, &expected.b, &expected.c, &expected.w};
            if ((unsigned)cursor < 5) target = channels[cursor];
        } else if (mode != LIGHT_MODE_SET && mode != LIGHT_MODE_INF) {
            target = &expected.brightness;
            expected.cursor = 0;
        }
        if (target) {
            const int max = mute ? 25 : 100;
            int value = level + (inc ? 1 : -1) * (mute ? 1 : mult);
            *target = (int16_t)(value < 0 ? 0 : value > max ? max : value);
        }
        send(EVT_ID_ENC_B, inc ? ENC_EVT_INC : ENC_EVT_DEC);
        assert(!memcmp(&light_state, &expected, sizeof expected));
        assert(encoder_mult_b == (target && !mute ? 1 : mult));
    }
}

int main(void)
{
    light_param_default(); light_state.power_on = 1;
    const int modes[] = {LIGHT_MODE_HSI, LIGHT_MODE_RGBCW, LIGHT_MODE_FX, LIGHT_MODE_SET,
                         LIGHT_MODE_INF, LIGHT_MODE_CCT};
    for (unsigned i = 0; i < sizeof modes / sizeof modes[0]; ++i) {
        send(EVT_ID_KEY_MODE, 1);
        assert(light_state.mode == modes[i] && light_state.cursor == 0);
    }
    light_state.brightness = 50;
    send(EVT_ID_ENC_B, ENC_EVT_INC); assert(light_state.brightness == 51);
    send(EVT_ID_ENC_B, ENC_EVT_DEC); assert(light_state.brightness == 50);
    light_state.power_on = input_power_long_held = 0;
    mode_key_pressed = 1;
    pd_external_present = 1;
    ble_enabled = 0;
    send(EVT_ID_KEY_POWER, KEY_EVT_LONG);
    assert(light_state.power_on == 1 && g_boot_state == 1 &&
           power_on_calls == 1 && !ble_enabled);
    send(EVT_ID_KEY_POWER, KEY_EVT_LONG_UP);
    assert(input_power_long_held == 0);
    light_state.power_on = input_power_long_held = g_boot_state = 0;
    mode_key_pressed = 0;
    pd_external_present = 1;
    send(EVT_ID_KEY_POWER, KEY_EVT_LONG);
    assert(light_state.power_on == 1 && g_boot_state == 1 &&
           power_on_calls == 2);
    send(EVT_ID_KEY_POWER, KEY_EVT_LONG_UP);
    g_boot_state = 0;
    light_state.mode = LIGHT_MODE_SET; light_state.cursor = 0;
    g_limit_mode = 0; g_pd_in_mode = 1; ble_enabled = 1;
    send(EVT_ID_ENC_A, ENC_EVT_INC); assert(light_state.cursor == 1);
    send(EVT_ID_ENC_A, ENC_EVT_INC); assert(light_state.cursor == 2);
    send(EVT_ID_ENC_A, ENC_EVT_DEC); assert(light_state.cursor == 1);
    send(EVT_ID_ENC_A, ENC_EVT_DEC); assert(light_state.cursor == 0);
    send(EVT_ID_ENC_B, ENC_EVT_INC); send(EVT_ID_ENC_B, ENC_EVT_DEC);
    assert(light_state.cursor == 0 && g_limit_mode == 0 && g_pd_in_mode == 1 && ble_enabled);
    for (int mode = LIGHT_MODE_CCT; mode <= LIGHT_MODE_SET; ++mode) {
        light_state.mode = (int16_t)mode;
        light_state.brightness = light_state.r = light_state.g = light_state.b = light_state.c = light_state.w = 50;
        unsigned before = off_calls;
        send(EVT_ID_KEY_MODE, 2);
        assert(off_calls == before + 1 && light_state.power_on == 1 && mode_output_off);
        assert(!light_state.brightness && !light_state.r && !light_state.g && !light_state.b && !light_state.c && !light_state.w);
        send(EVT_ID_KEY_MODE, KEY_EVT_LONG_UP);
        send(EVT_ID_KEY_MODE, 2);
        assert(light_state.brightness == 50 && light_state.r == 50 && light_state.g == 50 &&
               light_state.b == 50 && light_state.c == 50 && light_state.w == 50 && !mode_output_off);
    }
    light_state.mode = LIGHT_MODE_CCT;
    light_state.brightness = 60;
    send(EVT_ID_KEY_MODE, KEY_EVT_LONG);
    send(EVT_ID_ENC_B, ENC_EVT_INC);
    assert(light_state.brightness == 1);
    send(EVT_ID_KEY_MODE, KEY_EVT_LONG);
    assert(light_state.brightness == 0);
    send(EVT_ID_KEY_MODE, KEY_EVT_LONG);
    assert(light_state.brightness == 1);
    light_state.mode = LIGHT_MODE_INF; light_state.cursor = 0;
    light_state.brightness = 50; g_pd_in_mode = g_limit_mode = 0;
    send(EVT_ID_ENC_B, ENC_EVT_INC);
    assert(light_state.brightness == 50 && !g_pd_in_mode && !g_limit_mode);
    send(EVT_ID_KEY_POWER, KEY_EVT_CLICK);
    assert(light_state.cursor == 0);
    light_state.mode = LIGHT_MODE_SET; light_state.cursor = 1;
    g_pd_in_mode = 1;
    send(EVT_ID_KEY_POWER, KEY_EVT_CLICK); assert(g_pd_in_mode == 0 && pd_rx_flag == 1 && light_state.cursor == 1);
    send(EVT_ID_KEY_POWER, KEY_EVT_CLICK); assert(g_pd_in_mode == 1 && light_state.cursor == 1);
    light_state.cursor = 0; light_state.r = 100;
    send(EVT_ID_KEY_POWER, KEY_EVT_CLICK); assert(g_limit_mode == 1 && light_state.r == 25);
    send(EVT_ID_KEY_POWER, KEY_EVT_CLICK); assert(g_limit_mode == 0);
    light_state.cursor = 2;
    send(EVT_ID_KEY_POWER, KEY_EVT_CLICK); assert(!ble_enabled);
    send(EVT_ID_KEY_POWER, KEY_EVT_CLICK); assert(ble_enabled);
    light_state.power_on = 0; g_pd_in_mode = 1;
    send(EVT_ID_KEY_MODE, KEY_EVT_LONG);
    assert(g_pd_in_mode == 0 && pd_rx_flag == 1 && ui_charge_redraw == 1);
    send(EVT_ID_KEY_MODE, KEY_EVT_LONG_UP);
    send(EVT_ID_KEY_MODE, KEY_EVT_LONG);
    assert(g_pd_in_mode == 1);
    gpio_set_mask = 0;
    power_idle_ticks = POWER_IDLE_SHUTDOWN_TICKS + 1;
    pd_external_present = 0;
    gpio_op_count = 0;
    trace_gpio = 1;
    send(EVT_ID_KEY_POWER, KEY_EVT_PRESS);
    trace_gpio = 0;
    assert((gpio_set_mask & (UINT32_C(1) << PIN_PWR_HOLD)) && power_idle_ticks == 0);
    assert(gpio_op_count == 2 && gpio_ops[0] == (uint8_t)(PIN_LCD_BL | 0x80u) &&
           gpio_ops[1] == PIN_PWR_HOLD);
    send(EVT_ID_KEY_POWER, KEY_EVT_CLICK);
    assert(battery_preview_calls == 1);
    check_b_encoder_channels();
    puts("input_check: SET selection/toggle, mode cycle, power-on state, light toggle/restore and battery preview passed");
}

