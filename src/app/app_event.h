// 输入与 BLE 事件队列；UI 任务统一处理状态变更。
#pragma once
#include <stdbool.h>
#include <stdint.h>
#define UI_EVT_BLE 1
#define UI_EVT_INPUT 2
#define UI_EVT_WAKE 3
// INPUT: 类型、输入 ID、事件码；BLE: [1..18] 为载荷，[19] 为实际长度。
typedef uint8_t app_event_t[20];
struct QueueDefinition;
extern struct QueueDefinition *ui_queue;
// BLE、按键扫描和 WAKE 从任务上下文投递；编码器来自 EXTI。
void ble_rx_post_to_ui_queue(const uint8_t *data, uint8_t len);
void app_event_key_callback(uint8_t id, uint8_t code);
bool app_event_encoder_enabled(void);
// 在 UI 消费事件时更新光标，SET/RGBCW 保留当前选择。
void app_event_encoder_cursor(uint8_t id);
bool app_event_encoder_unlock(void);
void app_event_encoder_callback(uint8_t id, uint8_t code);
void app_event_post_wake(void);
