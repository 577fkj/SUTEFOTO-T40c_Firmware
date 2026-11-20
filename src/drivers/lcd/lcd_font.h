#pragma once
// 12/16 点阵 ASCII 字库，原固件 lcd_show_char 0x180429A0 用的表（24 点阵表无任何调用点，已移除）。
// 字模格式：下标 = 字符码 - 0x20，共 95 个字符（0x20–0x7E）；字宽 = 字号 / 2；按列存，每列 ceil(字号 / 8) 字节，
// 每个字节的 bit7 在上，一列画满「字号」个像素后换下一列（每列最后一个字节的低位用不到）。
#include <stdint.h>

extern const uint8_t lcd_font_1206[95][12];
extern const uint8_t lcd_font_1608[95][16];
