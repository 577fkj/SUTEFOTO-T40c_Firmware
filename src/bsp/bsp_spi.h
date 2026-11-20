#pragma once
// SPI2（LCD，单线只发）：端口初始化、单字节阻塞发送、中断方式发送。
// SPI 句柄（原固件 hspi_lcd，RAM 0x96A8）在 bsp_spi.c 内，参数全部来自 board_config.h 的 LCD_SPI_*、PIN_LCD_*。
#include <stdint.h>

// 端口初始化顺序沿用 lcd_port_init 0x1803CE7C（LCD_Init 0x1803CA88 开头调用）：
//   PIN_LCD_DC、PIN_LCD_CS、PIN_LCD_RST 写 LCD_PIN_INIT_LEVEL，PIN_LCD_BL 写 LCD_BL_INIT_LEVEL；
//   背光默认低，避免 LCD 复位、SLPOUT 和清屏期间把未定义显存内容直接亮出来；
//   spi2_clk_io_init(PIN_LCD_SCK)、spi2_mosi_io_init(PIN_LCD_MOSI)；按 LCD_SPI_* 填句柄；HAL_SPI_Init。
// 之后 CS / DC / RST / 背光的翻转由 drivers/lcd 用 bsp_gpio_set() / bsp_gpio_clr() 做。
void bsp_spi_init(void);

// 阻塞发送 1 字节 = 原固件 lcd_spi_write_byte 0x1803F3E4：HAL_SPI_Transmit(&hspi, &data, 1, LCD_SPI_TIMEOUT_MS)。
// 调用者：lcd_write_data8 0x1803D7F4、lcd_write_cmd 0x1803D812、lcd_write_data16 0x1803D830。
// 返回 SDK 的 HAL_StatusTypeDef 数值，0 = 成功。
uint8_t bsp_spi_write_byte(uint8_t data);

// 中断方式发送 = HAL_SPI_Transmit_IT(&hspi, buf, len)，行为照 SDK，这里不加等待也不加完成回调
// （原固件没有覆盖 HAL_SPI_TxCpltCallback，0x1803B614 是空函数）。返回 SDK 的 HAL_StatusTypeDef 数值，0 = 成功。
// 原固件唯一的调用点是 LCD_Fill 0x1803CA28：每个像素调一次（2 字节颜色、高字节在前，len = 2），返回非 0 就直接退出。
uint8_t bsp_spi_transmit_it(uint8_t *buf, uint16_t len);

// DMARAM 内至少 32 字节的数据块使用 DMA，其余走 SDK 轮询；返回前等待 FIFO 与移位器空闲。
uint8_t bsp_spi_write(uint8_t *data, uint16_t len);
