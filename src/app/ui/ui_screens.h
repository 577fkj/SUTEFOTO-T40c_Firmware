// 解锁图标、开机动画、充电百分比画面（P9）。
#pragma once
#include <stdint.h>

// 原固件 RAM 0x9648，20 字节、初值全 0；只在 ui_screens.c 定义，ui_status.c 也用它。
extern char ui_power_text[20];

// RAM 0x14BC，int32_t、初值 0；只在 ui_screens.c 定义。
// P12 app_state_init / app_power_on / app_power_off / app_shutdown 置 1，P11 battery_power_manage 也可置 1；
// lcd_show_charge_percent 消费后清 0。不得改成每次总清屏。
extern int32_t ui_charge_redraw;

// app_power_on 0x1803F10A–0x1803F122 绘图片段：在 (35,11) 画 64×64 解锁位图，白/黑。
// 无参数、无返回值；不清屏、不点背光、不加载参数、不计转动/超时，编排归 P12/P10。
void ui_show_unlock(void);

// ui_refresh 0x1803DDDC–0x1803DE84 动画片段：清屏，(25,10) 画 112×64 白色 logo；
// 忙等 100 ms，再 (20,34) 画 24×8 红条，每隔 100 ms 在 x=44/68/92/116 画绿/蓝/白/黄条。
// 底色均黑，最后忙等 800 ms；用 bsp_sys_delay_ms，总延时 1300 ms。
// 无参数、无返回值；不清 g_boot_state/光标、不初始化风扇、不管理电池，P10 在返回后继续原编排。
void ui_show_boot_animation(void);

// 0x1803CF9C：percent 为整数 %，正常 0…100；原值直接 "%3d%%"、不钳位。
// ui_charge_redraw 非 0 时清屏并在 (2,8) 画白色圆环，随后刷新百分比。
// 每次在 (16,32) 画白/黑、16 号百分比，无返回值。
void lcd_show_charge_percent(int32_t percent);
