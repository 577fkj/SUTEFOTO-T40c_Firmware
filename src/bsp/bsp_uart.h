#pragma once
// UART1 ↔ 电源板：句柄配置、初始化 / 反初始化、阻塞发送、定长中断接收、接收完成回调转发。
// UART 句柄（原固件 huart_pd，RAM 0x981C）在 bsp_uart.c 内，参数全部来自 board_config.h 的 PD_UART_*、PIN_PD_UART_*。
// 原固件的用法见 pd_uart_task 0x18049CA4：config → init → receive_it；每轮无条件再 init 一次（中间不 deinit），
// 靠 HAL_UART_Init 复位 gState/RxState 并清 FIFO；电源板复位流程是 deinit → config → init → receive_it。
// 这里只提供这几步与 RFRST 清 FIFO，顺序由 drivers/pd 照原固件安排。
#include <stdint.h>

// = 原固件 pd_uart_config 0x1804B0FC：uart1_io_init(PIN_PD_UART_TX, PIN_PD_UART_RX)，RX 脚上拉（PD_UART_RX_PULL），
// 再填句柄的实例、波特率、字长 / 停止位 / 校验（PD_UART_*）。只填句柄，不调 HAL_UART_Init。
void bsp_uart_config(void);

// = HAL_UART_Init(&huart)。除清 FIFO 外还把 gState/RxState 复位为 READY——后者是
// 帧错位后让 HAL_UART_Receive_IT 能重新挂上接收的关键（BUSY_RX 会直接返回 HAL_BUSY）。
// 原固件由 pd_uart_task 每轮无条件调用，返回值不用。
void bsp_uart_init(void);

// = HAL_UART_DeInit(&huart)。原固件的调用点：pd_uart_task 0x18049CA4 的复位流程、pd_uart_deinit 0x1803FD58，返回值不用。
void bsp_uart_deinit(void);

// 阻塞发送 = HAL_UART_Transmit(&huart, buf, len, timeout_ms)，发完或超时才返回。
// 原固件的调用点：pd_uart_send_frame 0x1803A31C（pd_tx_frame, PD_TX_FRAME_LEN, PD_TX_TIMEOUT_MS）、pd_uart_handshake 0x1803F288。
// 返回 SDK 的 HAL_StatusTypeDef 数值，0 = 成功。
uint8_t bsp_uart_transmit(uint8_t *buf, uint16_t len, uint32_t timeout_ms);

// 启动一次定长中断接收 = HAL_UART_Receive_IT(&huart, buf, len)，立即返回；收满 len 字节后在 UART 中断里调接收完成回调。
// buf 要一直有效到回调。原固件的调用点都在 pd_uart_task：(pd_rx_frame, PD_RX_FRAME_LEN)。返回值同上。
uint8_t bsp_uart_receive_it(uint8_t *buf, uint16_t len);

// 清空 RX FIFO 滞留字节（RFRST，同 SDK 驱动的帧错收尾）。每次重挂接收前调用：
// 「完成→重挂」窗口内到达的字节是残帧，混进下一次定长接收会让帧边界错位。
// 注意 RFRST 只清 FIFO、不复位 HAL 的 RxState；状态机自愈必须靠 bsp_uart_init()。
void bsp_uart_rx_flush(void);

// 注册接收完成回调。bsp_uart.c 给出 SDK 弱回调 HAL_UART_RxCpltCallback 的强定义并转给 cb（中断上下文）；没注册（NULL）时不调用。
// 原固件的 HAL_UART_RxCpltCallback 0x1803C300 只做一件事：把 RAM 0x1498 的标志置 1，由 pd_uart_task 查询并清 0。
void bsp_uart_set_rx_callback(void (*cb)(void));

// 原固件还覆盖了另一个弱回调 HAL_UART_TxCpltCallback 0x1803C394：把 RAM 0x1107 的一个字节清 0。这个字节没有别的读写者，
// 原固件又只用阻塞发送（镜像里没有 HAL_UART_Transmit_IT），这个回调实际调不到。bsp_uart.c 照样给出强定义，变量留在 bsp_uart.c 内，不对外。
