// FFE1 数据通道（纯逻辑）：连接状态、发送缓冲的入队与按 MTU 分片、写入数据向应用层的转发。
#include "ble/ble_uart_svc.h"
#include <string.h>
#include "config/app_config.h"
#include "bsp/bsp_sys.h"

volatile uint8_t ble_enabled = 1;
uint8_t  ble_con_idx = 0xFF;
int32_t  ble_connected;
uint16_t ble_mtu = BLE_MTU_DEFAULT;
uint8_t ble_notify_enabled;
uint8_t ble_battery_percent;
uint8_t  ble_ntf_done = 1;
uint8_t  ble_bdaddr[6];
void (*ble_rx_cb)(const uint8_t *data, uint8_t len);

static uint8_t ble_tx_buf[BLE_UART_TX_BUF_SIZE];    // 原固件 0x1525
// 原固件 0x110A。ui_task 入队、BLE 任务发送，两边都改写它；volatile 使每次读写都按源码的次序落到内存上
static volatile uint16_t ble_tx_len;

// 0x1803A378
// 原版缺陷 B25：见 TODO.md §9
void ble_tx_enqueue(const uint8_t *data, uint16_t len)
{
    if (!data || !len) return;
    uint32_t state = bsp_sys_enter_critical();
    if ((uint32_t)ble_tx_len + len <= BLE_UART_TX_BUF_SIZE) {
        memcpy(ble_tx_buf + ble_tx_len, data, len);
        ble_tx_len += len;
    }
    bsp_sys_exit_critical(state);
}

// 0x180457DC。原固件在这里取 FFE1 的属性句柄并调 gatt_manager_server_send_notification，这两步由 send 做。
// 原版缺陷 B15：见 TODO.md §9
void ls_uart_server_send_notification(ble_uart_send_fn send)
{
    if (!ble_enabled || !ble_notify_enabled || ble_con_idx == 0xFF || ble_mtu <= 3 || ble_tx_len == 0 || ble_ntf_done == 0)   // 0x180457E0
        return;
    ble_ntf_done = 0;
    uint32_t max = (uint32_t)ble_mtu - 3;   // 无符号（0x18045802–0x18045806）：MTU 小于 3 时回绕成大数，按 244 算
    if (max >= BLE_UART_MAX_LEN)
        max = BLE_UART_MAX_LEN;
    uint16_t have = ble_tx_len;             // 0x1804580A
    uint16_t n = max >= have ? have : max;
    ble_tx_len = have - n;                  // 0x18045822
    send(ble_tx_buf, n);
    // 原固件是 __aeabi_memcpy（0x18045836）：两段重叠、目的地址在前，结果相同。长度在 send 之后重读（0x18045832）
    memmove(ble_tx_buf, ble_tx_buf + n, ble_tx_len);
}

// 0x18048AC0，连同只做转发的 0x18048ACA
void ble_rx_write_ind(const uint8_t *value, uint8_t len)
{
    if (ble_rx_cb)
        ble_rx_cb(value, len);
}

void ble_tx_reset(void)
{
    uint32_t state = bsp_sys_enter_critical();
    ble_tx_len = 0;
    ble_ntf_done = 1;
    ble_notify_enabled = 0;
    bsp_sys_exit_critical(state);
}
