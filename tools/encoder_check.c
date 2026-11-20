#include <assert.h>
#include <stdio.h>
#include "drivers/encoder/encoder.c"
#include "encoder_irq_capture.inc"
uint8_t bsp_gpio_enc_a_phase, bsp_gpio_enc_phase;
uint32_t bsp_sys_enter_critical(void) { return 0; }
void bsp_sys_exit_critical(uint32_t state) { (void)state; }
static uint8_t phase;
static int total, enabled = 1;
static unsigned event_count;
uint8_t bsp_gpio_read(uint8_t pin)
{ return pin == PIN_ENC_A_1 || pin == PIN_ENC_B_1 ? phase >> 1 : phase & 1; }
void bsp_gpio_set_exti_callback(void (*cb)(uint8_t, uint8_t)) { assert(cb == encoder_io_callback); }
static bool allow(void) { return enabled; }
static bool unlock(void) { return false; }
static void cursor(uint8_t id) { (void)id; assert(0); }
static void event(uint8_t id, uint8_t code)
{ assert(id == EVT_ID_ENC_A || id == EVT_ID_ENC_B); total += code == ENC_EVT_INC ? 1 : -1; ++event_count; }

static void check_coalesced_edges(void)
{
    // SWD 中断入口记录：A 215032–215303 ms，B 216543–216709 ms。
    static const struct { uint8_t pin, phase; } captured_a[] = {
        {12,1}, {6,3}, {6,0}, {12,0},
        {12,1}, {6,3}, {6,0}, {12,0},
        {12,1}, {6,3}, {6,0}, {12,0},
    }, captured_b[] = {
        {7,0}, {9,0}, {7,1}, {9,3},
        {7,0}, {9,0}, {7,1}, {9,3},
        {7,0}, {9,0}, {7,1}, {9,3},
    };
    for (unsigned enc = 0; enc < 2; ++enc) {
        total = 0; enabled = 1; accumulated[enc] = 0; coalesced_pin[enc] = 0;
        uint8_t *previous = enc ? &bsp_gpio_enc_phase : &bsp_gpio_enc_a_phase;
        *previous = enc ? 3 : 0;
        for (unsigned i = 0; i < 12; ++i) {
            phase = enc ? captured_b[i].phase : captured_a[i].phase;
            encoder_io_callback(enc ? captured_b[i].pin : captured_a[i].pin, 2);
        }
        assert(total == 6 && accumulated[enc] == 0);

        // 实测反向：00→11 两个脚同次置位，随后 11→01→00。
        *previous = 0;
        for (unsigned turn = 0; turn < 3; ++turn) {
            const uint8_t reverse[] = {3,3,1,0};
            for (unsigned i = 0; i < 4; ++i) {
                phase = reverse[i];
                encoder_io_callback(i == 1 ? (enc ? PIN_ENC_B_2 : PIN_ENC_A_2) :
                                             (enc ? PIN_ENC_B_1 : PIN_ENC_A_1), 2);
            }
        }
        assert(total == 0 && accumulated[enc] == 0);
        for (unsigned bounce = 0; bounce < 100; ++bounce) {
            phase = 3; encoder_io_callback(enc ? 9 : 6, 2);
            phase = 0; encoder_io_callback(enc ? 7 : 12, 2);
        }
        assert(total == 0 && accumulated[enc] == 0);

        const uint8_t observed_cycle[] = {0,1,3};
        for (unsigned initial = 0; initial < 3; ++initial)
            for (unsigned reverse = 0; reverse < 2; ++reverse) {
                total = accumulated[enc] = coalesced_pin[enc] = 0;
                *previous = observed_cycle[initial];
                for (int turn = 0; turn < 100; ++turn) {
                    for (unsigned edge = 1; edge <= 3; ++edge) {
                        phase = observed_cycle[(initial + (reverse ? 3 - edge : edge)) % 3];
                        encoder_io_callback(enc ? 9 : 6, 2);
                        encoder_io_callback(enc ? 7 : 12, 2); // 同时挂起的另一路 IRQ 不得重复计数。
                    }
                    assert(total == (reverse ? -2 : 2) * (turn + 1));
                }
            }
    }
}

static void check_captured_rotation(void)
{
    bsp_gpio_enc_a_phase = 0;
    bsp_gpio_enc_phase = 3;
    accumulated[0] = accumulated[1] = 0;
    coalesced_pin[0] = coalesced_pin[1] = 0;
    total = 0; event_count = 0;
    for (unsigned i = 0; i < sizeof encoder_irq_capture / sizeof encoder_irq_capture[0]; ++i) {
        phase = encoder_irq_capture[i].phase;
        encoder_io_callback(encoder_irq_capture[i].pin, 2);
    }
    assert(event_count == 232 && total == 6);
}
int main(void)
{
    phase = 2;
    encoder_reset();
    assert(bsp_gpio_enc_a_phase == 2 && bsp_gpio_enc_phase == 2);
    assert(accumulated[0] == 0 && accumulated[1] == 0);
    bsp_gpio_enc_a_phase = bsp_gpio_enc_phase = 0;
    encoder_hooks_t hooks = {allow, cursor, unlock, event}; encoder_init(&hooks);
    for (unsigned enc = 0; enc < 2; ++enc) {
        uint8_t pin = enc ? PIN_ENC_B_1 : PIN_ENC_A_1;
        uint8_t phases[] = {1, 3, 2, 0};
        total = 0;
        for (unsigned n = 0; n < 1000; ++n) {
            for (unsigned j = 0; j < 4; ++j) {
                phase = phases[j]; encoder_io_callback(pin, 255);
                assert(total == (int)(n * 2 + (j + 1) / 2));
            }
        }
        assert(total == 2000 && encoder_mult_a == 1 && encoder_mult_b == 1);
        for (unsigned n = 0; n < 1000; ++n) {
            phase = 1; encoder_io_callback(pin, 255); phase = 0; encoder_io_callback(pin, 255);
        }
        assert(total == 2000); // 往返抖动不能生成额外步进。
        enabled = 0; phase = 3; encoder_io_callback(pin, 255); enabled = 1;
        phase = 0; encoder_io_callback(pin, 255); assert(total == 2000);
    }
    check_coalesced_edges();
    check_captured_rotation();
    puts("encoder_check: individual detents, captured coalesced edges, reverse and bounce passed");
}
