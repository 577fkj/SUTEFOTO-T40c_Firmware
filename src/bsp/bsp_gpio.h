#pragma once
// GPIO：上电引脚初始化、引脚读写、编码器 EXTI 的开关与中断回调转发。
// 原固件没有 BSP 层，应用代码直接调 SDK 的 io_*；这里每个函数对应原固件的一个函数或一类调用点，地址写在注释里。
// pin 一律用 board_config.h 的 PIN_*（编码 port<<4 | num，与 SDK 的 PAxx / PBxx / PCxx 相同）。
#include <stdint.h>
#include <stdbool.h>

// Recovery 入口清理启动按键，跳转 APP 前保存；APP 在 UI 队列可用后取出一次。
void bsp_gpio_boot_key_reset(void);
void bsp_gpio_boot_key_save(void);
bool bsp_gpio_boot_key_take(uint32_t *held_ms, bool *released);

// 上电引脚初始化 = 原固件 app_gpio_init 0x18045384，ui_task 0x180452E4 开头调用一次。顺序照原固件：
//   1. encoder_io_init(PIN_ENC_B_1, PIN_ENC_B_2)，再 encoder_io_init(PIN_ENC_A_1, PIN_ENC_A_2)；
//   2. io_cfg_input_pullup 0x18044C56（配成输入，再上拉 KEY_IO_PULL）：PIN_KEY_MODE、PIN_KEY_POWER；
//   3. PIN_FAN_PWM 配成输出后置低，PIN_PWR_HOLD 配成输出后置高，PIN_PD_EN 配成输出后置高。
// encoder_io_init 对脚 1、脚 2 依次各做：配成输入、上拉（ENC_IO_PULL）、配置双沿 EXTI、使能；
// 双沿由 bsp_gpio.c 在 SDK 单边沿初始化之上直接设置 EFTS/ERTS，不修改 SDK。
void bsp_gpio_init(void);

// 编码器相位字节 = 原固件 RAM 0x1455（初值 0）。写它的初始化代码只有 encoder_io_init 0x18042DE6；
// 之后由 drivers/encoder 的中断处理当作编码器 B（PA09 / PA07）的「上一次相位」使用（io_exti_callback 0x18044D40）。
// 原固件两次 encoder_io_init 写的是同一个字节：第二次（编码器 A：PA06 / PA12）覆盖第一次（编码器 B），
// 编码器 A 自己的上一次相位（RAM 0x1456）没有被初始化、保持 0。照搬，不要改成各写各的。
extern uint8_t bsp_gpio_enc_phase;

// 关掉 4 个编码器脚的 EXTI = 原固件 encoder_exti_disable 0x18042D70（ota_enter 0x18046BCC 调用）：
// 依次 io_exti_enable(pin, false)：PIN_ENC_B_1、PIN_ENC_B_2、PIN_ENC_A_1、PIN_ENC_A_2。原固件没有重新打开的路径。
void bsp_gpio_enc_exti_disable(void);

// 注册编码器中断回调。电源键启动捕获由 BSP 内部处理，其余引脚原样转发 pin；
// cb 在中断上下文执行，nostep_code 在 LPWKUP 时为 0，其他上下文为 2。没注册（NULL）时不调用。
// 原固件 io_exti_callback 0x18044D40 的函数体（两个编码器的解码）属于 drivers/encoder。
void bsp_gpio_set_exti_callback(void (*cb)(uint8_t pin, uint8_t nostep_code));

// 下面四个各包一个 SDK 调用，供上层在原固件的调用点原样使用（原固件的调用者见 LE5010_decomp/calls.tsv）。
void    bsp_gpio_cfg_output(uint8_t pin);   // io_cfg_output 0x18044C6A：配成输出。上层的调用点只有 pd_uart_deinit 0x1803FD58（PIN_FAN_PWM）
void    bsp_gpio_set(uint8_t pin);          // io_set_pin 0x180450D4：输出高
void    bsp_gpio_clr(uint8_t pin);          // io_clr_pin 0x18044C8A：输出低
uint8_t bsp_gpio_read(uint8_t pin);         // io_read_pin 0x180450B6：返回引脚电平 0 / 1

extern uint8_t bsp_gpio_enc_a_phase;
