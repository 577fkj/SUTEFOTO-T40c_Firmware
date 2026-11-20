#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "drivers/key/key.c"
static uint32_t now;
static uint8_t pressed;
static unsigned count;
static uint8_t events[8];
uint32_t bsp_sys_tick_ms(void) { return now; }
uint8_t bsp_gpio_read(uint8_t pin) { return pin == PIN_KEY_MODE && pressed ? KEY_ACTIVE_LEVEL : !KEY_ACTIVE_LEVEL; }
static void event(uint8_t id, uint8_t code) { assert(id == PIN_KEY_MODE && count < 8); events[count++] = code; }
int main(void)
{
    key_set_event_callback(event);
    for (int wrap = 0; wrap < 2; ++wrap) {
        memset(&mode_key, 0, sizeof mode_key); count = 0;
        now = wrap ? UINT32_MAX - 100 : 0; pressed = 1; key_scan(); key_scan();
        assert(count == 1 && events[0] == KEY_EVT_PRESS);
        now += KEY_LONG_MS; key_scan(); assert(count == 2 && events[1] == KEY_EVT_LONG);
        now += 10; key_scan(); assert(count == 2);
        pressed = 0; key_scan(); assert(count == 3 && events[2] == KEY_EVT_LONG_UP);
        pressed = 1; key_scan(); now += 100; pressed = 0; key_scan(); assert(events[4] == KEY_EVT_CLICK);
    }
    puts("key_check: tick-zero press, rollover, single long press and long release passed");
}
