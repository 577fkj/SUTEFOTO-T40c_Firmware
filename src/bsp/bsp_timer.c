// BSTIM 周期中断：句柄、启动、停止、周期回调转发。接口见 bsp_timer.h。
#include <stddef.h>
#include "board_config.h"
#include "bsp_timer.h"
#include "lstimer.h"

// 原固件 htim_bstim，RAM 0x94F0（.bss）。这三个字段原固件不写，保持 0；三个宏的值都是 0，句柄仍在 .bss。
static TIM_HandleTypeDef htim_bstim = {
    .Init.RepetitionCounter = TICK_TIM_REPETITION,
    .Init.AutoReloadPreload = TICK_TIM_AUTORELOAD,
    .Init.TrgoSource        = TICK_TIM_TRGO_SOURCE,
};
static void (*period_cb)(void);

// = 原固件 app_bstim_init 0x18049F38。写句柄的顺序同原固件；两个 HAL 函数的返回值原固件不检查。
void bsp_timer_init(void)
{
    htim_bstim.Instance           = TICK_TIM_INST;
    htim_bstim.Init.Prescaler     = TICK_TIM_PRESCALER;
    htim_bstim.Init.Period        = TICK_TIM_PERIOD;
    htim_bstim.Init.ClockDivision = TICK_TIM_CLOCK_DIV;
    htim_bstim.Init.CounterMode   = TICK_TIM_COUNTER_MODE;
    HAL_TIM_Init(&htim_bstim);
    HAL_TIM_Base_Start_IT(&htim_bstim);
}

// = 原固件 app_bstim_deinit 0x18049F24。
void bsp_timer_deinit(void)
{
    // 原版缺陷 B36：见 TODO.md §9
    HAL_TIM_Base_Stop_IT(&htim_bstim);
    HAL_TIM_DeInit(&htim_bstim);
}

// 原固件没有对应函数：周期回调的函数体原本直接写在 0x1803BF0C 里，本工程放在上层，这里只存它的指针。
void bsp_timer_set_callback(void (*cb)(void))
{
    period_cb = cb;
}

// = 原固件 HAL_TIM_PeriodElapsedCallback 0x1803BF0C 开头的实例判断（0x1803BF0E–0x1803BF14）；判断之内的函数体在 app/app_tasks。
// SDK 弱回调的强定义，HAL_TIM_IRQHandler 在定时器中断里调。
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
    if (htim->Instance == TICK_TIM_INST && period_cb != NULL) {
        period_cb();
    }
}
