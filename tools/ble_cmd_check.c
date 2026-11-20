#include <assert.h>
#include <string.h>
#include <stdio.h>
#include "app/light/light_param.c"
#include "app/light/thermal.c"
#include "ble/ble_proto.c"
#include "app/ble_cmd.c"
uint8_t ui_force_redraw;
int32_t input_cursor, input_cursor_rgb, g_save_flag;
uint32_t input_last_event_ms;
static unsigned replies;
static uint8_t last_reply[20];
static uint16_t last_reply_len;
static unsigned saves, requests, resets, hold_sets, recovery_jumps;
static int save_error;
static bool request_ok, recovery_jump_ok = true;
static light_state_t saved;
int light_param_save(void) { assert(hold_sets > saves); ++saves; saved = light_state; return save_error; }
bool bsp_boot_request_recovery(void) { ++requests; assert(!save_error && !g_save_flag); return request_ok; }
void bsp_sys_reset(uint32_t reason) { assert(reason == FW_RESET_REQUEST && request_ok); ++resets; }
bool bsp_boot_jump_recovery(void) { ++recovery_jumps; return recovery_jump_ok; }
void bsp_gpio_set(uint8_t pin) { assert(pin == PIN_PWR_HOLD); ++hold_sets; }
uint32_t bsp_sys_tick_ms(void) { return 1234; }
void ble_tx_enqueue(const uint8_t *data, uint16_t len)
{ assert(len >= 4 && len <= sizeof last_reply && data[0] == 0xfa); memcpy(last_reply, data, len); last_reply_len = len; ++replies; }
static void packet(uint8_t *item, uint8_t cmd, uint8_t len)
{
    item[0] = 1; item[1] = 0xfa; item[2] = cmd; item[19] = len;
    item[len] = 0x8a; item[len - 1] = proto_checksum(item + 1, len);
}
int main(void)
{
    uint8_t item[20] = {0}; light_param_default(); g_bri_max = 100;
    item[6] = 60; item[7] = 0xff; item[8] = 0xff; item[9] = 0xff;
    packet(item, 7, 11); ble_cmd_parse(item);
    assert(light_state.mode == LIGHT_MODE_HSI && light_state.brightness == 60 && light_state.hue == 359 && light_state.sat == 100);
    assert(replies == 1 && g_save_flag == 2 && input_last_event_ms == 1234);
    light_state_t before = light_state;
    for (int len = 0; len < 11; ++len) { item[19] = (uint8_t)len; ble_cmd_parse(item); assert(!memcmp(&before, &light_state, sizeof before)); }
    item[19] = 11; item[10] ^= 1; ble_cmd_parse(item); assert(replies == 1);
    item[6] = 255; item[7] = 0; item[8] = 0; item[9] = 0x80;
    packet(item, 6, 11); ble_cmd_parse(item);
    assert(light_state.mode == LIGHT_MODE_CCT && light_state.cct == 2800 && light_state.gm == -10 && light_state.brightness == 100);
    item[6] = 255; item[7] = 255; item[8] = 255;
    packet(item, 9, 10); ble_cmd_parse(item); assert(light_state.fx_index == 35 && light_state.fx_speed == 10);
    input_cursor = input_cursor_rgb = 2; ui_force_redraw = 0;
    for (unsigned i = 0; i < 5; ++i) item[6 + i] = (uint8_t)(i + 1);
    packet(item, BLE_CMD_SET_RGBCW, 12); ble_cmd_parse(item);
    assert(replies == 4 && ui_force_redraw && !input_cursor && !input_cursor_rgb && !light_state.cursor);
    assert(light_state.mode == LIGHT_MODE_RGBCW && light_state.r == 1 && light_state.g == 2 &&
           light_state.b == 3 && light_state.c == 4 && light_state.w == 5);
    ui_force_redraw = 0;
    ble_cmd_parse(item);
    assert(replies == 5 && !ui_force_redraw);
    unsigned count = replies;
    light_param_set(LIGHT_P_MODE, LIGHT_MODE_INF);
    packet(item, BLE_CMD_STATUS, 4);
    item[3] = BLE_CMD_STATUS;
    ble_cmd_parse(item);
    assert(replies == count + 1);
    assert(g_save_flag == 2 && last_reply_len == 14 && last_reply[6] == LIGHT_MODE_CCT);
    const int percentages[] = {0, 25, 75, 100};
    for (unsigned i = 0; i < sizeof percentages / sizeof percentages[0]; ++i) {
        light_param_set(LIGHT_P_BATT_PCT, percentages[i]);
        ble_cmd_parse(item);
        assert(last_reply[5] == percentages[i]);
        assert(last_reply[12] == proto_checksum(last_reply, last_reply_len));
    }
    assert(proto_checksum(NULL, -2147483647) == 0);
    count = replies;
    packet(item, BLE_CMD_ENTER_OTA, 4);
    item[3] ^= 1; ble_cmd_parse(item);
    item[3] ^= 1; item[4] ^= 1; ble_cmd_parse(item);
    assert(!saves && !requests && !resets && replies == count);
    packet(item, BLE_CMD_ENTER_OTA, 5); ble_cmd_parse(item);
    assert(!saves && !requests && !resets);
    packet(item, BLE_CMD_ENTER_OTA, 4);
    save_error = 1; ble_cmd_parse(item);
    assert(saves == 1 && !requests && !resets && g_save_flag == 2);
    assert(last_reply_len == 5 && !memcmp(last_reply, "\xfa\x2e\x03\x31\x8a", 5));
    save_error = 0; ble_cmd_parse(item);
    assert(saves == 2 && requests == 1 && !resets && !g_save_flag && hold_sets == saves);
    assert(last_reply_len == 5 && !memcmp(last_reply, "\xfa\x2e\x03\x31\x8a", 5));
    request_ok = true; g_save_flag = 2; ble_cmd_parse(item);
    assert(saves == 3 && requests == 2 && !resets && recovery_jumps == 1 && !g_save_flag && hold_sets == saves);
    assert(!memcmp(&saved, &light_state, sizeof saved));
    recovery_jump_ok = false; g_save_flag = 2; ble_cmd_parse(item);
    assert(saves == 4 && requests == 3 && resets == 1 && recovery_jumps == 2 && !g_save_flag && hold_sets == saves);
    puts("ble_cmd_check: first-packet mode values, length/checksum, limits and delayed save passed");
    puts("ble_cmd_check: Recovery entry saves settings, jumps when available and resets when validation fails");
}
