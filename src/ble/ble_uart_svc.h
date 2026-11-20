#pragma once
// FFE1 数据通道（纯逻辑，不包含协议栈头文件，可在主机上编译）：连接状态、1024 字节发送缓冲与按 MTU 分片、写入数据向应用层的转发。
// 协议栈一侧（三个回调、服务表、定时器）在 ble/ble_app.c。
#include <stdint.h>

// UI 写请求，BLE 任务定时器执行广播和连接操作。
extern volatile uint8_t ble_enabled;

// ---- 连接状态：定义在 ble_uart_svc.c，由 ble_app.c 的协议栈回调改写，其余模块只读 ----
extern uint8_t  ble_con_idx;    // 当前连接号；未连接时 0xFF，初值 0xFF：原固件 0x1104
extern int32_t  ble_connected;  // 已连接 1 / 未连接 0，初值 0；ui_status_bar_draw 0x1803A200 读它：原固件 0x1140
extern uint16_t ble_mtu;        // ATT MTU：初值与每次断开后是 BLE_MTU_DEFAULT（43），MTU 交换事件后是协商值：原固件 0x110C
extern uint8_t  ble_ntf_done;   // 上一条通知已发完 1 / 还没发完 0，初值 1：原固件 0x1105
extern uint8_t  ble_bdaddr[6];  // 蓝牙地址，协议栈就绪时取一次，字节顺序同 dev_manager_get_identity_bdaddr 的输出；
                                // ui_page_set_draw 0x1803D448 读 [0]–[2]：原固件 0x1152

// ---- 发送（F33）----
// 内部状态（ble_uart_svc.c 的 static）：ble_tx_buf[BLE_UART_TX_BUF_SIZE] 原固件 0x1525；
// ble_tx_len（uint16_t，缓冲里的字节数，初值 0）原固件 0x110A。

// 把一条应答追加到发送缓冲（0x1803A378）。
// ble_tx_len + len < 1024 时追加并把 ble_tx_len 加 len，否则整条丢弃（缓冲最多积到 1023 字节）；不看是否已连接。
// data：len 字节。原固件在 ui_task 里调用，没有临界区保护。
void ble_tx_enqueue(const uint8_t *data, uint16_t len);

// 协议栈的通知发送接口，由调用者给出：把 data[0..len) 作为 FFE1 特征值的一条通知发给当前连接。
typedef void (*ble_uart_send_fn)(uint8_t *data, uint16_t len);

// 从缓冲头部取一片发出去（0x180457DC）。ble_app.c 的 20 ms 定时器回调在已连接时、临界区里调用。
// ble_tx_len == 0 或 ble_ntf_done == 0 时什么都不做。否则依次：ble_ntf_done = 0；
// n = min(ble_tx_len, min(ble_mtu − 3, BLE_UART_MAX_LEN))（ble_mtu − 3 按无符号数比较）；ble_tx_len −= n；
// send(ble_tx_buf, n)；把剩下的 ble_tx_len 字节前移到缓冲头部。
// 积压的多条应答因此会拼进同一片。不看 CCCD，对端没订阅也发（原版缺陷 B15）。
void ls_uart_server_send_notification(ble_uart_send_fn send);

// ---- 接收：应用层注册回调 ----
// 回调在 BLE 任务上下文执行，初值 NULL；注册后将写入数据投递到 UI 队列。
extern void (*ble_rx_cb)(const uint8_t *data, uint8_t len); // FFE1 特征值被写入：data 是协议栈的缓冲，只在回调期间有效。
                                                            // P7 注册 ble_rx_post_to_ui_queue（0x18048AD4）

// FFE1 特征值的写请求（0x18048AC0，连同只做转发的 0x18048ACA）：把数据交给 ble_rx_cb。
// len：写入长度截成 8 位后的值（0x18048AC2），调用者传 (uint8_t)length。
void ble_rx_write_ind(const uint8_t *value, uint8_t len);

extern uint8_t ble_notify_enabled, ble_battery_percent;
void ble_tx_reset(void);
