// 实际 main 启动轨迹与任务创建失败检查；堆取自 prvHeapInit 0x18047668。
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// 同 pd_task_check：只替换 RTOS 边界，配置、main、看门狗 BSP 使用产品源码。
#include "config/FreeRTOSConfig.h"
#define INC_FREERTOS_H
#define pdPASS 1
#define INC_TASK_H
typedef int32_t BaseType_t;
typedef uint32_t UBaseType_t;
typedef void (*TaskFunction_t)(void *);
typedef struct tskTaskControlBlock *TaskHandle_t;
BaseType_t xTaskCreate(TaskFunction_t entry, const char *name, uint16_t depth,
                       void *arg, UBaseType_t priority, TaskHandle_t *handle);
void vTaskStartScheduler(void);
#define main firmware_main
#include "../src/main.c"
#undef main
#include "bsp/bsp_sys.c"

TaskHandle_t app_pd_uart_task_handle;
TaskHandle_t app_ui_task_handle;
TaskHandle_t app_wdt_idle_task_handle;
TaskHandle_t app_fx_task_handle;

static char trace[32];
static unsigned trace_len, created;
static int fail_at;
static struct tskTaskControlBlock { uint32_t unused; } handles[4];
static int wired;

static void record(char call)
{
    assert(trace_len + 1 < sizeof trace);
    trace[trace_len++] = call;
    trace[trace_len] = '\0';
}

void sys_init_app(void) { record('S'); }
void app_recovery_sync(void) { record('M'); }
void platform_reset(uint32_t reason) { (void)reason; assert(0); }
void ble_init(void) { record('B'); }
void rtos_init(void) { record('R'); }
void bsp_platform_init(void) { record('P'); }
void ble_task_init(void) { record('L'); }
void app_tasks_register_callbacks(void)
{
    assert(!wired);
    wired = 1;
    record('C');
}

// 按产品头文件的真实回调符号比较身份；本测试不执行 BLE 事件业务。
void dev_manager_callback(enum dev_evt_type type, union dev_evt_u *evt)
{
    (void)type; (void)evt; assert(0);
}
void gap_manager_callback(enum gap_evt_type type, union gap_evt_u *evt, uint8_t idx)
{
    (void)type; (void)evt; (void)idx; assert(0);
}
void gatt_manager_callback(enum gatt_evt_type type, union gatt_evt_u *evt, uint8_t idx)
{
    (void)type; (void)evt; (void)idx; assert(0);
}
void dev_manager_init(void (*cb)(enum dev_evt_type, union dev_evt_u *))
{
    assert(cb == dev_manager_callback); record('D');
}
void gap_manager_init(void (*cb)(enum gap_evt_type, union gap_evt_u *, uint8_t))
{
    assert(cb == gap_manager_callback); record('G');
}
void gatt_manager_init(void (*cb)(enum gatt_evt_type, union gatt_evt_u *, uint8_t))
{
    assert(cb == gatt_manager_callback); record('A');
}

HAL_StatusTypeDef HAL_IWDG_Init(uint32_t load)
{
    assert(load == 0x50000 && trace_len != 0 && trace[trace_len - 1] == 'S');
    record('W');
    return HAL_OK;
}
HAL_StatusTypeDef HAL_IWDG_Refresh(void) { assert(0); return HAL_ERROR; }
HAL_StatusTypeDef HAL_TRNG_Init(void) { assert(0); return HAL_ERROR; }
HAL_StatusTypeDef HAL_TRNG_GenerateRandomNumber(uint32_t *value)
{
    (void)value; assert(0); return HAL_ERROR;
}
static uint32_t tick;
uint32_t systick_get_value(void) { return tick; }
uint32_t enter_critical(void) { return 0; }
void exit_critical(uint32_t state) { (void)state; }
void ls_assert(const char *e, const char *f, int l) { (void)e; (void)f; (void)l; record('E'); }
void arm_cm_delay_asm(uint32_t cycles) { (void)cycles; assert(0); }

void pd_uart_task(void *arg) { (void)arg; assert(0); }
void ui_task(void *arg) { (void)arg; assert(0); }
void wdt_idle_task(void *arg) { (void)arg; assert(0); }
void fx_task(void *arg) { (void)arg; assert(0); }

// APP 的四个业务任务。
static const struct {
    TaskFunction_t entry;
    const char *name;
    uint16_t depth;
    UBaseType_t priority;
    TaskHandle_t *handle;
} expected[] = {
    {pd_uart_task,  "get sensor data", 200, 3, &app_pd_uart_task_handle},
    {ui_task,       "get sensor data", 400, 2, &app_ui_task_handle},
    {wdt_idle_task, "get sensor data", 200, 2, &app_wdt_idle_task_handle},
    {fx_task,       "get sensor data", 200, 3, &app_fx_task_handle},
};

BaseType_t xTaskCreate(TaskFunction_t entry, const char *name, uint16_t depth,
                       void *arg, UBaseType_t priority, TaskHandle_t *handle)
{
    unsigned i = created++;
    assert(i < 4 && wired);
    assert(entry == expected[i].entry && strcmp(name, expected[i].name) == 0);
    assert(depth == expected[i].depth && priority == expected[i].priority && arg == NULL);
    assert(handle == expected[i].handle && *handle == NULL);
    for (unsigned j = 0; j < i; ++j)
        assert(handle != expected[j].handle);
    record((char)('0' + i));
    if ((int)i == fail_at)
        return -1; // 原码不检查 errCOULD_NOT_ALLOCATE_REQUIRED_MEMORY，仍创建后续任务。
    *handle = &handles[i];
    return 1;
}

void vTaskStartScheduler(void)
{
    assert(wired && created == 4);
    record('Z');
    // C 是分层接线；其余调用次序直接取自原 main。
    assert(strcmp(trace, "SWMBDGACRPL0123Z") == 0);
    for (unsigned i = 0; i < 4; ++i)
        assert(*expected[i].handle == ((int)i == fail_at ? NULL : &handles[i]));
}

static void check_heap(void)
{
    extern uint8_t ucHeap[configTOTAL_HEAP_SIZE];
    // ARM32 BlockLink_t 为 next 指针32位 + size_t32位，不用主机的指针/size_t布局。
    struct arm32_block { uint32_t next, size; };
    _Static_assert(sizeof(struct arm32_block) == 8, "ARM32 heap header");
    _Static_assert(configTOTAL_HEAP_SIZE == 8400 && configAPPLICATION_ALLOCATED_HEAP == 1,
                   "original heap configuration");
    _Static_assert(sizeof app_heap_storage == 8404, "heap storage plus four-byte prefix");
    uintptr_t base = (uintptr_t)ucHeap;
    assert((uintptr_t)app_heap_storage % 8 == 0);
    assert(base == (uintptr_t)app_heap_storage + 4 && base % 8 == 4);
    uintptr_t start = (base + 7u) & ~(uintptr_t)7u;
    uintptr_t end = (base + 8400u - sizeof(struct arm32_block)) & ~(uintptr_t)7u;
    assert(start - base == 4 && end - start == 8384);
    uint32_t original_start = (UINT32_C(0x71BC) + 7u) & ~UINT32_C(7);
    uint32_t original_end = (UINT32_C(0x71BC) + 8400u - 8u) & ~UINT32_C(7);
    assert(original_start == 0x71C0 && original_end == 0x9280);
    assert(original_end - original_start == 8384);
}

int main(void)
{
    check_heap();
    tick = 10; assert(bsp_sys_tick_elapsed_ms(0) == 10);
    tick = 0; assert(bsp_sys_tick_elapsed_ms(UINT32_MAX) == 1);
    // 正常启动以及四个创建点逐一失败；包括返回调度器之后 main 的原版返回值。
    for (fail_at = -1; fail_at < 4; ++fail_at) {
        trace_len = created = 0;
        wired = 0;
        trace[0] = '\0';
        for (unsigned i = 0; i < 4; ++i)
            *expected[i].handle = NULL;
        assert(firmware_main() == (fail_at < 0 ? 0 : 1));
        if (fail_at < 0) assert(strcmp(trace, "SWMBDGACRPL0123Z") == 0);
        else { assert(created == (unsigned)fail_at + 1 && trace[trace_len - 1] == 'E' && !strchr(trace, 'Z')); }
    }
    puts("app_main_check: BLE callback identities, wiring, WDT(0x50000), four tasks and scheduler OK");
    puts("app_main_check: ARM32 heap header=8, ucHeap%8=4, initial free=8384; allocation failures preserved");
    return 0;
}
