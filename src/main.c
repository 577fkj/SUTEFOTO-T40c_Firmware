// 入口：初始化编排与启动调度（F02）。
#include "ls_ble.h"
#include "platform.h"
#include "ls_dbg.h"
#include "FreeRTOS.h"
#include "task.h"
#include "config/app_config.h"
#include "bsp/bsp_sys.h"
#include "bsp/bsp_platform.h"
#include "ble/ble_app.h"
#include "recovery/recovery_sync.h"
#include "app/app_tasks.h"
#include "app/light/fx.h"
#include "app/power/pd_task.h"

// SDK soc/arm_cm/le501x/freertos_adapt_ble.c 提供，没有头文件声明（官方例程也是这样声明）。
void ble_task_init(void);
void rtos_init(void);

// prvHeapInit 0x18047668：原 ucHeap=0x71BC，8400 字节，8 字节对齐后可用 8384 字节。
// 固定 ucHeap%8==4，不让其它 BSS 的布局改变 heap_4 的起始空闲量；不修改 SDK 分配器。
uint8_t app_heap_storage[configTOTAL_HEAP_SIZE + 4] __attribute__((aligned(8), used)) = {0};
__asm__(".global ucHeap\n.set ucHeap, app_heap_storage + 4");

// 原固件 main 0x18045AAC。
int main(void)
{
    sys_init_app();
    bsp_sys_wdt_init(IWDG_LOAD_VALUE);
    app_recovery_sync();
    ble_init();
    dev_manager_init(dev_manager_callback);
    gap_manager_init(gap_manager_callback);
    gatt_manager_init(gatt_manager_callback);
    app_tasks_register_callbacks();
    rtos_init();
    bsp_platform_init();
    ble_task_init();
    // 原版缺陷 B87：0x18045AE8–0x18045B50 不检查创建结果，失败仍启动调度器；见 TODO.md §9。
    if (xTaskCreate(pd_uart_task, TASK_NAME_COMMON, TASK_PD_UART_STACK, NULL, TASK_PD_UART_PRIO, &app_pd_uart_task_handle) != pdPASS) goto startup_failed;
    if (xTaskCreate(ui_task, TASK_NAME_COMMON, TASK_UI_STACK, NULL, TASK_UI_PRIO, &app_ui_task_handle) != pdPASS) goto startup_failed;
    if (xTaskCreate(wdt_idle_task, TASK_NAME_COMMON, TASK_WDT_IDLE_STACK, NULL, TASK_WDT_IDLE_PRIO, &app_wdt_idle_task_handle) != pdPASS) goto startup_failed;
    if (xTaskCreate(fx_task, TASK_NAME_COMMON, TASK_FX_STACK, NULL, TASK_FX_PRIO, &app_fx_task_handle) != pdPASS) goto startup_failed;
    vTaskStartScheduler();
    return 0;
startup_failed:
    ls_assert("task allocation", __FILE__, __LINE__);
    return 1;
}
