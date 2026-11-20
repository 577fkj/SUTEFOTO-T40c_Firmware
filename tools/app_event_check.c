#include <assert.h>
#include <string.h>
#include <stdio.h>
#define INC_FREERTOS_H
#define QUEUE_H
#define queueSEND_TO_BACK 0
#define xQueueSendToBack(q,p,t) send_item(q,p,t)
typedef int BaseType_t;
struct QueueDefinition { int unused; } queue;
static int send_item(struct QueueDefinition *, const void *, unsigned);
int xQueueGenericSendFromISR(struct QueueDefinition *, const void *, int *, int);
#include "app/light/light_param.c"
#include "app/app_event.c"
int32_t g_boot_state, g_light_updated, input_cursor, input_cursor_rgb, input_power_long_held, input_unlock_count;
void app_boot_transition(int32_t state) { g_boot_state = state; }
uint8_t input_inout_long_held;
uint32_t input_last_event_ms;
static app_event_t last;
static unsigned sends, encoder_resets;
static uint32_t now = 1;
static uint8_t power_key_level = 1, mode_key_level = 1;
uint32_t bsp_sys_tick_ms(void) { return now; }
uint8_t bsp_gpio_read(uint8_t pin)
{ return pin == PIN_KEY_POWER ? power_key_level : pin == PIN_KEY_MODE ? mode_key_level : 1; }
void encoder_reset(void) { ++encoder_resets; }
static int send_item(struct QueueDefinition *q, const void *p, unsigned timeout)
{ assert(q == &queue && !timeout); memcpy(last, p, sizeof last); ++sends; return 1; }
int xQueueGenericSendFromISR(struct QueueDefinition *q, const void *p, int *wake, int pos)
{ (void)wake; assert(pos == 0); return send_item(q, p, 0); }
int main(void)
{
    uint8_t data[255] = {0xfa, 1, 1, 0x8a}; ui_queue = &queue;
    for (unsigned len = 0; len <= 255; ++len) {
        unsigned before = sends;
        ble_rx_post_to_ui_queue(data, (uint8_t)len);
        assert(sends == before + (len >= 4 && len <= 18));
        if (sends != before) { assert(last[0] == UI_EVT_BLE && last[19] == len); assert(!memcmp(last + 1, data, len)); }
    }
    light_state.power_on = 1; g_light_updated = 0; assert(app_event_encoder_enabled());
    light_state.mode = LIGHT_MODE_SET; light_state.cursor = 2;
    app_event_encoder_cursor(EVT_ID_ENC_B); assert(light_state.cursor == 2);
    app_event_key_callback(EVT_ID_KEY_MODE, KEY_EVT_PRESS);
    assert(last[0] == UI_EVT_INPUT && encoder_resets == 1 && !app_event_encoder_enabled());
    now += KEY_ENCODER_GUARD_MS;
    assert(app_event_encoder_enabled());
    power_key_level = KEY_ACTIVE_LEVEL;
    assert(!app_event_encoder_enabled());
    power_key_level = !KEY_ACTIVE_LEVEL;
    app_event_key_callback(EVT_ID_KEY_POWER, KEY_EVT_CLICK);
    assert(encoder_resets == 2 && !app_event_encoder_enabled());
    now += KEY_ENCODER_GUARD_MS;
    assert(app_event_encoder_enabled());
    app_event_key_callback(EVT_ID_KEY_MODE, KEY_EVT_CLICK); assert(last[0] == UI_EVT_INPUT);
    app_event_post_wake(); assert(last[0] == UI_EVT_WAKE);
    puts("app_event_check: bounded queue items and key/encoder interference guard passed");
}
