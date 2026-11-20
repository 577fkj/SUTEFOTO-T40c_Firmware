// 电源板UART任务入口，主动喂帧心跳 + 链路维护，定义于pd_task.c。
#pragma once
// 合并原厂 ui_task 的 100 ms 主动喂帧与 pd_uart_task 的 UART 状态机维护，单任务串行：
// pd_link_start(pd_uart_on_frame) 注册完整帧发布回调，之后每轮
//   pd_uart_handshake() 无条件喂帧（按需握手 + 模式命令）
//   → 延时 PD_TASK_PERIOD_TICKS/2（50 ms，等待响应收满）
//   → pd_link_poll() 处理完整帧并发布快照、重挂接收
//   → 再延时 PD_TASK_PERIOD_TICKS/2，永不返回。
// 发送与收帧完全解耦：链路失步后不依赖合法帧也能自愈。
// HAL重初始化、严格帧校验、全零复位脉冲全归P3，不在任务重复实现，无返回值。
void pd_uart_task(void *argument);
