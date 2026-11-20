// 状态栏与 In/Out 功率显示。
#pragma once
#include <stdint.h>

// 绘制标题、电池、蓝牙与功率，仅重画变化部分。
void ui_status_bar_draw(void);

// 0x1803CEFC：bars 用完整 32 位比较，合法 0…4；charging 0 或 1，其余值不画。
// asm 的 __ARM_common_switch8 不截断 r3；256…260 不会按 0…4 绘制。
// (140,29) 画 16×8 电池、底色 0x0A94；charging==1 全绿 0x07E0；
// charging==0 时 0 格红 0xF800、1/2 格黄 0xFFE0、3/4 格绿。无返回值、不自行闪烁。
void lcd_show_battery_icon(int32_t bars, int32_t charging);

// ntc_temp_update 0x1804704A–0x18047082 的绘图片段；temp_c 是摄氏度，正常 0…84。
// get_power_on()==0 或 temp_c>=83 不画；否则 (115,26) 画 8×16 温度位图，底色 0x0A94，
// <70 白、70…74 黄、75…82 红。无返回值，不改温度、不关机。
// P12 app_tasks 保留 ADC/查表/恰好 83 度关机编排，并在原位置调用本函数。
void ui_show_temperature(uint8_t temp_c);

// 充电信息页（原 0x18042458 扩展）：电量圆环已贴左，右侧 2×2 网格画电压/电流/功率/输入输出。
// 上排 电压(左)/电流(右)，下排 功率(左)/输入输出(右)。每格 16×16 图标在上、16 号文字在下：
// V 图标 (80,24)/"20.0V" (68,44)，A 图标 (128,24)/" 1.5A" (116,44)，
// 闪电 (80,72)/"%2dw" (76,92)，方框 (128,72)/direction (124,92)，列中心 x=88/x=136。
// 电压/电流读 pd_measurements.bus_mv/bus_ma，均 1 位小数，格式 "%2u.%uV"/"%2u.%uA"（无尾随空格）。
// direction 为零结尾 ASCII，原实参 "In " 或 "Out"，保留尾空格；watts 为整数 W。
// 复用 ui_screens.h 的 ui_power_text[20]，无返回值。
void ui_show_power(const char *direction, int32_t watts);

// 0x180493E8：无参数、无返回值，无条件在 (95,25) 画 16×16 静音位图，0xF800/0x0A94。
// 静音开关的判断由调用方做；关闭时擦除归 P10。
void ui_show_limit_icon(void);

// 0x18049410：无参数、无返回值；读全局 light_state、g_power_w、g_pd_in_mode、g_limit_mode。
// 仅 power_on==1；通常在 (43,24) 画 "%s:%dw   "，字号 16，0xFFFF/0x0A94，标签 "In"/"Out"。
// 输出且亮度>65（RGB 任一 R/G/B/W/C>65）必须先 g_power_w=1，再画 "Out:%dw   "，
// 即使原功率>=50 也走此分支。否则功率>=50 不重画（旧文字不擦）；
// 输出、静音非 0、功率>=10 用 "Out:%d "。最后静音非 0 时画静音图标。
// 伪代码漏掉的 sprintf 可变参数以 asm 为准，r2/r3 是原功率/标签，不能传缺失参数。
void ui_show_inout_power(void);

// 0x180446FC：watts 单位整数 W，direction 同 ui_show_power，无返回值。
// 严格按序 bsp_pwm_fan_init()（0x1803A0DC）、P5 pwm_channel_write(9,0)（0x18048B0C）、ui_show_power。
// 通道 9 虽不写 LED 单路，仍触发风扇刷新及关机五路灭灯；不得删掉。原调用者在 power_on==0 调用。
void ui_show_inout_fan(int32_t watts, const char *direction);

// 状态栏背景重画后使缓存失效。
void ui_status_invalidate(void);
