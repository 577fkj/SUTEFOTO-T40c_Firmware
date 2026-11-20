#pragma once
// LCD 绘制原语：字符串、单色位图、清屏、清数值区。都经 lcd_st7735.h 的 lcd_set_window / lcd_write_data16 / lcd_fill 写屏。
// 坐标从可见区域左上角 (0,0) 开始，范围为 160×80，颜色为 RGB565。
// 顶部不可见区域的偏移由底层统一添加。矩形填充直接用 lcd_st7735.h 的 lcd_fill。
#include <stdint.h>

// 画字符串 = 原固件 LCD_ShowString 0x1803D6D0（本工程重写：缓冲连发、越界裁剪）。
// x, y：第一个字符的左上角；s：以 0 结尾的字符串；size：字号（字高，像素），字宽 = size / 2；
// fg / bg：笔画的颜色 / 底色，每个字符的整格都画。
// size 不是 12 / 16 时按 16（原固件另有 24 点阵，无任何调用点，已随字库移除）。对每个字符依次：
//   1. x + size / 2 > LCD_WIDTH 时换行：x 回到起始的 x，y += size；
//   2. y + size > LCD_HEIGHT 时结束；
//   3. 字符码在 0x20–0x7E 内：画这个字符（lcd_show_char），x += size / 2，取下一个字符；否则跳过。
// lcd_show_char = 原固件 0x180429A0 的重写：字模取 lcd_font.h 的 lcd_font_1206 / lcd_font_1608[(字符码 - 0x20)]；
// 字模共 ceil(size / 8) × (size / 2) 字节，按列展开到像素缓冲后整块连发（见 lcd_gfx.c）。
void lcd_show_string(uint16_t x, uint16_t y, const char *s, uint8_t size, uint16_t fg, uint16_t bg);

// 画单色位图 = 原固件 lcd_draw_bitmap 0x18045240。
// x, y：左上角；w, h：宽、高（像素）；位为 1 的点写 fg，为 0 的点写 bg；
// data：按行存，每行 ceil(w / 8) 字节，每字节的 bit0 是最左边的点（位图资源见 app/ui/ui_assets.h）。
// 右侧和底部超出可见区域的像素会裁剪，源数据仍按原始行宽取点。
void lcd_draw_bitmap(uint8_t x, uint8_t y, uint16_t w, uint16_t h, uint16_t fg, uint16_t bg, const uint8_t *data);

// 清整个可见区域。
void lcd_clear_all(void);

// 从 LCD_BODY_Y 开始清除数值区，保留标题栏。
void lcd_clear_body(void);
