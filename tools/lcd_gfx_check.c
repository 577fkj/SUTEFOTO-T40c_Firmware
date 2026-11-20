#include <assert.h>
#include <stdio.h>
#include "lcd_fb.h"
#include "drivers/lcd/lcd_font.c"
#include "drivers/lcd/lcd_gfx.c"
int main(void)
{
    lcd_fb_clear(123);
    lcd_clear_all(); assert(lcd_fb_writes == 160 * 80 && lcd_fb[79][159] == 0 && lcd_fb[80][0] == 123 && lcd_fb[0][160] == 123);
    lcd_fb_clear(123);
    lcd_clear_body();
    assert(lcd_fb_fill_rect[1] == 18 && lcd_fb_writes == 160 * (80 - 18));
    assert(lcd_fb[17][0] == 123 && lcd_fb[18][0] == 0 && lcd_fb[79][159] == 0 && lcd_fb[80][0] == 123);
    lcd_fb_clear(0);
    lcd_show_string(0, 68, "A", 12, 0xffff, 0);
    assert(lcd_fb_writes == 72 && lcd_fb_windows == 1);
    for (unsigned col = 0; col < 6; ++col)
        for (unsigned row = 0; row < 12; ++row)
            assert(lcd_fb[68 + row][col] == ((lcd_font_1206['A' - 32][col * 2 + row / 8] & (0x80 >> (row % 8))) ? 0xffff : 0));
    lcd_fb_clear(0);
    lcd_show_string(0, 69, "A", 12, 1, 0);
    lcd_show_string(0, 80, "A", 12, 1, 0);
    assert(!lcd_fb_writes && !lcd_fb_windows);
    lcd_fb_clear(0); lcd_show_string(0, 0, "\x01\xff" "A", 16, 1, 0); assert(lcd_fb_writes == 128);
    uint8_t bitmap[] = {0xff, 0xff, 0xff, 0xff};
    lcd_fb_clear(0); lcd_draw_bitmap(158, 79, 9, 2, 1, 0, bitmap);
    assert(lcd_fb_writes == 2 && lcd_fb[79][159] == 1 && lcd_fb[80][0] == 0);
    lcd_fb_clear(0); lcd_draw_bitmap(0, 80, 9, 2, 1, 0, bitmap);
    assert(!lcd_fb_writes && !lcd_fb_windows);
    lcd_fb_clear(0); lcd_show_string(0, 0, "MW", 16, 1, 0);
    for (unsigned col = 0; col < 8; ++col)
        for (unsigned row = 0; row < 16; ++row) {
            uint8_t m = lcd_font_1608['M' - 32][col * 2 + row / 8];
            uint8_t w = lcd_font_1608['W' - 32][col * 2 + row / 8];
            assert(lcd_fb[row][col] == ((m & (0x80 >> (row % 8))) ? 1 : 0));
            assert(lcd_fb[row][8 + col] == ((w & (0x80 >> (row % 8))) ? 1 : 0));
        }
    puts("lcd_gfx_check: clipping, bottom row, invalid text and batched windows passed");
}
