// SPI2（LCD，单线只发）：短命令轮询，像素块使用 DMA，返回前等待移位器空闲。
#include "board_config.h"
#include "bsp_spi.h"
#include "bsp_dma.h"
#include "bsp_sys.h"
#include "io_config.h"
#include "lsspi.h"
#include "field_manipulate.h"

static SPI_HandleTypeDef hspi_lcd;  // 原固件 hspi_lcd，RAM 0x96A8
static volatile bool lcd_dma_done;
extern uint8_t dmaram_start[], dmacs_start[];

static void lcd_dma_complete(DMA_Controller_HandleTypeDef *dma, uint32_t param,
                             uint8_t channel, bool alt)
{
    (void)dma; (void)param; (void)channel; (void)alt;
    lcd_dma_done = true;
}

// = 原固件 lcd_port_init 0x1803CE7C。HAL_SPI_Init 的返回值原固件的调用者（LCD_Init 0x1803CA88）不用。
void bsp_spi_init(void)
{
    io_write_pin(PIN_LCD_BL, LCD_BL_INIT_LEVEL);
    io_cfg_output(PIN_LCD_BL);
    io_cfg_output(PIN_LCD_DC);
    io_write_pin(PIN_LCD_DC, LCD_PIN_INIT_LEVEL);
    io_cfg_output(PIN_LCD_CS);
    io_write_pin(PIN_LCD_CS, LCD_PIN_INIT_LEVEL);
    io_cfg_output(PIN_LCD_RST);
    io_write_pin(PIN_LCD_RST, LCD_PIN_INIT_LEVEL);
    spi2_clk_io_init(PIN_LCD_SCK);
    spi2_mosi_io_init(PIN_LCD_MOSI);
    hspi_lcd.Instance = LCD_SPI_INST;
    hspi_lcd.Init.Mode = LCD_SPI_MODE;
    hspi_lcd.Init.Direction = LCD_SPI_DIRECTION;
    hspi_lcd.Init.DataSize = LCD_SPI_DATASIZE;
    hspi_lcd.Init.CLKPolarity = LCD_SPI_CPOL;
    hspi_lcd.Init.CLKPhase = LCD_SPI_CPHA;
    hspi_lcd.Init.NSS = LCD_SPI_NSS;
    hspi_lcd.Init.BaudRatePrescaler = LCD_SPI_PRESCALER;
    hspi_lcd.Init.FirstBit = LCD_SPI_FIRSTBIT;
    hspi_lcd.Init.TIMode = LCD_SPI_TIMODE;
    // Init.CRCCalculation 原固件不写：句柄在 .bss，保持 0（= LCD_SPI_CRC）。
    HAL_SPI_Init(&hspi_lcd);
    hspi_lcd.DMAC_Instance = bsp_dma_controller();
}

// = 原固件 lcd_spi_write_byte 0x1803F3E4。
uint8_t bsp_spi_write_byte(uint8_t data)
{
    return bsp_spi_write(&data, 1);
}

// 原固件没有单独的函数：= LCD_Fill 0x1803CA28 里 0x1803CA62 处对 HAL_SPI_Transmit_IT 0x1803B4C8 的调用。
uint8_t bsp_spi_transmit_it(uint8_t *buf, uint16_t len)
{
    return HAL_SPI_Transmit_IT(&hspi_lcd, buf, len);
}

uint8_t bsp_spi_write(uint8_t *data, uint16_t len)
{
    // Only the SDK's DMARAM region is reachable by the DMA data bus.
    if (len < 32 || !data || (uintptr_t)data < (uintptr_t)dmaram_start ||
        (uintptr_t)data + len > (uintptr_t)dmacs_start)
        return HAL_SPI_Transmit(&hspi_lcd, data, len, LCD_SPI_TIMEOUT_MS);
    if (hspi_lcd.State != HAL_SPI_STATE_READY) return HAL_BUSY;
    hspi_lcd.State = HAL_SPI_STATE_BUSY_TX;
    while (len) {
        uint16_t count = len > 1024 ? 1024 : len;
        struct DMA_Channel_Config config = {
            .src_data_end_ptr = (uint32_t)(uintptr_t)(data + count - 1),
            .dst_data_end_ptr = (uint32_t)(uintptr_t)&hspi_lcd.Instance->DR,
            .ctrl_data = {
                .cycle_ctrl = DMA_Cycle_Basic, .n_minus_1 = count - 1,
                .src_size = DMA_SIZE_BYTE, .src_inc = DMA_INC_BYTE,
                .dst_size = DMA_SIZE_BYTE, .dst_inc = DMA_INC_NONE,
            },
            .dummy = (uint32_t)(uintptr_t)lcd_dma_complete,
        };
        lcd_dma_done = false;
        // LE501x ignores TXDMAEN writes while SPE is set.
        __HAL_SPI_DISABLE(&hspi_lcd);
        HAL_DMA_Channel_Config_Set(hspi_lcd.DMAC_Instance, LCD_DMA_CHANNEL, false, &config);
        SPI_1LINE_TX(&hspi_lcd);
        HAL_DMA_Channel_Start_IT(hspi_lcd.DMAC_Instance, LCD_DMA_CHANNEL, CH_SPI2_TX, 0);
        SET_BIT(hspi_lcd.Instance->CR2, SPI_CR2_TXDMAEN_MASK);
        __HAL_SPI_ENABLE(&hspi_lcd);
        uint32_t start = bsp_sys_tick_ms();
        while (!lcd_dma_done) {
            if (bsp_sys_tick_ms() - start >= LCD_SPI_TIMEOUT_MS) goto timeout;
        }
        // DMA completion only fills the FIFO; CS must stay low until the wire is idle.
        while (hspi_lcd.Instance->SR & (SPI_SR_TXFLV_MASK | SPI_SR_BSY_MASK)) {
            if (bsp_sys_tick_ms() - start >= LCD_SPI_TIMEOUT_MS) goto timeout;
        }
        __HAL_SPI_DISABLE(&hspi_lcd);
        CLEAR_BIT(hspi_lcd.Instance->CR2, SPI_CR2_TXDMAEN_MASK);
        data += count;
        len -= count;
    }
    hspi_lcd.State = HAL_SPI_STATE_READY;
    return HAL_OK;

timeout:
    HAL_DMA_Channel_Abort(hspi_lcd.DMAC_Instance, LCD_DMA_CHANNEL);
    __HAL_SPI_DISABLE(&hspi_lcd);
    CLEAR_BIT(hspi_lcd.Instance->CR2, SPI_CR2_TXDMAEN_MASK);
    HAL_SPI_Init(&hspi_lcd); // Reset the FIFO before accepting another command.
    return HAL_TIMEOUT;
}
