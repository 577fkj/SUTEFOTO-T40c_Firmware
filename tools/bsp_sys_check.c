// Exercise the real BSP clock and key scanner while SysTick resets on every wake.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "bsp/bsp_sys.c"
#include "drivers/key/key.c"

static uint32_t systick_ms, rtos_ticks;
static uint8_t power_pressed;
static uint8_t events[8];
static unsigned event_count;

uint32_t systick_get_value(void) { return systick_ms; }
static uint32_t rtos_ms(void) { return rtos_ticks * 10u; }
uint32_t enter_critical(void) { return 0; }
void exit_critical(uint32_t state) { (void)state; }
void platform_reset(uint32_t reason) { (void)reason; assert(0); }
void arm_cm_delay_asm(uint32_t cycles) { (void)cycles; assert(0); }
HAL_StatusTypeDef HAL_IWDG_Init(uint32_t load) { (void)load; return HAL_OK; }
HAL_StatusTypeDef HAL_IWDG_Refresh(void) { return HAL_OK; }
HAL_StatusTypeDef HAL_TRNG_Init(void) { return HAL_OK; }
HAL_StatusTypeDef HAL_TRNG_GenerateRandomNumber(uint32_t *value)
{ *value = 100; return HAL_OK; }
uint8_t bsp_gpio_read(uint8_t pin)
{ return pin == PIN_KEY_POWER && power_pressed ? KEY_ACTIVE_LEVEL : !KEY_ACTIVE_LEVEL; }

static void event(uint8_t id, uint8_t code)
{
    assert(id == PIN_KEY_POWER && event_count < sizeof events);
    events[event_count++] = code;
}

static void sleep_ms(uint32_t ms)
{
    assert(ms % 10u == 0);
    rtos_ticks += ms / 10u;
    systick_ms = 0;
}

static void press(void)
{
    memset(&power_key, 0, sizeof power_key);
    event_count = 0;
    power_pressed = 1;
    key_scan();
    assert(event_count == 1 && events[0] == KEY_EVT_PRESS);
}

int main(void)
{
    systick_ms = 1234;
    assert(bsp_sys_tick_ms() == 1234);
    systick_ms += 66;
    assert(bsp_sys_tick_elapsed_ms(1234) == 66);

    rtos_ticks = 50;
    bsp_sys_set_tick_callback(rtos_ms);
    const uint32_t start = bsp_sys_tick_ms();
    assert(start == 1300);
    sleep_ms(1000);
    assert(bsp_sys_tick_ms() == 2300 && bsp_sys_tick_elapsed_ms(start) == 1000);

    key_set_event_callback(event);
    for (unsigned wrap = 0; wrap < 2; ++wrap) {
        if (wrap) rtos_ticks = (UINT32_MAX - tick_offset_ms) / 10u;
        press();
        sleep_ms(80);
        power_pressed = 0;
        key_scan();
        assert(event_count == 2 && events[1] == KEY_EVT_CLICK);

        if (wrap) rtos_ticks = (UINT32_MAX - tick_offset_ms) / 10u;
        press();
        for (unsigned ms = 10; ms <= KEY_LONG_MS; ms += 10) {
            sleep_ms(10);
            key_scan();
            assert(event_count == (ms < KEY_LONG_MS ? 1u : 2u));
        }
        assert(events[1] == KEY_EVT_LONG);
        sleep_ms(KEY_LONG_MS);
        key_scan();
        assert(event_count == 2);
        power_pressed = 0;
        key_scan();
        assert(event_count == 3 && events[2] == KEY_EVT_LONG_UP);
    }

    const uint32_t preview_started = bsp_sys_tick_ms();
    sleep_ms(POWER_OFF_DISPLAY_MS - 10u);
    assert(bsp_sys_tick_elapsed_ms(preview_started) < POWER_OFF_DISPLAY_MS);
    sleep_ms(10);
    assert(bsp_sys_tick_elapsed_ms(preview_started) == POWER_OFF_DISPLAY_MS);
    puts("bsp_sys_check: startup, sleep-reset clock, short/long power key, rollover and preview timing passed");
    return 0;
}
