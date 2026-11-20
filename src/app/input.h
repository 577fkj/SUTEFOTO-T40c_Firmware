// 输入处理与事件谓词；共享变量只在 P10 input.c 定义。
#pragma once
#include <stdint.h>
#include "app/app_event.h"

extern int32_t input_cursor;        // CCT / HSI / FX 页的光标，0…2：原固件 0x1464，初值 0
extern int32_t input_cursor_rgb;    // RGBCW 页的光标，0…4：原固件 0x1468，初值 0
                                    // 两个都由 key_event_handle 移动；ble_cmd_set_handle 在每条设置命令里把它们清 0（0x1803DB0A）

extern int32_t g_save_flag;         // 参数保存标志：原固件 0x1484，初值 0
                                    // 2：有一次延时保存还没执行。key_event_handle 末尾、app_state_init 0x1803A448 置位；
                                    //    wdt_idle_task 0x18045738 在计时超过 3000 ms 时清 0 并保存
                                    // 1：ble_cmd_parse 每处理一包置位（0x18043F52），不触发保存，并冲掉还没执行的 2
                                    //    （原版缺陷 B12：见 TODO.md §9）

extern uint32_t input_last_event_ms;  // RAM 0x147C，初值 0；输入处理入口/编码器投递后写毫秒，P12 延时保存读取
extern int32_t input_power_long_held; // RAM 0x14A0，初值 0；处理电源长按置 1，扫描器 CLICK/LONG_UP 回调清 0
extern uint8_t input_inout_long_held; // RAM 0x145B，初值 0；In/Out 长按首次动作置 1，任一按键 CLICK/LONG_UP 清 0
extern int32_t input_unlock_count;    // RAM 0x14AC，初值 0；开机等待期有效旋转逐格加 1（A/B 均计，不按加速倍率），
                                      // 达 BOOT_UNLOCK_ROTATIONS 解锁后清 0；app_power_on 与解锁超时也清 0（原版一格即解锁）
// 不再定义已有状态：g_boot_state 属 app_power.h；g_light_updated 属 light_output.h；
// g_limit_mode/g_bri_max 属 thermal.h；pd_rx_flag 属 pd_link.h。

// 0x18043F7C：item 非 NULL，固定 20 字节；只读 [0..2]，id/code 范围见 app_event.h，不修改事件。
// 先更新时间，再按原顺序执行电源长按、模式长按、光标/静音单击、模式单击、B 增/减、A 增/减。
// 模式/光标按完整参数值分派，合法模式 CCT→HSI→RGBCW→FX→SET→CCT；非法模式单击结果以 asm 为准（0）。
// CCT 2800–10000 K（每格 100 K）、GM -10–10、HSI 色相 0–359/饱和度 0–100%、FX 0–20/速度 1–10；
// B 的亮度/RGBCW 上限读取 g_bri_max，静音时每格 1 且上限 25；开启瞬间通道钳 10（B10）。
// A/B 的倍率直接用 P3 encoder_mult_a/b（1 或 10），仅原分支复位；自动移光标由 app_event 的 P3 回调完成。
// 调 P4 param_*，保留 max+step 环绕（B47），不在输入层二次钳位；FX 速度增到头环绕、减到下限停住。
// 门控按分支保留：PA11 单击要求 power_on==1 且 g_light_updated==1；PA08 单击只要求 power_on==1；
// B 增/减不再检查开机/刷新标志，A 增/减要求 g_light_updated==1 且 g_boot_state==0。
// 每次调用末尾无条件 g_save_flag=2，包含无匹配事件；返回固定 2。绘图/开关机通过已有下层与 P12 接口。
int32_t key_event_handle(const app_event_t item);

// 以下 4 个事件谓词只在 input_helpers.c 定义；item 非 NULL，读取固定事件的前三字节。
// id 为完整 int32_t，通常 8/11/100/101；与 item[1] 的 0–255 原样比较，非法 id 不截断、不别名。
// 0x180451C0：返回 1 当且仅当 item 为 {2,id,5}，否则 0；无副作用。
int32_t evt_is_encoder_inc(int32_t id, const app_event_t item);
// 0x180451DA：返回 1 当且仅当 item 为 {2,id,2}，否则 0；不检查按住时长。
int32_t evt_is_key_long(int32_t id, const app_event_t item);
// 0x180451F4：返回 1 当且仅当 item 为 {2,id,6}，否则 0；无副作用。
int32_t evt_is_encoder_dec(int32_t id, const app_event_t item);
// 0x1804520E：返回 1 当且仅当 item 为 {2,id,1}，否则 0；无副作用。
int32_t evt_is_key_click(int32_t id, const app_event_t item);
