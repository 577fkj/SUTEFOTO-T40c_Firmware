// GPIO：上电引脚初始化、编码器 EXTI 的开关与回调转发、引脚读写。接口说明见 bsp_gpio.h。
#include <stdbool.h>
#include <stdint.h>
#include "board_config.h"
#include "bsp_gpio.h"
#include "bsp_sys.h"
#include "io_config.h"
#include "le501x.h"
#include "reg_lsgpio.h"
#include "reg_rcc.h"
#include "reg_syscfg.h"

uint8_t bsp_gpio_enc_a_phase;
uint8_t bsp_gpio_enc_phase;     // 原固件 RAM 0x1455

static void (*exti_cb)(uint8_t pin, uint8_t nostep_code);

// BKD[0:1] 传递 Recovery 到 APP 的一次启动按键；不受 APP 的 BSS/SysTick 重置影响。
#define BOOT_KEY_MAGIC 0x4b455900u
#define BOOT_KEY_PENDING 1u
#define BOOT_KEY_RELEASED 2u
static volatile struct {
    uint32_t started_ms, held_ms;
    bool pending, released, capture;
} boot_key;

static void early_power_gpio(void)
{
    RCC->AHBEN |= RCC_GPIOA_MASK | RCC_GPIOB_MASK;
    io_clr_pin(PIN_LCD_BL);
    io_cfg_output(PIN_LCD_BL);
    io_set_pin(PIN_PWR_HOLD);
    io_cfg_output(PIN_PWR_HOLD);
    io_cfg_input(PIN_KEY_POWER);
    io_pull_write(PIN_KEY_POWER, KEY_IO_PULL);
}

// SDK 在复制数据段及初始化系统之前调用；这里只访问寄存器，不读取 C 静态状态。
void SystemInit(void)
{
    early_power_gpio();
}

static void boot_key_sample(void)
{
    if (!boot_key.capture) return;
    const bool pressed = io_read_pin(PIN_KEY_POWER) == KEY_ACTIVE_LEVEL;
    const uint32_t now = bsp_sys_tick_ms();
    if (!boot_key.pending) {
        if (pressed) { boot_key.pending = true; boot_key.started_ms = now; }
        return;
    }
    const uint32_t elapsed = now - boot_key.started_ms;
    if (boot_key.released && (!pressed || elapsed > KEY_CLICK_MIN_MS)) return;
    if (elapsed >= KEY_LONG_MS - boot_key.held_ms)
        boot_key.held_ms = KEY_LONG_MS;
    else
        boot_key.held_ms += elapsed;
    boot_key.started_ms = now;
    boot_key.released = !pressed;
}

void bsp_gpio_boot_key_reset(void)
{
    SYSCFG->BKD[0] = BOOT_KEY_MAGIC |
        (io_read_pin(PIN_KEY_POWER) == KEY_ACTIVE_LEVEL ? BOOT_KEY_PENDING : 0u);
    SYSCFG->BKD[1] = 0;
}

void bsp_gpio_boot_key_save(void)
{
    io_exti_enable(PIN_KEY_POWER, false);
    boot_key_sample();
    SYSCFG->BKD[1] = boot_key.held_ms;
    SYSCFG->BKD[0] = BOOT_KEY_MAGIC | (boot_key.pending ? BOOT_KEY_PENDING : 0u) |
                    (boot_key.released ? BOOT_KEY_RELEASED : 0u);
    boot_key.capture = false;
}

bool bsp_gpio_boot_key_take(uint32_t *held_ms, bool *released)
{
    io_exti_enable(PIN_KEY_POWER, false);
    boot_key_sample();
    *held_ms = boot_key.held_ms;
    *released = boot_key.released;
    const bool pending = boot_key.pending;
    boot_key.pending = boot_key.capture = false;
    return pending;
}

// SDK 接口只接受单边沿；沿用其 EXTI/PMU 初始化，再扩展为双沿。
static void gpio_exti_both_edges(uint8_t pin)
{
    uint32_t mask = 1u << (pin & 0x0f);
    io_exti_config(pin, INT_EDGE_RISING);
    EXTI->EFTS |= mask;
    EXTI->ERTS |= mask;
}

void __real_io_init(void);

// io_init 会清掉 GPIO 输出使能；立即恢复电源保持，并在校验及 LCD 初始化期间记录按键。
void __wrap_io_init(void)
{
    __real_io_init();
    early_power_gpio();
    const uint32_t flags = SYSCFG->BKD[0], held = SYSCFG->BKD[1];
    const bool valid = (flags & ~3u) == BOOT_KEY_MAGIC && held <= KEY_LONG_MS;
    SYSCFG->BKD[0] = 0;
    boot_key.held_ms = valid ? held : 0;
    boot_key.pending = valid && (flags & BOOT_KEY_PENDING);
    boot_key.released = valid && (flags & BOOT_KEY_RELEASED);
    boot_key.started_ms = bsp_sys_tick_ms() - (boot_key.released ? KEY_CLICK_MIN_MS + 1u : 0u);
    boot_key.capture = true;
    gpio_exti_both_edges(PIN_KEY_POWER);
    io_exti_enable(PIN_KEY_POWER, true);
    boot_key_sample();
}

// 一个编码器的两个脚配成上拉输入、开双沿 EXTI，再记下当前相位。
static void encoder_io_init(uint8_t pin1, uint8_t pin2)
{
    io_cfg_input(pin1);
    io_pull_write(pin1, ENC_IO_PULL);
    gpio_exti_both_edges(pin1);
    io_exti_enable(pin1, true);
    io_cfg_input(pin2);
    io_pull_write(pin2, ENC_IO_PULL);
    gpio_exti_both_edges(pin2);
    io_exti_enable(pin2, true);
    uint8_t level1 = io_read_pin(pin1);
    uint8_t level2 = io_read_pin(pin2);
    uint8_t phase = (uint8_t)((level1 << 1) | level2);
    if (pin1 == PIN_ENC_A_1) bsp_gpio_enc_a_phase = phase;
    else bsp_gpio_enc_phase = phase;
}

// 原固件 io_cfg_input_pullup 0x18044C56：配成输入并上拉（按键脚）。
static void io_cfg_input_pullup(uint8_t pin)
{
    io_cfg_input(pin);
    io_pull_write(pin, KEY_IO_PULL);
}

// 配成输出并给上电电平。原固件 0x180453A2–0x180453C2 按电平直接调 io_clr_pin / io_set_pin（不是 io_write_pin）；
// level 是 board_config.h 的常量，编译后只剩其中一个调用。
#define IO_OUT_INIT(pin, level) do { io_cfg_output(pin); if (level) io_set_pin(pin); else io_clr_pin(pin); } while (0)

// 原固件 app_gpio_init 0x18045384。
void bsp_gpio_init(void)
{
    // 先清锁存值再使能输出，启动检查期间保持背光关闭。
    io_clr_pin(PIN_LCD_BL);
    io_cfg_output(PIN_LCD_BL);
    encoder_io_init(PIN_ENC_B_1, PIN_ENC_B_2);
    encoder_io_init(PIN_ENC_A_1, PIN_ENC_A_2);
    io_cfg_input_pullup(PIN_KEY_MODE);
    io_cfg_input_pullup(PIN_KEY_POWER);
    IO_OUT_INIT(PIN_FAN_PWM, FAN_PIN_INIT_LEVEL);
    IO_OUT_INIT(PIN_PWR_HOLD, PWR_HOLD_INIT_LEVEL);
    IO_OUT_INIT(PIN_PD_EN, PD_EN_INIT_LEVEL);
}

// 原固件 encoder_exti_disable 0x18042D70。
void bsp_gpio_enc_exti_disable(void)
{
    io_exti_enable(PIN_ENC_B_1, false);
    io_exti_enable(PIN_ENC_B_2, false);
    io_exti_enable(PIN_ENC_A_1, false);
    io_exti_enable(PIN_ENC_A_2, false);
}

void bsp_gpio_set_exti_callback(void (*cb)(uint8_t pin, uint8_t nostep_code))
{
    exti_cb = cb;
}

// 中断上下文：电源键记录启动输入，其余引脚交给编码器回调。
void io_exti_callback(uint8_t pin)
{
    if (pin == PIN_KEY_POWER) {
        boot_key_sample();
        return;
    }
    if (exti_cb) {
        exti_cb(pin, __get_IPSR() == ((uint32_t)LPWKUP_IRQn + NVIC_USER_IRQ_OFFSET) ? 0u : 2u);
    }
}

// 原固件 io_cfg_output 0x18044C6A。
void bsp_gpio_cfg_output(uint8_t pin)
{
    io_cfg_output(pin);
}

// 原固件 io_set_pin 0x180450D4。
void bsp_gpio_set(uint8_t pin)
{
    io_set_pin(pin);
}

// 原固件 io_clr_pin 0x18044C8A。
void bsp_gpio_clr(uint8_t pin)
{
    io_clr_pin(pin);
}

// 原固件 io_read_pin 0x180450B6。
uint8_t bsp_gpio_read(uint8_t pin)
{
    return io_read_pin(pin);
}
