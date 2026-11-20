// 真实输入、BLE、开关机和任务调度的联合检查，硬件和 RTOS 边界用替身。
#include <assert.h>
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define INC_FREERTOS_H
#define INC_TASK_H
#define QUEUE_H
#define pdTRUE 1
#define queueSEND_TO_BACK 0
#define portTICK_PERIOD_MS 10U
typedef int32_t BaseType_t;
typedef uint32_t UBaseType_t, TickType_t;
struct QueueDefinition;
typedef struct QueueDefinition *QueueHandle_t;
typedef struct tskTaskControlBlock *TaskHandle_t;
QueueHandle_t xQueueCreate(UBaseType_t, UBaseType_t);
BaseType_t xQueueReceive(QueueHandle_t, void *, TickType_t);
BaseType_t xQueueGenericSendFromISR(QueueHandle_t, const void *, BaseType_t *, BaseType_t);
static BaseType_t send_back(QueueHandle_t, const void *, TickType_t);
#define xQueueSendToBack(q,p,t) send_back(q,p,t)
void vTaskDelay(TickType_t);
void vTaskSuspendAll(void);
int xTaskResumeAll(void);
TickType_t xTaskGetTickCountFromISR(void);
#include "app/app_tasks.c"
#include "app/app_event.c"
#include "app/light/light_param.c"
#include "app/light/thermal.c"
#include "app/input_helpers.c"
#include "app/input.c"
#include "app/app_power.c"
#include "app/ble_cmd.c"
#include "ble/ble_proto.c"
#include "app/ui/ui_assets.c"
#include "drivers/encoder/encoder.c"
#include "drivers/key/key.c"
int32_t g_light_updated, g_pwm_init_pending, g_pd_in_mode, power_state_previous, ui_title_redraw, ui_charge_redraw;
uint8_t ui_force_redraw, power_charge_complete, pd_external_present, pd_rx_frame[PD_RX_FRAME_LEN], ble_battery_percent;
volatile uint8_t ble_enabled = 1;
uint8_t bsp_gpio_enc_a_phase, bsp_gpio_enc_phase;
volatile uint32_t pd_rx_flag;
float g_ntc_comp_coef, g_power_frac_w, g_battery_estimate_pct;
uint16_t bsp_adc_buf[ADC_NBR_CONV];
void (*ble_rx_cb)(const uint8_t *, uint8_t);
struct QueueDefinition { app_event_t items[20]; unsigned count; } queue;
static jmp_buf stop;
static unsigned saves, loads, updates, refreshes, scheduler_depth, queue_failure, gpio_inits, faults, replies, off_calls;
static unsigned fan_refreshes;
static unsigned tick_callbacks;
static unsigned battery_previews;
static int save_error;
static bool startup_key_pending, startup_key_released;
static uint32_t startup_key_held;
static uint32_t (*tick_source)(void);
static uint32_t now;
static uint8_t measured_temp;
static light_state_t stored;
static uint32_t gpio_inputs = UINT32_MAX, gpio_outputs;
static void (*encoder_irq)(uint8_t, uint8_t);
void power_diag_report(void) {}
power_display_t power_mgr_show_battery(void)
{ ++battery_previews; return (power_display_t){.percent = -1, .bars = -1}; }
void ui_power_refresh(power_display_t display) { assert(display.percent == -1 && display.bars == -1); }
uint32_t bsp_sys_tick_ms(void) { return now; }
static uint8_t frame_status;
uint8_t pd_uart_status(void) { return frame_status; }
TickType_t xTaskGetTickCountFromISR(void) { return now / portTICK_PERIOD_MS; }
void bsp_sys_set_tick_callback(uint32_t (*callback)(void))
{ assert(callback); tick_source = callback; ++tick_callbacks; }
uint32_t bsp_sys_enter_critical(void) { return 0; }
void bsp_sys_exit_critical(uint32_t state) { (void)state; }
uint32_t bsp_sys_tick_elapsed_ms(uint32_t start) { return now - start; }
void ls_assert(const char *e, const char *f, int l) { (void)e; (void)f; (void)l; ++faults; longjmp(stop, 1); }
QueueHandle_t xQueueCreate(UBaseType_t count, UBaseType_t size)
{ assert(count == 20 && size == sizeof(app_event_t)); return queue_failure ? NULL : &queue; }
BaseType_t xQueueReceive(QueueHandle_t q, void *item, TickType_t wait)
{ (void)wait; assert(q == &queue); if (!q->count) return 0; memcpy(item, q->items[0], sizeof(app_event_t)); --q->count; memmove(q->items, q->items + 1, q->count * sizeof(app_event_t)); return 1; }
static BaseType_t send_back(QueueHandle_t q, const void *item, TickType_t wait)
{ assert(q == &queue && !wait); if (q->count == 20) return 0; memcpy(q->items[q->count++], item, sizeof(app_event_t)); return 1; }
BaseType_t xQueueGenericSendFromISR(QueueHandle_t q, const void *p, BaseType_t *wake, BaseType_t pos)
{ (void)wake; assert(!pos); return send_back(q, p, 0); }
void vTaskDelay(TickType_t ticks) { assert(ticks); longjmp(stop, 1); }
void vTaskSuspendAll(void) { ++scheduler_depth; }
int xTaskResumeAll(void) { assert(scheduler_depth); --scheduler_depth; return 1; }
void bsp_gpio_init(void) { ++gpio_inits; }
bool bsp_gpio_boot_key_take(uint32_t *held, bool *released)
{
    assert(ui_queue && gpio_inits);
    if (!startup_key_pending) return false;
    startup_key_pending = false;
    *held = startup_key_held;
    *released = startup_key_released;
    return true;
}
void bsp_gpio_set(uint8_t pin) { gpio_outputs |= UINT32_C(1) << pin; }
void bsp_gpio_clr(uint8_t pin) { gpio_outputs &= ~(UINT32_C(1) << pin); }
void bsp_pwm_pins_low(void) {}
void bsp_adc_init(void) {}
bool bsp_adc_ready(void) { return false; }
uint8_t bsp_adc_start(void) { return 0; }
void ntc_ring_push(const uint16_t *s) { (void)s; }
uint16_t ntc_raw_get(void) { return 2000; }
uint8_t ntc_temp_lookup(int32_t raw, uint8_t prev) { (void)raw; (void)prev; return measured_temp; }
void bsp_timer_set_callback(void (*cb)(void)) { assert(cb); }
void bsp_sys_wdt_feed(void) {}
void bsp_gpio_set_exti_callback(void (*cb)(uint8_t, uint8_t)) { encoder_irq = cb; }
uint8_t bsp_gpio_read(uint8_t pin) { return (uint8_t)((gpio_inputs >> pin) & 1u); }
void lcd_init(void) {}
void lcd_clear_all(void) {}
void lcd_clear_body(void) {}
void ui_show_unlock(void) {}
void ui_show_temperature(uint8_t t) { (void)t; }
void led_pwm_all_off(void) { ++off_calls; }
void pwm_channel_write(int ch, int counts)
{ assert(ch == 9 && counts == 0 && light_state.power_on == 0); ++fan_refreshes; }
void lcd_fill(uint16_t x1,uint16_t y1,uint16_t x2,uint16_t y2,uint16_t c)
{ (void)x1; (void)y1; (void)x2; (void)y2; (void)c; }
void lcd_show_string(uint16_t x,uint16_t y,const char *s,uint8_t size,uint16_t fg,uint16_t bg)
{ (void)x; (void)y; (void)s; (void)size; (void)fg; (void)bg; }
void lcd_draw_bitmap(uint8_t x,uint8_t y,uint16_t w,uint16_t h,uint16_t fg,uint16_t bg,const uint8_t *d)
{ (void)x; (void)y; (void)w; (void)h; (void)fg; (void)bg; (void)d; }
void ui_refresh(const light_state_t *state)
{
    assert(state == &light_state);
    if (state->power_on == 1 && g_boot_state == 0) assert(updates > refreshes);
    ++refreshes;
}
int light_update(const light_state_t *state) { assert(state == &light_state && scheduler_depth == 1); ++updates; return 1; }
int light_param_save(void) { assert(!scheduler_depth); ++saves; return save_error; }
int light_param_load(void) { ++loads; int on = light_state.power_on; light_state = stored; light_state.power_on = on; return 0; }
void ble_tx_enqueue(const uint8_t *data,uint16_t len) { assert(data && len); ++replies; }

static void encoder_phase(unsigned encoder, uint8_t phase)
{
    uint8_t first = encoder ? PIN_ENC_B_1 : PIN_ENC_A_1;
    uint8_t second = encoder ? PIN_ENC_B_2 : PIN_ENC_A_2;
    uint8_t previous = (uint8_t)((bsp_gpio_read(first) << 1) | bsp_gpio_read(second));
    gpio_inputs &= ~((1u << first) | (1u << second));
    gpio_inputs |= ((uint32_t)(phase >> 1) << first) | ((uint32_t)(phase & 1u) << second);
    encoder_irq((previous ^ phase) & 2u ? first : second, ENC_EVT_NOSTEP);
    if ((previous ^ phase) == 3u && (phase == 0 || phase == 3))
        encoder_irq(second, ENC_EVT_NOSTEP);
}

static void check_rotary_boot(void)
{
    static const uint8_t phases[] = {0, 1, 3, 2};
    app_event_t item;
    for (unsigned coalesced = 0; coalesced < 2; ++coalesced)
    for (unsigned encoder = 0; encoder < 2; ++encoder)
        for (unsigned held = 0; held < 2; ++held)
            for (unsigned initial = 0; initial < 4; ++initial)
                for (unsigned reverse = 0; reverse < 2; ++reverse) {
                    ui_queue = &queue;
                    queue.count = 0;
                    light_state.power_on = input_power_long_held = g_boot_state = 0;
                    now = 1000;
                    gpio_inputs |= UINT32_C(1) << PIN_KEY_MODE;
                    app_event_key_callback(EVT_ID_KEY_POWER, KEY_EVT_LONG);
                    if (!held)
                        app_event_key_callback(EVT_ID_KEY_POWER, KEY_EVT_LONG_UP);
                    assert(xQueueReceive(ui_queue, item, 0));
                    key_event_handle(item);
                    assert(g_boot_state == 1 && light_state.power_on == 1);
                    if (!held) {
                        assert(xQueueReceive(ui_queue, item, 0));
                        key_event_handle(item);
                        assert(input_power_long_held == 0);
                    } else {
                        app_event_key_callback(EVT_ID_KEY_POWER, KEY_EVT_LONG_UP);
                        assert(xQueueReceive(ui_queue, item, 0));
                        key_event_handle(item);
                        assert(input_power_long_held == 0);
                    }
                    gpio_inputs |= (UINT32_C(1) << PIN_KEY_POWER) | (UINT32_C(1) << PIN_KEY_MODE);
                    now += KEY_ENCODER_GUARD_MS;
                    uint8_t first = encoder ? PIN_ENC_B_1 : PIN_ENC_A_1;
                    uint8_t second = encoder ? PIN_ENC_B_2 : PIN_ENC_A_2;
                    uint8_t phase = phases[initial];
                    gpio_inputs = ((uint32_t)(phase >> 1) << first) |
                                  ((uint32_t)(phase & 1u) << second) |
                                  (UINT32_C(1) << PIN_KEY_POWER) | (UINT32_C(1) << PIN_KEY_MODE);
                    if (encoder) bsp_gpio_enc_phase = phase;
                    else bsp_gpio_enc_a_phase = phase;
                    accumulated[encoder] = 0;
                    coalesced_pin[encoder] = 0;
                    // 接点往返抖动和跨相跳变不能代替一次有效旋转。
                    for (unsigned bounce = 0; bounce < 8; ++bounce) {
                        encoder_phase(encoder, phases[(initial + 1) % 4]);
                        encoder_phase(encoder, phase);
                    }
                    if (phase == 1 || phase == 2) {
                        encoder_phase(encoder, phase ^ 3u);
                        encoder_phase(encoder, phase);
                    }
                    assert(g_boot_state == 1 && queue.count == 0 && input_unlock_count == 0);
                    // 解锁需累计 BOOT_UNLOCK_ROTATIONS 格有效旋转（每格两次相位变化）；
                    // 未凑满的格由解锁钩子就地消费，不得入队或改动参数。
                    for (unsigned edge = 1; edge <= 8 * BOOT_UNLOCK_ROTATIONS && g_boot_state == 1; ++edge) {
                        unsigned step = edge % 4;
                        uint8_t next = phases[(initial + (reverse ? (4 - step) % 4 : step)) % 4];
                        if (coalesced && phase != 2 && next == 2) continue;
                        encoder_phase(encoder, next);
                    }
                    assert(g_boot_state == 2 && queue.count == 0 && input_unlock_count == 0);
                    assert(light_state.brightness == stored.brightness);
                    now += BOOT_UNLOCK_TIMEOUT_MS;
                    app_boot_poll();
                    assert(light_state.power_on == 1 && g_boot_state == 2);
                    gpio_inputs &= ~(UINT32_C(1) << PIN_KEY_POWER);
                    app_event_key_callback(EVT_ID_KEY_POWER, KEY_EVT_LONG);
                    assert(xQueueReceive(ui_queue, item, 0));
                    key_event_handle(item);
                    assert(light_state.power_on == 0 && g_boot_state == 0);
                }
}

static unsigned recovery_requests;
static unsigned recovery_resets;
static unsigned recovery_jumps;
static bool recovery_request_ok = true;
bool bsp_boot_request_recovery(void) { assert(!scheduler_depth); ++recovery_requests; return recovery_request_ok; }
void bsp_sys_reset(uint32_t reset)
{ assert(reset == FW_RESET_REQUEST && !scheduler_depth); ++recovery_resets; longjmp(stop, 1); }
bool bsp_boot_jump_recovery(void)
{ assert(!scheduler_depth); ++recovery_jumps; return true; }
static void check_recovery_request(void)
{
    ui_queue = &queue; queue.count = 0;
    light_state.power_on = input_power_long_held = g_boot_state = 0;
    gpio_inputs = 0;
    app_event_key_callback(EVT_ID_KEY_POWER, KEY_EVT_LONG);
    unsigned before = recovery_requests;
    if (!setjmp(stop)) ui_task(NULL);
    assert(recovery_requests == before + 1 && !queue.count);
}

static void check_ble_recovery_request(void)
{
    for (unsigned on = 0; on < 2; ++on)
        for (unsigned boot = 0; boot < 2; ++boot)
            for (unsigned success = 0; success < 2; ++success) {
                queue.count = 0;
                updates = refreshes = 0;
                light_state.power_on = (uint8_t)on;
                stored = light_state;
                g_boot_state = (int32_t)boot;
                recovery_request_ok = success != 0;
                unsigned before = recovery_requests, resets_before = recovery_resets;
                unsigned jumps_before = recovery_jumps, saved_before = saves;
                static const uint8_t command[] = {0xfa, 0x2d, 0x2d, 0x8a};
                ble_rx_cb(command, sizeof command);
                if (!setjmp(stop)) ui_task(NULL);
                assert(!queue.count && recovery_requests == before + 1);
                assert(recovery_resets == resets_before && recovery_jumps == jumps_before + success &&
                       saves == saved_before + 1);
                assert(!g_save_flag && !scheduler_depth);
            }
    recovery_request_ok = true;
    puts("app_flow_check: BLE Recovery entry works during startup/on/off and requests outside scheduler suspension");
}

// 回归：原厂 0x1803C078 在「无外部输入 + 长期低功率」后自动把 USB-C 切回
// 输入/充电模式。删掉这句后，用户切到 OUT 再插充电器，pd_task 每轮喂的仍是
// 输出帧 0x19，电源板对外放电而不充电（显示充电但 0W / 实际并未充电）。
static void check_bstim_input_mode_reset(void)
{
    frame_status = 0;
    g_power_frac_w = 0.0f;                       // 低功率：idle 计数累加
    power_idle_ticks = 0;
    g_pd_in_mode = 0;                            // 用户曾切到 OUT
    for (unsigned i = 0; i <= POWER_IDLE_INPUT_RESET_TICKS; ++i)
        app_bstim_period_elapsed();
    assert(g_pd_in_mode == 1 && power_idle_ticks == 0);

    // 有外部输入时不复位，保留用户主动选择的 OUT。
    frame_status = 0x11;
    pd_rx_frame[1] = 0; // 未收完的新帧不能覆盖已发布状态。
    g_pd_in_mode = 0;
    power_idle_ticks = POWER_IDLE_INPUT_RESET_TICKS + 1;
    app_bstim_period_elapsed();
    assert(g_pd_in_mode == 0 && power_idle_ticks == POWER_IDLE_INPUT_RESET_TICKS + 2);

    // 高功率时 idle 直接清零，同样不复位。
    g_power_frac_w = 20.0f;
    g_pd_in_mode = 0;
    power_idle_ticks = POWER_IDLE_INPUT_RESET_TICKS + 1;
    app_bstim_period_elapsed();
    assert(g_pd_in_mode == 0 && power_idle_ticks == 0);
    g_power_frac_w = 0.0f;
}

static void check_startup_key_restore(void)
{
    for (unsigned test = 0; test < 4; ++test) {
        ui_queue = &queue; queue.count = 0;
        power_key = mode_key = (key_state_t){0};
        light_state.power_on = input_power_long_held = g_boot_state = 0;
        startup_key_pending = true;
        startup_key_released = test < 2;
        startup_key_held = test == 0 ? 80u : test == 3 ? 1000u : KEY_LONG_MS;
        gpio_inputs = UINT32_MAX;
        gpio_outputs = 0;
        if (!startup_key_released) gpio_inputs &= ~(UINT32_C(1) << PIN_KEY_POWER);
        now = 10000u * (test + 1);
        unsigned previews = battery_previews;
        if (!setjmp(stop)) ui_task(NULL);
        assert(!startup_key_pending && !queue.count);
        assert(gpio_outputs & (UINT32_C(1) << PIN_PWR_HOLD));
        if (test == 0) {
            assert(battery_previews == previews + 1 && !light_state.power_on);
        } else if (test == 3) {
            assert(battery_previews == previews && !light_state.power_on);
            now += KEY_LONG_MS - startup_key_held;
            if (!setjmp(stop)) wdt_idle_task(NULL);
            app_event_t item;
            assert(xQueueReceive(ui_queue, item, 0));
            assert(item[1] == EVT_ID_KEY_POWER && item[2] == KEY_EVT_LONG);
            key_event_handle(item);
            assert(g_boot_state == 1 && light_state.power_on == 1);
        } else {
            assert(battery_previews == previews && g_boot_state == 1 && light_state.power_on == 1);
            assert(input_power_long_held == (test == 2));
        }
    }
    puts("app_flow_check: cold-start short press, released long press and continuous hold passed");
}

static void check_save_retry(void)
{
    power_key = mode_key = (key_state_t){0};
    gpio_inputs = UINT32_MAX;
    now = LIGHT_SAVE_DELAY_MS + 1u;
    input_last_event_ms = 0;
    g_save_flag = 2;
    const unsigned before = saves;
    save_error = 1;
    if (!setjmp(stop)) wdt_idle_task(NULL);
    assert(saves == before + 1 && g_save_flag == 2);
    save_error = 0;
    if (!setjmp(stop)) wdt_idle_task(NULL);
    assert(saves == before + 2 && g_save_flag == 0);
    if (!setjmp(stop)) wdt_idle_task(NULL);
    assert(saves == before + 2);
}

static void check_ble_light_toggle(void)
{
    const uint8_t commands[] = {BLE_CMD_SET_CCT, BLE_CMD_SET_HSI, BLE_CMD_SET_RGBCW, BLE_CMD_SET_FX};
    const app_event_t mode_long = {UI_EVT_INPUT, EVT_ID_KEY_MODE, KEY_EVT_LONG};
    for (unsigned command = 0; command < sizeof commands; ++command) {
        light_param_default();
        light_state.power_on = 1;
        light_state.brightness = 60;
        g_boot_state = g_limit_mode = mode_output_off = 0;
        g_bri_max = 100;
        key_event_handle(mode_long);
        assert(mode_output_off && light_state.brightness == 0);
        app_event_t packet = {UI_EVT_BLE};
        packet[1] = BLE_PROTO_HEAD; packet[2] = commands[command];
        packet[6] = 80; packet[7] = 1; packet[8] = 80; packet[9] = 50; packet[10] = 40;
        const uint8_t length = packet[2] == BLE_CMD_SET_RGBCW ? 12 :
                               packet[2] == BLE_CMD_SET_FX ? 10 : 11;
        if (packet[2] == BLE_CMD_SET_FX) packet[6] = 1;
        packet[length - 1] = proto_checksum(packet + 1, length);
        packet[length] = BLE_PROTO_TAIL; packet[19] = length;
        ble_cmd_parse(packet);
        int values[sizeof mode_output_params];
        for (unsigned i = 0; i < sizeof mode_output_params; ++i)
            values[i] = light_param_get(mode_output_params[i]);
        assert(values[packet[2] == BLE_CMD_SET_RGBCW ? 1 : 0] == 80);
        key_event_handle(mode_long);
        for (unsigned i = 0; i < sizeof mode_output_params; ++i)
            assert(light_param_get(mode_output_params[i]) == 0);
        key_event_handle(mode_long);
        for (unsigned i = 0; i < sizeof mode_output_params; ++i)
            assert(light_param_get(mode_output_params[i]) == values[i]);
    }
}

int main(void)
{
    app_pd_uart_task_handle = (TaskHandle_t)(uintptr_t)2;
    app_ui_task_handle = (TaskHandle_t)(uintptr_t)3;
    app_wdt_idle_task_handle = (TaskHandle_t)(uintptr_t)4;
    app_fx_task_handle = (TaskHandle_t)(uintptr_t)5;
    light_param_default(); stored = light_state; light_state.power_on = 1; g_bri_max = 100;
    app_tasks_register_callbacks(); ui_queue = &queue;
    assert(tick_callbacks == 1 && WDT_IDLE_TASK_PERIOD_TICKS == 1U);
    now = 1234; assert(tick_source() == 1230); now = 0;
    light_state.power_on = 0;
    light_state.power_on = 1;
    app_event_key_callback(EVT_ID_KEY_MODE, KEY_EVT_CLICK);
    uint8_t command[11] = {0xfa, 7, 0, 0, 0, 60, 0, 120, 50, 0, 0x8a};
    command[9] = proto_checksum(command, 11);
    ble_rx_post_to_ui_queue(command, sizeof command);
    app_event_post_wake();
    if (!setjmp(stop)) ui_task(NULL);
    assert(!faults && !queue.count && updates == 1 && refreshes == 1 && replies == 1);
    assert(light_state.mode == LIGHT_MODE_HSI && light_state.brightness == 60 && light_state.hue == 120 && light_state.sat == 50);
    assert(g_save_flag == 2 && !scheduler_depth);
    now = 3001; if (!setjmp(stop)) wdt_idle_task(NULL); assert(saves == 1 && g_save_flag == 0);
    now = UINT32_MAX - 1000; app_power_on(); g_boot_state = 1; input_unlock_count = 3;
    assert(g_ntc_comp_coef == NTC_COMP_COEF_INITIAL);
    now += 4999; app_boot_poll(); assert(g_boot_state == 1);
    now++; app_boot_poll(); assert(!g_boot_state && !light_state.power_on && !input_unlock_count);
    for (int temperature = 82; temperature <= 85; ++temperature) {
        light_state.power_on = 1; measured_temp = (uint8_t)temperature; ntc_temp_update();
        assert(light_state.power_on == (temperature < 83));
    }
    unsigned initialized = gpio_inits; queue_failure = 1;
    if (!setjmp(stop)) ui_task(NULL);
    assert(faults == 1 && gpio_inits == initialized);
    queue_failure = 0;
    check_rotary_boot();
    check_recovery_request();
    check_bstim_input_mode_reset();
    check_startup_key_restore();
    check_ble_recovery_request();
    check_save_retry();
    check_ble_light_toggle();
    puts("app_flow_check: failed saves retry and BLE relighting preserves long-press off/restore");
    puts("app_flow_check: input, Recovery request, output, save, boot, thermal, allocation and input-mode reset passed");
}
