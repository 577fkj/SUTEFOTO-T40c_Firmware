#pragma once
// 电源板 UART 链路：25 字节接收帧、13 字节发送帧、复位脉冲（PIN_PD_EN）、反初始化。
// 对应原固件 pd_uart_task 0x18049CA4 除延时循环以外的部分、HAL_UART_RxCpltCallback 0x1803C300、pd_uart_deinit 0x1803FD58，
// 以及 pd_uart_send_frame 0x1803A31C、pd_uart_handshake 0x1803F288 里的阻塞发送。UART 经 bsp_uart，不依赖 RTOS。
// 发送帧内容及任务周期由 app/power 层决定。
#include <stdint.h>
#include "config/board_config.h"    // PD_RX_FRAME_LEN、PD_TX_FRAME_LEN

#define PD_FRAME_HEAD   0xA5    // 两种帧的第 0 字节：pd_uart_task 0x18049CD4；pd_tx_frame 的初值
#define PD_FRAME_TAIL   0x5A    // 接收帧的第 24 字节、发送帧的第 12 字节：pd_uart_task 0x18049CE0；pd_tx_frame 的初值

// 接收帧 = 原固件 pd_rx_frame（RAM 0x150C，初值全 0）。由 UART 中断直接填写（含非法帧），
// 线上最新状态必须覆盖旧值，上层的输入判据才能在拔电/失步时失效。
extern uint8_t pd_rx_frame[PD_RX_FRAME_LEN];

// 发送帧 = 原固件 pd_tx_frame（RAM 0x118C），初值 PD_FRAME_HEAD、11 个 0、PD_FRAME_TAIL（.data 镜像 0x18034B08）。
// 各字段由 power_mgr 在发送前填写，没填的字节保留上一次的值。
extern uint8_t pd_tx_frame[PD_TX_FRAME_LEN];

// 待处理标志：接收完成中断或应用事件（上电/开机/模式切换）时置 1，由 poll 清除。
// 应用事件只恢复 PIN_PD_EN；是否真正收满一帧由驱动私有标志记录。
// 完成中断不重挂接收：帧收满即停，直到 poll 处理后才重挂。
extern volatile uint32_t pd_rx_flag;

// 初始化 UART 并开始接收。非空的 on_frame 由 poll 在收到合法帧/全零复位时回调；
// 当前 pd_task 传 pd_uart_on_frame（只发布快照），发送由任务主动驱动；传 NULL 则只维护链路。
void pd_link_start(void (*on_frame)(void));

// 处理一次 = 原固件 pd_uart_task 循环体（0x18049CBC–0x18049D28）。
//
// pd_rx_flag == 0 时直接返回 0；只有应用请求而无接收完成事件时只 set(PIN_PD_EN)。
// 两种情况均不 init、不重挂、不清缓冲、不发布帧、不复位电源板。
// 25 字节响应帧才能从帧头到帧尾完整收进已挂好的接收；冷启动缓冲全 0 时也绝不进
// 复位分支，否则全零初值被当成「电源板请求复位」每轮拉低 PIN_PD_EN，电源板永远起不来。
//
// 真正接收完成时清标志，先 bsp_uart_init()（原厂 0x18049CD0，只在收到完整帧后执行：
// 帧已在 RAM 里，清 FIFO / 复位 gState/RxState 均安全；RxState 复位为 READY 也是错位后
// 能重新挂上接收的关键，BUSY_RX 下 HAL_UART_Receive_IT 直接返回 HAL_BUSY），再 set(PIN_PD_EN)，
// 然后按 pd_rx_frame 首尾分支：
//   [0] == A5 且 [24] == 5A：on_frame()（可为空）→ 重挂接收，返回 1；
//   [0] == A5 但尾错：只重挂接收，返回 0；
//   [0] == 0 且 [24] == 0（真实收到的全零帧）：clr(PIN_PD_EN) → deinit → config → init
//     → set(PIN_PD_EN) → 重挂接收 → on_frame() → 再重挂接收（复位支共两次），返回 1；
//   其它（含非法帧，保留线上原始状态）：只重挂接收，返回 0。
// 每次重挂前先 RFRST 清 RX FIFO：「收满一帧即停，处理完才重挂下一帧」——应用始终读
// 静止快照，这是原固件不闪烁的关键。返回值 1 表示走了回帧分支，供自检与链路统计使用。
int pd_link_poll(void);

// 阻塞发送 pd_tx_frame = bsp_uart_transmit(pd_tx_frame, PD_TX_FRAME_LEN, PD_TX_TIMEOUT_MS)：
// 原固件 pd_uart_send_frame 0x1803A31C 的末尾、pd_uart_handshake 0x1803F288 里各有一处。
// 返回 SDK 的 HAL_StatusTypeDef 数值，0 = 成功；原固件的调用点都不看返回值。
// 原固件缺陷 B18（两个任务不加互斥地发送）已消除：发送全部收归 pd_task 单任务，
// 每轮无条件主动喂帧（握手 + 模式命令），与是否收到合法帧无关；ui_task 不再自发发送。
uint8_t pd_link_send(void);

// = 原固件 pd_uart_deinit 0x1803FD58（ota_enter 0x18046BCC 调用）：
// bsp_gpio_cfg_output(PIN_FAN_PWM)，bsp_gpio_clr(PIN_FAN_PWM)（风扇脚改成 GPIO 输出低），bsp_uart_deinit()。
void pd_link_deinit(void);
