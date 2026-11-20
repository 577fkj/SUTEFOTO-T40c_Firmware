#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define INC_FREERTOS_H
#define INC_TASK_H
typedef uint32_t StackType_t;
typedef uint32_t UBaseType_t;
typedef void (*TaskFunction_t)(void *);
typedef struct { uint32_t words[24]; } StaticTask_t;
typedef struct task *TaskHandle_t;
#include "../src/app/ble_task_stack.c"

static unsigned real_calls;
static uint32_t real_depth;
static StackType_t *real_stack;

TaskHandle_t __real_xTaskCreateStatic(TaskFunction_t fn, const char *name, uint32_t depth,
                                      void *arg, UBaseType_t priority, StackType_t *stack,
                                      StaticTask_t *tcb)
{
    (void)fn; (void)name; (void)arg; (void)priority; (void)tcb;
    ++real_calls;
    real_depth = depth;
    real_stack = stack;
    return (TaskHandle_t)&real_calls;
}

static void task(void *arg) { (void)arg; }

int main(void)
{
    StackType_t sdk_stack[200];
    StaticTask_t tcb;
    assert(__wrap_xTaskCreateStatic(task, "ble", 200, NULL, 1, sdk_stack, &tcb) != NULL);
    assert(real_calls == 1 && real_depth == 512);
    assert(real_stack == suto_ble_task_stack && real_stack != sdk_stack);

    assert(__wrap_xTaskCreateStatic(task, "other", 200, NULL, 1, sdk_stack, &tcb) != NULL);
    assert(real_calls == 2 && real_depth == 200 && real_stack == sdk_stack);

    // 重复创建也必须使用同一块静态存储，不发生任何 heap_4 分配。
    assert(__wrap_xTaskCreateStatic(task, "ble", 200, NULL, 1, sdk_stack, &tcb) != NULL);
    assert(real_calls == 3 && real_depth == 512 && real_stack == suto_ble_task_stack);
    puts("ble_task_stack_check: BLE=2048 static bytes, non-BLE passthrough, no heap allocation OK");
    return 0;
}
