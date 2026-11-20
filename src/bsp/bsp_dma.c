#include "bsp_dma.h"
#include "bsp_sys.h"

DEF_DMA_CONTROLLER(dmac1_inst, DMAC1)

DMA_Controller_HandleTypeDef *bsp_dma_controller(void)
{
    static bool initialized;
    uint32_t state = bsp_sys_enter_critical();
    if (!initialized) {
        DMA_CONTROLLER_INIT(dmac1_inst);
        initialized = true;
    }
    bsp_sys_exit_critical(state);
    return &dmac1_inst;
}
