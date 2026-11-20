#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define IO_CONFIG_H_
#define _LSADC_H_
#define FIELD_MANIPULATE_H_
#define LSDMAC_H_
#define ADC_CLOCK 64000000U
#define ADC_ALIGN_MASK 0x20u
#define ADC_VREFEN_MASK 0x02u
#define ADC_VREF_INSIDE 1
#define ADC_DATAALIGN_RIGHT 0
#define ADC_SCAN_DISABLE 0
#define ADC_DISCONTINUOUSCONVMODE_DISABLE 0
#define ADC_SOFTWARE_START 0
#define ADC_REGULAR_RANK_1 1
#define ADC_SAMPLETIME_3CYCLES 0
#define ADC_INPUT_DRIVE_25 0
#define ADC_CLOCK_DIV_64 6
#define DMAC_CHANNEL_0 0
#define DMA_RAM_ATTR
#define DMA_CONTROLLER_INIT(dmac) ((void)(dmac))
typedef int DMA_Controller_HandleTypeDef;
static int shared_dma;
DMA_Controller_HandleTypeDef *bsp_dma_controller(void) { return &shared_dma; }
#define MODIFY_REG(reg, mask, value) ((reg) = ((reg) & ~(mask)) | ((value) & (mask)))
#define __HAL_ADC_ENABLE(h) ((h)->Instance->CR1 |= 1u)

typedef int HAL_StatusTypeDef;
enum { HAL_OK, HAL_ERROR };
typedef struct { volatile uint32_t CR1, CR2, CCR; } mock_adc_regs;
typedef struct { uint32_t DMA_Channel; } mock_dma_env;
typedef struct {
    mock_adc_regs *Instance;
    int *DMAC_Instance;
    struct { mock_dma_env DMA; } Env;
    struct {
        uint32_t DataAlign, ScanConvMode, NbrOfConversion, DiscontinuousConvMode,
                 NbrOfDiscConversion, ContinuousConvMode, TrigType, Vref,
                 AdcDriveType, AdcCkDiv;
    } Init;
} ADC_HandleTypeDef;
typedef struct { uint32_t Channel, Rank, SamplingTime; } ADC_ChannelConfTypeDef;
static mock_adc_regs regs;
#define LSADC (&regs)
#define ADC_SCAN_ENABLE 0x100
#define DISABLE 0
#define ADC_REGULAR_SOFTWARE_TRIGT 0x40000000
#define INRES_ONETHIRD_EINBUF_DRIVE_ADC 1
#define ADC_CLOCK_DIV8 3
#define ADC_CHANNEL_8 8
#define ADC_SAMPLETIME_15CYCLES 3
static unsigned dma_starts;

void adc12b_in8_io_init(void) {}
void bsp_timer_init(void) {}
void HAL_ADC_Init(ADC_HandleTypeDef *h)
{
    // 模拟重新初始化前的残留位，检验 BSP 不依赖 RAM 清零。
    h->Instance->CR2 = 0xffffffffu;
    h->Instance->CCR = 0xffffffffu;
}
void HAL_ADC_ConfigChannel(ADC_HandleTypeDef *h, ADC_ChannelConfTypeDef *c)
{ (void)h; assert(c->Rank == ADC_REGULAR_RANK_1); }
HAL_StatusTypeDef HAL_ADC_Start_DMA(ADC_HandleTypeDef *h, uint16_t *buf, uint32_t len,
                                    void (*cb)(ADC_HandleTypeDef *))
{
    assert(h->DMAC_Instance == &shared_dma);
    (void)buf; (void)len; (void)cb;
    assert(h->Instance->CR1 & 1u);  // 首次 DMA 前已由 BSP 使能并等待。
    ++dma_starts;
    return HAL_OK;
}

#include "../src/bsp/bsp_adc.c"

int main(void)
{
    bsp_adc_init();
    assert(dma_starts == 1 && !bsp_adc_ready());
    assert((regs.CR2 & ADC_ALIGN_MASK) == ADC_DATA_ALIGN);
    assert((regs.CCR & ADC_VREFEN_MASK) == ADC_VREFEN_MASK);
    HAL_ADC_ConvCpltCallback(&hadc);
    assert(bsp_adc_ready());
    puts("bsp_adc_check: ALIGN/VREFEN rewrite, pre-DMA stable enable and completion state OK");
    return 0;
}
