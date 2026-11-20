#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#define IO_CONFIG_H_
#define LSUART_H_
#define FIELD_MANIPULATE_H_
#define LE501X_H
#define PLATFORM_H_
#define COMPILE_FLAG_H_
#define XIP_BANNED
#define UART_SR_FE_MASK 0x08
#define UART_FCR_RFRST_POS 1
#define UART_FCR_RFRST_MASK 0x02
#define UART1_IRQn 5
#define UART_BAUDRATE_115200 556
#define UART_BYTESIZE8 3
#define UART_STOPBITS1 0
#define UART_NOPARITY 0
#define IO_PULL_UP 1
#define REG_FIELD_WR(reg, field, value) \
    ((reg) = ((reg) & ~(field##_MASK)) | ((uint32_t)(value) << (field##_POS)))

typedef struct { volatile uint32_t SR; volatile uint32_t FCR; } mock_uart_regs;
typedef struct {
    mock_uart_regs *UARTX;
    struct { uint32_t HwFlowCtl, BaudRate, MSBEN, Parity, StopBits, WordLength; } Init;
} UART_HandleTypeDef;

static mock_uart_regs regs;
#define UART1 (&regs)
static unsigned sdk_irq_calls;
static void (*vector)(void);
static uint32_t sent_timeout;
static uint8_t rx_callback_calls;
static unsigned irq_priority, flash_irq_calls;

void __NVIC_SetPriority(int irq, unsigned priority)
{ assert(irq == UART1_IRQn); irq_priority = priority; }
void bsp_platform_flash_irq(void (*handler)(void))
{ assert(irq_priority == 1); ++flash_irq_calls; handler(); }

void uart1_io_init(uint8_t tx, uint8_t rx) { (void)tx; (void)rx; }
void io_pull_write(uint8_t pin, uint8_t pull) { (void)pin; (void)pull; }
void HAL_UART_Init(UART_HandleTypeDef *h) { assert(h->UARTX == &regs); }
void HAL_UART_DeInit(UART_HandleTypeDef *h) { (void)h; }
uint8_t HAL_UART_Transmit(UART_HandleTypeDef *h, uint8_t *buf, uint16_t len, uint32_t timeout)
{ (void)h; (void)buf; (void)len; sent_timeout = timeout; return 0; }
uint8_t HAL_UART_Receive_IT(UART_HandleTypeDef *h, uint8_t *buf, uint16_t len)
{ (void)h; (void)buf; (void)len; return 0; }
void HAL_UARTx_IRQHandler(UART_HandleTypeDef *h) { assert(h->UARTX == &regs); ++sdk_irq_calls; }
void arm_cm_set_int_isr(int irq, void (*handler)(void)) { assert(irq == UART1_IRQn); vector = handler; }

#include "../src/bsp/bsp_uart.c"

static void on_rx(void) { ++rx_callback_calls; }

int main(void)
{
    uint8_t data[4] = {0};
    bsp_uart_config();
    bsp_uart_init();
    assert(vector != NULL && irq_priority < 2); // Flash SVC priority is 2.
    vector();
    assert(sdk_irq_calls == 1 && regs.FCR == 0);
    regs.SR = UART_SR_FE_MASK;
    vector();
    assert(sdk_irq_calls == 2 && flash_irq_calls == 2 && regs.FCR == UART_FCR_RFRST_MASK);
    assert(bsp_uart_transmit(data, sizeof data, 1000) == 0 && sent_timeout == 1000);
    bsp_uart_set_rx_callback(on_rx);
    HAL_UART_RxCpltCallback(&huart);
    assert(rx_callback_calls == 1);
    puts("bsp_uart_check: SDK IRQ passthrough, FE FIFO reset, 1000 ms timeout and RX callback OK");
    return 0;
}
