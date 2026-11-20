#pragma once
// BSTIM 周期中断（约 0.49 s 一拍）：启动、停止、周期回调转发。
// 定时器句柄（原固件 htim_bstim，RAM 0x94F0）在 bsp_timer.c 内，参数全部来自 board_config.h 的 TICK_TIM_*。

// = 原固件 app_bstim_init 0x18049F38：填句柄（实例、Prescaler、Period、ClockDivision、CounterMode），HAL_TIM_Init，HAL_TIM_Base_Start_IT。
// 原固件里由 app_adc_init 0x18041168 在末尾调用（本工程：bsp_adc_init()）。
void bsp_timer_init(void);

// = 原固件 app_bstim_deinit 0x18049F24（ota_enter 0x18046BCC 调用）：先 HAL_TIM_DeInit，后 HAL_TIM_Base_Stop_IT，顺序照原固件。
void bsp_timer_deinit(void);

// 注册周期回调。bsp_timer.c 给出 SDK 弱回调 HAL_TIM_PeriodElapsedCallback(htim) 的强定义：
// 只在 htim->Instance 是 BSTIM（TICK_TIM_INST）时调 cb，即原固件 0x1803BF0C 开头的那个判断；没注册（NULL）时不调用。
// cb 在 BSTIM 中断上下文执行。原固件 HAL_TIM_PeriodElapsedCallback 0x1803BF0C 判断之内的函数体属于 app/app_tasks。
void bsp_timer_set_callback(void (*cb)(void));
