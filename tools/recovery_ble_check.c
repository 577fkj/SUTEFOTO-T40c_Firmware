#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>

static int recovery_main(void) __attribute__((unused, noreturn));
#define main recovery_main
#include "recovery/main.c"
#undef main
#include "ble_identity_fixture.h"

static unsigned starts, stacks, services, registrations, objects, resets;
static jmp_buf loop_end;
static unsigned loops, exit_attempts, shutdown_step, shutdown_clears, stops, disconnects;
static unsigned screen_texts, screen_clears;
static bool exit_ok;
static bool normal_boot;
static unsigned boot_stage;
static uint8_t state;

void dev_manager_start_adv(uint8_t handle, uint8_t *data, uint8_t length,
                           uint8_t *response, uint8_t response_length)
{
    assert(handle == 3 && response == NULL && response_length == 0);
    assert(length + 3 <= 31); /* The SDK inserts discoverability Flags. */
    unsigned fields = 0;
    for (unsigned offset = 0; offset < length;) {
        unsigned size = data[offset];
        assert(size >= 1 && offset + size + 1 <= length);
        assert(data[offset + 1] != 0x01); /* An application Flags AD causes status 0x4a. */
        if (data[offset + 1] == 0x09) {
            assert(size == sizeof "SUTO Recovery-BE45CB");
            assert(!memcmp(data + offset + 2, "SUTO Recovery-BE45CB", size - 1));
            fields |= 1;
        } else if (data[offset + 1] == 0x03) {
            assert(size == 3 && data[offset + 2] == 0 && data[offset + 3] == 0x26);
            fields |= 2;
        } else {
            assert(0);
        }
        offset += size + 1;
    }
    assert(fields == 3);
    ++starts;
}

void dev_manager_stack_init(struct ble_stack_cfg *cfg)
{
    assert(cfg->private_addr && !cfg->controller_privacy && stored_mac_valid);
    memcpy(stack_mac, stored_mac, 6);
    ++stacks;
}
void ota_add_service(void) { ++services; }
void ota_server_init(uint16_t handle) { assert(handle == 20); ++registrations; }
void dev_manager_create_legacy_adv_object(struct legacy_adv_obj_param *param)
{
    assert(param->prop.connectable && param->prop.scannable);
    assert(param->disc_mode == ADV_MODE_GEN_DISC && param->ch_map == 7);
    assert(param->adv_intv_min == BLE_ADV_INTERVAL && param->adv_intv_max == BLE_ADV_INTERVAL);
    ++objects;
}
void platform_reset(uint32_t value) { assert(value == RESET_OTA_FAILED); ++resets; }

void sys_init_app(void) { assert(boot_stage == 1); boot_stage = 2; }
void bsp_platform_init(void) {}
void bsp_sys_wdt_init(uint32_t load) { assert(load == IWDG_LOAD_VALUE); }
void bsp_gpio_init(void) {}
void bsp_gpio_boot_key_reset(void) { assert(!loops); boot_stage = 1; }
void bsp_gpio_boot_key_save(void) { assert(boot_stage == 5); boot_stage = 6; }
void bsp_gpio_enc_exti_disable(void) {}
void bsp_pwm_pins_low(void) {}
bool bsp_boot_watchdog_reset(void) { return false; }
enum boot_reason bsp_boot_decide(bool mode_key, bool watchdog)
{ assert(!mode_key && !watchdog && boot_stage == 2); boot_stage = 3; return normal_boot ? BOOT_NORMAL : BOOT_REQUESTED; }
bool bsp_boot_copy_cleanup(void) { assert(boot_stage == 3); boot_stage = 4; return true; }
bool bsp_boot_mark_running(void) { assert(boot_stage == 4); boot_stage = 5; return true; }
void bsp_boot_jump_app(void) { assert(boot_stage == 6); longjmp(loop_end, 2); }
bool bsp_boot_maintenance(void) { return true; }
bool bsp_boot_manual_exit(void)
{ assert(loops == 3); ++exit_attempts; return exit_ok; }
void lcd_init(void) { screen_texts = 0; }
void ble_init(void) {}
void ble_sched(void) {}
void dev_manager_init(void (*cb)(enum dev_evt_type, union dev_evt_u *))
{ assert(cb == device_event); }
void gap_manager_init(void (*cb)(enum gap_evt_type, union gap_evt_u *, uint8_t))
{ assert(cb == gap_event); }
void gatt_manager_init(void (*cb)(enum gatt_evt_type, union gatt_evt_u *, uint8_t))
{ assert(cb == gatt_event); }
void ota_read_req_ind(uint8_t att_idx, uint8_t con_idx)
{ (void)att_idx; (void)con_idx; assert(0); }
void ota_write_req_ind(const struct gatt_server_write_req *req, uint8_t con_idx)
{ (void)req; (void)con_idx; assert(0); }
void gap_manager_set_pkt_size(uint8_t idx, struct gap_set_pkt_size *size)
{ (void)idx; (void)size; assert(0); }
uint8_t ota_state_get(void) { return state; }
void ota_state_set(uint32_t value)
{ assert(!powered && value == OTA_STATE_TIMEOUT); state = (uint8_t)value; }
uint8_t ota_progress_get(void) { return (uint8_t)loops; }
bool ota_start_timeout(void) { assert(powered); return false; }
bool ota_done_timeout(void) { assert(powered); return false; }
uint32_t bsp_sys_tick_ms(void) { return loops * 1000u; }
uint8_t bsp_gpio_read(uint8_t pin)
{
    assert(pin == PIN_KEY_MODE || pin == PIN_KEY_POWER);
    return pin == PIN_KEY_POWER && ((loops >= 1 && loops <= 3) ||
                                    loops == 5 || loops == 7 || loops == 9)
        ? KEY_ACTIVE_LEVEL : !KEY_ACTIVE_LEVEL;
}
void bsp_gpio_set(uint8_t pin)
{ assert(pin == PIN_LCD_BL && powered && screen_texts >= 1); }
void bsp_gpio_clr(uint8_t pin)
{
    assert(!powered);
    if (pin == PIN_LCD_BL) { assert(shutdown_step == 1); shutdown_step = 2; }
    else { assert(pin == PIN_PWR_HOLD && shutdown_step == 2); shutdown_step = 3; }
}
void lcd_clear_all(void)
{
    ++screen_clears;
    if (!powered) {
        assert(shutdown_step == 0);
        shutdown_step = 1;
        ++shutdown_clears;
    }
}
void lcd_show_string(uint16_t x, uint16_t y, const char *text, uint8_t size,
                     uint16_t fg, uint16_t bg)
{ (void)x; (void)text; (void)fg; (void)bg; assert(powered && y + size <= LCD_HEIGHT); ++screen_texts; }
void dev_manager_stop_adv(uint8_t handle)
{ assert(!powered && handle == 3); ++stops; }
void gap_manager_disconnect(uint8_t idx, uint8_t reason_code)
{ assert(!powered && idx == 2 && reason_code == 0x13); ++disconnects; }
void bsp_sys_wdt_feed(void)
{ if (++loops == 11) longjmp(loop_end, 1); }

static void check_shutdown(bool connected, bool allow_exit)
{
    loops = exit_attempts = shutdown_step = shutdown_clears = stops = disconnects = 0;
    powered = true;
    // Re-entering main in one process does not reset screen's static cache.
    state = OTA_STATE_BUSY;
    screen();
    state = OTA_STATE_IDLE;
    advertising = 3;
    connection = connected ? 2 : 0xff;
    exit_ok = allow_exit;
    if (setjmp(loop_end) == 0) recovery_main();
    assert(exit_attempts == 1 && powered == !allow_exit);
    assert(shutdown_clears == (unsigned)allow_exit);
    assert(shutdown_step == (allow_exit ? 3u : 0u));
    assert(stops == (unsigned)(allow_exit && !connected));
    assert(disconnects == (unsigned)(allow_exit && connected));
    assert(state == (allow_exit ? OTA_STATE_TIMEOUT : OTA_STATE_IDLE));
}

int main(void)
{
    check_uid_derivation();
    advertise();
    assert(starts == 0);
    device_event(STACK_INIT, NULL); assert(mac_writes == 1);
    device_event(STACK_INIT, NULL); assert(mac_writes == 1);
    stored_mac[0] ^= 1;
    device_event(STACK_INIT, NULL); assert(mac_writes == 2);
    device_event(STACK_READY, NULL);
    union gap_evt_u name = {0};
    gap_event(GET_DEV_INFO_DEV_NAME, &name, 0);
    assert(name.get_dev_name.length == 20);
    assert(!memcmp(name.get_dev_name.value, "SUTO Recovery-BE45CB", 20));
    union dev_evt_u event = { .service_added = { .start_hdl = 20 } };
    device_event(SERVICE_ADDED, &event);
    assert(stacks == 3 && services == 1 && registrations == 1 && objects == 1);
    assert(starts == 0);
    event.obj_created.handle = 3;
    event.obj_created.status = 0;
    device_event(ADV_OBJ_CREATED, &event);
    assert(starts == 1);
    gap_event(CONNECTED, NULL, 2);
    advertise();
    assert(starts == 1);
    gap_event(DISCONNECTED, NULL, 2);
    assert(starts == 2);
    powered = false;
    advertise();
    assert(starts == 2);
    event.obj_created.status = 1;
    device_event(ADV_OBJ_CREATED, &event);
    assert(resets == 1);
    powered = true;
    screen();
    assert(screen_texts == 2 && screen_clears == 1);
    screen();
    assert(screen_texts == 2 && screen_clears == 1);
    loops = 1;
    screen();
    assert(screen_texts == 2 && screen_clears == 1);
    state = OTA_STATE_BUSY;
    screen();
    assert(screen_texts == 5 && screen_clears == 2);
    check_shutdown(false, false);
    check_shutdown(true, false);
    check_shutdown(false, true);
    check_shutdown(true, true);
    loops = 0; normal_boot = true;
    int result = setjmp(loop_end);
    if (!result) recovery_main();
    assert(result == 2 && boot_stage == 6);
    assert(mac_writes == 2);
    puts("recovery_ble_check: key capture starts before SDK initialization and transfers after verified boot");
    puts("recovery_ble_check: advertising, reconnect, shutdown clear/power ordering and no redraw passed");
    puts("recovery_ble_check: UID-derived static MAC/name and write-on-change initialization passed");
    return 0;
}
