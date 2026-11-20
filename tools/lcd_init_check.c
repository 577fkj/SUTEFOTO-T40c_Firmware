#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include "drivers/lcd/lcd_st7735.c"

static bool data_mode, selected, reset_high, display_on;
static unsigned delays, delay_ms, pixel_bytes, display_on_count;
static uint8_t command;

void bsp_spi_init(void) { reset_high = true; }
void bsp_gpio_set(uint8_t pin)
{
    assert(pin != PIN_LCD_BL);
    if (pin == PIN_LCD_DC) data_mode = true;
    if (pin == PIN_LCD_CS) selected = false;
    if (pin == PIN_LCD_RST) reset_high = true;
}
void bsp_gpio_clr(uint8_t pin)
{
    if (pin == PIN_LCD_DC) data_mode = false;
    if (pin == PIN_LCD_CS) selected = true;
    if (pin == PIN_LCD_RST) reset_high = false;
}
void bsp_sys_delay_ms(int32_t ms)
{
    assert(ms == (delays == 0 ? 10 : 120));
    assert(reset_high == (delays != 0));
    if (delays == 2) assert(command == 0x11);
    delay_ms += (unsigned)ms;
    ++delays;
}
uint8_t bsp_spi_write_byte(uint8_t value)
{
    assert(selected);
    if (!data_mode) {
        command = value;
        if (command == 0x29) {
            assert(pixel_bytes == LCD_WIDTH * LCD_HEIGHT * 2);
            display_on = true;
            ++display_on_count;
        }
    }
    return 0;
}
uint8_t bsp_spi_write(uint8_t *data, uint16_t length)
{
    assert(selected && data_mode && command == 0x2c && !display_on);
    for (unsigned i = 0; i < length; ++i) assert(data[i] == 0);
    pixel_bytes += length;
    return 0;
}
int main(void)
{
    lcd_init();
    assert(delays == 3 && delay_ms == 250 && display_on_count == 1);
    assert(pixel_bytes == LCD_WIDTH * LCD_HEIGHT * 2 && !selected);
    puts("lcd_init_check: 10ms reset pulse, 120ms recovery/sleep-out waits and single pre-display clear passed");
}
