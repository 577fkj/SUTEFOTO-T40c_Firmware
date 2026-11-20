// PWM：GPTIMA / GPTIMC / GPTIMB 的初始化、比较值写入、5 路 LED 脚置低（原固件 led_Config/led_pwm.c 里直接调 SDK HAL 的函数）。
#include <stddef.h>
#include <stdint.h>
#include "board_config.h"
#include "bsp_pwm.h"
#include "io_config.h"
#include "ls_dbg.h"
#include "lstimer.h"

// bsp_pwm.h 给上层的实例值就是 board_config.h 选的 SDK 定时器的基址
_Static_assert(BSP_PWM_TIM_RGB == (uint32_t)PWM_TIM_RGB && BSP_PWM_TIM_FAN == (uint32_t)PWM_TIM_FAN
               && BSP_PWM_TIM_WHITE == (uint32_t)PWM_TIM_WHITE, "BSP_PWM_TIM_* 与 board_config.h 的 PWM_TIM_* 不一致");
// SDK 1.1.0 的 CCR1–CCR4 就在原固件 TIM_SetCompare1–4 写的偏移上（0x1803FB5E、0x1803FBDE、0x1803FC5E、0x1803FCDE）
_Static_assert(offsetof(reg_timer_t, CCR1) == 0x44 && offsetof(reg_timer_t, CCR2) == 0x48
               && offsetof(reg_timer_t, CCR3) == 0x4C && offsetof(reg_timer_t, CCR4) == 0x50, "CCRn 的偏移与原固件不一致");
// bsp_pwm_pins_low 照原固件直接调 io_clr_pin
_Static_assert(LED_PIN_OFF_LEVEL == 0, "LED_PIN_OFF_LEVEL 不是 0 时要改 bsp_pwm_pins_low");

// 原固件 led_pwm.c 的 IS_TIM_INSTANCE（SDK 1.1.0 没有这个宏），比较顺序照 0x1803FB2C–0x1803FB48
#define IS_TIM_INSTANCE(TIMx) \
    ((TIMx) == LSADTIM || (TIMx) == LSGPTIMC || (TIMx) == LSGPTIMA || (TIMx) == LSGPTIMB || (TIMx) == LSBSTIM)

// 原固件 htim_gptima 0x9774、htim_gptimb 0x9798、htim_gptimc 0x97BC
static TIM_HandleTypeDef htim_rgb;
static TIM_HandleTypeDef htim_fan;
static TIM_HandleTypeDef htim_white;

// 三个初始化函数的共同部分（原固件 0x1803A182–0x1803A1D6、0x1803A080–0x1803A0B6、0x1803A0F2–0x1803A144）：
// 填句柄 → HAL_TIM_Init → 从 CH1 起连续配置 cfg_ch_num 个通道。
static void pwm_tim_init(TIM_HandleTypeDef *htim, reg_timer_t *instance, uint32_t cfg_ch_num)
{
    // OCNPolarity、OCIdleState、OCNIdleState 原固件不写：GPTIMC / GPTIMB 两份先把结构清零，GPTIMA 那份 SDK 不读（board_config.h）
    TIM_OC_InitTypeDef oc = {
        .OCMode = PWM_OC_MODE,
        .OCFastMode = PWM_OC_FAST_MODE,
        .OCNPolarity = PWM_OCN_POLARITY,
        .OCIdleState = PWM_OC_IDLE_STATE,
        .OCNIdleState = PWM_OCN_IDLE_STATE,
    };

    htim->Instance = instance;
    htim->Init.Prescaler = PWM_PRESCALER;
    htim->Init.Period = PWM_PERIOD;
    htim->Init.ClockDivision = PWM_CLOCK_DIV;
    htim->Init.CounterMode = PWM_COUNTER_MODE;
    htim->Init.AutoReloadPreload = PWM_AUTORELOAD;
    htim->Init.RepetitionCounter = PWM_REPETITION;  // 这两项原固件不写：句柄在 .bss 里，一直是 0
    htim->Init.TrgoSource = PWM_TRGO_SOURCE;
    HAL_TIM_Init(htim);

    for (uint32_t i = 0; i < cfg_ch_num; i++) {
        oc.Pulse = PWM_OC_PULSE;            // 原固件每配一个通道前都重写这两项
        oc.OCPolarity = PWM_OC_POLARITY;
        HAL_TIM_PWM_ConfigChannel(htim, &oc, TIM_CHANNEL_1 + i * (TIM_CHANNEL_2 - TIM_CHANNEL_1));
    }
}

// 原固件 app_pwm_gptima_init 0x1803A160
// 原版缺陷 B34：见 TODO.md §9
void bsp_pwm_rgb_init(void)
{
    // 先以 CCR=0 配好定时器，再把保持低电平的引脚切到 PWM，避免复用切换期间点亮 LED。
    pwm_tim_init(&htim_rgb, PWM_TIM_RGB, PWM_RGB_CFG_CH_NUM);
    gptima1_ch1_io_init(PIN_LED_R, PWM_IO_OUTPUT, PWM_IO_DEFAULT_VAL);
    gptima1_ch2_io_init(PIN_LED_G, PWM_IO_OUTPUT, PWM_IO_DEFAULT_VAL);
    gptima1_ch3_io_init(PIN_LED_B, PWM_IO_OUTPUT, PWM_IO_DEFAULT_VAL);
    HAL_TIM_PWM_Start(&htim_rgb, PWM_CH_R);
    HAL_TIM_PWM_Start(&htim_rgb, PWM_CH_G);
    HAL_TIM_PWM_Start(&htim_rgb, PWM_CH_B);
}

// 原固件 app_pwm_gptimc_init 0x1803A060
void bsp_pwm_white_init(void)
{
    pwm_tim_init(&htim_white, PWM_TIM_WHITE, PWM_WHITE_CFG_CH_NUM);
    gptimc1_ch1_io_init(PIN_LED_CW, PWM_IO_OUTPUT, PWM_IO_DEFAULT_VAL);
    gptimc1_ch2_io_init(PIN_LED_WW, PWM_IO_OUTPUT, PWM_IO_DEFAULT_VAL);
    HAL_TIM_PWM_Start(&htim_white, PWM_CH_CW);
    HAL_TIM_PWM_Start(&htim_white, PWM_CH_WW);
}

// 原固件 app_pwm_gptimb_fan_init 0x1803A0DC。GPTIMB 同时是 SDK 给 LSI 计数用的定时器，这里不做避让或恢复（说明见 bsp_pwm.h）。
// 原版缺陷 B19：见 TODO.md §9
void bsp_pwm_fan_init(void)
{
    pwm_tim_init(&htim_fan, PWM_TIM_FAN, PWM_FAN_CFG_CH_NUM);
    gptimb1_ch4_io_init(PIN_FAN_PWM, PWM_IO_OUTPUT, PWM_IO_DEFAULT_VAL);
    HAL_TIM_PWM_Start(&htim_fan, PWM_CH_FAN);
}

// 原固件 io_pwm_pins_low 0x18045076
void bsp_pwm_pins_low(void)
{
    io_cfg_output(PIN_LED_WW);
    io_cfg_output(PIN_LED_CW);
    io_cfg_output(PIN_LED_G);
    io_cfg_output(PIN_LED_R);
    io_cfg_output(PIN_LED_B);
    io_clr_pin(PIN_LED_WW);
    io_clr_pin(PIN_LED_CW);
    io_clr_pin(PIN_LED_G);
    io_clr_pin(PIN_LED_R);
    io_clr_pin(PIN_LED_B);
}

// float → uint32_t，照原固件的 __aeabi_f2uiz 0x18035692（Keil microlib，只有 TIM_SetCompare1–4 调它）：
// 不看符号位，|value| 向 0 截断后取低 32 位，Inf / NaN 得 0。
// 不能写成 (uint32_t)value：GCC 的 __aeabi_f2uiz 把负数当有符号数转换（-5 得 0xFFFFFFFB），>= 2^32 的数得 0xFFFFFFFF。
// 原版缺陷 B33：见 TODO.md §9
static uint32_t pwm_f2uiz(float value)
{
    if (!(value > 0.0f)) return 0;
    if (value >= PWM_PERIOD) return PWM_PERIOD;
    return (uint32_t)value;
}

// 原固件 TIM_SetCompare1 0x1803FB28
void bsp_pwm_set_compare1(uint32_t tim, float value)
{
    reg_timer_t *TIMx = (reg_timer_t *)tim;

    LS_ASSERT(IS_TIM_INSTANCE(TIMx));
    TIMx->CCR1 = pwm_f2uiz(value);
}

// 原固件 TIM_SetCompare2 0x1803FBA8
void bsp_pwm_set_compare2(uint32_t tim, float value)
{
    reg_timer_t *TIMx = (reg_timer_t *)tim;

    LS_ASSERT(IS_TIM_INSTANCE(TIMx));
    TIMx->CCR2 = pwm_f2uiz(value);
}

// 原固件 TIM_SetCompare3 0x1803FC28
void bsp_pwm_set_compare3(uint32_t tim, float value)
{
    reg_timer_t *TIMx = (reg_timer_t *)tim;

    LS_ASSERT(IS_TIM_INSTANCE(TIMx));
    TIMx->CCR3 = pwm_f2uiz(value);
}

// 原固件 TIM_SetCompare4 0x1803FCA8
void bsp_pwm_set_compare4(uint32_t tim, float value)
{
    reg_timer_t *TIMx = (reg_timer_t *)tim;

    LS_ASSERT(IS_TIM_INSTANCE(TIMx));
    TIMx->CCR4 = pwm_f2uiz(value);
}
