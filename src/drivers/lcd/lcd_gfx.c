// LCD 绘制按窗口组织：先在缓冲区展开像素，再开窗整块连发，避免逐像素阻塞发送。
#include "drivers/lcd/lcd_gfx.h"
#include "drivers/lcd/lcd_font.h"
#include "drivers/lcd/lcd_st7735.h"
#include "config/board_config.h"

// 仅 UI 任务绘制，静态缓冲区可复用。RAM 紧张，字符与位图共用 64 像素小缓冲：
// 像素展开后写满即发，块间 CS 释放不影响 ST7735 的 RAMWR 续写。
#define LCD_PX_CHUNK 64u
static uint8_t s_px_buf[LCD_PX_CHUNK * 2] __attribute__((section("DMARAM")));
static uint16_t s_px_len;

static void lcd_px_flush(void)
{
    if (s_px_len) {
        lcd_write_data(s_px_buf, (uint32_t)s_px_len * 2);
        s_px_len = 0;
    }
}

static void lcd_px_push(uint16_t color)
{
    s_px_buf[s_px_len * 2] = (uint8_t)(color >> 8);
    s_px_buf[s_px_len * 2 + 1] = (uint8_t)color;
    if (++s_px_len >= LCD_PX_CHUNK) lcd_px_flush();
}

static void lcd_show_char(uint16_t x, uint16_t y, uint8_t ch, uint8_t size,
                          uint16_t fg, uint16_t bg)
{
    if (ch < 0x20 || ch > 0x7e || x >= LCD_WIDTH || y >= LCD_HEIGHT) return;
    const uint8_t *glyph;
    switch (size) {
    case 12: glyph = lcd_font_1206[ch - 0x20]; break;
    case 16: glyph = lcd_font_1608[ch - 0x20]; break;
    default: return;
    }
    uint16_t width = size / 2;
    uint16_t height = size;
    if (x + width > LCD_WIDTH) width = LCD_WIDTH - x;
    if (y + height > LCD_HEIGHT) height = LCD_HEIGHT - y;
    lcd_set_window((uint8_t)x, (uint8_t)y,
                   (uint8_t)(x + width - 1), (uint8_t)(y + height - 1));
    for (uint16_t row = 0; row < height; ++row) {
        for (uint16_t col = 0; col < width; ++col) {
            uint8_t bits = glyph[col * ((size + 7) / 8) + row / 8];
            lcd_px_push((bits & (0x80u >> (row % 8))) ? fg : bg);
        }
    }
    lcd_px_flush();
}

void lcd_show_string(uint16_t x, uint16_t y, const char *s, uint8_t size,
                     uint16_t fg, uint16_t bg)
{
    if (!s || x >= LCD_WIDTH || y >= LCD_HEIGHT) return;
    if (size != 12 && size != 16) size = 16;
    uint16_t start = x;
    while (*s) {
        uint8_t ch = (uint8_t)*s++;
        if (ch < 0x20 || ch > 0x7e) continue;
        if (x + size / 2 > LCD_WIDTH) { x = start; y += size; }
        if (y + size > LCD_HEIGHT) return;
        lcd_show_char(x, y, ch, size, fg, bg);
        x += size / 2;
    }
}

void lcd_draw_bitmap(uint8_t x, uint8_t y, uint16_t w, uint16_t h,
                     uint16_t fg, uint16_t bg, const uint8_t *data)
{
    if (!data || !w || !h || x >= LCD_WIDTH || y >= LCD_HEIGHT) return;
    uint32_t stride = ((uint32_t)w + 7) / 8;
    uint16_t width = w > LCD_WIDTH - x ? LCD_WIDTH - x : w;
    uint16_t height = h > LCD_HEIGHT - y ? LCD_HEIGHT - y : h;
    lcd_set_window(x, y, (uint8_t)(x + width - 1), (uint8_t)(y + height - 1));
    for (uint16_t row = 0; row < height; ++row) {
        for (uint16_t col = 0; col < width; ++col) {
            uint8_t bits = data[row * stride + col / 8];
            lcd_px_push((bits & (1u << (col % 8))) ? fg : bg);
        }
    }
    lcd_px_flush();
}

void lcd_clear_all(void) { lcd_fill(0, 0, LCD_WIDTH - 1, LCD_HEIGHT - 1, 0); }
void lcd_clear_body(void) { lcd_fill(0, LCD_BODY_Y, LCD_WIDTH - 1, LCD_HEIGHT - 1, 0); }
