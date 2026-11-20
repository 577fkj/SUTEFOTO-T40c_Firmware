// FFE1 查询、参数设置与 Recovery 请求；由 UI 任务执行。
#pragma once
#include <stdint.h>

// item 为 20 字节队列项；载荷从 item[1] 起，实际长度位于 item[19]。
// 检查帧头、帧尾、校验和与各命令长度；无效包不改变参数，也不应答。
// 查询 0x01–0x05、0x20：状态、CCT、HSI、RGBCW、FX 与能力；应答交给 ble_tx_enqueue。
// 设置 0x06–0x09：重置光标、切换模式并立即应用首包参数，按参数范围与静音上限限制。
// RGBCW 设置的 C 在 W 之前，查询的 W 在 C 之前；FX 协议序号从 1 开始。
// 设置成功应答 FA <cmd> 01 <chk> 8A，并更新输入时间、安排延时保存；查询不修改保存标志。
// 0x2D：先保存参数，再请求并进入 Recovery；失败应答 FA 2E 03 31 8A。
// ui_task 仅在开机时处理普通命令，Recovery 请求不受开机状态限制。
void ble_cmd_parse(uint8_t *item);
