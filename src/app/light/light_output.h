// 灯光输出：硬件标定、PWM 渐变、风扇与白光温度补偿。
#pragma once
#include <stdint.h>
#include "config/board_config.h"
#include "app/light/light_param.h"
#include "app/light/light_calc.h"
extern float pwm_smooth[LED_CH_NUM]; // 当前实际输出占空比，作为下一次渐变的续接起点。
extern int16_t pwm_target[LED_CH_NUM];
extern int32_t g_pwm_init_pending, g_light_updated;
extern float g_ntc_comp_coef; // 每次开机恢复标定系数。

// 使用当前参数计算并输出；SET/INF 关闭灯光，进入 FX 时清除旧输出。
int light_update(const light_state_t *snapshot);
void light_apply_channels(void);
void light_apply_channels_now(void);
// 由灯光/特效任务独立推进已补偿的 PWM 渐变，不依赖 UI/LCD 刷新。
void light_output_tick(void);
// 目标包含白光补偿；先推进旧渐变，再按 LIGHT_PWM_RAMP_MS 续接新目标。
void pwm_channel_smooth_write(int ch, int target_counts);
// 应用开关机、静音、风扇与白光补偿；零通道不追加补偿。
void pwm_channel_write(int ch, int counts);
