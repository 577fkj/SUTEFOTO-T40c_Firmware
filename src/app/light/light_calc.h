#pragma once
// CCT / HSI / RGBCW 三种模式的通道计算、功率归一化与标定曲线查表（纯逻辑）。
#include <stdbool.h>
#include <stdint.h>
#include "config/board_config.h"    // LED_CH_*

// 5 路通道的归一化输出（0–1），下标 LED_CH_R…LED_CH_WW（原固件 light_ch 0x971C）。
// 下面三个 light_calc_* 与特效渲染往里写，输出级从里读。
extern float light_ch[LED_CH_NUM];

// 按当前灯光参数算出 light_ch。原固件的这三个函数算完直接调输出级 light_apply_channels 0x18042F04，
// 亮度为 0 时改调 pwm_all_off 0x1804A6C4；这里把收尾留给调用方：
// 返回 false 表示亮度为 0、light_ch 没有改动，调用方应当全关；返回 true 时调用方接着走输出级。
bool light_calc_cct(void);      // 0x18041A54
bool light_calc_hsi(void);      // 0x18044894
void light_calc_rgbw(void);     // 0x18048600，不看亮度，每次都算

// 把 light_ch 按比例缩放到总和为 level（0x180472D4）。
// level 是 0–1 的功率比例（HSI 模式传 亮度/100 × 0.85）；全黑或非有限总和输出 0。
void light_normalize_power(float level);

// 过 (x0, y0)、(x1, y1) 的直线在 x 处的值（0x18044B60）。x 可以在两点之外（外推），调用方保证 x1 ≠ x0。
float interp_linear(float x0, float y0, float x1, float y1, float x);

// 标定曲线（0x18041368）：通道 ch（LED_CH_R…LED_CH_WW）的归一化值 v（0–1）→ 占空比（0 到本通道的满量程，
// 即 led_curve_y[ch] 的末项）。在 led_curve_x[ch] 里从第 2 个点起找第一个不小于 v 的点，与它前一点之间线性插值。
// 非有限输入与负值输出 0，超出量程取端点，下标始终有效。
float led_curve_lookup(int ch, float v);

// 计算满饱和色相，供特效的 24 位 RGB 段使用。
uint32_t light_hue_color(int hue);
