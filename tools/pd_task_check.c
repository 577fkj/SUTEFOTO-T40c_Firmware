// PD 单任务事务自检：发布回调 + 发送/等待/接收，不允许 UI 再发送。
#include <assert.h>
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>

#define INC_FREERTOS_H
#define INC_TASK_H
typedef uint32_t TickType_t;
void vTaskDelay(TickType_t ticks);
#include "app/power/pd_task.c"

volatile uint32_t pd_rx_flag;
uint8_t pd_rx_frame[PD_RX_FRAME_LEN];
uint8_t pd_tx_frame[PD_TX_FRAME_LEN];

static jmp_buf finished;
static unsigned starts, polls, delays, handshakes;
static void (*registered_on_frame)(void);

void pd_link_start(void (*on_frame)(void))
{
    ++starts;
    registered_on_frame = on_frame;
}

int pd_link_poll(void)
{
    ++polls;
    return 0;
}

void pd_uart_on_frame(void) {}
void pd_uart_handshake(void) { ++handshakes; }

void vTaskDelay(TickType_t ticks)
{
    assert(ticks == PD_TASK_PERIOD_TICKS / 2u);
    ++delays;
    static unsigned budget = 5;
    if (--budget == 0)
        longjmp(finished, 1);
}

int main(void)
{
    int argument = 1;
    if (setjmp(finished) == 0) {
        pd_uart_task(&argument);
        assert(0 && "pd_uart_task 不得返回");
    }
    assert(starts == 1);
    assert(registered_on_frame == pd_uart_on_frame);
    assert(handshakes == 3 && polls == 2 && delays == 5);
    assert(PD_TASK_PERIOD_TICKS == 10u);
    assert(pd_rx_flag == 0);
    puts("pd_task_check: single-sender 100 ms transaction and complete-frame callback OK");
    return 0;
}
