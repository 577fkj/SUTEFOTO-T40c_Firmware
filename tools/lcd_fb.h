#pragma once
// 主机 LCD 替身：256×256，不裁剪；先包含本文件，再 #include 被测的 .c，保证面板接口为 static。
#include <stddef.h>
#include <stdint.h>

static uint16_t lcd_fb[256][256];
static uint8_t lcd_fb_window[4];
static uint16_t lcd_fb_x, lcd_fb_y;
static size_t lcd_fb_writes, lcd_fb_windows, lcd_fb_fills;
static uint16_t lcd_fb_fill_rect[4], lcd_fb_fill_color;

static void lcd_fb_clear(uint16_t color)
{
    for (unsigned y = 0; y < 256; ++y)
        for (unsigned x = 0; x < 256; ++x)
            lcd_fb[y][x] = color;
    for (unsigned i = 0; i < 4; ++i) {
        lcd_fb_window[i] = 0;
        lcd_fb_fill_rect[i] = 0;
    }
    lcd_fb_x = lcd_fb_y = 0;
    lcd_fb_writes = lcd_fb_windows = lcd_fb_fills = 0;
    lcd_fb_fill_color = 0;
}

static void lcd_set_window(uint8_t x1, uint8_t y1, uint8_t x2, uint8_t y2)
{
    lcd_fb_window[0] = x1;
    lcd_fb_window[1] = y1;
    lcd_fb_window[2] = x2;
    lcd_fb_window[3] = y2;
    lcd_fb_x = x1;
    lcd_fb_y = y1;
    ++lcd_fb_windows;
}

static void lcd_write_data16(uint16_t data)
{
    lcd_fb[lcd_fb_y][lcd_fb_x] = data;
    ++lcd_fb_writes;
    if (lcd_fb_x == lcd_fb_window[2]) {
        lcd_fb_x = lcd_fb_window[0];
        lcd_fb_y = lcd_fb_y == lcd_fb_window[3] ? lcd_fb_window[1] : (uint16_t)(lcd_fb_y + 1);
    } else {
        ++lcd_fb_x;
    }
}

static void lcd_write_data(const uint8_t *data, uint32_t len)
{
    for (uint32_t i = 0; i + 1 < len; i += 2)
        lcd_write_data16((uint16_t)((uint16_t)data[i] << 8 | data[i + 1]));
}

static void lcd_fill(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2, uint16_t color)
{
    lcd_fb_fill_rect[0] = x1;
    lcd_fb_fill_rect[1] = y1;
    lcd_fb_fill_rect[2] = x2;
    lcd_fb_fill_rect[3] = y2;
    lcd_fb_fill_color = color;
    ++lcd_fb_fills;
    lcd_set_window((uint8_t)x1, (uint8_t)y1, (uint8_t)x2, (uint8_t)y2);
    const uint16_t width = (uint16_t)(x2 - x1 + 1);
    const uint16_t height = (uint16_t)(y2 - y1 + 1);
    for (uint16_t row = 0; row < height; ++row)
        for (uint16_t col = 0; col < width; ++col)
            lcd_write_data16(color);
}
