// 编码器 EXTI：每两次相位变化为一格，兼容本板 10 相位的合并边沿。
#include "drivers/encoder/encoder.h"
#include "bsp/bsp_gpio.h"
#include "bsp/bsp_sys.h"
#include "config/board_config.h"
#include "config/app_config.h"

// @0x18055718[16]：两个 2 位相位作行、列，下标范围各为 0…3。
static const int8_t encoder_tbl[4][4] = {
    { 0, 1, -1, 0 },
    { -1, 0, 0, 1 },
    { 1, 0, 0, -1 },
    { 0, -1, 1, 0 }
};

volatile uint8_t encoder_mult_a = 1;   // RAM 0x145A（.data）
volatile uint8_t encoder_mult_b = 1;   // RAM 0x1459（.data）
static const encoder_hooks_t *encoder_hooks;
static int8_t accumulated[2];
static uint8_t coalesced_pin[2];

void encoder_reset(void)
{
    uint32_t state = bsp_sys_enter_critical();
    accumulated[0] = accumulated[1] = 0;
    coalesced_pin[0] = coalesced_pin[1] = 0;
    bsp_gpio_enc_a_phase = (uint8_t)((bsp_gpio_read(PIN_ENC_A_1) << 1) |
                                     bsp_gpio_read(PIN_ENC_A_2));
    bsp_gpio_enc_phase = (uint8_t)((bsp_gpio_read(PIN_ENC_B_1) << 1) |
                                   bsp_gpio_read(PIN_ENC_B_2));
    bsp_sys_exit_critical(state);
}

void encoder_io_callback(uint8_t pin, uint8_t nostep_code)
{
    (void)nostep_code;
    if (!encoder_hooks) return;
    bool is_a = pin == PIN_ENC_A_1 || pin == PIN_ENC_A_2;
    if (!is_a && pin != PIN_ENC_B_1 && pin != PIN_ENC_B_2) return;
    uint8_t phase = (uint8_t)((bsp_gpio_read(is_a ? PIN_ENC_A_1 : PIN_ENC_B_1) << 1) |
                              bsp_gpio_read(is_a ? PIN_ENC_A_2 : PIN_ENC_B_2));
    uint8_t *previous = is_a ? &bsp_gpio_enc_a_phase : &bsp_gpio_enc_phase;
    uint8_t old_phase = *previous;
    unsigned index = is_a ? 0 : 1;
    *previous = phase;
    if (!encoder_hooks->enabled()) {
        accumulated[index] = 0;
        coalesced_pin[index] = 0;
        return;
    }
    int8_t delta = encoder_tbl[old_phase][phase];
    if (coalesced_pin[index]) {
        int8_t merged = old_phase == 0 ? 2 : -2;
        // 用另一路 IRQ 或同向后续边沿确认合并跳变，单路往返不计步。
        if (phase == old_phase && pin == coalesced_pin[index]) return;
        if (phase == old_phase || delta * merged > 0)
            delta += merged;
        coalesced_pin[index] = 0;
    }
    if ((old_phase ^ phase) == 3) {
        if (old_phase == 0 || old_phase == 3)
            coalesced_pin[index] = pin;
        else
            accumulated[index] = 0;
        return;
    }
    accumulated[index] += delta;
    while (accumulated[index] >= 2 || accumulated[index] <= -2) {
        bool inc = accumulated[index] > 0;
        accumulated[index] += inc ? -2 : 2;
        if (encoder_hooks->unlock()) { accumulated[index] = 0; return; }
        encoder_mult_a = encoder_mult_b = 1;
        encoder_hooks->event(is_a ? EVT_ID_ENC_A : EVT_ID_ENC_B, inc ? ENC_EVT_INC : ENC_EVT_DEC);
    }
}

// 原固件 0x18042E44 → 0x18044D40：EXTI 入栈上下文的未赋值事件字节为 2。
// 原固件 0x18044D40 的函数体由 BSP 的 EXTI 回调转发；注册不重置解码状态。
void encoder_init(const encoder_hooks_t *hooks)
{
    encoder_hooks = hooks;
    bsp_gpio_set_exti_callback(encoder_io_callback);
}
