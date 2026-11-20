#pragma once
// ADC：扫描 + 软件触发 + DMA，每轮 ADC_NBR_CONV（11）个采样；初始化、启动一轮转换、转换完成标志。
// ADC 句柄在 bsp_adc.c；DMA 控制器与 LCD 共用，由 bsp_dma.c 初始化一次。
// 参数全部来自 board_config.h 的 ADC_*。环形缓冲（原固件 adc_ring，RAM 0x9514）不在这里，属于 drivers/ntc。
#include <stdbool.h>
#include <stdint.h>

// DMA 的目的缓冲 = 原固件 adc_dma_buf（RAM 0xA900），ADC_NBR_CONV 项、每项 2 字节，共 22 字节。
// [0] / [1] / [2] = rank1 / rank2 / rank3（通道 2 / 8 / 3）；原固件只用 [ADC_NTC_SAMPLE_IDX]（通道 8，NTC）。
// bsp_adc_ready() 为真时内容是最近完成的一轮，可以整块拷走。
extern uint16_t bsp_adc_buf[];

// = 原固件 app_adc_init 0x18041168（ui_task 0x180452E4 启动时调用一次）。顺序照原固件：
//   adc12b_in2_io_init()、adc12b_in8_io_init()（PIN_ADC_UNUSED、PIN_NTC 的模拟输入）；bsp_adc_buf 清零（22 字节）；
//   lsadc_init 0x18045874（bsp_adc.c 内的静态函数：HAL_DMA_Controller_Init，填 ADC 句柄，HAL_ADC_Init，
//   三次 HAL_ADC_ConfigChannel：rank1 / 2 / 3 = ADC_RANK1_CH / ADC_RANK2_CH / ADC_RANK3_CH，采样时间 ADC_SAMPLE_TIME）；
//   完成标志置为「就绪」；最后调 bsp_timer_init()（原固件 app_bstim_init 0x18049F38）。
// 本函数不启动转换：第一轮由 BSTIM 的第一拍启动。调用前要先 bsp_timer_set_callback()。
void bsp_adc_init(void);

// 上一轮转换是否已完成（可以取数并启动下一轮）= 原固件 RAM 0x137C 的标志等于 10。
// 标志由 bsp_adc_init 和转换完成回调（原固件 HAL_ADC_ConvCpltCallback 0x1803A708，DMA 完成时在中断里调）置 10，
// 由 bsp_adc_start() 在启动成功时清 0；.data 上电初值也是 10（镜像 0x18034CF8），首次转换前就绪。
bool bsp_adc_ready(void);

// 启动一轮转换 = 原固件 HAL_TIM_PeriodElapsedCallback 0x1803BF0C 里的
// HAL_ADC_Start_DMA(&hadc, adc_dma_buf, 11, HAL_ADC_ConvCpltCallback)，返回 0 时把完成标志清 0。
// 返回 SDK 的 HAL_StatusTypeDef 数值，0 = 已启动。在 BSTIM 中断里调用。
// 原固件每拍的用法（app/app_tasks 照做）：if (就绪) { 把 22 字节拷进环形缓冲的当前组；组号 = (组号 + 1) % ADC_RING_GROUPS；启动 }。
uint8_t bsp_adc_start(void);
