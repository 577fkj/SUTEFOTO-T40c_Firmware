#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "drivers/lcd/lcd_st7735.c"
static unsigned bytes, blocks, fail, cs_high = 1, cs_rises;
static unsigned raw;
static uint8_t window[11];
static unsigned window_len;
void bsp_gpio_clr(uint8_t pin) { if (pin == PIN_LCD_CS) cs_high = 0; }
void bsp_gpio_set(uint8_t pin) { if (pin == PIN_LCD_CS && !cs_high) { cs_high = 1; if (blocks) ++cs_rises; } }
void bsp_spi_init(void) {}
void bsp_sys_delay_ms(int32_t ms) { (void)ms; }
uint8_t bsp_spi_write_byte(uint8_t data)
{
    assert(window_len < sizeof window);
    window[window_len++] = data;
    return 0;
}
uint8_t bsp_spi_write(uint8_t *data, uint16_t len)
{
    assert(!cs_high);
    if (!raw) {
        assert(len <= 128 && len % 2 == 0);
        for (unsigned i = 0; i < len; i += 2) assert(data[i] == 0x12 && data[i + 1] == 0x34);
    }
    ++blocks; bytes += len; return (uint8_t)fail;
}
static void expect_window(uint8_t x1, uint8_t y1, uint8_t x2, uint8_t y2)
{
    const uint8_t expected[] = {0x2a, 0, x1, 0, x2, 0x2b, 0, y1, 0, y2, 0x2c};
    assert(window_len == sizeof expected && !memcmp(window, expected, sizeof expected));
    window_len = 0;
}
int main(void)
{
    assert(LCD_WIDTH == 160 && LCD_HEIGHT == 80 && LCD_Y_OFFSET == 24);
    assert(LCD_Y_OFFSET + LCD_HEIGHT + 24 == LCD_RAM_HEIGHT);
    lcd_set_window(0, 0, 0, 0);
    expect_window(0, 24, 0, 24);
    lcd_set_window(159, 79, 159, 79);
    expect_window(159, 103, 159, 103);
    lcd_fill(0, 0, 999, 999, 0x1234);
    expect_window(0, 24, 159, 103);
    assert(bytes == 25600 && blocks == 200 && cs_high && cs_rises == 1);
    bytes = blocks = cs_rises = 0;
    lcd_fill(159, 79, 999, 999, 0x1234);
    expect_window(159, 103, 159, 103);
    assert(bytes == 2 && blocks == 1 && cs_high && cs_rises == 1);
    bytes = blocks = cs_rises = 0; fail = 1;
    lcd_fill(0, 0, 159, 79, 0x1234); assert(blocks == 1 && cs_high && cs_rises == 1);
    expect_window(0, 24, 159, 103);
    blocks = 0; lcd_fill(10, 10, 9, 10, 0x1234); assert(!blocks);
    lcd_fill(0, 80, 159, 100, 0x1234);
    lcd_fill(160, 0, 200, 79, 0x1234);
    assert(!blocks && !window_len);
    static const uint8_t data[65536];
    raw = 1; fail = bytes = blocks = cs_rises = 0;
    lcd_write_data(data, sizeof data);
    assert(bytes == sizeof data && blocks == 2 && cs_high && cs_rises == 1);
    fail = 1; bytes = blocks = cs_rises = 0;
    lcd_write_data(data, sizeof data);
    assert(bytes == 65535 && blocks == 1 && cs_high && cs_rises == 1);
    puts("lcd_st7735_check: 160x80 clipping, automatic +24 row offset, block transfers and failure release passed");
}
