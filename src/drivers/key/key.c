// 两个按键的扫描状态机：原固件 key_scan 0x18041728 / key_scan_one 0x18041680。
// CLICK / LONG_UP 投递前清 RAM 0x14A0 / 0x145B 的动作由上层回调做，见 key.h。
#include "drivers/key/key.h"

#include <stddef.h>

#include "bsp/bsp_gpio.h"
#include "bsp/bsp_sys.h"
#include "config/app_config.h"
#include "config/board_config.h"

// 对应原固件队列投递 0x180416DE / 0x18041716；驱动不依赖 RTOS。
static void (*key_event_cb)(uint8_t id, uint8_t code);

void key_set_event_callback(void (*cb)(uint8_t id, uint8_t code))
{
    key_event_cb = cb;
}

typedef struct { uint32_t pressed_ms; uint8_t down, long_sent; } key_state_t;
static key_state_t power_key, mode_key;

void key_restore_power_press(uint32_t held_ms, bool released)
{
    power_key.pressed_ms = bsp_sys_tick_ms() - held_ms;
    power_key.down = !released;
    power_key.long_sent = held_ms >= KEY_LONG_MS;
    if (!key_event_cb) return;
    key_event_cb(PIN_KEY_POWER, KEY_EVT_PRESS);
    if (power_key.long_sent) key_event_cb(PIN_KEY_POWER, KEY_EVT_LONG);
    if (released)
        key_event_cb(PIN_KEY_POWER, power_key.long_sent ? KEY_EVT_LONG_UP : KEY_EVT_CLICK);
}

static void key_scan_one(key_state_t *state, uint8_t id)
{
    uint32_t now = bsp_sys_tick_ms();
    uint8_t pressed = bsp_gpio_read(id) == KEY_ACTIVE_LEVEL;
    if (pressed && !state->down) {
        state->pressed_ms = now;
        state->down = 1;
        state->long_sent = 0;
        if (key_event_cb) key_event_cb(id, KEY_EVT_PRESS);
    } else if (pressed && !state->long_sent && now - state->pressed_ms >= KEY_LONG_MS) {
        state->long_sent = 1;
        if (key_event_cb) key_event_cb(id, KEY_EVT_LONG);
    } else if (!pressed && state->down) {
        if (key_event_cb && (state->long_sent || now - state->pressed_ms > KEY_CLICK_MIN_MS))
            key_event_cb(id, state->long_sent ? KEY_EVT_LONG_UP : KEY_EVT_CLICK);
        state->down = 0;
    }
}

void key_scan(void)
{
    key_scan_one(&power_key, PIN_KEY_POWER);
    key_scan_one(&mode_key, PIN_KEY_MODE);
}
