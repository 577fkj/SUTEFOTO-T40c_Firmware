#pragma once
// 温度相关的状态与公式：当前温度、静音模式与亮度上限，风扇占空比公式，状态栏温度图标的颜色。
#include <stdbool.h>
#include <stdint.h>

extern uint8_t g_temp_c;        // 当前温度 ℃（0–84，NTC 查表得到）：原固件 0x13B9
extern int32_t g_limit_mode;    // 静音模式：非 0 时风扇停转、亮度上限 25：原固件 0x14B0
extern int32_t g_bri_max;       // 亮度与 R/G/B/W/C 的上限，开机时置 100：原固件 0x1494

// 开机状态下的风扇占空比（0–1）（0x1804188C）：
// ≤40 ℃ 为 0.15，之后每 ℃ 增加 0.0155（≤72 ℃）/ 0.0165（73–75 ℃）/ 0.0175（76–85 ℃），都从 40 ℃ 起算。
// temp_c 是 ℃ 的整数值，调用方传 g_temp_c（0–84）。超过 85 时原固件不计算就返回，
// 返回值是 temp_c 这个整数的位型按 float 解释的结果（约等于 0）。
float fan_duty_from_temp(int temp_c);

// 状态栏温度图标的前景色（RGB565）（ntc_temp_update 0x18047052–0x18047070）：
// <70 ℃ 白、70–74 ℃ 黄、75–82 ℃ 红；≥83 ℃ 不画，返回 false。
bool thermal_icon_color(uint8_t temp_c, uint16_t *color);
