// 应用初始状态与开关机编排；共享状态及四个函数只在 P12 app_power.c 定义。
#pragma once
#include <stdint.h>

extern int32_t g_boot_state; // 原 RAM 0x148C，初值 0；0 普通、1 等待编码器解锁、2 播放开机动画

enum { APP_BOOT_READY, APP_BOOT_UNLOCKING, APP_BOOT_ANIMATING };
void app_boot_transition(int32_t state);

// 0x1803A448：无参数、无返回值；ui_task 在 GPIO/LCD 初始化与 PWM 脚置低后、ADC 初始化前调用一次。
// 顺序：ui_title_redraw=0、g_save_flag=2、ui_force_redraw=1、g_pd_in_mode=1、背光拉低，
// pd_rx_flag=1、ui_charge_redraw=1、私有 RAM 0x1490 对应字清 0、g_light_updated=1。
// 不清 light_state、输入计时/解锁累计、BSTIM 计数或 g_boot_state；0x1490 无读者，在本文件保留私有写入。
void app_state_init(void);

// 0x1803F0D4：无参数、无返回值；P10 电源长按分支调用。
// 先 light_param_load（P4 负责重试/默认值），置 ui_charge_redraw=1、g_bri_max=LIGHT_BRI_MAX；
// SET/INF 模式改 CCT，旧记录的隐藏状态字段清零。随后背光置高并调 P9 ui_show_unlock。
// 依次 power_state_previous=-1、pd_rx_flag=1、g_limit_mode=0、ui_title_redraw=1，
// 私有 RAM 0x119C 对应字清 0（初值 0、无读者）、g_pd_in_mode=1。
// 不在此处置 power_on/g_boot_state，也不执行动画；P10 在调用前后保持原顺序，参数在显示解锁图标前加载。
void app_power_on(void);

// 0x1803F3FC：无参数、无返回值；先 light_state.power_on=0，复制 g_battery_estimate_pct 到 batt_estimate，
// 无条件 light_param_save，再 g_ntc_comp_coef=0、g_limit_mode=1、lcd_clear_all、关灯并刷新风扇、pd_rx_flag=1。
// 总是拉低背光；最近完整帧过期或状态<0x11 时拉低 PIN_PWR_HOLD；不拉低 PIN_PD_EN。
// 最后 ui_charge_redraw=1、power_state_previous=-1；充电界面的后续处理仍由 P11 完成。
// 不清 g_boot_state、不恢复补偿系数、不添加保存限频或参数已加载检查（B11 等原版行为）。
void app_power_off(void);

// 0x1803F45C：无参数、无返回值；只由 BSTIM 解锁超时路径调用，不保存参数。
// 顺序：lcd_clear_all、power_on=0、g_ntc_comp_coef=0、g_limit_mode=1、PIN_PD_EN 拉低、
// 关灯并刷新风扇、背光拉低、pd_rx_flag=1、PIN_PWR_HOLD 拉低、ui_charge_redraw=1、
// power_state_previous=-1、g_boot_state=0。调用后返回；不新增睡眠或 SPI/ADC/DMA 反初始化。
// 关机低功率路径的保存/断电属于 P11 battery_power_manage，不能在这里重复。
void app_shutdown(void);

// 在 UI 任务检查 5 秒解锁期限，避免中断内操作 LCD。
void app_boot_poll(void);
