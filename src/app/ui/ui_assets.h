#pragma once
// 界面位图与特效名表，取自原固件。
// 位图格式（lcd_draw_bitmap 0x18045240）：单色，按行存，每行 宽 / 8 字节，每个字节的 bit0 在左；置位的像素画前景色，
// 其余画背景色。原固件给每张位图留了 512 或 1024 字节的定长数组，图像之后全是 0、代码读不到，这里只留图像本身。
//
// | 名字 | 原固件地址 | 宽×高 | 内容 | 使用位置：函数 (x,y)、颜色（RGB565） |
// |---|---|---|---|---|
// | ui_bmp_batt0 | 0x1804ED50 | 16×8 | 电池 0 格 | lcd_show_battery_icon (140,29)，背景 0x0A94，前景 0xF800；第二个参数为 1 时前景一律 0x07E0 |
// | ui_bmp_batt1 | 0x1804EF50 | 16×8 | 电池 1 格 | lcd_show_battery_icon (140,29)，背景 0x0A94，前景 0xFFE0；第二个参数为 1 时前景一律 0x07E0 |
// | ui_bmp_batt2 | 0x1804F150 | 16×8 | 电池 2 格 | lcd_show_battery_icon (140,29)，背景 0x0A94，前景 0xFFE0；第二个参数为 1 时前景一律 0x07E0 |
// | ui_bmp_batt3 | 0x1804F350 | 16×8 | 电池 3 格 | lcd_show_battery_icon (140,29)，背景 0x0A94，前景 0x07E0；第二个参数为 1 时前景一律 0x07E0 |
// | ui_bmp_batt4 | 0x1804F550 | 16×8 | 电池 4 格 | lcd_show_battery_icon (140,29)，背景 0x0A94，前景 0x07E0；第二个参数为 1 时前景一律 0x07E0 |
// | ui_bmp_bt | 0x1804F750 | 8×16 | 蓝牙标志 | ui_status_bar_draw (127,26)，背景 0x0A94，前景 0x001F 或 0xFFFF |
// | ui_bmp_temp | 0x1804F950 | 8×16 | 温度计 | ntc_temp_update (115,26)，背景 0x0A94，前景按温度 0xFFFF / 0xFFE0 / 0xF800 |
// | ui_bmp_power | 0x1804FB50 | 16×16 | 圆圈里的闪电 | ui_show_power (100,45)，背景 0，前景 0xFFFF |
// | ui_bmp_inout | 0x1804FD50 | 16×16 | 两个叠放的方框 | ui_show_power (100,75)，背景 0，前景 0xFFFF |
// | ui_bmp_panel_bri | 0x1804FF50 | 56×64 | 亮度栏（太阳） | ui_page_cct_draw、ui_page_hsi_draw、ui_page_fx_draw、ui_refresh (x=104,y=43)，背景 0，前景 0x7FFF 或 0x0A94 |
// | ui_bmp_panel_cct | 0x18050150 | 56×64 | 色温栏（温度计加太阳） | ui_page_cct_draw、ui_refresh (x=0,y=43)，背景 0，前景 0x7FFF 或 0x0A94 |
// | ui_bmp_panel_gm | 0x18050350 | 48×64 | GM 栏 | ui_page_cct_draw、ui_refresh (x=56,y=43)，背景 0，前景 0x7FFF 或 0x0A94 |
// | ui_bmp_panel_hue | 0x18050550 | 56×64 | 色相栏（云形图标） | ui_page_hsi_draw、ui_refresh (x=0,y=43)，背景 0，前景 0x7FFF 或 0x0A94 |
// | ui_bmp_panel_sat | 0x18050750 | 48×64 | 饱和度栏（半边涂黑的圆） | ui_page_hsi_draw、ui_refresh (x=56,y=43)，背景 0，前景 0x7FFF 或 0x0A94 |
// | ui_bmp_panel_speed | 0x18050950 | 32×64 | 特效速度栏（一对箭头） | ui_page_fx_draw、ui_refresh (x=72,y=43)，背景 0，前景 0x7FFF 或 0x0A94 |
// | ui_bmp_panel_fx | 0x18050B50 | 72×64 | 特效名栏（星形图标） | ui_page_fx_draw、ui_refresh (x=0,y=43)，背景 0，前景 0x7FFF 或 0x0A94 |
// | ui_bmp_panel_r | 0x18050F50 | 32×64 | R 栏 | ui_page_rgb_draw、ui_refresh (x=0,y=43)，背景 0，前景 0x7FFF 或 0x0A94 |
// | ui_bmp_panel_g | 0x18051150 | 32×64 | G 栏 | ui_page_rgb_draw、ui_refresh (x=32,y=43)，背景 0，前景 0x7FFF 或 0x0A94 |
// | ui_bmp_panel_b | 0x18051350 | 32×64 | B 栏 | ui_page_rgb_draw、ui_refresh (x=64,y=43)，背景 0，前景 0x7FFF 或 0x0A94 |
// | ui_bmp_panel_c | 0x18051550 | 32×64 | C 栏 | ui_page_rgb_draw、ui_refresh (x=96,y=43)，背景 0，前景 0x7FFF 或 0x0A94 |
// | ui_bmp_panel_w | 0x18051750 | 32×64 | W 栏 | ui_page_rgb_draw、ui_refresh (x=128,y=43)，背景 0，前景 0x7FFF 或 0x0A94 |
// | ui_bmp_set_mute | 0x18051950 | 40×64 | SET 页开关栏（划掉的风扇） | ui_page_set_draw (4,43)，背景 0，前景 0x7FFF |
// | ui_bmp_set_ver | 0x18051B50 | 112×32 | SET 页版本行（叠层图标） | ui_page_set_draw (44,43)，背景 0，前景 0x0A94 |
// | ui_bmp_set_id | 0x18051D50 | 112×32 | SET 页蓝牙 ID 行 | ui_page_set_draw (44,75)，背景 0，前景 0x0A94 |
// | ui_bmp_charge_ring | 0x18051F50 | 64×64 | 圆环 | lcd_show_charge_percent (25,35)，背景 0，前景 0xFFFF |
// | ui_bmp_title_bar | 0x18052150 | 120×18 | 全 1 的实心块（标题栏底色） | ui_refresh (40,24)，背景 0，前景 0x0A94 |
// | ui_bmp_title_tab | 0x18052350 | 40×18 | 全 1 的实心块（页名底色） | ui_refresh (0,24)，背景 0，前景 0x5DFF |
// | ui_bmp_logo | 0x18052550 | 112×64 | 开机画面 T40c SUTEFOTO | ui_refresh (25,34)，背景 0，前景 0xFFFF |
// | ui_bmp_boot_bar | 0x18052950 | 24×8 | 开机动画的色条（上 4 行实心） | ui_refresh (20/44/68/92/116,58)，背景 0，前景依次 0xF800 0x07E0 0x001F 0xFFFF 0xFFE0，各隔 100 ms |
// | ui_bmp_mute | 0x18052CA8、0x18055318 | 16×16 | 带叉的风扇（原固件里有两份相同的） | ui_show_limit_icon (95,25)，背景 0x0A94，前景 0xF800；key_event_handle (95,25)，背景 0x0A94，前景 0xF800 或 0x0A94 |
// | ui_bmp_unlock | 0x18055518 | 64×64 | 开机解锁提示（旋钮与旋转箭头） | app_power_on (35,35)，背景 0，前景 0xFFFF |
#include <stdint.h>

extern const uint8_t ui_bmp_batt0[16 / 8 * 8];
extern const uint8_t ui_bmp_batt1[16 / 8 * 8];
extern const uint8_t ui_bmp_batt2[16 / 8 * 8];
extern const uint8_t ui_bmp_batt3[16 / 8 * 8];
extern const uint8_t ui_bmp_batt4[16 / 8 * 8];
extern const uint8_t ui_bmp_bt[8 / 8 * 16];
extern const uint8_t ui_bmp_temp[8 / 8 * 16];
extern const uint8_t ui_bmp_power[16 / 8 * 16];
extern const uint8_t ui_bmp_inout[16 / 8 * 16];
extern const uint8_t ui_bmp_panel_bri[56 / 8 * 64];
extern const uint8_t ui_bmp_panel_cct[56 / 8 * 64];
extern const uint8_t ui_bmp_panel_gm[48 / 8 * 64];
extern const uint8_t ui_bmp_panel_hue[56 / 8 * 64];
extern const uint8_t ui_bmp_panel_sat[48 / 8 * 64];
extern const uint8_t ui_bmp_panel_speed[32 / 8 * 64];
extern const uint8_t ui_bmp_panel_fx[72 / 8 * 64];
extern const uint8_t ui_bmp_panel_r[32 / 8 * 64];
extern const uint8_t ui_bmp_panel_g[32 / 8 * 64];
extern const uint8_t ui_bmp_panel_b[32 / 8 * 64];
extern const uint8_t ui_bmp_panel_c[32 / 8 * 64];
extern const uint8_t ui_bmp_panel_w[32 / 8 * 64];
extern const uint8_t ui_bmp_set_mute[40 / 8 * 64];
extern const uint8_t ui_bmp_set_ver[112 / 8 * 32];
extern const uint8_t ui_bmp_set_id[112 / 8 * 32];
extern const uint8_t ui_bmp_charge_ring[64 / 8 * 64];
extern const uint8_t ui_bmp_title_bar[120 / 8 * 18];
extern const uint8_t ui_bmp_title_tab[40 / 8 * 18];
extern const uint8_t ui_bmp_logo[112 / 8 * 64];
extern const uint8_t ui_bmp_boot_bar[24 / 8 * 8];
extern const uint8_t ui_bmp_mute[16 / 8 * 16];
extern const uint8_t ui_bmp_unlock[64 / 8 * 64];

// 特效名：ui_show_fx_name 0x1803D854 按特效序号 0–20 选的字符串，每个 11 个字符。
#define UI_FX_NAME_COUNT    21
extern const char ui_fx_names[UI_FX_NAME_COUNT][12];
