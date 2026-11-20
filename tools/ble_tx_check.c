#include <assert.h>
#include <stdio.h>
#include "ble/ble_uart_svc.c"
static unsigned locked, sends, bytes;
uint32_t bsp_sys_enter_critical(void) { assert(!locked); locked = 1; return 0; }
void bsp_sys_exit_critical(uint32_t state) { (void)state; assert(locked); locked = 0; }
static void send_data(uint8_t *data, uint16_t len)
{ assert(data && len <= 244); ++sends; bytes += len; }
int main(void)
{
    uint8_t data[1024] = {0}; ble_con_idx = 0;
    ble_tx_enqueue(data, 1024); assert(ble_tx_len == 1024 && !locked);
    ble_tx_enqueue(data, 1); assert(ble_tx_len == 1024);
    ls_uart_server_send_notification(send_data); assert(!sends);
    ble_notify_enabled = 1; ble_mtu = 247;
    ls_uart_server_send_notification(send_data); assert(sends == 1 && bytes == 244 && !ble_ntf_done);
    ls_uart_server_send_notification(send_data); assert(sends == 1);
    ble_tx_reset(); assert(!ble_tx_len && ble_ntf_done && !ble_notify_enabled);
    ble_notify_enabled = 1; ble_tx_enqueue(data, 4); ble_enabled = 0;
    ls_uart_server_send_notification(send_data); assert(sends == 1);
    ble_enabled = 1; ls_uart_server_send_notification(send_data); assert(sends == 2 && bytes == 248);
    puts("ble_tx_check: subscription gating, bounded atomic enqueue and reconnect reset passed");
}
