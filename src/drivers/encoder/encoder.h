#pragma once
// 两路编码器的完整周期解码；本板 00↔11 可合并两个边沿，往返抖动相互抵消。
#include <stdbool.h>
#include <stdint.h>

#define ENC_EVT_INC 5
#define ENC_EVT_DEC 6
#define ENC_EVT_NOSTEP 2 // 保留 BSP 回调参数，驱动不再产生无步进事件。

typedef struct {
    bool (*enabled)(void);
    // 保留接口；光标由 UI 消费事件时更新。
    void (*cursor)(uint8_t id);
    // 两个编码器均在有效周期完成后调用；返回 true 时消费该次旋转。
    bool (*unlock)(void);
    void (*event)(uint8_t id, uint8_t code);
} encoder_hooks_t;

// 每个有效周期固定一步。
extern volatile uint8_t encoder_mult_a, encoder_mult_b;
// hooks 必须长期有效；在 bsp_gpio_init 初始化相位和 EXTI 之前注册。
void encoder_init(const encoder_hooks_t *hooks);
// 按键事件时丢弃半周期并重新同步当前相位，防止按键机械联动被解码成旋转。
void encoder_reset(void);
void encoder_io_callback(uint8_t pin, uint8_t nostep_code);
