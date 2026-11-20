// 灯光页面与设备信息页面。
#pragma once
#include "app/light/light_param.h"

// 原固件 RAM 0x965C，20 字节、初值全 0；只在 ui_pages.c 定义一次。
// 页面共用，不改成每页一份局部缓冲。
extern char ui_value_text[20];

// 在 y=19 绘制 61 像素高面板，保留原 64 行位图的图标与底部圆角。
void ui_panel_draw(uint8_t x, uint16_t width, uint16_t color, const uint8_t *bitmap);

// 页面绘制只读取应用状态，不改变输入参数。
// 只画标题/数值区：不清屏、不画标题栏底块、不移动光标。
// RGB565：标题底 0x5DFF，非选中栏 0x0A94，初始选中栏 0x7FFF，数字白 0xFFFF。
// CCT/HSI/FX 仅 g_limit_mode==1 时把亮度数字画红 0xF800；RGB 静态页仅 R 数字按此变红。

// 0x1803D008：亮度 0…100 %、色温 2800…10000 K、GM -10…+10。
// 标题 " CCT "；亮度 "%3d%%"；色温 10000 用 "%d"、其余 " %d"，单位 "K"；GM "%2d "。
void ui_page_cct_draw(void);

// 0x1803D178：亮度 0…100 %、色相 0…359 度、饱和度 0…100 %。
// 标题 " HSI "；亮度 "%3d%%"，色相和饱和度均 "%3d"。
void ui_page_hsi_draw(void);

// 0x1803D2A8：R/G/B/C/W 为 0…100 %，显示顺序 R、G、B、C、W，均 "%3d"。
// 标题 " RGB "；C 读参数 16（冷白）、W 读参数 15（暖白）。
void ui_page_rgb_draw(void);

// 0x1803D5AC：亮度 0…100 %、速度 1…10、特效序号 0…20。
// 标题 " FX  "；亮度 "%3d%%"、速度 "%2d"；调 ui_show_fx_name(1,34,index,0,12)。
void ui_page_fx_draw(void);

// 复用 CCT 三栏布局：左静音、中 USB-C IN/OUT、右蓝牙；光标 0/1/2 高亮对应面板。
void ui_page_set_draw(void);
// 左右各两条原 INF 纹理信息栏；左侧显示电压/温度，右侧显示版本/广播名。
void ui_page_inf_draw(void);
// INF 页停留时按 UI 采样周期刷新电池电压与当前温度。
void ui_page_inf_measurements_draw(void);

// 0x1803F08C：state 非空且为原 light_state 布局，仅从 state->mode 读取待画模式。
// 开机时绘制 state->mode 对应页面；未识别的 mode 不绘制。
void ui_page_draw(const light_state_t *state);
