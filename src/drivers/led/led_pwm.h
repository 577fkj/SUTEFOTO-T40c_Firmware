#pragma once
// 5 路 LED 通道与风扇通道的 PWM 比较值写入、全关、定时器初始化。原固件 led_Config/led_pwm.c 里按通道选定时器的那几段，硬件操作都落到 bsp_pwm。
// 比较值的单位同 bsp_pwm：定时器计数，float，0 = 恒低，PWM_PERIOD + 1（1939）及以上 = 恒高，不做范围检查。
// 原固件 pwm_channel_write 0x18048B0C 的其余内容（开关机判断、风扇占空比怎么算、SET 页强制 0、CW / WW 低温补偿）属于 app/light/light_output。
#include <stdint.h>

// R / G / B 与 CW / WW 两个定时器的初始化 = 原固件 pwm_timers_init 0x18047FF0：bsp_pwm_rgb_init()，再 bsp_pwm_white_init()。
// 原固件由 light_update 0x180453C8 在第一次非 0 输出时调用一次。
void led_pwm_init(void);

// 风扇定时器的初始化 = 原固件 app_fan_pwm_init 0x18047FFC：bsp_pwm_fan_init()。调用者：ui_refresh 0x1803DDC0。
void led_pwm_fan_init(void);

// 5 路全关 = 原固件 pwm_all_off 0x1804A6C4：依次把 R、G、B、CW、WW 的比较值写成 0.0f
// （GPTIMA 的通道 1 / 2 / 3，再 GPTIMC 的通道 1 / 2）。不动风扇。
// pwm_channel_write 0x18048B0C 在关机状态和 SET 页走的那一段是同样的五次写入，light_output 在那里也调本函数。
void led_pwm_all_off(void);

// 写一路 LED 的比较值 = 原固件 pwm_channel_write 0x18048B0C 末尾按通道分支的那一段（0x18048B44 起，分支表 5 项）：
// ch == LED_CH_R / LED_CH_G / LED_CH_B → GPTIMA 的通道 1 / 2 / 3；LED_CH_CW / LED_CH_WW → GPTIMC 的通道 1 / 2；别的值什么都不做。
// counts：比较值。原固件对 R / G / B 是把整数实参转成 float，对 CW / WW 是加上低温补偿之后的 float，都由调用方算好再传进来。
void led_pwm_write(uint8_t ch, float counts);

// 写风扇的比较值 = TIM_SetCompare4(GPTIMB, counts)：pwm_channel_write 0x18048B0C 开头的两处、light_update 0x180453C8。
// counts：原固件传的是 占空比 × 1938.0，或常数 0.0 / 387.6。
void led_pwm_fan_write(float counts);
