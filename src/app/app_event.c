// UI 队列投递及按键、编码器的应用回调；扫描、解码和任务循环由各自模块负责。
#include "app/app_event.h"
#include <stdlib.h>
#include <string.h>
#include "FreeRTOS.h"
#include "queue.h"
#include "app/app_power.h"
#include "app/input.h"
#include "app/light/light_output.h"
#include "app/light/light_param.h"
#include "bsp/bsp_gpio.h"
#include "bsp/bsp_sys.h"
#include "config/app_config.h"
#include "config/board_config.h"
#include "drivers/encoder/encoder.h"
#include "drivers/key/key.h"

struct QueueDefinition *ui_queue; // RAM 0x1488；P12 创建队列，每项 20 字节。
static volatile uint32_t encoder_guard_until_ms;

// 原固件 ble_rx_post_to_ui_queue 0x18048AD4。
void ble_rx_post_to_ui_queue(const uint8_t *data, uint8_t len)
{
    if (!ui_queue || !data || len < 4 || len > 18) return;
    app_event_t item = {UI_EVT_BLE};
    memcpy(item + 1, data, len);
    item[19] = len;
    (void)xQueueSendToBack(ui_queue, item, 0);
}

// 原固件 key_scan_one 0x18041680：0x180416B2/0x18041706 清标志，随后投递。
void app_event_key_callback(uint8_t id, uint8_t code)
{
    if (id == EVT_ID_KEY_POWER || id == EVT_ID_KEY_MODE) {
        encoder_reset();
        encoder_guard_until_ms = bsp_sys_tick_ms() + KEY_ENCODER_GUARD_MS;
    }
    if (ui_queue == NULL)
        return;
    app_event_t item = {0};
    item[0] = UI_EVT_INPUT;
    item[1] = id;
    item[2] = code;
    // 原版 0x180416DE/0x18041716：只定义前三字节，不检查队满，也不请求 ISR 切换。
    (void)xQueueSendToBack(ui_queue, item, 0);
}

// 原固件 io_exti_callback 0x18044D44–0x18044D52。
bool app_event_encoder_enabled(void)
{
    if (light_state.power_on != 1)
        return false;
    if (bsp_gpio_read(PIN_KEY_POWER) == KEY_ACTIVE_LEVEL ||
        bsp_gpio_read(PIN_KEY_MODE) == KEY_ACTIVE_LEVEL)
        return false;
    return (int32_t)(bsp_sys_tick_ms() - encoder_guard_until_ms) >= 0;
}

// 原固件 io_exti_callback 0x18044D70–0x18044D8E / 0x18044E86–0x18044E9A。
void app_event_encoder_cursor(uint8_t id)
{
    if (id == EVT_ID_ENC_A) {
        if (light_param_get(LIGHT_P_CURSOR) == 0 &&
            light_param_get(LIGHT_P_MODE) != LIGHT_MODE_RGBCW &&
            light_param_get(LIGHT_P_MODE) != LIGHT_MODE_SET &&
            light_param_get(LIGHT_P_MODE) != LIGHT_MODE_INF) {
            light_param_set(LIGHT_P_CURSOR, 1);
            input_cursor = 1;
        }
    } else if (id == EVT_ID_ENC_B) {
        if (light_param_get(LIGHT_P_MODE) != LIGHT_MODE_RGBCW &&
            light_param_get(LIGHT_P_MODE) != LIGHT_MODE_SET &&
            light_param_get(LIGHT_P_MODE) != LIGHT_MODE_INF) {
            light_param_set(LIGHT_P_CURSOR, 0);
            input_cursor = 0;
        }
    }
}

// 驱动已确认完整正交周期；开机等待期间累计 BOOT_UNLOCK_ROTATIONS 格有效旋转才解锁，
// 防止误触（原版一格即解锁）。未凑满的每一格也返回 true 就地消费，不投递普通编码器
// 事件，避免解锁前改动光标/参数；计数在 app_power_on 与解锁超时时清 0。
bool app_event_encoder_unlock(void)
{
    if (light_state.power_on != 1 || g_boot_state != 1)
        return false;
    if (++input_unlock_count >= BOOT_UNLOCK_ROTATIONS) {
        g_light_updated = 0;
        input_unlock_count = 0;
        app_boot_transition(APP_BOOT_ANIMATING);
    }
    return true;
}

// 原固件 io_exti_callback 0x18044E6E–0x18044E76 / 0x18044EF0–0x18044EF8。
void app_event_encoder_callback(uint8_t id, uint8_t code)
{
    if (ui_queue == NULL)
        return;
    app_event_t item = {0};
    item[0] = UI_EVT_INPUT;
    item[1] = id;
    item[2] = code;
    // 0x18044D66/0x18044E7C：原栈上的第二引脚号也随队列项复制，其余字节不初始化。
    item[4] = id == EVT_ID_ENC_A || id == PIN_ENC_A_1 || id == PIN_ENC_A_2
        ? PIN_ENC_A_2 : PIN_ENC_B_2;
    item[5] = item[6] = item[7] = 0;
    (void)xQueueGenericSendFromISR(ui_queue, item, NULL, queueSEND_TO_BACK);
    input_last_event_ms = bsp_sys_tick_ms();
}

// 原固件 wdt_idle_task：0x18045746 清首字，0x18045764 写类型；后 16 字节不初始化。
void app_event_post_wake(void)
{
    // 软件复位后，事件生产者可能早于 UI 任务创建队列。
    if (ui_queue == NULL)
        return;
    app_event_t item = {0};
    item[0] = UI_EVT_WAKE;
    item[1] = item[2] = item[3] = 0;
    (void)xQueueSendToBack(ui_queue, item, 0);
}
