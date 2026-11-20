// 四函数的调用边界快照，期望顺序来自 0x1803A448/0x1803F0D4/0x1803F3FC/0x1803F45C asm。
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include "app/app_power.c"
#include "app/ui/ui_screens.c"
#include "app/ui/ui_assets.c"
#include "app/app_tasks.h"

static uint32_t test_now;
static bool mode_pressed;
static unsigned mode_reads, requests, resets;
uint8_t bsp_gpio_read(uint8_t pin) { assert(pin == PIN_KEY_MODE); ++mode_reads; return !mode_pressed; }
bool bsp_boot_request_recovery(void) { ++requests; return true; }
void bsp_sys_reset(uint32_t reason) { assert(reason == FW_RESET_REQUEST); ++resets; }
uint32_t bsp_sys_tick_ms(void) { return test_now; }
light_state_t light_state;
int32_t g_save_flag, g_light_updated, g_limit_mode, g_bri_max, g_pd_in_mode, ui_title_redraw;
int32_t power_state_previous, input_unlock_count, g_pwm_init_pending;
uint32_t input_last_event_ms;
volatile int32_t power_idle_ticks;
float g_ntc_comp_coef, g_battery_estimate_pct;
uint8_t ui_force_redraw, power_charge_complete, pd_rx_frame[PD_RX_FRAME_LEN];
volatile uint32_t pd_rx_flag;
static uint8_t frame_status;
uint8_t pd_uart_status(void) { return frame_status; }

// words 的顺序只用于检查；不依赖结构体填充或 enum 的固件宽度。
enum { BOOT, TITLE, SAVE, FORCE, PD_MODE, RX, CHARGE, UPDATED, BRI, LIMIT,
       PREVIOUS, COEF, PRIVATE_ON, PRIVATE_INIT, ESTIMATE, WORDS };
typedef struct {
    light_state_t light;
    uint32_t words[WORDS];
} snapshot_t;
static struct {
    char kind;
    int a, b;
    snapshot_t state;
} calls[16];
static unsigned call_count, next_call, cases;
static snapshot_t expected;
static light_state_t stored, saved;

static uint32_t bits(float value)
{
    uint32_t word;
    memcpy(&word, &value, sizeof word);
    return word;
}

static snapshot_t snapshot(void)
{
    return (snapshot_t){light_state, {
        (uint32_t)g_boot_state, (uint32_t)ui_title_redraw, (uint32_t)g_save_flag,
        ui_force_redraw, (uint32_t)g_pd_in_mode, pd_rx_flag, (uint32_t)ui_charge_redraw,
        (uint32_t)g_light_updated, (uint32_t)g_bri_max, (uint32_t)g_limit_mode,
        (uint32_t)power_state_previous, bits(g_ntc_comp_coef), power_state_119c,
        power_state_1490, bits(g_battery_estimate_pct)}};
}

static void record(char kind, int a, int b)
{
    assert(call_count < sizeof calls / sizeof calls[0]);
    calls[call_count].kind = kind;
    calls[call_count].a = a;
    calls[call_count].b = b;
    calls[call_count++].state = snapshot();
}

int light_param_load(void)
{
    record('L', 0, 0);
    light_state = stored;
    return -7; // 原函数忽略加载返回值，不中止解锁。
}
int light_param_save(void)
{
    record('V', 0, 0);
    saved = light_state;
    return -9; // 原函数忽略保存返回值，仍关灯/拉低 GPIO。
}
int light_param_get(int id)
{
    record('G', id, 0);
    assert(id == 2);
    return (uint16_t)light_state.mode;
}
void light_param_set(int id, int value)
{
    record('S', id, value);
    assert(id == 2);
    light_state.mode = (int16_t)value;
}
void bsp_gpio_set(uint8_t pin) { record('+', pin, 0); }
void bsp_gpio_clr(uint8_t pin) { record('-', pin, 0); }
void lcd_clear_all(void) { record('C', 0, 0); }
void led_pwm_all_off(void) { record('P', 0, 0); }
void pwm_channel_write(int ch, int counts) { record('F', ch, counts); }
void bsp_sys_delay_ms(int32_t ms) { record('D', ms, 0); }
void lcd_draw_bitmap(uint8_t x, uint8_t y, uint16_t w, uint16_t h,
                     uint16_t fg, uint16_t bg, const uint8_t *data)
{
    // 真正复用 P9，原 0x1803F10A–0x1803F11E 的绘图片段，坐标使用可见区域；不是另写解锁状态机。
    assert(x == 35 && y == 11 && w == 64 && h == 64);
    assert(fg == 0xFFFF && bg == 0 && data == ui_bmp_unlock);
    record('U', 0, 0);
}
void lcd_show_string(uint16_t x, uint16_t y, const char *s, uint8_t size,
                     uint16_t fg, uint16_t bg)
{
    (void)x; (void)y; (void)s; (void)size; (void)fg; (void)bg;
    assert(0 && "开关机不得绘制充电/OTA 页面");
}

static void begin(void)
{
    call_count = next_call = 0;
    expected = snapshot(); // 只取调用前的输入，不用被测函数输出生成期望值。
}

static void expect(char kind, int a, int b)
{
    assert(next_call < call_count);
    assert(calls[next_call].kind == kind && calls[next_call].a == a && calls[next_call].b == b);
    assert(memcmp(&calls[next_call].state.light, &expected.light, sizeof light_state) == 0);
    assert(memcmp(calls[next_call].state.words, expected.words, sizeof expected.words) == 0);
    ++next_call;
}

static void done(void)
{
    expect('E', 0, 0);
    assert(next_call == call_count);
    assert((input_unlock_count == 31 || input_unlock_count == 0) && input_last_event_ms == UINT32_C(0xFEDCBA98));
    assert(power_idle_ticks == 32 && g_pwm_init_pending == 33 && power_charge_complete == 34);
    ++cases;
}

static void reset(void)
{
    memset(&light_state, 0xA5, sizeof light_state);
    light_state.mode = 0x83;
    light_state.power_on = 9;
    light_state.batt_estimate = 12.5f;
    light_state.set_state_a = -8;
    light_state.set_state_b = -9;
    stored = light_state;
    stored.mode = 0x85;
    stored.power_on = 0; // 加载覆盖整个记录；app_power_on 不替调用者置开机标志。
    stored.set_state_a = 3;
    stored.set_state_b = INT32_C(0x12345678);
    memset(&saved, 0xDA, sizeof saved);
    memset(pd_rx_frame, 0, sizeof pd_rx_frame);
    frame_status = 0xE7;
    g_boot_state = 7; ui_title_redraw = 11; g_save_flag = 12; ui_force_redraw = 13;
    g_pd_in_mode = 14; pd_rx_flag = 15; ui_charge_redraw = 16; g_light_updated = 17;
    g_bri_max = 18; g_limit_mode = 19; power_state_previous = 20;
    g_ntc_comp_coef = 0.1f; power_state_119c = 21; power_state_1490 = 22;
    g_battery_estimate_pct = 67.25f;
    input_unlock_count = 31; input_last_event_ms = UINT32_C(0xFEDCBA98);
    power_idle_ticks = 32; g_pwm_init_pending = 33; power_charge_complete = 34;
}

static void check_init(void)
{
    begin();
    app_state_init();
    record('E', 0, 0);
    expect('L', 0, 0);
    expected.light = stored;
    // 0x1803A450–0x1803A45C：背光清零时，后四个状态仍是旧值。
    expected.words[TITLE] = 0; expected.words[SAVE] = 2;
    expected.words[FORCE] = 1; expected.words[PD_MODE] = 1;
    expect('-', 0x0A, 0);
    expected.words[RX] = 1; expected.words[CHARGE] = 1;
    expected.words[PRIVATE_INIT] = 0; expected.words[UPDATED] = 1;
    done();
}

static void check_on(void)
{
    begin();
    app_power_on();
    assert(input_unlock_count == 0);
    record('E', 0, 0);
    expect('L', 0, 0); // 0x1803F0D6：必须先加载，连重画标志都尚未写。
    expected.light = stored;
    expected.words[COEF] = bits(NTC_COMP_COEF_INITIAL);
    expected.words[CHARGE] = 1; expected.words[BRI] = 100;
    expect('G', 2, 0);
    if ((uint16_t)stored.mode == LIGHT_MODE_SET || (uint16_t)stored.mode == LIGHT_MODE_INF) {
        expect('S', 2, 0x81);
        expected.light.mode = 0x81;
    }
    expected.light.set_state_a = expected.light.set_state_b = 0;
    expect('C', 0, 0);
    expect('U', 0, 0);
    expect('+', 0x0A, 0);
    // 0x1803F126–0x1803F132：只有图标完成后才写这一组状态。
    expected.words[PREVIOUS] = UINT32_MAX; expected.words[RX] = 1;
    expected.words[LIMIT] = 0; expected.words[TITLE] = 1;
    expected.words[PRIVATE_ON] = 0; expected.words[PD_MODE] = 1;
    done();
}

static void check_off(void)
{
    begin();
    app_power_off();
    record('E', 0, 0);
    // 0x1803F406–0x1803F40A：关机标志和估计先入记录，补偿/静音尚未改。
    expected.light.power_on = 0;
    memcpy(&expected.light.batt_estimate, &expected.words[ESTIMATE], sizeof(float));
    expect('V', 0, 0);
    assert(memcmp(&saved, &expected.light, sizeof saved) == 0);
    expected.words[COEF] = 0; expected.words[LIMIT] = 1;
    expect('C', 0, 0);
    expect('F', 9, 0);
    expected.words[RX] = 1; // 0x1803F422：先 pd_rx_flag，再背光。
    expect('-', 0x0A, 0);
    if (frame_status < 0x11)
        expect('-', 0x1A, 0);
    expected.words[CHARGE] = 1; expected.words[PREVIOUS] = UINT32_MAX;
    done();
}

static void check_shutdown(void)
{
    light_state_t untouched_save = saved;
    begin();
    app_shutdown();
    record('E', 0, 0);
    expect('C', 0, 0); // 0x1803F45E：清屏时还未清 power_on 或补偿。
    expected.light.power_on = 0;
    expected.words[COEF] = 0; expected.words[LIMIT] = 1;
    expect('-', 0x18, 0);
    expect('F', 9, 0);
    expect('-', 0x0A, 0); // shutdown 的 pd_rx_flag 写入晚于背光，不能与 power_off 合并。
    expected.words[RX] = 1;
    expect('-', 0x1A, 0); // 不论 status，均拉低 PB10；无参数保存。
    expected.words[CHARGE] = 1; expected.words[PREVIOUS] = UINT32_MAX;
    expected.words[BOOT] = 0;
    done();
    assert(memcmp(&saved, &untouched_save, sizeof saved) == 0);
}

int main(void)
{
    mode_pressed = true;
    app_power_on();
    assert(mode_reads == 1 && requests == 1 && resets == 1 && call_count == 0);
    mode_pressed = false;
    assert(g_boot_state == 0 && power_state_119c == 0 && power_state_1490 == 0);
    reset();
    check_init();
    check_init(); // 再入仍不清输入计时、累计、light_state 或 boot_state。

    const uint16_t modes[] = {0x81, 0x82, 0x83, 0x84, 0x85, 0x86, 0x185, 0xFF85, 0xFFFF};
    const int32_t states[] = {0, 2, 3, 4, 0x103, -1, INT32_MIN};
    for (unsigned m = 0; m < sizeof modes / sizeof modes[0]; ++m) {
        for (unsigned s = 0; s < sizeof states / sizeof states[0]; ++s) {
            reset();
            stored.mode = (int16_t)modes[m];
            stored.set_state_a = states[s];
            stored.power_on = (int32_t)(s % 3);
            check_on();
        }
    }

    // 全部 uint8 状态，特别是 0x10/0x11；复制普通值、负零和 NaN 的完整 32 位。
    const uint32_t estimates[] = {0x42868000, 0x80000000, 0x7FC12345, 0x7FA01234};
    for (unsigned status = 0; status <= UINT8_MAX; ++status) {
        reset();
        frame_status = (uint8_t)status;
        memcpy(&g_battery_estimate_pct, &estimates[status % 4], sizeof(float));
        check_off();
    }
    check_off(); // 已关机也保存，且不等待有效 PD 帧。
    check_on();
    check_init();
    assert(g_ntc_comp_coef == NTC_COMP_COEF_INITIAL); // B11：软开机及状态初始化都不恢复补偿。

    const uint8_t statuses[] = {0, 0x10, 0x11, 0xFF};
    for (unsigned s = 0; s < sizeof statuses / sizeof statuses[0]; ++s) {
        reset();
        frame_status = statuses[s];
        check_shutdown();
        check_on();
        assert(g_ntc_comp_coef == NTC_COMP_COEF_INITIAL);
    }
    printf("app_power_check: %u cases, call/state order and B11 passed\n", cases);
    test_now = UINT32_MAX - 1000;
    unlock_started_ms = test_now;
    g_boot_state = 1;
    test_now += 4999;
    app_boot_poll(); assert(g_boot_state == 1);
    call_count = 0;
    test_now++;
    app_boot_poll(); assert(g_boot_state == 0 && input_unlock_count == 0);
    return 0;
}
