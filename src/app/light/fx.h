// 特效接口：24 字节段、带有符号随机数的段生成与纯渲染，以及 RTOS 任务编排。
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "app/light/light_tables.h"  // fx_seg_t、fx_tbl_*、fx_speed_tbl 直接用 P4，不另定义表或段类型
#include "app/light/light_calc.h"    // light_ch

_Static_assert(sizeof(fx_seg_t) == 24 && offsetof(fx_seg_t, time_ms) == 0 &&
               offsetof(fx_seg_t, var_ms) == 2 && offsetof(fx_seg_t, rgb_a) == 8 &&
               offsetof(fx_seg_t, white_a) == 12 && offsetof(fx_seg_t, rgb_b) == 16 &&
               offsetof(fx_seg_t, white_b) == 20 && offsetof(fx_seg_t, type) == 22 &&
               offsetof(fx_seg_t, repeat) == 23, "特效段的大小和偏移必须与原固件一致");

// 随机数来源（ls_rand 0x1804599C）：有符号 32 位，负数不取绝对值、不掩符号位；固件绑定 bsp_sys_rand。
// 每次实际需要随机数才调用；包括 fx_render 在 var_ms == 0 时仍调用一次。回调不可为 NULL。
typedef int32_t (*fx_rand_fn)(void);

// fx_task 的随机数与毫秒时钟来源；用于硬件/主机注入，不增加用户可配置项。
// tick_ms 对应 get_tick_ms 0x18043A54；elapsed_ms 对应 tick_elapsed_ms 0x18049EC0，
// start==0 返回 0，回绕时少算 1 ms 的原版行为由回调保留。三个回调都不可为 NULL。
typedef struct {
    fx_rand_fn rand;
    uint32_t (*tick_ms)(void);
    uint32_t (*elapsed_ms)(uint32_t start_ms);
} fx_sources_t;

// 段填充（0x18048DA4）：out 非 NULL；time_ms 是有符号 16 位毫秒，var_ms 是无符号 16 位毫秒；
// level_a/b 为 0–255；rgb_a/b 为 0x00RRGGBB（高字节不参与渲染）；white_a/b 为 CW<<8 | WW；type 为原版 0–9。
// 写各字段并置 repeat=1，不改 +6/+7/+14/+15 的填充字节；无返回值，不做范围检查。
void fx_seg_fill(fx_seg_t *out, int16_t time_ms, uint16_t var_ms, uint8_t level_a, uint8_t level_b,
                 uint32_t rgb_a, uint16_t white_a, uint32_t rgb_b, uint16_t white_b, uint8_t type);

// 带重复数的段填充（0x18048DCA）：参数同上，repeat 为 0–255 的周期数，填充后覆盖 repeat；无返回值。
void fx_seg_fill_rep(fx_seg_t *out, int16_t time_ms, uint16_t var_ms, uint8_t level_a, uint8_t level_b,
                     uint32_t rgb_a, uint16_t white_a, uint32_t rgb_b, uint16_t white_b, uint8_t type, uint8_t repeat);

// 表取段（0x18041BEC）：out/table/step 非 NULL，table_bytes 是表的字节数，至少 24 且为 24 的倍数。
// *step 先按无符号 32 位对 table_bytes/24 取模并写回，再复制该段的全部 24 字节；不递增 step；无返回值。
void fx_seg_from_table(fx_seg_t *out, const fx_seg_t *table, uint32_t table_bytes, int32_t *step);

// 速度倍率（0x18049734）：显式传参数 11 的速度，低于 1 按 1、高于 10 按 10；
// 速度 10…1 返回 1/2/3/5/7/10/14/20/30/45；纯逻辑，不读取参数或时钟。
int32_t fx_speed_factor(int speed);

// 下一段（0x18048DF4）：fx_index 为完整整数特效号，支持 0–35；33、>=36、负数均走 Lightning 分支，不截为 uint8_t。
// out/rand 非 NULL；factor 是 fx_speed_factor 返回的整数倍率（1–45）。返回本次生成后递增的内部段计数。
// fx.c 独占 last_index（原 RAM 0x1450）和 step（0x144C），初值均为 0；完整特效号变化才清 step，速度变化不清。
// 表/随机段选择后，time_ms 按有符号读、乘 factor、向零除 2、截成 16 位；var_ms 按无符号读，同样缩放、截断。
// Fire/Faultbulb/TV/CANDLE 等分支已经乘过 factor 的地方再照原码缩放，不统一改成一次缩放。
// 原版缺陷 B06：见 TODO.md §9；3000 ms、factor=30 得 -20536，factor=45 得 1964，负周期由任务直接跳过。
int32_t fx_next_segment(int fx_index, fx_seg_t *out, int32_t factor, fx_rand_fn rand);

// 特效功率归一化（0x18047338）：level 是电平×亮度比例/2，正常范围 0–0.5；
// 原样将 light_ch[i] 变为 (level×0.95+0.05)×light_ch[i]/五路总和，依原版 float/double 次序；无返回值。
// 原版缺陷 B08：见 TODO.md §9；保留逐路运算，原除法的零操作数结果为 +0，全黑直接 PWM 为 0。
void fx_normalize_power(float level);

// 纯渲染（0x18048700）：seg/rand 非 NULL，elapsed_ms 是段起点之后的整数毫秒，非 float 的位型；
// brightness 为亮度/100，正常 0–1。rand 每帧调用一次，以有符号余数加有符号 time_ms 后转为 uint32_t 周期 T，
// 相位为 (elapsed_ms % T)/T；type 8 的脉冲比较使用有符号 elapsed_ms % time_ms。除数为 0 的余数按 U11 取 0（B07）。
// type 0–9 按原码算电平、颜色和归一化；type 7 颜色乘法不除 255。只更新 light_ch，无返回值、无硬件/RTOS/时钟调用。
// 原码尾部 light_apply_channels_now 的副作用交由 fx_task 在本函数返回后执行一次，不能经过渐变。
void fx_render(const fx_seg_t *seg, uint32_t elapsed_ms, float brightness, fx_rand_fn rand);

// FreeRTOS 任务（0x18048964）：arg==NULL 时使用 bsp_sys_rand/tick_ms/tick_elapsed_ms；
// 非 NULL 时指向有效且生命周期覆盖任务的 const fx_sources_t，仅替换随机数/毫秒时钟来源。无返回值，持续循环。
// 入口调 bsp_sys_trng_init 一次（0x1804896A；0x18048A28 回跳到 0x1804896E，不重新初始化）。
// 非 FX 模式先 vTaskDelay(30)；开机且 FX 时记录完整特效号/速度和起点时刻，取段，elapsed 从 0 开始。
// repeat×有符号 time_ms−1 > 有符号 elapsed 时：渲染、直接输出、vTaskDelay(1)，再检查特效号/速度/模式变化，随后读取 elapsed_ms。
// 不额外增加段内 power_on 打断；无论是否生成/渲染，轮末 vTaskDelay(10)。所有延时参数是 RTOS 拍数（100 Hz：每拍 10 ms）。
void fx_task(void *arg);

// 运行时缩放使用 32 位；常量段保持原始 24 字节布局。
extern uint32_t fx_time_factor;
uint32_t fx_duration_ms(const fx_seg_t *seg);
