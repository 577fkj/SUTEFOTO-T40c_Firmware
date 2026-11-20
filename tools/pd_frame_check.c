#define INC_FREERTOS_H
#define INC_TASK_H
static unsigned scheduler_depth;
void vTaskSuspendAll(void) { ++scheduler_depth; }
int xTaskResumeAll(void) { --scheduler_depth; return 1; }
// PD 帧自检；期望字节/边界来自 0x1803C450、0x1803F150、0x1803A31C、0x1803F288、0x1803DD14 asm。
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "app/power/pd_frame.c"

// 记录发送的帧和测量值。
uint8_t pd_rx_frame[PD_RX_FRAME_LEN];
uint8_t pd_tx_frame[PD_TX_FRAME_LEN];
int32_t g_pd_in_mode;
int32_t g_power_w;
float g_power_frac_w;
light_state_t light_state;
static uint32_t now;
uint32_t bsp_sys_tick_ms(void) { return now; }
static unsigned critical_depth;
uint32_t bsp_sys_enter_critical(void) { return critical_depth++; }
void bsp_sys_exit_critical(uint32_t state) { assert(critical_depth == state + 1); critical_depth = state; }

static uint8_t sent[4][PD_TX_FRAME_LEN];
static unsigned send_count;
static uint8_t send_status[4];

uint8_t pd_link_send(void)
{
    assert(!scheduler_depth && !critical_depth);
    assert(send_count < 4);
    memcpy(sent[send_count], pd_tx_frame, PD_TX_FRAME_LEN);
    return send_status[send_count++];
}

static void put_be16(uint8_t *bytes, uint16_t value)
{
    bytes[0] = (uint8_t)(value >> 8);
    bytes[1] = (uint8_t)value;
}

static void seed_tx(uint8_t tx[PD_TX_FRAME_LEN])
{
    for (unsigned i = 0; i < PD_TX_FRAME_LEN; ++i) tx[i] = (uint8_t)(0x80u + i);
}

static void check_decode(void)
{
    uint8_t rx[PD_RX_FRAME_LEN] = {
        0, 0, 0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF0, 0x12, 0xAB
    };
    pd_measurements_t out;
    pd_measurements.bus_mv = 0xBEEF;
    pd_uart_decode_frame(rx, 1, &out);
    assert(out.battery_mv == 0xDEF0 && out.battery_ma == 0x12AB);
    assert(out.battery_raw_mv == 0xDEF0 && out.bus_mv == 0x1234 && out.bus_ma == 0x5678);
    assert(pd_measurements.bus_mv == 0xBEEF); // 纯解码不动全局，也不验证首尾。
    pd_uart_decode_frame(rx, 0, &out);
    assert(out.bus_ma == 0x5678);
    put_be16(&rx[2], 9999);
    pd_uart_decode_frame(rx, -1, &out);
    assert(out.bus_mv == 9999 && out.bus_ma == 0x5678);
    put_be16(&rx[2], 10000);
    pd_uart_decode_frame(rx, 2, &out);
    assert(out.bus_mv == 10000 && out.bus_ma == 0x9ABC);
    pd_uart_decode_frame(rx, 1, &out);
    assert(out.bus_ma == 0x5678);
}

static void check_input(void)
{
    // 0x1803C530–0x1803C550 字面量与 STRB：中档 2200/2100，顶档 1500/1480。
    static const struct {
        uint16_t voltage, available;
        uint8_t status;
        uint16_t expected;
    } cases[] = {
        {0, 65535, 0x10, 0xCAFE}, {4864, 65535, 0x11, 0xCAFE},
        {4865, 0, 0x11, 0}, {5000, 2999, 0x11, 2999},
        {5000, 3000, 0x11, 3000}, {5000, 3001, 0x11, 3000},
        {9000, 65535, 0x11, 3000}, {11000, 3001, 0x11, 3000},
        {11001, 3001, 0x11, 3000}, {12999, 3001, 0x11, 3000},
        {13000, 3001, 0x11, 3000}, {15000, 3001, 0x11, 3000},
        {15999, 3001, 0x11, 3000}, {16000, 2201, 0x11, 2100},
        {20000, 2199, 0x11, 2199}, {20000, 2200, 0x11, 2200},
        {20000, 2201, 0x11, 2100}, {20999, 65535, 0x11, 2100},
        {21000, 65535, 0x11, 0xCAFE}, {22000, 65535, 0x10, 0xCAFE},
        {23000, 65535, 0x11, 0xCAFE}, {23001, 1501, 0x11, 1480},
        {24000, 1499, 0x11, 1499}, {24000, 1500, 0x11, 1500},
        {24000, 1501, 0x11, 1480}, {65535, 65535, 0x11, 1480},
        {5000, 0, 0x00, 1600}, {20000, 65535, 0x12, 1600},
        {24000, 100, 0xFF, 1600}, {4864, 100, 0x00, 0xCAFE},
        {21000, 100, 0x00, 0xCAFE}, {23000, 100, 0x00, 0xCAFE}
    };
    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        uint8_t rx[PD_RX_FRAME_LEN] = {0};
        uint8_t tx[PD_TX_FRAME_LEN], expected[PD_TX_FRAME_LEN];
        rx[1] = cases[i].status;
        put_be16(&rx[2], cases[i].voltage);
        put_be16(&rx[6], cases[i].available);
        seed_tx(tx);
        tx[9] = 0xCA;
        tx[10] = 0xFE;
        memcpy(expected, tx, sizeof(expected));
        expected[1] = 0x45;
        expected[3] = 0x2A;
        expected[4] = 0;
        expected[11] = 0;
        put_be16(&expected[9], cases[i].expected);
        pd_uart_build_in_frame(rx, tx);
        assert(memcmp(tx, expected, sizeof(tx)) == 0);
    }
}

static void expect_output(const light_state_t *state, uint8_t code)
{
    uint8_t tx[PD_TX_FRAME_LEN], expected[PD_TX_FRAME_LEN];
    seed_tx(tx);
    memcpy(expected, tx, sizeof(expected));
    expected[1] = 0x19;
    expected[3] = 0;
    expected[4] = code;
    expected[5] = 0x2E;
    expected[6] = 0xE0;
    expected[11] = 1;
    pd_uart_build_out_frame(state, tx);
    assert(memcmp(tx, expected, sizeof(tx)) == 0);
}

static void check_output(void)
{
    static const int16_t modes[] = {0x81, 0x82, 0x83, 0x85, 0x184}; // 0x184 不别名 RGBCW。
    static const int16_t levels[] = {0, 1, 35, 36, 65, 66, 100, -1};
    static const uint8_t codes[] = {0x28, 0x1B, 0x1B, 0x0F, 0x0F, 0x08, 0x08, 0x08};
    light_state_t state = {0};
    state.power_on = 1;
    for (unsigned m = 0; m < sizeof(modes) / sizeof(modes[0]); ++m) {
        state.mode = modes[m];
        for (unsigned i = 0; i < sizeof(levels) / sizeof(levels[0]); ++i) {
            state.brightness = levels[i];
            expect_output(&state, codes[i]);
        }
    }
    int16_t *channels[] = {&state.r, &state.g, &state.b, &state.w, &state.c};
    for (unsigned c = 0; c < 5; ++c) {
        for (unsigned i = 0; i < sizeof(levels) / sizeof(levels[0]); ++i) {
            memset(&state, 0, sizeof(state));
            state.power_on = 1;
            state.mode = 0x84;
            state.brightness = 100; // RGBCW 必须忽略总亮度，五路任何一路都影响档位。
            *channels[c] = levels[i];
            expect_output(&state, codes[i]);
        }
    }
    state.r = 35; state.g = 65; state.b = 36; state.w = 1; state.c = 0;
    expect_output(&state, 0x0F);
    state.power_on = 0;
    expect_output(&state, 0x28);
    state.power_on = 2;
    expect_output(&state, 0x28);
    state.power_on = -1;
    expect_output(&state, 0x28);
}

static void check_send_and_handshake(void)
{
    uint8_t expected[PD_TX_FRAME_LEN];
    memset(pd_rx_frame, 0, sizeof(pd_rx_frame));
    // 完整帧发布不修改 UI 已消费的测量值。
    pd_rx_frame[0] = PD_FRAME_HEAD;
    pd_rx_frame[PD_RX_FRAME_LEN - 1] = PD_FRAME_TAIL;
    pd_rx_frame[1] = 0x11;
    put_be16(&pd_rx_frame[2], 5000);
    put_be16(&pd_rx_frame[4], 1200);
    put_be16(&pd_rx_frame[6], 3200);
    put_be16(&pd_rx_frame[8], 8000);
    put_be16(&pd_rx_frame[10], 321);
    seed_tx(pd_tx_frame);
    memcpy(expected, pd_tx_frame, sizeof(expected));
    expected[1] = 2;
    expected[2] = 9;
    g_pd_in_mode = 1;
    send_count = 0;
    send_status[0] = 2; // 0x1803F288 不看握手 HAL 返回值。
    send_status[1] = 3;
    pd_measurements.bus_mv = 0xBEEF;
    pd_uart_on_frame();
    uint8_t rx[PD_RX_FRAME_LEN];
    uint32_t age;
    assert(pd_uart_snapshot(rx, &age) != 0 && age == 0 && !critical_depth);
    assert(!memcmp(rx, pd_rx_frame, sizeof rx) && pd_measurements.bus_mv == 0xBEEF);
    pd_uart_handshake();
    assert(send_count == 2 && memcmp(sent[0], expected, sizeof(expected)) == 0);
    expected[1] = 0x45;
    expected[3] = 0x2A;
    expected[4] = 0;
    expected[9] = 0x0B;
    expected[10] = 0xB8;
    expected[11] = 0;
    assert(memcmp(sent[1], expected, sizeof(expected)) == 0);
    assert(pd_measurements.bus_mv == 0xBEEF);

    pd_rx_frame[14] = 1;
    pd_uart_on_frame();
    send_count = 0;
    pd_uart_handshake();
    assert(send_count == 1 && memcmp(sent[0], expected, sizeof(expected)) == 0);

    g_pd_in_mode = 2; // 只有恰为 1 才是输入；其它值输出。
    light_state.mode = 0x81;
    light_state.power_on = 1;
    light_state.brightness = 66;
    put_be16(&pd_rx_frame[2], 10000);
    pd_uart_on_frame();
    expected[1] = 0x19;
    expected[3] = 0;
    expected[4] = 8;
    expected[5] = 0x2E;
    expected[6] = 0xE0;
    expected[11] = 1;
    send_count = 0;
    send_status[0] = 7;
    assert(pd_uart_send_frame() == 7);
    assert(send_count == 1 && memcmp(sent[0], expected, sizeof(expected)) == 0);

    pd_rx_frame[14] = 0;
    pd_uart_on_frame();
    send_count = 0;
    pd_uart_handshake();
    assert(send_count == 2);
    uint8_t handshake[PD_TX_FRAME_LEN];
    memcpy(handshake, expected, sizeof(handshake));
    handshake[1] = 2;
    handshake[2] = 9;
    assert(memcmp(sent[0], handshake, sizeof(handshake)) == 0);
    assert(memcmp(sent[1], expected, sizeof(expected)) == 0);

    // 回归：PD 协商期的错位/垃圾帧不得把随机解码值写进 pd_measurements，
    // 否则电池字段可能落进低电窗口，开机被误判低电压关回充电界面。
    pd_measurements.bus_mv = 7777;
    pd_measurements.battery_raw_mv = 8100;
    pd_rx_frame[0] = 0x33;
    pd_rx_frame[PD_RX_FRAME_LEN - 1] = 0x77;
    put_be16(&pd_rx_frame[2], 0xDEAD);
    put_be16(&pd_rx_frame[8], 5500); // 假低电压，若被解码即触发误关机
    send_count = 0;
    (void)pd_uart_send_frame();
    assert(send_count == 1);
    assert(pd_measurements.bus_mv == 7777 && pd_measurements.battery_raw_mv == 8100);
}

static void check_power(void)
{
    // 0x1803DD14：double 除法/乘法，再向零取整。
    static const struct { uint16_t mv, ma; int32_t watts; } cases[] = {
        {0, 65535, 0}, {999, 999, 0}, {12345, 2345, 28},
        {576, 46875, 26}, // 原函数仿真：double 除法舍入后略低于 27，再向零截断。
        {20000, 2499, 49}, {20000, 2500, 50}, {65535, 65535, 4294}
    };
    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        pd_measurements.bus_mv = cases[i].mv;
        pd_measurements.bus_ma = cases[i].ma;
        g_power_w = -1;
        power_calc_watts();
        assert(g_power_w == cases[i].watts);
        assert(g_power_frac_w == (float)((double)cases[i].mv * cases[i].ma / 1000000.0));
    }
}

int main(void)
{
    assert(pd_measurements.battery_mv == 0 && pd_measurements.battery_ma == 0);
    assert(pd_measurements.battery_raw_mv == 0 && pd_measurements.bus_mv == 0);
    assert(pd_measurements.bus_ma == 0);
    check_decode();
    check_input();
    check_output();
    check_send_and_handshake();
    check_power();
    puts("pd_frame_check: decode, input bands, RGBCW/output, handshake/send, power/sample OK");
    return 0;
}
