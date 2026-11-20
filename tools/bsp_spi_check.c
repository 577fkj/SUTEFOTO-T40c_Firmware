#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "lsdmac.h"

#define IO_CONFIG_H_
#define LSSPI_H_
#define FIELD_MANIPULATE_H_
#define HAL_OK 0
#define HAL_ERROR 1
#define HAL_BUSY 2
#define HAL_TIMEOUT 3
#define HAL_SPI_STATE_READY 0
#define HAL_SPI_STATE_BUSY_TX 1
#define SPI_MODE_MASTER 0x104
#define SPI_DIRECTION_1LINE 0x8000
#define SPI_DATASIZE_8BIT 0x700
#define SPI_POLARITY_LOW 0
#define SPI_PHASE_1EDGE 0
#define SPI_NSS_SOFT 0x200
#define SPI_BAUDRATEPRESCALER_8 0x10
#define SPI_FIRSTBIT_MSB 0
#define SPI_TIMODE_DISABLE 0
#define SPI_SR_BSY_MASK 0x80
#define SPI_SR_TXFLV_MASK 0x1f0000
#define SPI_CR2_TXDMAEN_MASK 2
#define SET_BIT(reg, bit) mock_bits(&(reg), (bit), true)
#define CLEAR_BIT(reg, bit) mock_bits(&(reg), (bit), false)
#define SPI_1LINE_TX(h) SET_BIT((h)->Instance->CR1, 0x4000)
#define __HAL_SPI_ENABLE(h) SET_BIT((h)->Instance->CR1, 0x40)
#define __HAL_SPI_DISABLE(h) CLEAR_BIT((h)->Instance->CR1, 0x40)

typedef struct { volatile uint32_t DR, SR, CR1, CR2; } mock_spi_regs;
typedef struct {
    mock_spi_regs *Instance;
    void *DMAC_Instance;
    uint32_t State;
    struct { uint32_t Mode, Direction, DataSize, CLKPolarity, CLKPhase, NSS,
             BaudRatePrescaler, FirstBit, TIMode; } Init;
} SPI_HandleTypeDef;
static mock_spi_regs regs;
uint8_t dmaram_start[1536] = {0}, dmacs_start[128] = {0};
static void mock_bits(volatile uint32_t *reg, uint32_t bits, bool set)
{
    if (reg == &regs.CR2 && (regs.CR1 & 0x40)) return;
    if (set) *reg |= bits; else *reg &= ~bits;
}
#define SPI2 (&regs)
#include "config/board_config.h"

static uint8_t pin_configured[33], pin_value[33];
void io_cfg_output(uint8_t pin)
{
    assert(pin < 33);
    if (pin == PIN_LCD_BL) assert(pin_value[pin] == 0);
    pin_configured[pin] = 1;
}
void io_write_pin(uint8_t pin, uint8_t value)
{ assert(pin < 33 && (pin_configured[pin] || pin == PIN_LCD_BL)); pin_value[pin] = value; }
void spi2_clk_io_init(uint8_t pin) { (void)pin; }
void spi2_mosi_io_init(uint8_t pin) { (void)pin; }
uint8_t HAL_SPI_Init(SPI_HandleTypeDef *h)
{ h->State = HAL_SPI_STATE_READY; h->Instance->SR = h->Instance->CR2 = h->Instance->CR1 = 0; return HAL_OK; }

static SPI_HandleTypeDef hspi_lcd;
static uint8_t *tx_data;
static uint16_t tx_len;
static uint32_t tx_timeout;
static uint8_t tx_result;
static unsigned tx_calls;
uint8_t HAL_SPI_Transmit(SPI_HandleTypeDef *h, uint8_t *data, uint16_t len, uint32_t timeout)
{
    assert(h == &hspi_lcd);
    ++tx_calls;
    tx_data = data;
    tx_len = len;
    tx_timeout = timeout;
    assert(!(regs.CR2 & SPI_CR2_TXDMAEN_MASK));
    regs.CR1 |= 0x4040; // The SDK leaves SPE enabled after polling commands.
    return tx_result;
}
uint8_t HAL_SPI_Transmit_IT(SPI_HandleTypeDef *h, uint8_t *data, uint16_t len)
{ (void)h; (void)data; (void)len; return HAL_OK; }

#include "../src/bsp/bsp_spi.c"

static DMA_Controller_HandleTypeDef shared_dma;
static uint32_t now;
static unsigned dma_starts, dma_aborts, stall_after, wire_busy;
static bool stuck_wire, dma_pending;
static const uint8_t *expected;
static unsigned expected_length, sent;
DMA_Controller_HandleTypeDef *bsp_dma_controller(void) { return &shared_dma; }
void HAL_DMA_Channel_Config_Set(DMA_Controller_HandleTypeDef *dma, uint8_t channel,
                                bool alt, struct DMA_Channel_Config *config)
{
    assert(dma == &shared_dma && channel == LCD_DMA_CHANNEL && channel != ADC_DMA_CHANNEL && !alt);
    unsigned count = config->ctrl_data.n_minus_1 + 1;
    assert(!(regs.CR1 & 0x40));
    assert(count <= 1024 && count <= expected_length - sent);
    assert(config->ctrl_data.cycle_ctrl == DMA_Cycle_Basic);
    assert(config->ctrl_data.src_size == DMA_SIZE_BYTE && config->ctrl_data.src_inc == DMA_INC_BYTE);
    assert(config->ctrl_data.dst_size == DMA_SIZE_BYTE && config->ctrl_data.dst_inc == DMA_INC_NONE);
    const uint8_t *source = expected + sent;
    assert(config->src_data_end_ptr == (uint32_t)(uintptr_t)(source + count - 1));
    assert(config->dst_data_end_ptr == (uint32_t)(uintptr_t)&regs.DR);
    assert(config->dummy == (uint32_t)(uintptr_t)lcd_dma_complete);
    sent += count;
}
void HAL_DMA_Channel_Start_IT(DMA_Controller_HandleTypeDef *dma, uint8_t channel,
                              uint8_t handshake, uint32_t param)
{
    assert(dma == &shared_dma && channel == LCD_DMA_CHANNEL && handshake == CH_SPI2_TX && param == 0);
    assert(hspi_lcd.State == HAL_SPI_STATE_BUSY_TX && !lcd_dma_done);
    assert(!(regs.CR1 & 0x40));
    dma_pending = true;
    ++dma_starts;
}
void HAL_DMA_Channel_Abort(DMA_Controller_HandleTypeDef *dma, uint8_t channel)
{ assert(dma == &shared_dma && channel == LCD_DMA_CHANNEL); dma_pending = false; ++dma_aborts; }
static void mock_progress(void)
{
    assert(regs.CR2 & SPI_CR2_TXDMAEN_MASK);
    assert((regs.CR1 & 0x4040) == 0x4040);
    if (stall_after && dma_starts >= stall_after) return;
    dma_pending = false;
    regs.SR = 1u << 16; // FIFO may still contain data even before BSY rises.
    wire_busy = 3;
    lcd_dma_complete(&shared_dma, 0, LCD_DMA_CHANNEL, false);
}
uint32_t bsp_sys_tick_ms(void)
{
    if (wire_busy && !stuck_wire) {
        if (--wire_busy == 1) regs.SR = SPI_SR_BSY_MASK;
        else if (!wire_busy) regs.SR = 0;
    }
    if (dma_pending && (regs.CR1 & 0x40)) mock_progress();
    return now++;
}
static void check_dma(const uint8_t *data, uint16_t length, uint8_t result)
{
    expected = data; expected_length = length; sent = 0;
    assert(bsp_spi_write((uint8_t *)data, length) == result);
    assert(hspi_lcd.State == HAL_SPI_STATE_READY && !(regs.CR2 & SPI_CR2_TXDMAEN_MASK));
    assert(!(regs.CR1 & 0x40));
}

int main(void)
{
    assert(dmacs_start == dmaram_start + sizeof dmaram_start);
    uint8_t data[] = {0x11, 0x22, 0x33};
    pin_value[PIN_LCD_BL] = 1; // A retained high latch must never reach the backlight.
    bsp_spi_init();
    // LCD 复位、SLPOUT 和清屏期间背光必须保持关闭，其余控制脚沿用原高电平。
    assert(pin_value[PIN_LCD_BL] == 0);
    assert(pin_value[PIN_LCD_DC] == 1 && pin_value[PIN_LCD_CS] == 1 &&
           pin_value[PIN_LCD_RST] == 1);
    tx_result = HAL_OK;
    assert(bsp_spi_write(data, sizeof data) == HAL_OK);
    assert(tx_calls == 1 && tx_data == data && tx_len == sizeof data &&
           tx_timeout == LCD_SPI_TIMEOUT_MS);
    assert(bsp_spi_write_byte(0x44) == HAL_OK);
    assert(tx_calls == 2 && tx_len == 1 && *tx_data == 0x44);

    tx_result = HAL_BUSY;
    assert(bsp_spi_write(data, sizeof data) == HAL_BUSY);
    tx_result = HAL_TIMEOUT;
    assert(bsp_spi_write(data, sizeof data) == HAL_TIMEOUT);
    tx_result = HAL_ERROR;
    assert(bsp_spi_write(NULL, 0) == HAL_ERROR);
    assert(tx_calls == 5);
    uint8_t *block = dmaram_start;
    for (unsigned i = 0; i < sizeof dmaram_start; ++i) block[i] = (uint8_t)i;
    now = UINT32_MAX - 10;
    check_dma(block, 1301, HAL_OK);
    assert(dma_starts == 2 && sent == 1301 && !dma_aborts && !regs.SR);
    check_dma(block, 32, HAL_OK);
    assert(dma_starts == 3 && sent == 32);
    hspi_lcd.State = HAL_SPI_STATE_BUSY_TX;
    assert(bsp_spi_write(block, 128) == HAL_BUSY && dma_starts == 3);
    hspi_lcd.State = HAL_SPI_STATE_READY;
    stall_after = 5;
    now = UINT32_MAX - 10;
    check_dma(block, 1301, HAL_TIMEOUT);
    assert(dma_starts == 5 && sent == 1301 && dma_aborts == 1);
    stall_after = 0; stuck_wire = true;
    check_dma(block, 128, HAL_TIMEOUT);
    assert(dma_starts == 6 && dma_aborts == 2);
    stuck_wire = false;
    check_dma(block, 128, HAL_OK);
    assert(dma_starts == 7 && sent == 128 && tx_calls == 5);
    assert(bsp_spi_write_byte(0x2c) == HAL_ERROR && tx_calls == 6);
    check_dma(block, 128, HAL_OK);
    assert(dma_starts == 8 && !regs.SR);
    check_dma(dmaram_start, sizeof dmaram_start, HAL_OK);
    check_dma(dmaram_start + sizeof dmaram_start - 32, 32, HAL_OK);
    assert(dma_starts == 11);
    tx_result = HAL_OK;
    assert(bsp_spi_write(dmacs_start, 32) == HAL_OK && tx_calls == 7 && dma_starts == 11);
    assert(bsp_spi_write(data, sizeof data) == HAL_OK && tx_calls == 8 && dma_starts == 11);
    assert(bsp_spi_write(dmaram_start + sizeof dmaram_start - 16, 32) == HAL_OK &&
           tx_calls == 9 && dma_starts == 11);
    puts("bsp_spi_check: SPE-gated DMA requests, DMARAM bounds, 1024-transfer limit, FIFO/BSY drain, timeout and ADC channel isolation passed");
    return 0;
}
