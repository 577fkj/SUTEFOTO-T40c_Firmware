// ADC：扫描 + 软件触发 + DMA，每轮 ADC_NBR_CONV 个采样。句柄、DMA 控制器实例、完成标志都在本文件内，接口见 bsp_adc.h。
#include <string.h>
#include "board_config.h"
#include "bsp_adc.h"
#include "bsp_timer.h"
#include "io_config.h"
#include "lsadc.h"
#include "field_manipulate.h"
#include "bsp_dma.h"

// 完成标志的两个取值：原固件 0x1803A70A、0x18041180 写 10，0x1803BF50 写 0，0x1803BF1C 与 10 比较。
#define ADC_CONV_DONE   10
#define ADC_CONV_BUSY   0

static ADC_HandleTypeDef hadc;                          // 原固件 hadc，RAM 0x94AC
DMA_RAM_ATTR uint16_t bsp_adc_buf[ADC_NBR_CONV];        // 原固件 adc_dma_buf，RAM 0xA900
static volatile uint8_t adc_conv_flag = ADC_CONV_DONE;  // 原固件 RAM 0x137C，.data 初值 10（镜像 0x18034CF8）

// = 原固件 HAL_ADC_ConvCpltCallback 0x1803A708：SDK 弱回调的强定义，同时是 HAL_ADC_Start_DMA 的回调参数（DMA 完成中断里调）。
void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *h)
{
    (void)h;
    adc_conv_flag = ADC_CONV_DONE;
}

// = 原固件 lsadc_init 0x18045874。HAL_ADC_Init、HAL_ADC_ConfigChannel 的返回值原固件不检查。
static void lsadc_init(void)
{
    hadc.Env.DMA.DMA_Channel        = ADC_DMA_CHANNEL;
    hadc.DMAC_Instance              = bsp_dma_controller();
    hadc.Instance                   = ADC_INST;
    hadc.Init.DataAlign             = ADC_DATA_ALIGN;
    hadc.Init.ScanConvMode          = ADC_SCAN_MODE;
    hadc.Init.NbrOfConversion       = ADC_NBR_CONV;
    hadc.Init.DiscontinuousConvMode = ADC_DISCONTINUOUS;
    hadc.Init.NbrOfDiscConversion   = ADC_NBR_DISC_CONV;
    hadc.Init.ContinuousConvMode    = ADC_CONTINUOUS;
    hadc.Init.TrigType              = ADC_TRIG_TYPE;
    hadc.Init.Vref                  = ADC_VREF;
    hadc.Init.AdcDriveType          = ADC_INPUT_MODE;
    hadc.Init.AdcCkDiv              = ADC_CLOCK_DIV;
    HAL_ADC_Init(&hadc);
    // SDK 的 MODIFY_REG 掩码遗漏 ALIGN/VREFEN；在 BSP 按本次配置明确写全。
    MODIFY_REG(hadc.Instance->CR2, ADC_ALIGN_MASK, hadc.Init.DataAlign);
    MODIFY_REG(hadc.Instance->CCR, ADC_VREFEN_MASK,
               hadc.Init.Vref == ADC_VREF_INSIDE ? ADC_VREFEN_MASK : 0);

    // 原版缺陷 B35：见 TODO.md §9
    ADC_ChannelConfTypeDef sConfig;
    sConfig.Channel      = ADC_RANK1_CH;
    sConfig.Rank         = ADC_REGULAR_RANK_1;
    sConfig.SamplingTime = ADC_SAMPLE_TIME;
    HAL_ADC_ConfigChannel(&hadc, &sConfig);

    // 先完成 ADC 稳定等待，后续 HAL_ADC_Start_DMA 看到 ADEN 已置位便不会再走 SDK 的空循环。
    __HAL_ADC_ENABLE(&hadc);
    volatile uint32_t wait_loop_index = ADC_CLOCK / 1000000U;
    while (wait_loop_index != 0U) {
        __asm volatile("");
        wait_loop_index--;
    }
}

// = 原固件 app_adc_init 0x18041168。
void bsp_adc_init(void)
{
    adc12b_in8_io_init();   // PIN_NTC（PA04）
    memset(bsp_adc_buf, 0, sizeof(bsp_adc_buf));
    lsadc_init();
    adc_conv_flag = ADC_CONV_DONE;
    (void)bsp_adc_start();
    bsp_timer_init();
}

// = 原固件 HAL_TIM_PeriodElapsedCallback 0x1803BF0C 里 0x1803BF18 处的判断。
bool bsp_adc_ready(void)
{
    return adc_conv_flag == ADC_CONV_DONE;
}

// = 原固件 HAL_TIM_PeriodElapsedCallback 0x1803BF0C 里 0x1803BF3C–0x1803BF50 的一段：先启动，返回 0 之后才清标志。
uint8_t bsp_adc_start(void)
{
    adc_conv_flag = ADC_CONV_BUSY;
    HAL_StatusTypeDef status = HAL_ADC_Start_DMA(&hadc, bsp_adc_buf, ADC_NBR_CONV, HAL_ADC_ConvCpltCallback);
    if (status != HAL_OK) {
        adc_conv_flag = ADC_CONV_DONE;
    }
    return status;
}
