#pragma once
// 灯光计算回归测试的期望值。行类型在这里，数据在 light_orig_vectors.inc。
// 数据的写法：每张表是一个 static const 数组，名字与元素类型见下面各段，项数用 ORIG_COUNT 取；
// float 按 %.9g 写（能逐位还原 float32）；只用数字字面量和本文件的 ORIG_* 常量；结果是 NaN 或无穷大的输入不收。
// 自检的比较方式：不经过 cos 的结果（CCT、RGBCW、曲线、风扇、参数）要求与原固件逐位相同，float 用 == 比较；
// 经过 cos 的（HSI）容差 1e-5，因为主机 libm 的 cos 可以与目标机差 1 ulp。
#include <stdint.h>

#define ORIG_COUNT(a)       ((int)(sizeof(a) / sizeof((a)[0])))
#define ORIG_CH_SENTINEL    9.0f    // 调用 light_calc_* 之前 light_ch 五项的填充值

// ---- tools/light_calc_check.c ----
// 三个 light_calc_* 的取值方法：light_state 清 0，mode 置成对应模式，写入本行的参数（16 位字段，只取低 16 位），
// light_ch 五项填 ORIG_CH_SENTINEL，调用原固件函数，取调用后的 light_ch（0x971C，顺序 R、G、B、CW、WW）。
// on = 1：原固件算完调了 light_apply_channels 0x18042F04（本工程的函数返回 true）。
// on = 0：原固件调的是 pwm_all_off 0x1804A6C4，没有动 light_ch（本工程返回 false，light_ch 保持调用前的值）；此时 ch 全 0，不比较。

// light_calc_cct 0x18041A54 → orig_cct[]。
// 至少包含：5600 K / 亮度 50 / GM 0、GM ±10、亮度 5 / 20 / 40 / 60 / 90 各一组、亮度分段的边界（10、30、50、75）、
// 色温上下限、色温 ≤75 的四个选表分支（B03）、亮度 0。
typedef struct {
    int32_t cct;        // light_state.cct，K
    int32_t bri;        // light_state.brightness，%
    int32_t gm;         // light_state.gm，−10…+10
    int32_t on;
    float   ch[5];
} orig_cct_row_t;

// light_calc_hsi 0x18044894 → orig_hsi[]。
// 至少包含：饱和度 0、色相 0 / 60 / 300 × 饱和度 100 / 50、六个 60° 扇区各一组、色相超过 359、亮度 0。
typedef struct {
    int32_t hue;        // light_state.hue，度
    int32_t sat;        // light_state.sat，%
    int32_t bri;
    int32_t on;
    float   ch[5];
} orig_hsi_row_t;

// light_calc_rgbw 0x18048600 → orig_rgbw[]。不看亮度，每次都算，没有 on。
// 至少包含：总量 <100、恰好 100、>100；R 为 0、R 非 0（按 R + 1 算）、R = 100（+1 被封顶）；五路全 0。
typedef struct {
    int32_t r, g, b, w, c;  // light_state.r / g / b / w（暖白）/ c（冷白），0–100
    float   ch[5];
} orig_rgbw_row_t;

// led_curve_lookup 0x18041368 → orig_curve[]：r0 = 通道，r1 = v 的位型，返回的 r0 是占空比的位型。
// 每个通道至少包含 v = 0、v = 本通道最后一个 X（led_curve_x[ch][100]）、中间值及 1 < v <= 98 的原镜像零输出（B04）。
typedef struct {
    int32_t ch;         // 0–4：R、G、B、CW、WW
    float   v;
    float   duty;
} orig_curve_row_t;

// ---- tools/light_param_check.c ----
// light_param_default 0x180452AC → orig_param_default[60]（uint8_t）：light_state 的 60 字节先全填 0xEE，调用后的内容。
// light_param_set 0x18048CE0 → orig_param_set[60]（uint8_t）：light_state 清 0，对 id = −1…20 依次调
//   light_param_set(id, 0x1234FF00 + id)，之后的 60 字节。
// light_param_get 0x18043308 → orig_param_get[]：light_state 的第 i 字节填 0x80 + i（i = 0…59），读 id = −1…20 的返回值。
typedef struct {
    int32_t id;
    int32_t value;      // r0 按有符号 32 位
} orig_param_get_row_t;

// param_inc* / param_dec* → orig_incdec[]：light_state 清 0，mode 置成本行的值，*p 置成 start，调用后取 *p。
// 至少包含原固件 key_event_handle 0x18043F7C 的各种用法（亮度与 R/G/B/C/W、静音模式下每格 1、色温、GM、色相、饱和度、
// 特效序号、特效速度；step 取 1 和 10），每种都走到上下边界和环绕处，以及调用点没有用到的分支。
enum {
    ORIG_INC,           // param_inc         0x18047104
    ORIG_INC_SIGNED,    // param_inc_signed  0x180470A4
    ORIG_INC_LIMITED,   // param_inc_limited 0x18047130
    ORIG_INC_WRAP,      // param_inc_wrap    0x18047156
    ORIG_DEC,           // param_dec         0x180471BE
    ORIG_DEC_LIMITED,   // param_dec_limited 0x180471EC
    ORIG_DEC_WRAP,      // param_dec_wrap    0x1804720E
};
typedef struct {
    int32_t fn;         // ORIG_INC…ORIG_DEC_WRAP
    int32_t mode;       // 调用时的 light_state.mode（0x81…0x84）
    int32_t start;      // *p 的初值（有符号 16 位）
    int32_t max, min, wrap;
    int32_t step;       // 第五个实参；ORIG_INC、ORIG_INC_SIGNED、ORIG_DEC 没有这个参数，填 0
    int32_t result;     // 调用后的 *p（有符号 16 位）
} orig_incdec_row_t;

// ---- tools/thermal_check.c ----
// fan_duty_from_temp 0x1804188C → orig_fan[]：r0 = temp_c，bits 是返回时 r0 的 32 位位型。
// temp_c ≤ 85 时它是占空比（float）的位型；超过 85 时原固件不计算，r0 原样是 temp_c。自检把返回的 float 按位取出与 bits 比较。
// 至少包含：低于 40、40、72、73、75、76、84、85 和两个超过 85 的温度。
typedef struct {
    int32_t  temp_c;
    uint32_t bits;
} orig_fan_row_t;

#include "light_orig_vectors.inc"
