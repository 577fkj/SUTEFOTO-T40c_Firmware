#pragma once
// PWM：GPTIMA（R / G / B）、GPTIMC（CW / WW）、GPTIMB（风扇）的初始化，比较值写入，5 路 LED 脚置低。
// 对应原固件 led_Config/led_pwm.c 里直接调 SDK HAL 的函数。比较值用原固件的单位：定时器计数（0…PWM_PERIOD），float。
// 三个定时器句柄（原固件 htim_gptima / htim_gptimb / htim_gptimc，RAM 0x9774 / 0x9798 / 0x97BC）在 bsp_pwm.c 内，
// 参数全部来自 board_config.h 的 PWM_*、PIN_LED_*、PIN_FAN_PWM。
#include <stdint.h>

// 定时器实例 = 外设基址，就是原固件传给 TIM_SetCompareN 的第一个参数（上层看不到 SDK 的 LSGPTIMx）。
// 数值与 board_config.h 的 PWM_TIM_RGB / PWM_TIM_FAN / PWM_TIM_WHITE 相同，bsp_pwm.c 里核对。
#define BSP_PWM_TIM_RGB     0x40000000u     // LSGPTIMA：pwm_all_off 0x1804A6C4、pwm_channel_write 0x18048B0C
#define BSP_PWM_TIM_FAN     0x40000400u     // LSGPTIMB：light_update 0x180453C8、pwm_channel_write 0x18048B0C（TIM_SetCompare4）
#define BSP_PWM_TIM_WHITE   0x40014000u     // LSGPTIMC：pwm_all_off 0x1804A6C4、pwm_channel_write 0x18048B0C

// 三个初始化函数的共同步骤（顺序照原固件）：引脚复用 gptimX_chN_io_init(pin, PWM_IO_OUTPUT, PWM_IO_DEFAULT_VAL)
// → 填句柄（实例、Prescaler、Period、ClockDivision、CounterMode、AutoReloadPreload）→ HAL_TIM_Init
// → 从 CH1 起连续 HAL_TIM_PWM_ConfigChannel（PWM1、Pulse 0、极性高）→ HAL_TIM_PWM_Start。重复调用就是重新初始化一遍。

// R / G / B = 原固件 app_pwm_gptima_init 0x1803A160：复用 PIN_LED_R(CH1)、PIN_LED_G(CH2)、PIN_LED_B(CH3)；
// 配置 CH1–CH4（PWM_RGB_CFG_CH_NUM），启动 CH1、CH2、CH3。
// 原固件由 pwm_timers_init 0x18047FF0（light_update 第一次非 0 输出时）调用，后面紧跟 bsp_pwm_white_init。
void bsp_pwm_rgb_init(void);

// CW / WW = 原固件 app_pwm_gptimc_init 0x1803A060：复用 PIN_LED_CW(CH1)、PIN_LED_WW(CH2)；
// 配置 CH1–CH2（PWM_WHITE_CFG_CH_NUM），启动 CH1、CH2。
void bsp_pwm_white_init(void);

// 风扇 = 原固件 app_pwm_gptimb_fan_init 0x1803A0DC：复用 PIN_FAN_PWM(CH4)；配置 CH1–CH4（PWM_FAN_CFG_CH_NUM），只启动 CH4。
// 调用者：app_fan_pwm_init 0x18047FFC（ui_refresh 0x1803DDC0）、ui_show_inout_fan 0x180446FC。
// GPTIMB 也是 SDK 给 LSI 计数用的定时器。原固件不做任何避让或恢复（TODO.md §7 U14 已查清、§9 B19），这里照做，只调 SDK 的 HAL：
//   HAL_TIM_Init 里 SDK 的 HAL_TIM_MSP_Init（原固件 0x1803BA54，GPTIMB 分支同 1.1.0）复位 GPTIMB、把中断向量换成 GPTIMB1_Handler，LSI 计数从此停止；
//   开机后外设状态恒为 busy、系统不进 LP0，rco_freq_counting_config 0x18048050 不会再执行，所以风扇 PWM 不会被改写。
void bsp_pwm_fan_init(void);

// 5 路 LED 脚配成 GPIO 输出并置低 = 原固件 io_pwm_pins_low 0x18045076（ui_task 0x180452E4 启动时、ota_enter 0x18046BCC）。
// 顺序：io_cfg_output PIN_LED_WW、PIN_LED_CW、PIN_LED_G、PIN_LED_R、PIN_LED_B，再按同样顺序 io_clr_pin。不含风扇脚。
void bsp_pwm_pins_low(void);

// 写比较寄存器 = 原固件 TIM_SetCompare1–4 0x1803FB28 / 0x1803FBA8 / 0x1803FC28 / 0x1803FCA8：
//   先断言 tim 是定时器实例，再把 value 转成 uint32_t 写进 TIMx->CCRn，不做范围检查。
//   转换照原固件的 __aeabi_f2uiz 0x18035692（Keil microlib，与 GCC 的不同）：不看符号位，|value| 向 0 截断后取低 32 位，Inf / NaN 得 0。
//   断言 = 原固件 led_Config/led_pwm.c 里的 LS_ASSERT(IS_TIM_INSTANCE(TIMx))：tim 是 LSADTIM、LSGPTIMC、LSGPTIMA、LSGPTIMB、LSBSTIM 之一，
//   否则 ls_assert（原固件 0x180457C8，复位）。SDK 1.1.0 没有 IS_TIM_INSTANCE 这个宏，bsp_pwm.c 里按这 5 个实例自己写条件。
// tim：上面的 BSP_PWM_TIM_*；value：计数值，0 = 恒低，>= PWM_PERIOD + 1 = 恒高。
// 通道分配：RGB 的 1 / 2 / 3 = R / G / B，WHITE 的 1 / 2 = CW / WW，FAN 的 4 = 风扇（board_config.h 的 PWM_CH_*）。
void bsp_pwm_set_compare1(uint32_t tim, float value);
void bsp_pwm_set_compare2(uint32_t tim, float value);
void bsp_pwm_set_compare3(uint32_t tim, float value);
void bsp_pwm_set_compare4(uint32_t tim, float value);
