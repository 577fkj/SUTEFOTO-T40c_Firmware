// BLE 任务栈适配：不改变 SDK 任务体与初始化流程，只扩大 ECDSA 验签所需栈空间。
#include <stdint.h>
#include <string.h>
#include "FreeRTOS.h"
#include "task.h"

#define SUTO_BLE_TASK_STACK_WORDS 512u
#define SDK_BLE_TASK_STACK_WORDS  200u

// 使用静态存储：heap_4 还要容纳 UI 队列和 BLE 软件定时器，不能承担这 2048 字节。
static StackType_t suto_ble_task_stack[SUTO_BLE_TASK_STACK_WORDS];

TaskHandle_t __real_xTaskCreateStatic(TaskFunction_t pxTaskCode, const char *pcName,
                                      uint32_t ulStackDepth, void *pvParameters,
                                      UBaseType_t uxPriority, StackType_t *puxStackBuffer,
                                      StaticTask_t *pxTaskBuffer);

TaskHandle_t __wrap_xTaskCreateStatic(TaskFunction_t pxTaskCode, const char *pcName,
                                      uint32_t ulStackDepth, void *pvParameters,
                                      UBaseType_t uxPriority, StackType_t *puxStackBuffer,
                                      StaticTask_t *pxTaskBuffer)
{
    if (pcName != NULL && strcmp(pcName, "ble") == 0 && ulStackDepth == SDK_BLE_TASK_STACK_WORDS)
    {
        puxStackBuffer = suto_ble_task_stack;
        ulStackDepth = SUTO_BLE_TASK_STACK_WORDS;
    }
    return __real_xTaskCreateStatic(pxTaskCode, pcName, ulStackDepth, pvParameters,
                                    uxPriority, puxStackBuffer, pxTaskBuffer);
}
