// 恢复原厂后的 PD 链路语义自检：
//  - pd_rx_flag==0（无完整帧）时 poll **什么都不做**：不 init、不重挂、不清缓冲、
//    不复位电源板。25 字节响应帧才能从帧头到帧尾完整收进已挂好的接收。
//    T2 的「每轮无条件 init」会打断未收满的响应、T4 的「无帧清全零」会误断连，
//    二者是「插拔才显示 / 亮一下就灭」的根因，均已删除。
//  - 收到完整帧（flag=1）才 bsp_uart_init() 复位 UART 状态机并清 FIFO（原厂 0x18049CD0）；
//    回帧 / 全零复位电源板严格由真实帧内容门控。
//  - 【核心回归】冷启动无帧（flag=0）且 pd_rx_frame 全零时，绝不拉低 PIN_PD_EN。
//  - UART 直接接收进 pd_rx_frame（非法帧也覆盖旧值）；帧收满即停、中断只置标志不重挂，
//    poll 处理完才重挂 → 应用读静止快照（连续接收会撕裂读取，导致充电界面闪烁）。
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define INC_FREERTOS_H
#define INC_TASK_H
static unsigned scheduler_depth;
void vTaskSuspendAll(void) { ++scheduler_depth; }
int xTaskResumeAll(void) { assert(scheduler_depth); --scheduler_depth; return 1; }
#include "drivers/pd/pd_link.c"
#include "app/power/pd_frame.c"

int32_t g_pd_in_mode, g_power_w;
float g_power_frac_w;
light_state_t light_state;
static uint32_t now;
uint32_t bsp_sys_tick_ms(void) { return now; }
uint32_t bsp_sys_enter_critical(void) { return 0; }
void bsp_sys_exit_critical(uint32_t state) { (void)state; }

static unsigned configs, inits, deinits, receives, frames, resets, flushes;
static int flushed;
static uint8_t sent[32][PD_TX_FRAME_LEN];
static unsigned sends;
static void (*rx_callback)(void);
static int rx_active, pd_enabled;
void bsp_uart_config(void) { ++configs; }
void bsp_uart_init(void) { ++inits; rx_active = 0; }
void bsp_uart_deinit(void) { ++deinits; rx_active = 0; }
void bsp_uart_set_rx_callback(void (*cb)(void)) { rx_callback = cb; }
void bsp_uart_rx_flush(void) { ++flushes; flushed = 1; }
uint8_t bsp_uart_receive_it(uint8_t *data, uint16_t size)
{
    assert(size == PD_RX_FRAME_LEN && data == pd_rx_frame);
    assert(flushed); // 重挂前必须先 RFRST 清 RX FIFO
    flushed = 0;
    rx_active = 1; ++receives;
    return 0;
}
uint8_t bsp_uart_transmit(uint8_t *data, uint16_t size, uint32_t timeout)
{
    assert(!scheduler_depth);
    assert(data == pd_tx_frame && size == PD_TX_FRAME_LEN && timeout == PD_TX_TIMEOUT_MS);
    assert(sends < sizeof sent / sizeof sent[0]);
    memcpy(sent[sends++], data, size);
    return 0;
}
void bsp_gpio_set(uint8_t pin) { assert(pin == PIN_PD_EN); pd_enabled = 1; }
void bsp_gpio_clr(uint8_t pin)
{
    assert(pin == PIN_PD_EN || pin == PIN_FAN_PWM);
    if (pin == PIN_PD_EN) { ++resets; pd_enabled = 0; }
}
void bsp_gpio_cfg_output(uint8_t pin) { assert(pin == PIN_FAN_PWM); }

static void on_frame(void)
{
    assert(pd_enabled);
    ++frames;
    pd_uart_handshake();
    assert(!scheduler_depth);
}

// 完成一次接收：直接写入 pd_rx_frame，再触发完成中断。
// 中断只置标志、RX 停在这里（rx_active=0），pd_rx_frame 从此静止直到 poll 重挂。
static void complete(uint8_t head, uint8_t tail, uint8_t payload)
{
    assert(rx_active);
    memset(pd_rx_frame, payload, PD_RX_FRAME_LEN);
    pd_rx_frame[0] = head;
    pd_rx_frame[PD_RX_FRAME_LEN - 1] = tail;
    rx_active = 0;
    rx_callback();
    assert(!rx_active && pd_rx_flag == 1);
    assert(pd_rx_frame[0] == head && pd_rx_frame[PD_RX_FRAME_LEN - 1] == tail);
}

static void check_partial_frame_request(void)
{
    uint8_t previous[PD_RX_FRAME_LEN], current[PD_RX_FRAME_LEN];
    uint32_t age;
    pd_link_start(pd_uart_on_frame);
    memset(pd_rx_frame, 0, sizeof pd_rx_frame);
    const unsigned initial_inits = inits, initial_receives = receives, initial_resets = resets;
    pd_enabled = 0;
    pd_rx_flag = 1;
    assert(pd_link_poll() == 0);
    assert(pd_enabled && rx_active && inits == initial_inits &&
           receives == initial_receives && resets == initial_resets);

    complete(PD_FRAME_HEAD, PD_FRAME_TAIL, 0x11);
    assert(pd_link_poll() == 1);
    const uint32_t sequence = pd_uart_snapshot(previous, &age);
    assert(pd_uart_status() == 0x11);
    const unsigned before_inits = inits, before_receives = receives, before_flushes = flushes;
    now += 100;
    pd_rx_frame[2] = 0x13; pd_rx_frame[3] = 0x88;
    pd_rx_frame[1] = 0;
    for (unsigned request = 0; request < 3; ++request) {
        pd_rx_flag = 1;
        assert(pd_link_poll() == 0);
        assert(rx_active && inits == before_inits && receives == before_receives && flushes == before_flushes);
        assert(pd_uart_snapshot(current, &age) == sequence && age == 100);
        assert(!memcmp(previous, current, sizeof previous));
        assert(pd_uart_status() == 0x11);
    }
    complete(PD_FRAME_HEAD, PD_FRAME_TAIL, 0x22);
    pd_rx_flag = 1;
    assert(pd_link_poll() == 1);
    assert(pd_uart_snapshot(current, &age) == sequence + 1 && age == 0);
    assert(current[2] == 0x22 && current[3] == 0x22);
    assert(pd_uart_status() == 0x22);
    assert(pd_link_poll() == 0);
    now += PD_VALID_FRAME_TIMEOUT_MS + 1u;
    assert(pd_uart_status() == 0);
}

int main(void)
{
    static const uint8_t handshake[PD_TX_FRAME_LEN] = {
        PD_FRAME_HEAD, 2, 9, 0, 0, 0, 0, 0, 0, 0, 0, 0, PD_FRAME_TAIL
    };
    pd_link_start(on_frame); // config + init + 挂接收（接收直接进 pd_rx_frame）
    assert(configs == 1 && inits == 1 && receives == 1);

    // 【关键回归：冷启动无帧】flag=0 时 poll 必须完全空转：不 init、不重挂、
    // 不清缓冲、不复位电源板。旧版每轮 init 打断未收满响应、清全零误断连，
    // 是「要插拔两次 / 亮一下就灭」的根因。所有计数都不许变化。
    {
        const unsigned bi = inits, br = receives, bf = flushes, bres = resets;
        assert(pd_rx_flag == 0);
        assert(pd_link_poll() == 0);
        assert(inits == bi && receives == br && flushes == bf && resets == bres);
        assert(frames == 0 && sends == 0);
        // 无帧轮完全空转：接收仍挂着（start 时挂的），PD_EN 保持初值不被碰。
        assert(rx_active);
    }

    // 真实收到一帧全零（flag=1）：才复位电源板 + 握手（复位支 init 两次、重挂两次）。
    complete(0, 0, 0);
    assert(pd_link_poll() == 1);
    assert(frames == 1 && receives == 3 && inits == 3 && deinits == 1 && resets == 1);
    assert(configs == 2 && sends == 2);
    assert(memcmp(sent[0], handshake, sizeof handshake) == 0);
    assert(sent[1][0] == PD_FRAME_HEAD && sent[1][12] == PD_FRAME_TAIL);

    complete(PD_FRAME_HEAD, PD_FRAME_TAIL, 0x11); // 合法帧：中断后帧静止
    assert(receives == 3); // 完成中断绝不重挂（连续接收会撕裂应用读取）
    assert(pd_link_poll() == 1); // 合法帧：init + 回帧，随后才重挂接收
    assert(frames == 2 && receives == 4 && inits == 4 && deinits == 1 && resets == 1);
    assert(rx_active && pd_rx_frame[8] == 0x11);

    // 回归（充电界面卡死/插拔无反应）：非法帧必须覆盖 pd_rx_frame，
    // 令上层输入判据失效从而断连——「只拷合法帧」会把旧帧冻结。
    complete(0x33, 0x33, 0x33);
    assert(pd_link_poll() == 0); // 垃圾头：不回帧，只重挂接收（init 一次）
    assert(frames == 2 && receives == 5 && inits == 5 && resets == 1);
    assert(pd_rx_frame[0] == 0x33 && pd_rx_frame[PD_RX_FRAME_LEN - 1] == 0x33);

    complete(PD_FRAME_HEAD, 0x77, 0x22); // 帧头对但尾错：不回帧
    assert(pd_link_poll() == 0);
    assert(frames == 2 && receives == 6 && inits == 6);
    assert(pd_rx_frame[0] == PD_FRAME_HEAD && pd_rx_frame[PD_RX_FRAME_LEN - 1] == 0x77);

    complete(PD_FRAME_HEAD, PD_FRAME_TAIL, 0x44);
    assert(pd_link_poll() == 1);
    assert(frames == 3);
    pd_rx_flag = 1; // 应用请求不能将活动接收缓冲当成新帧。
    assert(pd_link_poll() == 0);
    assert(frames == 3 && receives == 7 && inits == 7 && rx_active);

    complete(0, 0, 0); // 真实全零帧：复位电源板并握手（复位支两次重挂）
    assert(pd_link_poll() == 1);
    assert(frames == 4 && receives == 9 && inits == 9 && deinits == 2 && resets == 2);
    assert(configs == 3);

    pd_link_start(NULL); // on_frame 为空不崩
    // 再模拟一次真实全零帧：仍走复位支并 goto handshake 返回 1，只是没有回调发帧。
    {
        const unsigned bfr = frames;
        complete(0, 0, 0);
        assert(pd_link_poll() == 1);
        assert(frames == bfr); // 无回调，不发握手帧
    }
    assert(rx_active && pd_enabled);

    pd_link_deinit();
    assert(!rx_active && deinits == 4);
    assert(flushes == receives); // 每次挂接收都先清 FIFO
    check_partial_frame_request();
    puts("pd_link_check: no work without flag, init only on complete frame, no cold-start reset, quiescent snapshot passed");
    puts("pd_link_check: application requests preserve partial RX, snapshot age and real completion");
    return 0;
}
