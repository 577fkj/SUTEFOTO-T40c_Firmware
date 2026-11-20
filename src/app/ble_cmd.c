// FFE1 查询、设置命令与 Recovery 请求；帧校验后由 UI 任务执行。
#include "app/ble_cmd.h"
#include "app/input.h"
#include "app/light/light_param.h"
#include "app/light/thermal.h"
#include "app/ui/ui.h"
#include "ble/ble_proto.h"
#include "ble/ble_uart_svc.h"
#include "config/app_config.h"
#include "config/board_config.h"
#include "bsp/bsp_gpio.h"
#include "bsp/bsp_sys.h"
#include "recovery/boot/bsp_boot.h"

static uint8_t ble_cmd_last_command;

// 七个应答帧，内容在两次应答之间保留：每次应答只改写命令码和各自的数据、校验字节。
// @0x18034B1C[20]：0x20 能力（原固件 0x11A0）
static uint8_t ble_cmd_rsp_caps[20] = { 0xFA, 0x20, 0x03, 0x00, 0x00, 0x00, 0x00, 0x0A, 0x00, 0x00,
                                        0x00, 0x00, 0x00, 0x00, 0x03, 0xFF, 0x00, 0x00, 0x00, 0x00 };
// @0x18034B30[14]：0x01 状态（原固件 0x11B4）
static uint8_t ble_cmd_rsp_status[14] = { 0xFA, 0x01, 0x00, 0x01, 0x01, 0x64, 0x01, 0x02, 0x01, 0x00, 0x00, 0x00, 0x00, 0x8A };
// @0x18034B3E[8]：0x02 CCT（原固件 0x11C2）
static uint8_t ble_cmd_rsp_cct[8] = { 0xFA, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x8A };
// @0x18034B46[8]：0x03 HSI（原固件 0x11CA）
static uint8_t ble_cmd_rsp_hsi[8] = { 0xFA, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x8A };
// @0x18034B4E[9]：0x04 RGBCW（原固件 0x11D2）
static uint8_t ble_cmd_rsp_rgbcw[9] = { 0xFA, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x8A };
// @0x18034B57[7]：0x05 FX（原固件 0x11DB）。命令码的初值是 0
static uint8_t ble_cmd_rsp_fx[7] = { 0xFA, 0x00, 0x00, 0x00, 0x00, 0x00, 0x8A };
// @0x18034B5E[5]：设置命令的应答（原固件 0x11E2）
static uint8_t ble_cmd_rsp_set[5] = { 0xFA, 0x06, 0x01, 0x07, 0x8A };

// 亮度与 R/G/B/W/C 的上限。v 是 0–255，与 g_bri_max 按有符号数比较。
// 原固件没有对应的函数：这一段在 ble_cmd_set_handle 里内联了 8 次，第一次在 0x1803DB30
static int ble_cmd_clamp(int v)
{
    if (g_limit_mode != 0)
        return v > LIGHT_LIMIT_BRI_MAX ? LIGHT_LIMIT_BRI_MAX : v;
    return v > g_bri_max ? g_bri_max : v;
}

// 设置命令统一重置光标并切换模式。
static void ble_cmd_enter_mode(int mode)
{
    input_cursor = 0;
    input_cursor_rgb = 0;
    light_param_set(LIGHT_P_CURSOR, 0);
    light_param_set(LIGHT_P_MODE, mode);
}

// 设置命令的数据从 item[6] 起；包长与校验在 ble_cmd_parse 中检查。
static void ble_cmd_set_handle(uint8_t *item)
{
    int gm;

    // 原版缺陷 B54：见 TODO.md §9
    if (item[2] != ble_cmd_last_command)
        ui_force_redraw = 1;

    switch (item[2]) {
    case BLE_CMD_SET_CCT:
        ble_cmd_enter_mode(LIGHT_MODE_CCT);
        light_param_set(LIGHT_P_BRI, ble_cmd_clamp(item[6]));
        // 原版缺陷 B50：见 TODO.md §9
        light_param_set(LIGHT_P_CCT, bytes_to_u16_be(item[7], item[8]));
        gm = (int8_t)item[9];
        light_param_set(LIGHT_P_GM, gm);
        break;
    case BLE_CMD_SET_HSI:
        ble_cmd_enter_mode(LIGHT_MODE_HSI);
        light_param_set(LIGHT_P_BRI, ble_cmd_clamp(item[6]));
        // 原版缺陷 B52：见 TODO.md §9
        light_param_set(LIGHT_P_HUE, bytes_to_u16_be(item[7], item[8]));
        light_param_set(LIGHT_P_SAT, item[9]);
        break;
    case BLE_CMD_SET_RGBCW:
        ble_cmd_enter_mode(LIGHT_MODE_RGBCW);
        light_param_set(LIGHT_P_R, ble_cmd_clamp(item[6]));
        light_param_set(LIGHT_P_G, ble_cmd_clamp(item[7]));
        light_param_set(LIGHT_P_B, ble_cmd_clamp(item[8]));
        light_param_set(LIGHT_P_C, ble_cmd_clamp(item[9]));     // C 在 W 之前
        light_param_set(LIGHT_P_W, ble_cmd_clamp(item[10]));
        break;
    case BLE_CMD_SET_FX:
        ble_cmd_enter_mode(LIGHT_MODE_FX);
        // 原版缺陷 B17：见 TODO.md §9
        light_param_set(LIGHT_P_FX_INDEX, item[6] - 1);
        // 原版缺陷 B52：见 TODO.md §9
        light_param_set(LIGHT_P_FX_SPEED, item[7]);
        light_param_set(LIGHT_P_BRI, ble_cmd_clamp(item[8]));
        break;
    default:
        return;
    }

    ble_cmd_last_command = item[2];
    ble_cmd_rsp_set[1] = item[2];
    ble_cmd_rsp_set[3] = proto_checksum(ble_cmd_rsp_set, sizeof ble_cmd_rsp_set);
    ble_tx_enqueue(ble_cmd_rsp_set, sizeof ble_cmd_rsp_set);
}

// 0x18043D98
void ble_cmd_parse(uint8_t *item)
{
    if (!item || item[19] < 4 || item[19] > 18 || item[1] != BLE_PROTO_HEAD) return;
    uint8_t len = item[19];
    if (item[len] != BLE_PROTO_TAIL || item[len - 1] != proto_checksum(item + 1, len)) return;
    uint16_t be;    // byteswap16 的结果：按小端写进帧，帧里就是高字节在前

    // 查询：FA cc cc 8A，别的字节不看
    if (len == 4 && item[3] == item[2]) {
        switch (item[2]) {
        case BLE_CMD_ENTER_OTA: {
            bsp_gpio_set(PIN_PWR_HOLD);
            if (light_param_save() == 0) {
                g_save_flag = 0;
                if (bsp_boot_request_recovery()) {
                    if (!bsp_boot_jump_recovery())
                        bsp_sys_reset(FW_RESET_REQUEST);
                    return;
                }
            }
            uint8_t reply[] = { BLE_PROTO_HEAD, 0x2E, 3, 0, BLE_PROTO_TAIL };
            reply[3] = proto_checksum(reply, sizeof reply);
            ble_tx_enqueue(reply, sizeof reply);
            break;
        }
        case BLE_CMD_STATUS:
            ble_cmd_rsp_status[1] = item[2];
            ble_cmd_rsp_status[3] = 0;
            ble_cmd_rsp_status[4] = 0;
            ble_cmd_rsp_status[5] = (uint8_t)light_param_get(LIGHT_P_BATT_PCT);
            if (light_param_get(LIGHT_P_MODE) == LIGHT_MODE_SET ||
                light_param_get(LIGHT_P_MODE) == LIGHT_MODE_INF)   // 非灯光页面报成 CCT
                ble_cmd_rsp_status[6] = LIGHT_MODE_CCT;
            else
                ble_cmd_rsp_status[6] = (uint8_t)light_param_get(LIGHT_P_MODE);
            ble_cmd_rsp_status[12] = proto_checksum(ble_cmd_rsp_status, sizeof ble_cmd_rsp_status);
            ble_tx_enqueue(ble_cmd_rsp_status, sizeof ble_cmd_rsp_status);
            break;
        case BLE_CMD_GET_CCT:
            ble_cmd_rsp_cct[1] = item[2];
            ble_cmd_rsp_cct[2] = (uint8_t)light_param_get(LIGHT_P_BRI);
            be = byteswap16((uint16_t)light_param_get(LIGHT_P_CCT));
            ble_cmd_rsp_cct[3] = (uint8_t)be;
            ble_cmd_rsp_cct[4] = (uint8_t)(be >> 8);
            ble_cmd_rsp_cct[5] = (uint8_t)light_param_get(LIGHT_P_GM);     // 负数是补码
            ble_cmd_rsp_cct[6] = proto_checksum(ble_cmd_rsp_cct, sizeof ble_cmd_rsp_cct);
            ble_tx_enqueue(ble_cmd_rsp_cct, sizeof ble_cmd_rsp_cct);
            break;
        case BLE_CMD_GET_HSI:
            ble_cmd_rsp_hsi[1] = item[2];
            ble_cmd_rsp_hsi[2] = (uint8_t)light_param_get(LIGHT_P_BRI);
            be = byteswap16((uint16_t)light_param_get(LIGHT_P_HUE));
            ble_cmd_rsp_hsi[3] = (uint8_t)be;
            ble_cmd_rsp_hsi[4] = (uint8_t)(be >> 8);
            ble_cmd_rsp_hsi[5] = (uint8_t)light_param_get(LIGHT_P_SAT);
            ble_cmd_rsp_hsi[6] = proto_checksum(ble_cmd_rsp_hsi, sizeof ble_cmd_rsp_hsi);
            ble_tx_enqueue(ble_cmd_rsp_hsi, sizeof ble_cmd_rsp_hsi);
            break;
        case BLE_CMD_GET_RGBCW:
            ble_cmd_rsp_rgbcw[1] = item[2];
            ble_cmd_rsp_rgbcw[2] = (uint8_t)light_param_get(LIGHT_P_R);
            ble_cmd_rsp_rgbcw[3] = (uint8_t)light_param_get(LIGHT_P_G);
            ble_cmd_rsp_rgbcw[4] = (uint8_t)light_param_get(LIGHT_P_B);
            ble_cmd_rsp_rgbcw[5] = (uint8_t)light_param_get(LIGHT_P_W);    // W 在 C 之前
            ble_cmd_rsp_rgbcw[6] = (uint8_t)light_param_get(LIGHT_P_C);
            ble_cmd_rsp_rgbcw[7] = proto_checksum(ble_cmd_rsp_rgbcw, sizeof ble_cmd_rsp_rgbcw);
            ble_tx_enqueue(ble_cmd_rsp_rgbcw, sizeof ble_cmd_rsp_rgbcw);
            break;
        case BLE_CMD_GET_FX:
            ble_cmd_rsp_fx[1] = item[2];
            ble_cmd_rsp_fx[2] = (uint8_t)(light_param_get(LIGHT_P_FX_INDEX) + 1);
            ble_cmd_rsp_fx[3] = (uint8_t)light_param_get(LIGHT_P_FX_SPEED);
            ble_cmd_rsp_fx[4] = (uint8_t)light_param_get(LIGHT_P_BRI);
            ble_cmd_rsp_fx[5] = proto_checksum(ble_cmd_rsp_fx, sizeof ble_cmd_rsp_fx);
            ble_tx_enqueue(ble_cmd_rsp_fx, sizeof ble_cmd_rsp_fx);
            break;
        case BLE_CMD_CAPS:      // 没有校验和与帧尾
            ble_cmd_rsp_caps[1] = item[2];
            be = byteswap16(LIGHT_CCT_MIN);
            ble_cmd_rsp_caps[3] = (uint8_t)be;
            ble_cmd_rsp_caps[4] = (uint8_t)(be >> 8);
            be = byteswap16(LIGHT_CCT_MAX);
            ble_cmd_rsp_caps[5] = (uint8_t)be;
            ble_cmd_rsp_caps[6] = (uint8_t)(be >> 8);
            ble_tx_enqueue(ble_cmd_rsp_caps, sizeof ble_cmd_rsp_caps);
            break;
        default:
            break;
        }
    }
    uint8_t expected = item[2] == BLE_CMD_SET_CCT || item[2] == BLE_CMD_SET_HSI ? 11 :
                       item[2] == BLE_CMD_SET_RGBCW ? 12 : item[2] == BLE_CMD_SET_FX ? 10 : 0;
    if (expected && len == expected) {
        ble_cmd_set_handle(item);
        input_last_event_ms = bsp_sys_tick_ms();
        g_save_flag = 2;
    }
}
