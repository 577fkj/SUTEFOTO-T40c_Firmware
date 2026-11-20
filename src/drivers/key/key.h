#pragma once
// 两个按键（PIN_KEY_POWER、PIN_KEY_MODE，低有效）的扫描状态机：按下 / 单击 / 长按 / 长按后松开。
// 原固件 key_scan 0x18041728、key_scan_one 0x18041680。引脚电平用 bsp_gpio_read，时间用 bsp_sys_tick_ms（毫秒）。
// 驱动不依赖 RTOS，事件经注册的回调交给上层。
#include <stdint.h>
#include <stdbool.h>

// 事件码（事件的第 3 个字节，分析文档 §6）
#define KEY_EVT_PRESS       0   // 刚按下：0x180416EE
#define KEY_EVT_CLICK       1   // 松开，尚未报长按且按住超过 KEY_CLICK_MIN_MS
#define KEY_EVT_LONG        2   // 按住达到 KEY_LONG_MS，仅报一次
#define KEY_EVT_LONG_UP     3   // 已报长按后松开

// 注册事件回调。id：EVT_ID_KEY_POWER / EVT_ID_KEY_MODE（就是引脚号）；code：KEY_EVT_*。
// 回调在调用 key_scan() 的任务上下文里执行；没注册（NULL）时不调用。
// 原固件在这个位置直接往 ui_queue 投 { 2, id, code }（xQueueGenericSendFromISR(ui_queue, 事件, NULL, 0)，0x180416DE / 0x18041716）；
// RAM 0x14A0 / 0x145B 的长按标志由应用在消费松开事件时清零，避免队列处理顺序竞争。
void key_set_event_callback(void (*cb)(uint8_t id, uint8_t code));

// 在 UI 队列可用后恢复启动期间的电源按键，持续长按沿用已按时长。
void key_restore_power_press(uint32_t held_ms, bool released);

// 每 10 ms 扫描一次，先电源键、后模式键。每键独立记录按下状态、起点和长按是否已报。
// 以无符号差值计时，支持零起点和回绕；松开已报长按的键不会再产生单击。
void key_scan(void);
