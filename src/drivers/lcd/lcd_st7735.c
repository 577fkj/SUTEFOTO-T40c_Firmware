// ST7735S 面板（160×80 可见区域，SPI2 单线只发）驱动。
// 原固件：LCD_Init 0x1803CA88、LCD_Fill 0x1803CA28、lcd_set_window 0x18048D48、
// lcd_write_cmd 0x1803D812、lcd_write_data8 0x1803D7F4、lcd_write_data16 0x1803D830。
// 控制流、字节序列、CS / DC 时序逐条照原固件（伪代码 + asm 核对）。
#include "config/board_config.h"
#include "bsp/bsp_gpio.h"
#include "bsp/bsp_spi.h"
#include "bsp/bsp_sys.h"
#include "drivers/lcd/lcd_st7735.h"

// 写命令 = 原固件 lcd_write_cmd 0x1803D812：CS 低、DC 低（命令）、发一个字节、CS 高。
// bsp_spi_write_byte 的返回值（HAL_SPI_Transmit 的状态）原固件不看。
static void lcd_write_cmd(uint8_t cmd)
{
    bsp_gpio_clr(PIN_LCD_CS);
    bsp_gpio_clr(PIN_LCD_DC);
    bsp_spi_write_byte(cmd);
    bsp_gpio_set(PIN_LCD_CS);
}

// 写 1 字节数据 = 原固件 lcd_write_data8 0x1803D7F4：CS 低、DC 高、发一个字节、CS 高。
static void lcd_write_data8(uint8_t data)
{
    bsp_gpio_clr(PIN_LCD_CS);
    bsp_gpio_set(PIN_LCD_DC);
    bsp_spi_write_byte(data);
    bsp_gpio_set(PIN_LCD_CS);
}

// 缩短硬复位脉冲，保留恢复等待；显存只需在 DISPON 前清屏一次。
void lcd_init(void)
{
    bsp_spi_init();
    bsp_gpio_clr(PIN_LCD_RST);
    bsp_sys_delay_ms(LCD_RESET_PULSE_MS);
    bsp_gpio_set(PIN_LCD_RST);
    bsp_sys_delay_ms(LCD_RESET_MS);
    lcd_write_cmd(0x11);                    // SLPOUT
    bsp_sys_delay_ms(LCD_RESET_MS);
    lcd_write_cmd(0xB1);                    // FRMCTR1（原固件三组参数相同：5, 60, 60）
    lcd_write_data8(0x05);
    lcd_write_data8(0x3C);
    lcd_write_data8(0x3C);
    lcd_write_cmd(0xB2);                    // FRMCTR2
    lcd_write_data8(0x05);
    lcd_write_data8(0x3C);
    lcd_write_data8(0x3C);
    lcd_write_cmd(0xB3);                    // FRMCTR3（正常 + 空闲两种速率，共 6 个参数）
    lcd_write_data8(0x05);
    lcd_write_data8(0x3C);
    lcd_write_data8(0x3C);
    lcd_write_data8(0x05);
    lcd_write_data8(0x3C);
    lcd_write_data8(0x3C);
    lcd_write_cmd(0xB4);                    // INVCTR：不反色
    lcd_write_data8(0x03);
    lcd_write_cmd(0xC0);                    // PWCTR1
    lcd_write_data8(0x28);
    lcd_write_data8(0x08);
    lcd_write_data8(0x04);
    lcd_write_cmd(0xC1);                    // PWCTR2
    lcd_write_data8(0xC0);
    lcd_write_cmd(0xC2);                    // PWCTR3
    lcd_write_data8(0x0D);
    lcd_write_data8(0x00);
    lcd_write_cmd(0xC3);                    // PWCTR4
    lcd_write_data8(0x8D);
    lcd_write_data8(0x2A);
    lcd_write_cmd(0xC4);                    // PWCTR5
    lcd_write_data8(0x8D);
    lcd_write_data8(0xEE);
    lcd_write_cmd(0xC5);                    // VCOMCTR1
    lcd_write_data8(0x1A);
    lcd_write_cmd(0x36);                    // MADCTL：横屏（行列交换）
    lcd_write_data8(LCD_MADCTL);
    lcd_write_cmd(0xE0);                    // GMCTRP1（正伽马 16 个参数）
    lcd_write_data8(0x04);
    lcd_write_data8(0x22);
    lcd_write_data8(0x07);
    lcd_write_data8(0x0A);
    lcd_write_data8(0x2E);
    lcd_write_data8(0x30);
    lcd_write_data8(0x25);
    lcd_write_data8(0x2A);
    lcd_write_data8(0x28);
    lcd_write_data8(0x26);
    lcd_write_data8(0x2E);
    lcd_write_data8(0x3A);
    lcd_write_data8(0x00);
    lcd_write_data8(0x01);
    lcd_write_data8(0x03);
    lcd_write_data8(0x13);
    lcd_write_cmd(0xE1);                    // GMCTRN1（负伽马 16 个参数）
    lcd_write_data8(0x04);
    lcd_write_data8(0x16);
    lcd_write_data8(0x06);
    lcd_write_data8(0x0D);
    lcd_write_data8(0x2D);
    lcd_write_data8(0x26);
    lcd_write_data8(0x23);
    lcd_write_data8(0x27);
    lcd_write_data8(0x27);
    lcd_write_data8(0x25);
    lcd_write_data8(0x2D);
    lcd_write_data8(0x3B);
    lcd_write_data8(0x00);
    lcd_write_data8(0x01);
    lcd_write_data8(0x04);
    lcd_write_data8(0x13);
    lcd_write_cmd(0x2A);                    // COLADDRSET：初始窗口 x 0…127
    lcd_write_data8(0x00);
    lcd_write_data8(0x00);
    lcd_write_data8(0x00);
    lcd_write_data8(LCD_RAM_HEIGHT - 1);
    lcd_write_cmd(0x2B);                    // ROWADDRSET：初始窗口 y 0…159
    lcd_write_data8(0x00);
    lcd_write_data8(0x00);
    lcd_write_data8(0x00);
    lcd_write_data8(LCD_WIDTH - 1);
    lcd_write_cmd(0x3A);                    // COLMOD：16 位 / 像素
    lcd_write_data8(LCD_COLMOD);
    lcd_fill(0, 0, LCD_WIDTH - 1, LCD_HEIGHT - 1, 0x0000);
    lcd_write_cmd(0x29);                    // DISPON
}

// 可见区域坐标含端点；绘图层负责裁剪，硬件行偏移只在此处添加。
void lcd_set_window(uint8_t x1, uint8_t y1, uint8_t x2, uint8_t y2)
{
    lcd_write_cmd(0x2A);
    lcd_write_data8(0x00);
    lcd_write_data8(x1);
    lcd_write_data8(0x00);
    lcd_write_data8(x2);
    lcd_write_cmd(0x2B);
    lcd_write_data8(0x00);
    lcd_write_data8((uint8_t)(y1 + LCD_Y_OFFSET));
    lcd_write_data8(0x00);
    lcd_write_data8((uint8_t)(y2 + LCD_Y_OFFSET));
    lcd_write_cmd(0x2C);                    // RAMWR：之后写入的像素进窗口
}

// 写像素 = 原固件 lcd_write_data16 0x1803D830：高字节在前。
void lcd_write_data16(uint16_t data)
{
    bsp_gpio_clr(PIN_LCD_CS);
    bsp_gpio_set(PIN_LCD_DC);
    bsp_spi_write_byte((uint8_t)(data >> 8));
    bsp_spi_write_byte((uint8_t)data);
    bsp_gpio_set(PIN_LCD_CS);
}

// 批量数据：CS / DC 只在整块首尾各操作一次，中间按 HAL 单次最大长度连发。
// 字节序由调用者保证（RGB565 高字节在前），分块间 CS 不释放。
void lcd_write_data(const uint8_t *data, uint32_t len)
{
    bsp_gpio_clr(PIN_LCD_CS);
    bsp_gpio_set(PIN_LCD_DC);
    while (len) {
        uint16_t chunk = (len > 0xFFFFu) ? 0xFFFFu : (uint16_t)len;
        if (bsp_spi_write((uint8_t *)data, chunk) != 0) break;
        data += chunk;
        len -= chunk;
    }
    bsp_gpio_set(PIN_LCD_CS);
}

// 填矩形：开窗后把颜色展开成字节块连发，避免逐像素的 CS 翻转与 HAL 调用开销。
void lcd_fill(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2, uint16_t color)
{
    if (x1 > x2 || y1 > y2 || x1 >= LCD_WIDTH || y1 >= LCD_HEIGHT) return;
    if (x2 >= LCD_WIDTH) x2 = LCD_WIDTH - 1;
    if (y2 >= LCD_HEIGHT) y2 = LCD_HEIGHT - 1;
    lcd_set_window((uint8_t)x1, (uint8_t)y1, (uint8_t)x2, (uint8_t)y2);
    static uint8_t buf[64 * 2] __attribute__((section("DMARAM"))); // 64 像素直接供 DMA 读取。
    for (uint16_t i = 0; i < 64; ++i) {
        buf[i * 2] = (uint8_t)(color >> 8);
        buf[i * 2 + 1] = (uint8_t)color;
    }
    uint32_t total = (uint32_t)(x2 - x1 + 1) * (y2 - y1 + 1);
    bsp_gpio_clr(PIN_LCD_CS);
    bsp_gpio_set(PIN_LCD_DC);
    while (total) {
        uint16_t n = (total > 64) ? 64 : (uint16_t)total;
        if (bsp_spi_write(buf, (uint16_t)(n * 2)) != 0) break;
        total -= n;
    }
    bsp_gpio_set(PIN_LCD_CS);
}
