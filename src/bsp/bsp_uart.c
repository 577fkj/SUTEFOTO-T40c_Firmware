// UART1 ↔ 电源板：句柄配置、初始化 / 反初始化、阻塞发送、定长中断接收、SDK 两个弱回调的强定义。
#include "bsp_uart.h"
#include "bsp_platform.h"
#include <stdbool.h>
#include "board_config.h"
#include "io_config.h"
#include "lsuart.h"
#include "field_manipulate.h"
#include "le501x.h"
#include "platform.h"
#include "compile_flag.h"

// 原固件 0x1804B114–0x1804B118 写进句柄的分频是 556（139 << 2）。SDK 的枚举值由 SDK_PCLK_MHZ 算出，时钟配置变了在这里拦住。
_Static_assert(PD_UART_BAUD == 556, "PD_UART_BAUD 与原固件写入的分频不一致");

// 原固件 huart_pd，RAM 0x981C（.bss）。bsp_uart_config 不写的字段保持这里的初值。
static UART_HandleTypeDef huart = { .Init.HwFlowCtl = PD_UART_HWFLOW };

static void (*rx_cb)(void);

// 原固件 RAM 0x1107，SDK 例程 ble_uart_server 的 uart_server_tx_busy 留下来的：只有 HAL_UART_TxCpltCallback 写它，没有读者。
// volatile 只为了让编译器保留这次写。
static volatile bool uart_server_tx_busy;

// 原固件 pd_uart_config 0x1804B0FC。四个位域合起来就是原固件的「位域字节 &= 0xC3 再 |= 3」，HwFlowCtl（bit6）不写。
void bsp_uart_config(void)
{
    uart1_io_init(PIN_PD_UART_TX, PIN_PD_UART_RX);
    io_pull_write(PIN_PD_UART_RX, PD_UART_RX_PULL);
    huart.UARTX = PD_UART_INST;
    huart.Init.BaudRate = PD_UART_BAUD;
    huart.Init.MSBEN = PD_UART_MSBEN;
    huart.Init.Parity = PD_UART_PARITY;
    huart.Init.StopBits = PD_UART_STOPBITS;
    huart.Init.WordLength = PD_UART_WORDLEN;
}

// 以下四个是 HAL 调用的单行包装，原固件的调用点见 bsp_uart.h。
static void pd_uart_irq(void)
{
    uint32_t status = huart.UARTX->SR;
    HAL_UARTx_IRQHandler(&huart);
    if ((status & UART_SR_FE_MASK) != 0)
        bsp_uart_rx_flush();
}

XIP_BANNED static void bsp_uart1_handler(void)
{
    bsp_platform_flash_irq(pd_uart_irq);
}

void bsp_uart_init(void)
{
    HAL_UART_Init(&huart);
    // 保留 SDK 接收/自动波特率状态机，只在 PD 帧错误后追加 FIFO 恢复。
    arm_cm_set_int_isr(UART1_IRQn, bsp_uart1_handler);
    // The PD FIFO must be drained while the lower-priority Flash SVC is waiting.
    __NVIC_SetPriority(UART1_IRQn, 1);
}

void bsp_uart_deinit(void)
{
    HAL_UART_DeInit(&huart);
}

uint8_t bsp_uart_transmit(uint8_t *buf, uint16_t len, uint32_t timeout_ms)
{
    return HAL_UART_Transmit(&huart, buf, len, timeout_ms);
}

uint8_t bsp_uart_receive_it(uint8_t *buf, uint16_t len)
{
    return HAL_UART_Receive_IT(&huart, buf, len);
}

// 帧错误收尾由本文件的项目 IRQ 包装调用：RFRST 清空 RX FIFO。
// 接收停止期间到达的字节只会是残帧（25 字节响应帧大于 FIFO，必然在「完成→重挂」窗口内溢出/残缺），
// 不冲掉会让下一次定长接收的起点错开、帧边界错位。原固件靠 pd_uart_task 每轮 HAL_UART_Init
// （UART_SetConfig 写 FCR=TFRST|RFRST|FIFOEN）顺带完成同样的事，且额外把 gState/RxState
// 复位为 READY；RFRST 本身不复位状态机，卡在 BUSY_RX 时仍须 bsp_uart_init() 才能重新接收。
void bsp_uart_rx_flush(void)
{
    REG_FIELD_WR(huart.UARTX->FCR, UART_FCR_RFRST, 1);
}

void bsp_uart_set_rx_callback(void (*cb)(void))
{
    rx_cb = cb;
}

// 原固件 HAL_UART_RxCpltCallback 0x1803C300（UART 中断上下文）：原固件在这里直接把 RAM 0x1498 的标志置 1，这里转给注册的函数去置。
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *h)
{
    (void)h;
    if (rx_cb) {
        rx_cb();
    }
}

// 原固件 HAL_UART_TxCpltCallback 0x1803C394。原固件只用阻塞发送，这个回调调不到。
void HAL_UART_TxCpltCallback(UART_HandleTypeDef *h)
{
    (void)h;
    uart_server_tx_busy = false;
}
