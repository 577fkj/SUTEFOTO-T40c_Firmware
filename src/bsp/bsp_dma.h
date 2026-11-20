#pragma once
#include "lsdmac.h"

// ADC and LCD share one control table and IRQ owner; initialization is idempotent.
DMA_Controller_HandleTypeDef *bsp_dma_controller(void);
