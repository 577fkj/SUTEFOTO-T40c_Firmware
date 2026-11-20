// 电源板帧构造、解码与原版共享缓冲发送包装。
#include "app/power/pd_frame.h"
#include <string.h>
#include "app/power/power_mgr.h"
#include "bsp/bsp_sys.h"
#include "config/app_config.h"
#include "FreeRTOS.h"
#include "task.h"
#include "drivers/pd/pd_link.h"

pd_measurements_t pd_measurements; // 原 RAM 0x1110–0x1118，初值全零。
static uint8_t stable_rx[PD_RX_FRAME_LEN];
static uint32_t stable_sequence, stable_last_ms;

static bool valid_frame(const uint8_t rx[PD_RX_FRAME_LEN])
{
    return rx[0] == PD_FRAME_HEAD && rx[PD_RX_FRAME_LEN - 1] == PD_FRAME_TAIL;
}

// 发布与读取均使用短中断临界区，BSTIM 也可读取完整快照。
void pd_uart_on_frame(void)
{
    if (!valid_frame(pd_rx_frame))
        return;
    uint32_t state = bsp_sys_enter_critical();
    memcpy(stable_rx, pd_rx_frame, sizeof stable_rx);
    stable_last_ms = bsp_sys_tick_ms();
    ++stable_sequence;
    bsp_sys_exit_critical(state);
}

uint32_t pd_uart_snapshot(uint8_t rx[PD_RX_FRAME_LEN], uint32_t *age_ms)
{
    uint32_t state = bsp_sys_enter_critical();
    memcpy(rx, stable_rx, sizeof stable_rx);
    *age_ms = stable_sequence ? bsp_sys_tick_ms() - stable_last_ms : UINT32_MAX;
    const uint32_t sequence = stable_sequence;
    bsp_sys_exit_critical(state);
    return sequence;
}

uint8_t pd_uart_status(void)
{
    uint8_t rx[PD_RX_FRAME_LEN];
    uint32_t age_ms;
    return pd_uart_snapshot(rx, &age_ms) != 0 && age_ms <= PD_VALID_FRAME_TIMEOUT_MS
        ? rx[1] : 0;
}

// 0x1803C450 / 0x1803F150：LDRB + REV16 的大端字段读取。
static uint16_t read_be16(const uint8_t *bytes)
{
    return (uint16_t)(((uint16_t)bytes[0] << 8) | bytes[1]);
}

// 0x1803C450 / 0x1803F150：电池、母线测量字段，输出模式在 10V 切换电流字段。
void pd_uart_decode_frame(const uint8_t rx[PD_RX_FRAME_LEN], int in_mode,
                          pd_measurements_t *out)
{
    out->battery_mv = read_be16(&rx[8]);
    out->battery_ma = read_be16(&rx[10]);
    out->bus_mv = read_be16(&rx[2]);
    out->bus_ma = read_be16(&rx[in_mode == 1 ||
                                 out->bus_mv < PD_OUT_CURRENT_FIELD_BUS_MV ? 4 : 6]);
    out->battery_raw_mv = out->battery_mv;
}

// 0x1803F288：握手只覆盖两个字节，其余沿用共享缓冲。
void pd_uart_build_handshake_frame(uint8_t tx[PD_TX_FRAME_LEN])
{
    tx[1] = 0x02;
    tx[2] = 0x09;
}

// 0x1803C450 / 0x1803A31C：输入模式与各母线电压带的限流。
void pd_uart_build_in_frame(const uint8_t rx[PD_RX_FRAME_LEN],
                            uint8_t tx[PD_TX_FRAME_LEN])
{
    const uint32_t voltage = read_be16(&rx[2]);
    const uint16_t available = read_be16(&rx[6]);
    uint16_t comparison;
    uint16_t limit;

    tx[1] = 0x45;
    tx[3] = 0x2A;
    tx[4] = 0;
    tx[11] = 0;

    // 原 asm 的四个重叠范围合起来恰为 [4865,16000)，保留无符号减法。
    if (voltage - PD_IN_CURRENT_MIN_BUS_MV <
        PD_IN_CURRENT_MID_BUS_MV - PD_IN_CURRENT_MIN_BUS_MV) {
        comparison = PD_IN_CURRENT_LOW_LIMIT_MA;
        limit = PD_IN_CURRENT_LOW_LIMIT_MA;
    } else if (voltage - PD_IN_CURRENT_MIN_BUS_MV <
               PD_IN_CURRENT_HIGH_BUS_MV - PD_IN_CURRENT_MIN_BUS_MV) {
        comparison = PD_IN_CURRENT_MID_AVAIL_MA;
        limit = PD_IN_CURRENT_MID_LIMIT_MA;
    } else if (voltage > PD_IN_CURRENT_TOP_BUS_MV) {
        comparison = PD_IN_CURRENT_TOP_AVAIL_MA;
        limit = PD_IN_CURRENT_TOP_LIMIT_MA;
    } else {
        // 原 0x1803C4FA–0x1803C506：21–23V / <4865mV 不更新旧限流，状态异常也一样。
        return;
    }

    if (rx[1] != 0x11) {
        limit = PD_IN_CURRENT_DEFAULT_MA;
    } else if (available <= comparison) {
        tx[9] = rx[6];
        tx[10] = rx[7];
        return;
    }
    tx[9] = (uint8_t)(limit >> 8);
    tx[10] = (uint8_t)limit;
}

// 0x1803F150 / 0x1803A31C：输出电压与功率档，参数按原 LDRH 无符号读取。
void pd_uart_build_out_frame(const light_state_t *state,
                             uint8_t tx[PD_TX_FRAME_LEN])
{
    tx[1] = 0x19;
    tx[3] = 0;
    tx[5] = (uint8_t)(PD_OUT_VOLTAGE_LIMIT_MV >> 8);
    tx[6] = (uint8_t)PD_OUT_VOLTAGE_LIMIT_MV;
    tx[11] = 1;

    if (state->power_on != 1) {
        tx[4] = 0x28;
        return;
    }

    uint16_t intensity = (uint16_t)state->brightness;
    if ((uint16_t)state->mode == LIGHT_MODE_RGBCW) {
        intensity = (uint16_t)state->r;
        if ((uint16_t)state->g > intensity) intensity = (uint16_t)state->g;
        if ((uint16_t)state->b > intensity) intensity = (uint16_t)state->b;
        if ((uint16_t)state->w > intensity) intensity = (uint16_t)state->w;
        if ((uint16_t)state->c > intensity) intensity = (uint16_t)state->c;
    }
    tx[4] = intensity == 0 ? 0x28 :
            intensity <= PD_OUT_BRIGHTNESS_LOW_PCT ? 0x1B :
            intensity <= PD_OUT_BRIGHTNESS_MID_PCT ? 0x0F : 0x08;
}

// 单任务事务使用最近完整快照构造发送帧；无帧或快照过期时按冷启动处理。
uint8_t pd_uart_send_frame(void)
{
    uint8_t rx[PD_RX_FRAME_LEN];
    uint32_t age_ms;
    const bool fresh = pd_uart_snapshot(rx, &age_ms) != 0 &&
                       age_ms <= PD_VALID_FRAME_TIMEOUT_MS;
    if (!fresh)
        memset(rx, 0, sizeof rx);

    vTaskSuspendAll();
    if (g_pd_in_mode == 1)
        pd_uart_build_in_frame(rx, pd_tx_frame);
    else
        pd_uart_build_out_frame(&light_state, pd_tx_frame);
    (void)xTaskResumeAll();
    return pd_link_send();
}

// 每次事务需要时先发握手，再发模式帧；是否握手只取决于完整快照。
void pd_uart_handshake(void)
{
    uint8_t rx[PD_RX_FRAME_LEN];
    uint32_t age_ms;
    const bool fresh = pd_uart_snapshot(rx, &age_ms) != 0 &&
                       age_ms <= PD_VALID_FRAME_TIMEOUT_MS;
    if (!fresh || rx[14] == 0) {
        vTaskSuspendAll();
        pd_uart_build_handshake_frame(pd_tx_frame);
        (void)xTaskResumeAll();
        (void)pd_link_send();
    }
    (void)pd_uart_send_frame();
}

// 以同一组测量更新显示瓦数和充满判定使用的功率。
void power_calc_watts(void)
{
    const double current_a = (double)pd_measurements.bus_ma / 1000.0;
    const double voltage_v = (double)pd_measurements.bus_mv / 1000.0;
    g_power_frac_w = (float)(voltage_v * current_a);
    g_power_w = (int32_t)(voltage_v * current_a);
}
