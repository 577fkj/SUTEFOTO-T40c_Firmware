// UI/看门狗任务、BSTIM 周期编排。
#include "app/app_tasks.h"
#include <string.h>
#include "FreeRTOS.h"
#include "queue.h"
#include "task.h"
#include "ls_dbg.h"
#include "app/app_event.h"
#include "app/app_power.h"
#include "app/ble_cmd.h"
#include "app/input.h"
#include "app/light/light_output.h"
#include "app/light/thermal.h"
#include "app/power/battery.h"
#include "app/power/power_mgr.h"
#include "app/power/power_diag.h"
#include "app/ui/ui.h"
#include "app/ui/ui_screens.h"
#include "app/ui/ui_status.h"
#include "ble/ble_uart_svc.h"
#include "ble/ble_proto.h"
#include "bsp/bsp_adc.h"
#include "bsp/bsp_gpio.h"
#include "bsp/bsp_pwm.h"
#include "bsp/bsp_sys.h"
#include "bsp/bsp_timer.h"
#include "config/app_config.h"
#include "drivers/encoder/encoder.h"
#include "drivers/key/key.h"
#include "drivers/lcd/lcd_gfx.h"
#include "drivers/lcd/lcd_st7735.h"
#include "drivers/ntc/ntc.h"
#include "drivers/pd/pd_link.h"

volatile int32_t power_idle_ticks;        // RAM 0x1384

TaskHandle_t app_pd_uart_task_handle;     // RAM 0x1124
TaskHandle_t app_ui_task_handle;          // RAM 0x1128
TaskHandle_t app_wdt_idle_task_handle;    // RAM 0x112C
TaskHandle_t app_fx_task_handle;          // RAM 0x1130

static uint32_t app_tick_ms(void)
{
    return (uint32_t)xTaskGetTickCountFromISR() * portTICK_PERIOD_MS;
}

// 分层接线：原回调地址见 app_tasks.h；不启动外设、不重置已有状态。
void app_tasks_register_callbacks(void)
{
    static const encoder_hooks_t encoder_hooks = {
        app_event_encoder_enabled, app_event_encoder_cursor,
        app_event_encoder_unlock, app_event_encoder_callback
    };
    bsp_sys_set_tick_callback(app_tick_ms);
    ble_rx_cb = ble_rx_post_to_ui_queue;
    key_set_event_callback(app_event_key_callback);
    encoder_init(&encoder_hooks);
    bsp_timer_set_callback(app_bstim_period_elapsed);

}

// 原固件 ui_task 0x180452E4。
void ui_task(void *arg)
{
    (void)arg;
    app_event_t item;
    // 原版缺陷 B87：0x180452E4 队列创建失败仍继续；见 TODO.md §9。
    ui_queue = xQueueCreate(UI_QUEUE_LENGTH, sizeof item);
    if (!ui_queue) { ls_assert("UI queue allocation", __FILE__, __LINE__); return; }
    bsp_gpio_init();
    lcd_init();
    bsp_pwm_pins_low();
    app_state_init();
    uint32_t boot_held_ms;
    bool boot_released;
    if (bsp_gpio_boot_key_take(&boot_held_ms, &boot_released))
        key_restore_power_press(boot_held_ms, boot_released);
    bsp_adc_init();
    g_pwm_init_pending = 1;
    for (;;) {
        if (xQueueReceive(ui_queue, item, UI_QUEUE_WAIT_TICKS) == pdTRUE) {
            unsigned budget = UI_QUEUE_LENGTH;
            do {
                if (item[0] == UI_EVT_BLE && (light_state.power_on == 1 || item[2] == BLE_CMD_ENTER_OTA))
                    ble_cmd_parse(item);
                else if (item[0] == UI_EVT_INPUT)
                    (void)key_event_handle(item);
            } while (--budget && xQueueReceive(ui_queue, item, 0) == pdTRUE);
        }
        app_boot_poll();
        if (light_state.power_on == 1 && g_boot_state == 0) {
            vTaskSuspendAll();
            (void)light_update(&light_state);
            (void)xTaskResumeAll();
        }
        ui_refresh(&light_state);
        power_diag_report();
        ble_battery_percent = (uint8_t)light_param_get(LIGHT_P_BATT_PCT);
        vTaskDelay(UI_TASK_PERIOD_TICKS);
    }
}

// 原固件 wdt_idle_task 0x18045738：elapsed 结果按有符号数比较。
void wdt_idle_task(void *arg)
{
    (void)arg;
    uint32_t wake_ms = 1;
    for (;;) {
        bsp_sys_wdt_feed();
        key_scan();
        if ((int32_t)bsp_sys_tick_elapsed_ms(wake_ms) > UI_WAKE_INTERVAL_MS) {
            wake_ms = bsp_sys_tick_ms();
            app_event_post_wake();
        }
        if ((int32_t)bsp_sys_tick_elapsed_ms(input_last_event_ms) > LIGHT_SAVE_DELAY_MS &&
            g_save_flag == 2) {
            if (light_param_save() == 0)
                g_save_flag = 0;
        }
        vTaskDelay(WDT_IDLE_TASK_PERIOD_TICKS);
    }
}

// 原固件 HAL_TIM_PeriodElapsedCallback 0x1803BF0C，实例门控在 BSP。
void app_bstim_period_elapsed(void)
{
    if (bsp_adc_ready()) {
        ntc_ring_push(bsp_adc_buf);
        (void)bsp_adc_start();
    }
    const uint8_t status = pd_uart_status();
    const float idle_max = POWER_IDLE_MAX_W;
    int32_t power_bits, max_bits;
    memcpy(&power_bits, &g_power_frac_w, sizeof power_bits);
    memcpy(&max_bits, &idle_max, sizeof max_bits);
    // 原版 0x1803C06E/84：浮点位型按 signed 整数比较，负数/NaN 不改用浮点语义。
    if (power_bits <= max_bits) {
        power_idle_ticks = (int32_t)((uint32_t)power_idle_ticks + 1u);
        if (status < 0x11u && power_idle_ticks > POWER_IDLE_INPUT_RESET_TICKS) {
            power_idle_ticks = 0;
            // 原厂 0x1803C078：确认无外部输入且长期低功率后自动切回 USB-C
            // 输入/充电模式。删掉这句后，用户曾在设置里切到 OUT 再插充电器，
            // pd_task 每轮喂的仍是输出帧 0x19，电源板对外放电而不充电——
            // 表现为「显示充电但功率 0W / 实际并未充电」。
            g_pd_in_mode = 1;
        }
    } else {
        power_idle_ticks = 0;
    }
}

// 原固件 ntc_temp_update 0x18047024；查表与图标绘制复用 P3/P9。
void ntc_temp_update(void)
{
    const int32_t raw = ntc_raw_get();
    g_temp_c = ntc_temp_lookup(raw - light_param_get(LIGHT_P_BRI), g_temp_c);
    if (get_power_on() != 0) {
        ui_show_temperature(g_temp_c);
        // 原版缺陷 B09：0x18047084 只在 83 ℃ 关机，84 ℃ 不关；见 TODO.md §9。
        if (g_temp_c >= TEMP_ICON_HIDE_C)
            app_power_off();
    }
}
