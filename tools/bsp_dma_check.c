#include <assert.h>
#include <stdio.h>
#include "bsp/bsp_dma.c"

static unsigned initializations, critical;
uint32_t bsp_sys_enter_critical(void) { assert(!critical); critical = 1; return 7; }
void bsp_sys_exit_critical(uint32_t state) { assert(critical && state == 7); critical = 0; }
void HAL_DMA_Controller_Init(DMA_Controller_HandleTypeDef *dma, void *table)
{
    assert(critical && dma == &dmac1_inst && table == &dmac1_inst_cs);
    ++initializations;
}

int main(void)
{
    DMA_Controller_HandleTypeDef *adc = bsp_dma_controller();
    dmac1_inst_cs.prim[0].src_data_end_ptr = 0x12345678;
    adc->channel_param[0] = 0xabcdef;
    DMA_Controller_HandleTypeDef *lcd = bsp_dma_controller();
    assert(adc == lcd && initializations == 1 && !critical);
    assert(dmac1_inst_cs.prim[0].src_data_end_ptr == 0x12345678);
    assert(lcd->channel_param[0] == 0xabcdef);
    puts("bsp_dma_check: one initialization, shared table and active ADC channel preserved");
}
