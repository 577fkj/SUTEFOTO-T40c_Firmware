#pragma once
// 系统杂项：独立看门狗、TRNG 随机数、毫秒节拍、忙等延时。
// bsp_sys_reset 转发至 SDK platform_reset；断言复位在 bsp_dbg.c。
#include <stdint.h>

// 启动看门狗使用 SDK 官方 HAL_IWDG_Init(load)。
void bsp_sys_wdt_init(uint32_t load);

// 喂狗使用 SDK 官方 HAL_IWDG_Refresh()；供 APP 空闲任务、Recovery 和本地维护调用。
void bsp_sys_wdt_feed(void);

// = HAL_TRNG_Init()。应用侧唯一的调用点：fx_task 0x18048964 在任务入口 0x1804896A 调一次，不配对 DeInit。
void bsp_sys_trng_init(void);

// 取 32 位随机数 = 原固件 ls_rand 0x1804599C：局部变量先置 100，HAL_TRNG_GenerateRandomNumber(&v)，返回 v。
// 不检查 HAL 的返回值，本函数不做 TRNG 初始化。调用者：fx_render 0x18048700、fx_next_segment 0x18048DF4。
// 返回值有符号：原固件的 18 个调用点全部对它做有符号取模（__aeabi_idivmod 0x18002030，或 0x1804924A、0x180492A2 处内联的 % 4）。
int32_t bsp_sys_rand(void);

// 启动时注册非空毫秒时钟，切换时保留当前计时起点；回调须可在中断中调用。
void bsp_sys_set_tick_callback(uint32_t (*callback)(void));

// 32 位毫秒计时：APP 使用含睡眠补偿的 RTOS 时钟（10 ms 分辨率）；
// 未注册回调的启动阶段及裸机 Recovery 使用 SDK SysTick（1 ms）。
uint32_t bsp_sys_tick_ms(void);

// 从 start 起经过的毫秒数；无符号差值正确处理零起点和一次回绕。
uint32_t bsp_sys_tick_elapsed_ms(uint32_t start);

// 忙等 ms 毫秒 = 原固件 app_delay_ms 0x1803A3A8：循环 ms 次 arm_cm_delay_asm(12800)（64 MHz 下每次 1 ms），不让出 CPU；
// ms <= 0 时立即返回。调用者：LCD_Init 0x1803CA88、ui_refresh 0x1803DDC0。
void bsp_sys_delay_ms(int32_t ms);

uint32_t bsp_sys_enter_critical(void);
void bsp_sys_exit_critical(uint32_t state);

void bsp_sys_reset(uint32_t reason);
