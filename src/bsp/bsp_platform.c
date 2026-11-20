// 平台适配均在项目侧完成：SDK 启动完成后接管 LSI 校准，并安装带恢复延时的 BLE 中断入口。
#include <stdbool.h>
#include <stdint.h>
#include "platform.h"
#include "bsp_platform.h"
#include "common.h"
#include "compile_flag.h"
#include "cpu.h"
#include "field_manipulate.h"
#include "le501x.h"
#include "ls_dbg.h"
#include "lspis.h"
#include "lstimer.h"
#include "pis_config.h"
#include "reg_lptim.h"
#include "reg_rcc.h"
#include "spi_flash.h"

extern void ble_stack_isr(void);

XIP_BANNED void bsp_platform_flash_irq(void (*handler)(void))
{
    bool flash_writing_status = spi_flash_writing_busy();
    bool xip = spi_flash_xip_status_get();
    if (flash_writing_status)
    {
        LS_RAM_ASSERT(xip == false);
        spi_flash_prog_erase_suspend();
        uint8_t status_reg1;
        do {
            spi_flash_read_status_register_1(&status_reg1);
        } while (spi_flash_write_in_process() &&
                 (status_reg1 & (STATUS_REG1_SUS1_MASK | STATUS_REG1_SUS2_MASK)) == 0);
    }
    if (xip == false)
        spi_flash_xip_start();
    handler();
    if (xip == false)
        spi_flash_xip_stop();
    if (flash_writing_status)
    {
        spi_flash_prog_erase_resume();
        // PUYA 路径恢复后保留 20 µs；与后续官方 SDK 的兼容处理一致。
        DELAY_US(20);
    }
}

XIP_BANNED static void suto_ble_handler(void)
{
    bsp_platform_flash_irq(ble_stack_isr);
}

#if SDK_LSI_USED
static uint16_t suto_lsi_cnt_val;
static uint16_t suto_lsi_dummy_cnt;

static void suto_lsi_isr(void)
{
    LSADTIM->ICR = TIMER_ICR_UIE_MASK;
    suto_lsi_dummy_cnt = LSADTIM->CCR1;
    __NVIC_DisableIRQ(ADTIM1_IRQn);
}

// sleep.c 在唤醒后调用这些入口；链接包装使它们使用 ADTIM1 而非风扇占用的 GPTIMB。
void __wrap_rco_freq_counting_config(void)
{
    HAL_PIS_Config(7, LPTIM_TRGO, ADTIM1_ITR0, PIS_SYNC_SRC_LEVEL, PIS_EDGE_NONE);
    LSADTIM->PSC = SDK_PCLK_MHZ - 1;
    LSADTIM->ARR = 0xFFFFFFFF;
    REG_FIELD_WR(LSADTIM->CR1, TIMER_CR1_DIR, 0);
    LSADTIM->ICR = TIMER_ICR_UIE_MASK;
    LSADTIM->IER = TIMER_IER_UIE_MASK;
    REG_FIELD_WR(LSADTIM->CCMR1, TIMER_CCMR1_CC1S, 0x3);
    REG_FIELD_WR(LSADTIM->SMCR, TIMER_SMCR_TS, 0);
    REG_FIELD_WR(LSADTIM->SMCR, TIMER_SMCR_SMS, 4);
    REG_FIELD_WR(LSADTIM->CR1, TIMER_CR1_CEN, 1);
    LPTIM->ARR = LSI_CNT_CYCLES - 1;
    LPTIM->CON1 = 1;
    LPTIM->CON0 |= 1 << 22;
}

void __wrap_rco_freq_counting_start(void)
{
    __NVIC_ClearPendingIRQ(ADTIM1_IRQn);
    __NVIC_EnableIRQ(ADTIM1_IRQn);
    while (LPTIM->SYNCSTAT & 2) {}
    LPTIM->CON1 |= 4;
}

uint64_t __wrap_lpcycles_to_hus(uint32_t lpcycles)
{
    uint64_t hus = 2 * suto_lsi_cnt_val * (uint64_t)lpcycles;
    __div64_32(&hus, LSI_CNT_CYCLES);
    return hus;
}

uint32_t __wrap_us_to_lpcycles(uint32_t us)
{
    return us * LSI_CNT_CYCLES / suto_lsi_cnt_val;
}

uint16_t __wrap_get_lsi_cnt_val(void)
{
    return suto_lsi_cnt_val;
}

uint32_t __wrap_lsi_freq_update_and_hs_to_lpcycles(int32_t hs_cnt)
{
    LS_ASSERT(hs_cnt);
    if ((NVIC->ISER[0U] & (1u << ADTIM1_IRQn)) == 0)
    {
        uint16_t ccr = LSADTIM->CCR1;
        if (ccr != suto_lsi_dummy_cnt)
            suto_lsi_cnt_val = ccr;
    }
    LS_ASSERT(suto_lsi_cnt_val);
    uint64_t lpcycles = LSI_CNT_CYCLES * 625 * (uint64_t)hs_cnt;
    __div64_32(&lpcycles, 2 * suto_lsi_cnt_val);
    return lpcycles;
}

uint16_t __real_get_lsi_cnt_val(void);

static void suto_lsi_init(void)
{
    // module_init 已在调度器启动前完成官方 GPTIMB 首次校准，直接复用有效计数值。
    // 此处只准备唤醒后的 ADTIM1 校准；不能再启动一次校准并等待捕获中断，
    // 否则 PIS/LPTIM 未按预期完成时会卡死 main，按键任务和风扇 GPIO 初始化均无法运行。
    suto_lsi_cnt_val = __real_get_lsi_cnt_val();
    __NVIC_DisableIRQ(GPTIMB1_IRQn);
    __NVIC_ClearPendingIRQ(GPTIMB1_IRQn);
    REG_FIELD_WR(LSGPTIMB->CR1, TIMER_CR1_CEN, 0);
    REG_FIELD_WR(RCC->APB2EN, RCC_ADTIM1, 1);
    arm_cm_set_int_isr(ADTIM1_IRQn, suto_lsi_isr);
}
#endif

void bsp_platform_init(void)
{
#if SDK_LSI_USED
    suto_lsi_init();
#endif
    arm_cm_set_int_isr(BLE_IRQn, suto_ble_handler);
}
