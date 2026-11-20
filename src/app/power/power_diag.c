// 充电链路观测：不改变电源管理状态，只把原始帧和各级判定送到 FFE1。
#include "app/power/power_diag.h"
#include <stdio.h>
#include <string.h>
#include "FreeRTOS.h"
#include "task.h"
#include "app/app_power.h"
#include "app/app_tasks.h"
#include "app/power/power_mgr.h"
#include "app/power/pd_frame.h"
#include "ble/ble_uart_svc.h"
#include "bsp/bsp_sys.h"
#include "config/app_config.h"
#include "drivers/pd/pd_link.h"

#define POWER_DIAG_PERIOD_MS 500u

static void append_hex(char *dst, size_t size, int *used,
                       const char *name, const uint8_t *data, size_t len)
{
    static const char hex[] = "0123456789ABCDEF";
    int n = snprintf(dst + *used, size - (size_t)*used, ",%s=", name);
    if (n < 0 || (size_t)n >= size - (size_t)*used)
        return;
    *used += n;
    for (size_t i = 0; i < len && *used + 2 < (int)size; ++i) {
        dst[(*used)++] = hex[data[i] >> 4];
        dst[(*used)++] = hex[data[i] & 0x0F];
    }
    dst[*used] = '\0';
}

void power_diag_report(void)
{
    static uint32_t last_ms, sequence;
    uint8_t rx[PD_RX_FRAME_LEN], tx[PD_TX_FRAME_LEN];
    char line[320];

    if (!ble_connected || !ble_notify_enabled)
        return;
    const uint32_t now = bsp_sys_tick_ms();
    if (sequence && now - last_ms < POWER_DIAG_PERIOD_MS)
        return;

    uint32_t frame_age_ms;
    const uint32_t frame_sequence = pd_uart_snapshot(rx, &frame_age_ms);
    const bool valid = frame_sequence != 0 && frame_age_ms <= PD_VALID_FRAME_TIMEOUT_MS &&
                       rx[0] == PD_FRAME_HEAD && rx[sizeof rx - 1] == PD_FRAME_TAIL;
    pd_measurements_t measurements;
    pd_uart_decode_frame(rx, g_pd_in_mode, &measurements);

    vTaskSuspendAll();
    memcpy(tx, pd_tx_frame, sizeof tx);
    const int mode = g_pd_in_mode;
    const int power_on = light_state.power_on;
    const int32_t boot = g_boot_state;
    const int32_t idle = power_idle_ticks;
    const uint8_t external = pd_external_present;
    const uint8_t fast = pd_fast_charge_active;
    const uint8_t full = power_charge_complete;
    const power_mgr_debug_t manager = power_mgr_debug;
    (void)xTaskResumeAll();
    last_ms = now;

    // 输入判据直接上报 power_mgr 的判定结果（manager.input），不在本地维护第二份。
    const bool charging = external && mode == 1;
    int used = snprintf(line, sizeof line,
        "$CHG,%lu,%lu,on=%d,boot=%ld,mode=%ld,valid=%d,input=%d,ext=%u,chg=%d,"
        "fs=%lu,age=%lu,idle=%ld,status=%02X,bus=%u,busma=%u,batt=%u,battma=%u,"
        "pct=%ld,bars=%ld,fast=%u,act=%u,full=%u,ms=%02X,mi=%u,mb=%u,cc=%u,dc=%u",
        (unsigned long)sequence++, (unsigned long)now,
        power_on, (long)boot, (long)mode,
        (int)valid, (int)manager.input, (unsigned)external, (int)charging,
        (unsigned long)frame_sequence, (unsigned long)frame_age_ms,
        (long)idle, (unsigned)rx[1],
        (unsigned)measurements.bus_mv, (unsigned)measurements.bus_ma,
        (unsigned)measurements.battery_mv, (unsigned)measurements.battery_ma,
        (long)light_param_get(LIGHT_P_BATT_PCT),
        (long)light_param_get(LIGHT_P_BATT_BARS), (unsigned)fast,
        (unsigned)manager.charge_active, (unsigned)full,
        (unsigned)manager.status, (unsigned)manager.input,
        (unsigned)manager.bus_mv, (unsigned)manager.connect_count,
        (unsigned)manager.disconnect_count);
    if (used < 0 || (size_t)used >= sizeof line)
        return;
    append_hex(line, sizeof line, &used, "rx", rx, sizeof rx);
    append_hex(line, sizeof line, &used, "tx", tx, sizeof tx);
    if (used + 2 >= (int)sizeof line)
        return;
    line[used++] = '\r';
    line[used++] = '\n';
    ble_tx_enqueue((const uint8_t *)line, (uint16_t)used);
}
