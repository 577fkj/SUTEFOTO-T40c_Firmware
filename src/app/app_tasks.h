// 应用任务、BSTIM 周期编排；本头声明的状态/函数只在 P12 app_tasks.c 定义。
#pragma once
#include <stdbool.h>
#include <stdint.h>

// 原 RAM 0x1384、初值 0；单位为 BSTIM 拍（约 0.492 s），P11 battery_power_manage 读取。
// 0x1803C068–0x1803C090 对 g_power_frac_w 的原始 32 位位型作有符号整数比较，阈值是
// POWER_IDLE_MAX_W 的位型 0x3D23D70A；<= 时计数加 1，否则清 0。不能改为浮点比较（NaN 等不同）。
// 最近完整帧状态<0x11（含无帧/过期）且累计 >POWER_IDLE_INPUT_RESET_TICKS 时切回输入模式并清计数。
// 32 位加法保留回绕；P11 仅严格 A5..5A 且关机、计数>POWER_IDLE_SHUTDOWN_TICKS 时保存/断电。
extern volatile int32_t power_idle_ticks;

// 与 SDK TaskHandle_t 相同的指针类型；用前置声明保持 P9/UI 主机编译不依赖 FreeRTOS 头。
// 四个句柄初值 NULL；main 按下面顺序交给 xTaskCreate 写入。
struct tskTaskControlBlock;
extern struct tskTaskControlBlock *app_pd_uart_task_handle;  // 原 RAM 0x1124
extern struct tskTaskControlBlock *app_ui_task_handle;       // 原 RAM 0x1128
extern struct tskTaskControlBlock *app_wdt_idle_task_handle; // 原 RAM 0x112C
extern struct tskTaskControlBlock *app_fx_task_handle;       // 原 RAM 0x1130

// 本工程的分层接线，无独立原函数：main 在启动调度器前调用一次；无参数、无返回值，不启动外设。
// BSP 毫秒时钟切换到含睡眠补偿的 RTOS 节拍，保留切换前的计时起点。
// ble_rx_cb=ble_rx_post_to_ui_queue（0x18048AD4）；
// key_set_event_callback(app_event_key_callback)，encoder_init 使用静态存续的 encoder_hooks_t，
// 四项依次 app_event_encoder_enabled/cursor/unlock/callback（0x18041680/0x18044D40 的原应用片段）。
// bsp_timer_set_callback(app_bstim_period_elapsed)，必须早于 ui_task 的 bsp_adc_init/bsp_gpio_init。
// UART 回调由 pd_link_start 注册。
void app_tasks_register_callbacks(void);

// 0x180452E4：arg 是 main 传入的 NULL、不使用；永久任务，无返回。
// 启动顺序：ui_queue=xQueueCreate(UI_QUEUE_LENGTH,sizeof(app_event_t)) → bsp_gpio_init → lcd_init →
// bsp_pwm_pins_low → app_state_init → 恢复启动按键 → bsp_adc_init（内部已启动 BSTIM）→ g_pwm_init_pending=1。
// 不重复创建队列、清 NTC 环形缓冲或初始化 LED 定时器；队列创建失败仍按原码继续。
// 每轮 xQueueReceive(...,UI_QUEUE_WAIT_TICKS)：BLE 仅 power_on==1 时 ble_cmd_parse 后 xQueueReset；
// INPUT 先 key_event_handle，再按 uxQueueMessagesWaiting/零等待接收耗尽积压（后续项不重新检查类型）。
// WAKE/其它类型或超时不处理事件；随后总是 ui_refresh(&light_state)，仅 power_on==1 且 boot_state==0
// 时 light_update(&light_state)，最后 vTaskDelay(UI_TASK_PERIOD_TICKS)。RTOS 一拍 10 ms。
void ui_task(void *arg);

// 0x18045738：arg=NULL、不使用；永久任务，无返回。局部最近唤醒时刻初值 1 ms。
// 每轮 bsp_sys_wdt_feed → key_scan → (int32_t)bsp_sys_tick_elapsed_ms(最近唤醒)>UI_WAKE_INTERVAL_MS
// 时先更新时间再 app_event_post_wake → (int32_t)elapsed(input_last_event_ms)>LIGHT_SAVE_DELAY_MS
// 且 g_save_flag==2 时保存，成功后清标志、失败则下轮重试 → vTaskDelay(WDT_IDLE_TASK_PERIOD_TICKS)。
// 两次 elapsed 均照原位置调用；保持 BSP 的 start==0/回绕行为；g_save_flag==1（BLE）不保存。
void wdt_idle_task(void *arg);

// 0x1803BF0C 实例判断之内的函数体；BSP 已判断 TICK_TIM_INST，注册为其无参回调，无返回值。
// BSTIM 中断只推进 ADC/NTC 采样与低功率计数；解锁期限由 UI 任务检查。
void app_bstim_period_elapsed(void);

// ntc_temp_update 0x18047024 的应用编排；P10 ui_refresh 在原位置调用，无参数、无返回值。
// g_temp_c=ntc_temp_lookup(ntc_raw_get()-light_param_get(LIGHT_P_BRI),g_temp_c)，单位 ℃、正常 0–84。
// get_power_on()!=0 时调用 P9 ui_show_temperature(g_temp_c)，随后仅 g_temp_c==83 调 app_power_off。
// 查表超出冷端沿用上次温度，维持 B09/B21；不把 >=83 当作关机条件。
void ntc_temp_update(void);
