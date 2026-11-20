// 系统杂项：独立看门狗、TRNG 随机数、毫秒节拍、忙等延时。接口见 bsp_sys.h。
#include "bsp_sys.h"
#include "lsiwdg.h"
#include "lstrng.h"
#include "platform.h"
#include "systick.h"
#include "cpu.h"

// 看门狗初始化使用 SDK 官方 HAL，不保留旧固件的中断屏蔽差异。
void bsp_sys_wdt_init(uint32_t load)
{
    HAL_IWDG_Init(load);
}

// 任务喂狗沿用 SDK 官方刷新实现。
void bsp_sys_wdt_feed(void)
{
    HAL_IWDG_Refresh();
}

// = 原固件对 HAL_TRNG_Init 0x1803C118 的调用。
void bsp_sys_trng_init(void)
{
    HAL_TRNG_Init();
}

// = 原固件 ls_rand 0x1804599C。
int32_t bsp_sys_rand(void)
{
    uint32_t v = 100;   // 0x1804599E：调用前先置 100；HAL 的返回值不检查
    HAL_TRNG_GenerateRandomNumber(&v);
    return (int32_t)v;
}

static uint32_t (*tick_callback)(void);
static uint32_t tick_offset_ms;

void bsp_sys_set_tick_callback(uint32_t (*callback)(void))
{
    tick_offset_ms = bsp_sys_tick_ms() - callback();
    tick_callback = callback;
}

// SDK 的 systick_start() 在每次深睡唤醒时清零；APP 注册包含睡眠补偿的时钟。
uint32_t bsp_sys_tick_ms(void)
{
    return tick_callback ? tick_offset_ms + tick_callback() : systick_get_value();
}

// = 原固件 tick_elapsed_ms 0x18049EC0。先取当前计数再判 start；比较是无符号的（0x18049ECE bcs）。
uint32_t bsp_sys_tick_elapsed_ms(uint32_t start)
{
    return bsp_sys_tick_ms() - start;
}

// = 原固件 app_delay_ms 0x1803A3A8。循环变量与比较是有符号的（0x1803A3BE blt）。
void bsp_sys_delay_ms(int32_t ms)
{
    for (int32_t i = 0; i < ms; i++) {
        DELAY_US(1000);     // = arm_cm_delay_asm(12800)：原固件 0x1803A3AC–0x1803A3B6 的常量 25 << 9（HCLK 64 MHz）
    }
}

uint32_t bsp_sys_enter_critical(void) { return enter_critical(); }
void bsp_sys_exit_critical(uint32_t state) { exit_critical(state); }

void bsp_sys_reset(uint32_t reason) { platform_reset(reason); }
