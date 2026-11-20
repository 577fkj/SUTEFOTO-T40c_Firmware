// 电源板 UART 链路：收发帧、收满即停的帧快照、复位脉冲（PIN_PD_EN）、反初始化。
// 对应原固件 pd_uart_task 0x18049CA4 除延时循环以外的部分、HAL_UART_RxCpltCallback 0x1803C300、
// pd_uart_send_frame 0x1803A31C 与 pd_uart_handshake 0x1803F288 的阻塞发送、pd_uart_deinit 0x1803FD58。
// 恢复首个提交实现：UART 直接接收进 pd_rx_frame——拔掉充电器/电源板重启/PD 重协商期间的
// 非法或全零帧必须覆盖旧值，上层输入判据才能失效并断连；「只拷贝合法帧」会令
// pd_rx_frame 冻结在最后一帧合法帧（母线>0x10），表现为充电界面卡死、插拔无反应。
#include "drivers/pd/pd_link.h"
#include "config/board_config.h"
#include "bsp/bsp_uart.h"
#include "bsp/bsp_gpio.h"

// 接收帧 = 原固件 pd_rx_frame（RAM 0x150C，.bss，初值全 0）
uint8_t pd_rx_frame[PD_RX_FRAME_LEN];

// 发送帧 = 原固件 pd_tx_frame（RAM 0x118C），.data 镜像 0x18034B08：A5、11 个 0、5A
uint8_t pd_tx_frame[PD_TX_FRAME_LEN] = { PD_FRAME_HEAD,
                                         0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                         PD_FRAME_TAIL };

// 链路处理请求；实际接收完成另记，避免应用事件被当成新帧。
volatile uint32_t pd_rx_flag;
static volatile uint8_t pd_rx_complete;

// power_mgr 提供的回帧回调，等价于原固件 pd_uart_handshake。
static void (*pd_on_frame)(void);

// 重挂定长接收。先 RFRST 清 RX FIFO 再挂：
// 「完成中断 → poll 重挂」之间接收是停着的，这期间 PD 重协商期的残帧若滞留在
// FIFO 里会混进下一次定长接收的起点，帧边界一旦错开就再也回不来（除帧错外
// 驱动没有其它清 FIFO 的路径），表现为数据拿不到、连接态来回跳、界面一闪一闪。
// 注意：只清 FIFO，不 bsp_uart_init()——后者会复位 RxState/gState。
// 复位状态机的 init 严格放在「已收到完整帧」之后（poll 内），绝不能放在无帧
// 轮次或发帧之后：那会把正在接收、尚未收满的响应打断，帧永远对不齐。
static void pd_rx_rearm(void)
{
    bsp_uart_rx_flush();
    (void)bsp_uart_receive_it(pd_rx_frame, PD_RX_FRAME_LEN);
}

// = 原固件 HAL_UART_RxCpltCallback 0x1803C300：只把 0x1498 的标志置 1。
// 帧收满后接收停在这里，直到 pd_link_poll 处理本帧后才重挂；pd_rx_frame 在
// 应用读取期间是静止的完整快照，避免 ui_task 读到半帧导致判据高频抖动。
static void pd_rx_cplt_callback(void)
{
    pd_rx_complete = 1;
    pd_rx_flag = 1;
}

// = 原固件 pd_uart_task 0x18049CA4 进循环之前的部分（0x18049CA4–0x18049CB8）。
void pd_link_start(void (*on_frame)(void))
{
    pd_on_frame = on_frame;
    bsp_uart_set_rx_callback(pd_rx_cplt_callback);
    bsp_uart_config();
    bsp_uart_init();
    pd_rx_complete = 0;
    pd_rx_rearm();
}

// = 原固件 pd_uart_task 循环体里 vTaskDelay 之前的部分（0x18049CBE–0x18049CF8、0x18049D02–0x18049D28）。
// 原固件用 goto 复用「回帧」（0x18049CE4）与「再挂一次接收」（0x18049CF0）两段代码，这里等价展开：
//   首字节非 A5 非 0（0x18049CDC→0x18049CF0）、或 A5 但尾字节非 5A（0x18049CE2→0x18049CF0）→ 只重挂接收；
//   A5 + 5A（0x18049CE4）→ 回帧，随后落到 0x18049CF0 重挂接收；
//   首尾均 0（0x18049D02–0x18049D28）→ 复位电源板：clr(PIN_PD_EN) → deinit → config → init → set(PIN_PD_EN) →
//     重挂接收（0x18049D24，复位那一支的第一次），跳回 0x18049CE4 回帧，再落到 0x18049CF0 第二次重挂接收。
//
// 【核心时序，务必保持】与原厂完全一致：pd_rx_flag == 0（没有收到完整帧）时
// **直接返回，什么都不做**——不 init、不重挂、不清缓冲。这样 25 字节的响应帧
// 才能从帧头到帧尾完整收进已挂好的接收里。
// T2 曾把 bsp_uart_init() 挪到每轮无条件执行：init 写 FCR=TFRST|RFRST|FIFOEN 清
// FIFO 并把 RxState 复位，若此刻电源板响应只收到一半，这一半就被冲掉、接收从
// 半帧重挂，固定 100ms 相位下帧永远对不齐——数据拿不到、功率乱跳、反复插拔。
// T4 又在无帧轮把 pd_rx_frame 清全零，令 pd_external_present 走断连、触发 idle
// 断电，表现为「亮一下风扇转一下就熄灭，拔出再插（电源板已带电、响应快）才显示」。
// 两处都已删除，回到原厂语义。
//
// init 只在真实收到一帧之后执行：此时帧已在 RAM 快照里，清 FIFO / 复位 RxState
// 都不会破坏它，正是原厂 0x18049CD0 那句的原始位置与用途。
// 全零帧 → 拉低 PIN_PD_EN 复位电源板是原厂语义，只由真实收到的全零帧触发：
// 冷启动无帧（flag=0）绝不进这个分支，否则刚上电的电源板被每轮重启、永远起不来。
// 返回值 1 表示走了回帧分支，供自检与链路统计使用。
int pd_link_poll(void)
{
    if (pd_rx_flag == 0)
        return 0;
    pd_rx_flag = 0;
    if (!pd_rx_complete) {
        // 应用请求只恢复电源板使能，不能打断未完成的接收。
        bsp_gpio_set(PIN_PD_EN);
        return 0;
    }
    pd_rx_complete = 0;

    // 原厂 0x18049CD0：收到完整帧之后才重新初始化 UART。此时清 RX FIFO 与
    // 复位 RxState/gState 均安全；后者让下一轮接收从 READY 状态重新挂上。
    bsp_uart_init();
    bsp_gpio_set(PIN_PD_EN);

    if (pd_rx_frame[0] == PD_FRAME_HEAD)
    {
        if (pd_rx_frame[PD_RX_FRAME_LEN - 1] == PD_FRAME_TAIL)
            goto handshake;                                   // 0x18049CE4
        pd_rx_rearm();                                        // 0x18049CF0
        return 0;
    }
    if (pd_rx_frame[0] == 0 && pd_rx_frame[PD_RX_FRAME_LEN - 1] == 0)
    {
        // 真的收到一帧全 0（电源板请求复位/重新握手）才执行完整复位脉冲。
        bsp_gpio_clr(PIN_PD_EN);                              // 0x18049D04
        bsp_uart_deinit();                                    // 0x18049D0A
        bsp_uart_config();                                    // 0x18049D0E
        bsp_uart_init();                                      // 0x18049D14
        bsp_gpio_set(PIN_PD_EN);                              // 0x18049D1A
        pd_rx_rearm();                                        // 0x18049D24
        goto handshake;                                       // 0x18049D28 → 0x18049CE4
    }
    pd_rx_rearm();                                            // 0x18049CF0
    return 0;
handshake:
    if (pd_on_frame)
        pd_on_frame();
    pd_rx_rearm();                                            // 0x18049CE8 → 0x18049CF0
    return 1;
}

// = 原固件 pd_uart_send_frame 0x1803A31C 的末尾（0x1803A344–0x1803A366）、
//   pd_uart_handshake 0x1803F288 的阻塞发送（0x1803F2A0–0x1803F2AA）。
// 帧内容（握手、输入 / 输出模式各字段）归 power_mgr；发送参数 13 字节 / 1000 ms 照原固件。
// 原版缺陷 B18（两个任务不加互斥地发送）已消除：发送全部收归 pd_task。
uint8_t pd_link_send(void)
{
    return bsp_uart_transmit(pd_tx_frame, PD_TX_FRAME_LEN, PD_TX_TIMEOUT_MS);
}

// = 原固件 pd_uart_deinit 0x1803FD58：风扇脚（5）改成 GPIO 输出并拉低，再反初始化 UART。
void pd_link_deinit(void)
{
    bsp_gpio_cfg_output(PIN_FAN_PWM);
    bsp_gpio_clr(PIN_FAN_PWM);
    bsp_uart_deinit();
}
