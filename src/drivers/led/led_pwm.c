// LED 5 路与风扇的 PWM 比较值写入、全关、定时器初始化。接口见 led_pwm.h。
// 原固件这些函数只是按通道选定时器转发到 TIM_SetCompareN，这里同样转发到 bsp_pwm 的
// bsp_pwm_set_compareN（转换与断言在 bsp_pwm.c，照原固件 __aeabi_f2uiz 0x18035692）。
#include "bsp/bsp_pwm.h"
#include "config/board_config.h"    // LED_CH_*
#include "drivers/led/led_pwm.h"

// 原固件 pwm_timers_init 0x18047FF0：app_pwm_gptima_init() 后跟 app_pwm_gptimc_init()。
void led_pwm_init(void)
{
    bsp_pwm_rgb_init();
    bsp_pwm_white_init();
}

// 原固件 app_fan_pwm_init 0x18047FFC：只有 app_pwm_gptimb_fan_init()。
void led_pwm_fan_init(void)
{
    bsp_pwm_fan_init();
}

// 原固件 pwm_all_off 0x1804A6C4：五次写入的顺序照 asm——GPTIMA CH1/CH2/CH3，再 GPTIMC CH1/CH2。
void led_pwm_all_off(void)
{
    bsp_pwm_set_compare1(BSP_PWM_TIM_RGB, 0.0f);
    bsp_pwm_set_compare2(BSP_PWM_TIM_RGB, 0.0f);
    bsp_pwm_set_compare3(BSP_PWM_TIM_RGB, 0.0f);
    bsp_pwm_set_compare1(BSP_PWM_TIM_WHITE, 0.0f);
    bsp_pwm_set_compare2(BSP_PWM_TIM_WHITE, 0.0f);
}

// 原固件 pwm_channel_write 0x18048B0C 按 ch 分支的那一段（0x18048B44 起，分支表 5 项）。
// 其余内容（开关机判断、风扇占空比、SET 页强制 0、CW/WW 低温补偿）归 app/light/light_output。
void led_pwm_write(uint8_t ch, float counts)
{
    switch (ch)
    {
    case LED_CH_R:
        bsp_pwm_set_compare1(BSP_PWM_TIM_RGB, counts);
        break;
    case LED_CH_G:
        bsp_pwm_set_compare2(BSP_PWM_TIM_RGB, counts);
        break;
    case LED_CH_B:
        bsp_pwm_set_compare3(BSP_PWM_TIM_RGB, counts);
        break;
    case LED_CH_CW:
        bsp_pwm_set_compare1(BSP_PWM_TIM_WHITE, counts);
        break;
    case LED_CH_WW:
        bsp_pwm_set_compare2(BSP_PWM_TIM_WHITE, counts);
        break;
    default:
        break;  // 原固件 default 直接 return a1，不写任何寄存器
    }
}

// 原固件 pwm_channel_write 0x18048B0C 开头两处与 light_update 0x180453C8：TIM_SetCompare4(GPTIMB, counts)。
void led_pwm_fan_write(float counts)
{
    bsp_pwm_set_compare4(BSP_PWM_TIM_FAN, counts);
}
