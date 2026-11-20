// 特效名绘制；只引用 P1 的 ui_assets.h 定宽原文（P9）。
#pragma once
#include <stdint.h>

// 0x1803D854：在像素坐标 (x,y) 画完整 32 位 index 0…20 对应 ui_fx_names，其它值不画。
// 原文字、空格、大小写、拼写、定宽均保持；size 为字高像素，原调用 12，其余按 lcd_gfx.h。
// bg 为 RGB565 底色，前景固定 0xFFFF；坐标、换行规则同 lcd_show_string。不清屏、无返回值。
void ui_show_fx_name(uint16_t x, uint16_t y, uint32_t index, uint16_t bg, uint8_t size);
