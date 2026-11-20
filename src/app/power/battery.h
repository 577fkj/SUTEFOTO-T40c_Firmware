// 电池电压/电流的七帧环形缓冲与中值，纯逻辑，单位 mV/mA。
#pragma once
#include <stdint.h>
#include "config/app_config.h"

typedef struct {
    float voltage_mv[BATT_SAMPLE_COUNT]; // 原0x9670，初值全0
    float current_ma[BATT_SAMPLE_COUNT]; // 原0x968C，初值全0
    uint32_t write_index;                // 原0x13D0，初值0，范围0–6
    uint32_t count;                      // 原0x13D4，初值0，饱和在7
} battery_samples_t;
extern battery_samples_t battery_samples; // battery.c定义

// 0x1804B278：加入电压/电流各一次，范围0–65535 mV/mA，写位置环绕、有效数饱和；无返回值。
// 原版每轮可调用两次（管理函数入口及power_calc_watts），不可合并。
void battery_sample_push(float voltage_mv, float current_ma);
// 0x180496F4：将count个float原地升序插入排序；samples非NULL、count为1–7；无返回值。
void sort_float(float *samples, uint32_t count);
// 0x18043AF8：复制再排序，返回samples[count/2]（偶数取上中值），不改输入。
// samples非NULL、count为1–7；原版没有空缓冲保护，须先取得样本。
float median_filter_get(const float *samples, uint32_t count);
// 0x18043AB0：返回电压缓冲中值（mV）；须先采样；P8 OTA直接调用。
float battery_voltage_get(void);
// 0x18043A98：返回电流缓冲中值（mA）；须先采样。
float battery_current_get(void);
