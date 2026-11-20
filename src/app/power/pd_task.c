// 电源板 UART 单任务事务。
// 每 100 ms 发送一次握手/模式命令，50 ms 后处理完整响应并发布稳定快照。
// 接收在等待期间保持挂载；UI 只消费快照，不再发送或读取活动 RX 缓冲。
#include "app/power/pd_task.h"
#include "app/power/pd_frame.h"
#include "drivers/pd/pd_link.h"
#include "config/app_config.h"
#include "FreeRTOS.h"
#include "task.h"

void pd_uart_task(void *argument)
{
    (void)argument;
    // 完整帧回调只发布快照，发送统一由下面的事务循环执行。
    pd_link_start(pd_uart_on_frame);
    for (;;) {
        (void)pd_uart_handshake();
        vTaskDelay(PD_TASK_PERIOD_TICKS / 2u);
        (void)pd_link_poll();
        vTaskDelay(PD_TASK_PERIOD_TICKS / 2u);
    }
}
