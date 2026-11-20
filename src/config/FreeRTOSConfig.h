#pragma once
// FreeRTOS 配置：以 SDK 的 examples/ble/ble_dis_freertos/FreeRTOSConfig.h 为底，取值按原固件改（TODO.md §7 U1）。
// 节拍是 100 Hz（10 ms）：原固件的 vTaskDelay / xQueueReceive 参数都是节拍数，不是毫秒；
// APP 毫秒计时使用含睡眠补偿的 RTOS 节拍；启动阶段和 Recovery 使用 SysTick。
// 节拍由 BLE 定时器驱动（soc/arm_cm/le501x/compiler/gnu/port.c）。

#include "sdk_config.h"
#include "ls_dbg.h"

#define configUSE_PREEMPTION                    1
#define configUSE_PORT_OPTIMISED_TASK_SELECTION 0
#define configUSE_TICKLESS_IDLE                 1
#define configCPU_CLOCK_HZ                      (SDK_HCLK_MHZ * 1000000)
#define configSYSTICK_CLOCK_HZ                  1000000
#define configTICK_RATE_HZ                      100
#define configMAX_PRIORITIES                    5       // prvInitialiseNewTask 0x180477E0：优先级 ≥5 钳到 4
#define configMINIMAL_STACK_SIZE                128     // Idle 任务的栈深度（字），vTaskStartScheduler 0x1804B8F6
#define configMAX_TASK_NAME_LEN                 16      // 0x180477D2
#define configUSE_16_BIT_TICKS                  0
#define configIDLE_SHOULD_YIELD                 1
#define configUSE_TASK_NOTIFICATIONS            1
#define configTASK_NOTIFICATION_ARRAY_ENTRIES   3
#define configUSE_MUTEXES                       0
#define configUSE_RECURSIVE_MUTEXES             0
#define configUSE_COUNTING_SEMAPHORES           0
#define configUSE_ALTERNATIVE_API               0
#define configQUEUE_REGISTRY_SIZE               10      // vQueueAddToRegistry 0x1804B554
#define configUSE_QUEUE_SETS                    0
#define configUSE_TIME_SLICING                  0
#define configUSE_NEWLIB_REENTRANT              0
#define configENABLE_BACKWARD_COMPATIBILITY     0
#define configNUM_THREAD_LOCAL_STORAGE_POINTERS 5
#define configSTACK_DEPTH_TYPE                  uint16_t
#define configMESSAGE_BUFFER_LENGTH_TYPE        size_t

// 内存：BLE 任务由 SDK 静态创建，Timer 命令队列也是静态队列，因此保留静态分配支持。
// 应用任务仍使用 heap_4；Idle/Timer 任务使用 SDK 官方静态实现，不再经覆盖层改为动态分配。
#define configSUPPORT_STATIC_ALLOCATION             1
#define configSUPPORT_DYNAMIC_ALLOCATION            1
#define configTOTAL_HEAP_SIZE                       8400    // prvHeapInit 0x18047668：ucHeap 0x71BC，长 0x20D0
#define configAPPLICATION_ALLOCATED_HEAP            1       // main.c 固定 ucHeap%8==4，初始可用 8384 字节
#define configSTACK_ALLOCATION_FROM_SEPARATE_HEAP   1

#define configUSE_IDLE_HOOK                     0
#define configUSE_TICK_HOOK                     0
#define configCHECK_FOR_STACK_OVERFLOW          0
#define configUSE_MALLOC_FAILED_HOOK            0
#define configUSE_DAEMON_TASK_STARTUP_HOOK      0

#define configGENERATE_RUN_TIME_STATS           0
#define configUSE_TRACE_FACILITY                0
#define configUSE_STATS_FORMATTING_FUNCTIONS    0

#define configUSE_CO_ROUTINES                   0
#define configMAX_CO_ROUTINE_PRIORITIES         1

// Timer 任务：xTimerCreateTimerTask 0x1804CB98 以优先级 5、栈 128 字创建（优先级在创建时钳到 4，与 BLE 任务相同）；
// 命令队列 10 项、每项 12 字节（prvCheckForValidListAndQueue 0x180474F4）。
#define configUSE_TIMERS                        1
#define configTIMER_TASK_PRIORITY               configMAX_PRIORITIES    // BLE 任务优先级 = 它减 1
#define configTIMER_QUEUE_LENGTH                10
#define configTIMER_TASK_STACK_DEPTH            configMINIMAL_STACK_SIZE

#define configASSERT(x) LS_ASSERT(x)

#define INCLUDE_vTaskPrioritySet                1
#define INCLUDE_uxTaskPriorityGet               1
#define INCLUDE_vTaskDelete                     1
#define INCLUDE_vTaskSuspend                    1
#define INCLUDE_xResumeFromISR                  1
#define INCLUDE_vTaskDelayUntil                 1
#define INCLUDE_vTaskDelay                      1
#define INCLUDE_xTaskGetSchedulerState          1
#define INCLUDE_xTaskGetCurrentTaskHandle       1
#define INCLUDE_uxTaskGetStackHighWaterMark     0
#define INCLUDE_xTaskGetIdleTaskHandle          0
#define INCLUDE_eTaskGetState                   0
#define INCLUDE_xEventGroupSetBitFromISR        1
#define INCLUDE_xTimerPendFunctionCall          0
#define INCLUDE_xTaskAbortDelay                 0
#define INCLUDE_xTaskGetHandle                  0
#define INCLUDE_xTaskResumeFromISR              1
