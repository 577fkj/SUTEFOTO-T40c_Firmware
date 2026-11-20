// 主机自检：检查字库与位图的编译结果及两种像素格式的解码结果。
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "app/ui/ui_assets.c"
#include "drivers/lcd/lcd_font.c"

// 字模：按列存，每列 ceil(字号 / 8) 字节，bit7 在上（lcd_show_char 0x180429A0）
static int glyph_pixel(const uint8_t *glyph, int size, int x, int y)
{
    return glyph[x * ((size + 7) / 8) + y / 8] >> (7 - y % 8) & 1;
}

// 位图：按行存，每行 宽 / 8 字节，bit0 在左（lcd_draw_bitmap 0x18045240）
static int bitmap_pixel(const uint8_t *bmp, int w, int x, int y)
{
    return bmp[y * (w / 8) + x / 8] >> (x % 8) & 1;
}

int main(void)
{
    static const char *const four[12] = {       // 12 点阵的 '4'
        "......", "......", "...##.", "..###.", "..###.", ".####.",
        "##.##.", "######", "...##.", "..####", "......", "......",
    };
    static const char *const batt2[8] = {       // 电池 2 格
        "..#############.", ".#.............#", "##.......##.##.#", "##.......##.##.#",
        "##.......##.##.#", "##.......##.##.#", ".#.............#", "..#############.",
    };
    for (int y = 0; y < 12; y++)
        for (int x = 0; x < 6; x++)
            assert(glyph_pixel(lcd_font_1206['4' - 0x20], 12, x, y) == (four[y][x] == '#'));
    for (int y = 0; y < 8; y++)
        for (int x = 0; x < 16; x++)
            assert(bitmap_pixel(ui_bmp_batt2, 16, x, y) == (batt2[y][x] == '#'));

    assert(sizeof ui_bmp_logo == 112 / 8 * 64 && sizeof ui_bmp_panel_fx == 72 / 8 * 64);
    assert(sizeof ui_fx_names == 21 * 12);
    assert(strcmp(ui_fx_names[0], "1.Lightning") == 0 && strcmp(ui_fx_names[20], "21. CANDLE ") == 0);
    puts("assets_check 通过");
    return 0;
}
