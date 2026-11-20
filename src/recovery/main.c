#include <stdio.h>
#include <string.h>
#include "ls_ble.h"
#include "platform.h"
#include "recovery/power_key.h"
#include "recovery/boot/bsp_boot.h"
#include "bsp/bsp_platform.h"
#include "bsp/bsp_gpio.h"
#include "bsp/bsp_pwm.h"
#include "bsp/bsp_sys.h"
#include "bsp/bsp_identity.h"
#include "recovery/ota/ota_server.h"
#include "config/app_config.h"
#include "config/board_config.h"
#include "drivers/lcd/lcd_gfx.h"
#include "drivers/lcd/lcd_st7735.h"

void ble_sched(void);

static uint8_t advertising = 0xff, connection = 0xff;
static bool powered = true, service_ready;
static enum boot_reason reason;
static char device_name[21];

static void advertise(void)
{
    if (!powered || !service_ready || advertising == 0xff || connection != 0xff) return;
    // The SDK adds Flags for ADV_MODE_GEN_DISC; supplying them again is rejected.
    static uint8_t data[26] = { 21, 9 };
    memcpy(data + 2, device_name, sizeof device_name - 1);
    memcpy(data + 22, (const uint8_t[]){ 3, 3, 0, 0x26 }, 4);
    dev_manager_start_adv(advertising, data, sizeof data, NULL, 0);
}

static void device_event(enum dev_evt_type type, union dev_evt_u *evt)
{
    switch (type) {
    case STACK_INIT: {
        uint8_t address[6];
        if (bsp_identity_addr_needs_update(address)) dev_manager_set_mac_addr(address);
        struct ble_stack_cfg cfg = { .private_addr = true, .controller_privacy = false };
        dev_manager_stack_init(&cfg);
        break;
    }
    case STACK_READY: {
        uint8_t address[6];
        bool random;
        dev_manager_get_identity_bdaddr(address, &random);
        snprintf(device_name, sizeof device_name, "SUTO Recovery-%02X%02X%02X",
                 address[0], address[1], address[2]);
        ota_add_service();
        break;
    }
    case SERVICE_ADDED: {
        ota_server_init(evt->service_added.start_hdl);
        service_ready = true;
        struct legacy_adv_obj_param param = {
            .prop.connectable = 1, .prop.scannable = 1,
            .adv_intv_min = BLE_ADV_INTERVAL, .adv_intv_max = BLE_ADV_INTERVAL,
            .own_addr_type = PUBLIC_OR_RANDOM_STATIC_ADDR, .ch_map = 7, .disc_mode = ADV_MODE_GEN_DISC,
        };
        dev_manager_create_legacy_adv_object(&param);
        break;
    }
    case ADV_OBJ_CREATED:
        if (evt->obj_created.status) platform_reset(RESET_OTA_FAILED);
        else { advertising = evt->obj_created.handle; advertise(); }
        break;
    default: break;
    }
}

static void gap_event(enum gap_evt_type type, union gap_evt_u *evt, uint8_t idx)
{
    if (type == CONNECTED) {
        connection = idx;
    } else if (type == DISCONNECTED) {
        connection = 0xff;
        advertise();
    } else if (type == GET_DEV_INFO_DEV_NAME) {
        evt->get_dev_name.value = (uint8_t *)device_name;
        evt->get_dev_name.length = sizeof device_name - 1;
    }
}

static void gatt_event(enum gatt_evt_type type, union gatt_evt_u *evt, uint8_t idx)
{
    if (type == SERVER_READ_REQ) ota_read_req_ind(evt->server_read_req.att_idx, idx);
    else if (type == SERVER_WRITE_REQ) ota_write_req_ind(&evt->server_write_req, idx);
    else if (type == MTU_CHANGED_INDICATION) {
        struct gap_set_pkt_size size = { .pkt_size = BLE_PKT_SIZE };
        gap_manager_set_pkt_size(idx, &size);
    }
}

static void screen(void)
{
    static unsigned last_state = 255, last_value = 255;
    const unsigned state = ota_state_get(), value = ota_progress_get();
    if (last_state == state && last_value == value) return;
    static const char *const reasons[] = {
        "Manual", "Mode key", "Requested", "APP invalid", "OTA interrupted", "APP faults", "Storage error",
    };
    static const char *const states[] = { "Waiting", "Receiving", "Failed", "Complete" };
    if (last_state != state) {
        lcd_clear_all();
        lcd_show_string(10, 6, reasons[reason], 16, 0xffff, 0);
        lcd_show_string(10, 31, states[state], 16, 0xffff, 0);
    }
    if (state != 0) {
        char text[8];
        snprintf(text, sizeof text, "%3u%%", value);
        lcd_show_string(10, 56, text, 16, 0xffff, 0);
    }
    last_state = state; last_value = value;
}

int main(void)
{
    bsp_gpio_boot_key_reset();
    const bool watchdog = bsp_boot_watchdog_reset();
    sys_init_app();
    bsp_platform_init();
    bsp_sys_wdt_init(IWDG_LOAD_VALUE);
    bsp_gpio_init();
    bsp_gpio_enc_exti_disable();
    bsp_pwm_pins_low();
    reason = bsp_boot_decide(bsp_gpio_read(PIN_KEY_MODE) == KEY_ACTIVE_LEVEL, watchdog);
    if (reason == BOOT_NORMAL && bsp_boot_copy_cleanup() && bsp_boot_mark_running()) {
        bsp_gpio_boot_key_save();
        bsp_boot_jump_app();
    }
    (void)bsp_boot_maintenance();
    lcd_init();
    screen();
    bsp_gpio_set(PIN_LCD_BL);
    ble_init();
    dev_manager_init(device_event);
    gap_manager_init(gap_event);
    gatt_manager_init(gatt_event);
    struct recovery_power_key key = {0};
    for (;;) {
        ble_sched();
        if (powered) {
            if (ota_start_timeout()) ota_state_set(OTA_STATE_TIMEOUT);
            screen();
            if (ota_done_timeout())
                platform_reset(ota_state_get() == OTA_STATE_DONE ? RESET_OTA_SUCCEED : RESET_OTA_FAILED);
        }
        if (recovery_key_held(&key, bsp_gpio_read(PIN_KEY_POWER) == KEY_ACTIVE_LEVEL, bsp_sys_tick_ms())) {
            if (powered) {
                if (bsp_boot_manual_exit()) {
                    powered = false;
                    ota_state_set(OTA_STATE_TIMEOUT);
                    if (connection != 0xff) gap_manager_disconnect(connection, 0x13);
                    else if (advertising != 0xff) dev_manager_stop_adv(advertising);
                    lcd_clear_all();
                    bsp_gpio_clr(PIN_LCD_BL);
                    bsp_gpio_clr(PIN_PWR_HOLD);
                }
            } else {
                bsp_gpio_set(PIN_PWR_HOLD);
                platform_reset(FW_RESET_REQUEST);
            }
        }
        bsp_sys_wdt_feed();
    }
}
