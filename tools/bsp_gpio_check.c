#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include "config/board_config.h"

#define IO_CONFIG_H_
#define LE501X_H
#define REG_LSGPIO_H_
#define REG_RCC_H_
#define REG_SYSCFG_H_
#define RCC_GPIOA_MASK 1u
#define RCC_GPIOB_MASK 2u
#define IO_PULL_UP 2
#define INT_EDGE_RISING 1
#define LPWKUP_IRQn 9
#define NVIC_USER_IRQ_OFFSET 16

typedef struct {
    uint32_t unused[7];
    volatile uint32_t ERTS;
    volatile uint32_t EFTS;
} mock_exti_t;
static mock_exti_t mock_exti;
#define EXTI (&mock_exti)
static struct { uint32_t AHBEN; } mock_rcc;
static struct { uint32_t BKD[8]; } mock_syscfg;
#define RCC (&mock_rcc)
#define SYSCFG (&mock_syscfg)

static unsigned exti_configs;
static unsigned exti_enables;
static uint32_t ipsr;
static bool backlight_high = true, backlight_output;
static bool hold_high, hold_output, power_pressed, power_exti;
static uint32_t now;
uint32_t bsp_sys_tick_ms(void) { return now; }
void __real_io_init(void) { backlight_output = hold_output = false; }
static void cfg_input(uint8_t pin) { (void)pin; }
void io_cfg_input(uint8_t pin) { cfg_input(pin); }
void io_cfg_output(uint8_t pin)
{
    if (pin == PIN_LCD_BL) {
        assert(!backlight_high);
        backlight_output = true;
    } else {
        assert(backlight_output && !backlight_high);
        if (pin == PIN_PWR_HOLD) hold_output = true;
    }
}
void io_pull_write(uint8_t pin, uint8_t pull) { (void)pin; assert(pull == IO_PULL_UP); }
void io_exti_config(uint8_t pin, uint8_t edge) { (void)pin; assert(edge == INT_EDGE_RISING); ++exti_configs; }
void io_exti_enable(uint8_t pin, bool enable)
{ exti_enables += enable; if (pin == PIN_KEY_POWER) power_exti = enable; }
void io_set_pin(uint8_t pin)
{ if (pin == PIN_LCD_BL) backlight_high = true; if (pin == PIN_PWR_HOLD) hold_high = true; }
void io_clr_pin(uint8_t pin)
{ if (pin == PIN_LCD_BL) backlight_high = false; if (pin == PIN_PWR_HOLD) hold_high = false; }
void io_write_pin(uint8_t pin, uint8_t value) { (void)pin; (void)value; }
uint8_t io_read_pin(uint8_t pin)
{
    if (pin == PIN_KEY_POWER) return power_pressed ? KEY_ACTIVE_LEVEL : !KEY_ACTIVE_LEVEL;
    if (pin == PIN_KEY_MODE) return !KEY_ACTIVE_LEVEL;
    return pin & 1u;
}
uint32_t __get_IPSR(void) { return ipsr; }

#include "../src/bsp/bsp_gpio.c"
#include "../src/drivers/key/key.c"

static unsigned event_count;
static uint8_t events[8];
static void key_event(uint8_t id, uint8_t code)
{ assert(id == PIN_KEY_POWER && event_count < sizeof events); events[event_count++] = code; }

static void recovery_start(bool pressed)
{
    now = event_count = 0;
    power_pressed = pressed;
    power_key = (key_state_t){0};
    SystemInit();
    assert(hold_high && hold_output && !backlight_high && backlight_output);
    assert(mock_rcc.AHBEN == (RCC_GPIOA_MASK | RCC_GPIOB_MASK));
    bsp_gpio_boot_key_reset();
    __wrap_io_init();
    assert(hold_high && hold_output && power_exti);
}

static void power_edge(uint32_t ms, bool pressed)
{
    now = ms;
    power_pressed = pressed;
    assert(power_exti);
    io_exti_callback(PIN_KEY_POWER);
}

static void app_start(void)
{
    bsp_gpio_boot_key_save();
    boot_key.started_ms = boot_key.held_ms = 0;
    boot_key.pending = boot_key.released = boot_key.capture = false;
    now = 0; // APP startup clears its C state and restarts SysTick.
    SystemInit();
    __wrap_io_init();
    assert(mock_syscfg.BKD[0] == 0 && hold_high && hold_output);
}

static bool ui_ready(uint32_t ms, uint32_t expected_held, bool expected_released)
{
    uint32_t held;
    bool released;
    now = ms;
    const bool pending = bsp_gpio_boot_key_take(&held, &released);
    assert(!power_exti);
    if (pending) {
        assert(held == expected_held && released == expected_released);
        key_restore_power_press(held, released);
    }
    assert(!bsp_gpio_boot_key_take(&held, &released));
    return pending;
}

static void check_boot_key(void)
{
    key_set_event_callback(key_event);
    recovery_start(true);
    power_edge(80, false);
    now = 3000; app_start();
    assert(ui_ready(360, 80, true));
    key_scan();
    assert(event_count == 2 && events[0] == KEY_EVT_PRESS && events[1] == KEY_EVT_CLICK);

    recovery_start(true);
    power_edge(3000, false);
    now = 3200; app_start();
    assert(ui_ready(360, KEY_LONG_MS, true));
    key_scan();
    assert(event_count == 3 && events[1] == KEY_EVT_LONG && events[2] == KEY_EVT_LONG_UP);

    recovery_start(true);
    now = 1000; app_start();
    assert(ui_ready(360, 1360, false));
    now = 499; key_scan(); assert(event_count == 1);
    now = 500; key_scan(); assert(event_count == 2 && events[1] == KEY_EVT_LONG);
    now = 2000; key_scan(); assert(event_count == 2);
    power_pressed = false; key_scan();
    assert(event_count == 3 && events[2] == KEY_EVT_LONG_UP);

    recovery_start(true);
    now = 1000; app_start();
    power_edge(80, false); // Release while APP is still initializing the display.
    assert(ui_ready(800, 1080, true));
    assert(event_count == 2 && events[1] == KEY_EVT_CLICK);

    recovery_start(false); // External power startup is not a power-key click.
    now = 3000; app_start();
    assert(!ui_ready(360, 0, false) && event_count == 0);

    recovery_start(true);
    power_edge(2, false); power_edge(4, true);
    now = KEY_LONG_MS; app_start();
    assert(ui_ready(360, KEY_LONG_MS, false));
    key_scan(); assert(event_count == 2 && events[1] == KEY_EVT_LONG);

    recovery_start(false);
    power_edge(UINT32_MAX - 30u, true);
    power_edge(49, false);
    app_start();
    assert(ui_ready(360, 80, true) && events[1] == KEY_EVT_CLICK);
    puts("bsp_gpio_check: early hold, 80ms cold press, 3s release, cross-image hold, LCD release, bounce and rollover passed");
}

static void on_exti(uint8_t pin, uint8_t code)
{
    assert(pin == PIN_ENC_A_1);
    assert(code == 0);
}

int main(void)
{
    bsp_gpio_init();
    assert(backlight_output && !backlight_high);
    assert(exti_configs == 4 && exti_enables == 4);
    uint32_t mask = (1u << PIN_ENC_A_1) | (1u << PIN_ENC_A_2) |
                    (1u << PIN_ENC_B_1) | (1u << PIN_ENC_B_2);
    assert(mock_exti.ERTS == mask && mock_exti.EFTS == mask);
    assert(bsp_gpio_enc_a_phase == ((io_read_pin(PIN_ENC_A_1) << 1) | io_read_pin(PIN_ENC_A_2)));
    assert(bsp_gpio_enc_phase == ((io_read_pin(PIN_ENC_B_1) << 1) | io_read_pin(PIN_ENC_B_2)));
    ipsr = LPWKUP_IRQn + NVIC_USER_IRQ_OFFSET;
    bsp_gpio_set_exti_callback(on_exti);
    io_exti_callback(PIN_ENC_A_1);
    bsp_gpio_enc_exti_disable();
    backlight_high = true;
    backlight_output = false;
    bsp_gpio_init();
    assert(backlight_output && !backlight_high);
    puts("bsp_gpio_check: four encoder pins use rising+falling EXTI and callback routing OK");
    check_boot_key();
    return 0;
}
