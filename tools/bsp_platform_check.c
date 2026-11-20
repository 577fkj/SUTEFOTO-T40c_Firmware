#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define PLATFORM_H_
#define COMMON_H_
#define COMPILE_FLAG_H_
#define CPU_H_
#define FIELD_MANIPULATE_H_
#define LE501X_H
#define LS_DBG_H_
#define LSPIS_H_
#define LSTIMER_H_
#define PIS_CONFIG_H_
#define REG_LPTIM_H_
#define REG_RCC_H_
#define SPI_FLASH_H_

#define SDK_LSI_USED 1
#define SDK_PCLK_MHZ 64
#define LSI_CNT_CYCLES 100
#define XIP_BANNED
#define LS_ASSERT(e) assert(e)
#define LS_RAM_ASSERT(e) assert(e)
#define LPTIM_TRGO 0x20
#define ADTIM1_ITR0 0x04
#define PIS_SYNC_SRC_LEVEL 1
#define PIS_EDGE_NONE 0
#define STATUS_REG1_SUS1_MASK 0x80
#define STATUS_REG1_SUS2_MASK 0x04

#define TIMER_CR1_CEN_POS 0
#define TIMER_CR1_CEN_MASK (1u << TIMER_CR1_CEN_POS)
#define TIMER_CR1_DIR_POS 4
#define TIMER_CR1_DIR_MASK (1u << TIMER_CR1_DIR_POS)
#define TIMER_ICR_UIE_MASK 1u
#define TIMER_IER_UIE_MASK 1u
#define TIMER_CCMR1_CC1S_POS 0
#define TIMER_CCMR1_CC1S_MASK (3u << TIMER_CCMR1_CC1S_POS)
#define TIMER_SMCR_TS_POS 0
#define TIMER_SMCR_TS_MASK (7u << TIMER_SMCR_TS_POS)
#define TIMER_SMCR_SMS_POS 4
#define TIMER_SMCR_SMS_MASK (7u << TIMER_SMCR_SMS_POS)
#define RCC_ADTIM1_POS 3
#define RCC_ADTIM1_MASK (1u << RCC_ADTIM1_POS)
#define REG_FIELD_WR(reg, field, value) \
    ((reg) = ((reg) & ~(field##_MASK)) | (((uint32_t)(value) << field##_POS) & field##_MASK))

typedef struct { volatile uint32_t ISER[1]; } mock_nvic_t;
typedef struct {
    volatile uint32_t CR1, IER, ICR, PSC, ARR, CCMR1, SMCR, CCR1;
} mock_timer_t;
typedef struct { volatile uint32_t ARR, CON1, CON0, SYNCSTAT; } mock_lptim_t;
typedef struct { volatile uint32_t APB2EN; } mock_rcc_t;

enum { BLE_IRQn = 3, ADTIM1_IRQn = 15, GPTIMB1_IRQn = 18 };
static mock_nvic_t nvic;
static mock_timer_t adtim, gptimb;
static mock_lptim_t lptim;
static mock_rcc_t rcc;
static unsigned clear_pending[32], pis_calls;
static bool wake_test;
static void (*vectors[32])(void);

#define NVIC (&nvic)
#define LSADTIM (&adtim)
#define LSGPTIMB (&gptimb)
#define LPTIM (&lptim)
#define RCC (&rcc)

void __NVIC_DisableIRQ(int irq) { nvic.ISER[0] &= ~(1u << irq); }
void __NVIC_EnableIRQ(int irq) { nvic.ISER[0] |= 1u << irq; }
void __NVIC_ClearPendingIRQ(int irq) { ++clear_pending[irq]; }
void arm_cm_set_int_isr(int irq, void (*isr)(void)) { vectors[irq] = isr; }
static bool flash_writing, flash_xip = true, flash_suspended, flash_wip;
static unsigned status_reads, irq_trace_length;
static char irq_trace[16];
static void irq_record(char c)
{ assert(irq_trace_length + 1 < sizeof irq_trace); irq_trace[irq_trace_length++] = c; irq_trace[irq_trace_length] = 0; }
void DELAY_US(uint32_t us) { assert(us == 20); irq_record('D'); }
void __div64_32(uint64_t *value, uint32_t divisor) { *value /= divisor; }

void HAL_PIS_Config(int channel, int src, int dst, int sync, int edge)
{
    // 旧实现会在 bsp_platform_init() 中第二次启动校准；这里立即判错，避免测试死等。
    assert(wake_test);
    assert(channel == 7 && src == LPTIM_TRGO && dst == ADTIM1_ITR0);
    assert(sync == PIS_SYNC_SRC_LEVEL && edge == PIS_EDGE_NONE);
    ++pis_calls;
}

uint16_t __real_get_lsi_cnt_val(void) { return 32000; }
void ble_stack_isr(void) { assert(flash_xip); irq_record('B'); }
bool spi_flash_writing_busy(void) { return flash_writing; }
bool spi_flash_xip_status_get(void) { return flash_xip; }
void spi_flash_prog_erase_suspend(void)
{ assert(flash_writing && !flash_xip); flash_suspended = true; irq_record('S'); }
void spi_flash_read_status_register_1(uint8_t *status)
{ *status = ++status_reads == 1 ? 0 : STATUS_REG1_SUS1_MASK; }
bool spi_flash_write_in_process(void) { return flash_wip; }
void spi_flash_xip_start(void)
{ assert(!flash_xip && (!flash_writing || flash_suspended)); flash_xip = true; irq_record('X'); }
void spi_flash_xip_stop(void) { assert(flash_xip); flash_xip = false; irq_record('x'); }
void spi_flash_prog_erase_resume(void)
{ assert(flash_writing && flash_suspended && !flash_xip); flash_suspended = false; irq_record('R'); }

#include "../src/bsp/bsp_platform.c"

static void peripheral_irq(void) { assert(flash_xip); irq_record('I'); }

static void check_flash_irq(void)
{
    irq_trace_length = 0;
    vectors[BLE_IRQn]();
    assert(strcmp(irq_trace, "B") == 0 && flash_xip);
    for (unsigned writing = 0; writing < 2; ++writing) {
        for (unsigned busy = 0; busy < 2; ++busy) {
            irq_trace_length = status_reads = 0;
            flash_xip = false; flash_writing = writing != 0; flash_wip = busy != 0;
            bsp_platform_flash_irq(peripheral_irq);
            assert(strcmp(irq_trace, writing ? "SXIxRD" : "XIx") == 0);
            assert(!flash_xip && !flash_suspended);
            assert(status_reads == (writing ? (busy ? 2u : 1u) : 0u));
        }
    }
    irq_trace_length = status_reads = 0;
    vectors[BLE_IRQn]();
    assert(strcmp(irq_trace, "SXBxRD") == 0 && !flash_xip && !flash_suspended);
    flash_writing = false; flash_xip = true;
}

int main(void)
{
    gptimb.CR1 = TIMER_CR1_CEN_MASK;
    nvic.ISER[0] = 1u << GPTIMB1_IRQn;
    bsp_platform_init();

    // 启动只复用官方首次校准并准备 ADTIM1，不再执行 PIS/LPTIM 二次校准。
    assert(__wrap_get_lsi_cnt_val() == 32000);
    assert(pis_calls == 0 && lptim.CON1 == 0 && adtim.CCR1 == 0);
    assert((nvic.ISER[0] & (1u << GPTIMB1_IRQn)) == 0);
    assert(clear_pending[GPTIMB1_IRQn] == 1);
    assert((gptimb.CR1 & TIMER_CR1_CEN_MASK) == 0);
    assert((rcc.APB2EN & RCC_ADTIM1_MASK) != 0);
    assert(vectors[ADTIM1_IRQn] != NULL && vectors[BLE_IRQn] != NULL);
    check_flash_irq();

    // 唤醒路径仍须配置并启动 ADTIM1，随后由捕获中断更新校准值。
    wake_test = true;
    __wrap_rco_freq_counting_config();
    assert(pis_calls == 1 && adtim.PSC == SDK_PCLK_MHZ - 1);
    assert(adtim.ARR == 0xffffffffu && lptim.ARR == LSI_CNT_CYCLES - 1);
    adtim.CCR1 = 24000;
    __wrap_rco_freq_counting_start();
    assert((nvic.ISER[0] & (1u << ADTIM1_IRQn)) != 0);
    assert((lptim.CON1 & 4u) != 0);
    vectors[ADTIM1_IRQn]();
    assert((nvic.ISER[0] & (1u << ADTIM1_IRQn)) == 0);

    adtim.CCR1 = 25000;
    assert(__wrap_lsi_freq_update_and_hs_to_lpcycles(2) == 2);
    assert(__wrap_get_lsi_cnt_val() == 25000);
    assert(__wrap_lpcycles_to_hus(500) == 250000);
    assert(__wrap_us_to_lpcycles(5000) == 20);

    puts("bsp_platform_check: nonblocking boot init, wake calibration and LP conversions OK");
    return 0;
}
