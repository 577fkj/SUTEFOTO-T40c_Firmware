#pragma once
// 灯光参数：light_state（60 字节，原样存 tinyfs 记录 0x3FA）、按参数号读写、默认值、编码器用的增减函数。
#include <stddef.h>
#include <stdint.h>

// 模式（light_state.mode 的取值，BLE 协议里也是这组值）
enum {
    LIGHT_MODE_CCT   = 0x81,
    LIGHT_MODE_FX    = 0x82,
    LIGHT_MODE_HSI   = 0x83,
    LIGHT_MODE_RGBCW = 0x84,
    LIGHT_MODE_SET   = 0x85,    // SET 页
    LIGHT_MODE_INF   = 0x86,    // 设备信息页
};

// 参数号：light_param_get / light_param_set 的 id
enum {
    LIGHT_P_MODE      = 2,
    LIGHT_P_CURSOR    = 3,      // 当前选中项：普通模式 0…2；SET 0…3；RGBCW 0…4
    LIGHT_P_BRI       = 4,      // 亮度 %
    LIGHT_P_BATT_BARS = 5,      // 电池格数 0–4
    LIGHT_P_GM        = 6,      // 绿/品偏移 −10…+10
    LIGHT_P_CCT       = 7,      // 色温 K
    LIGHT_P_HUE       = 8,
    LIGHT_P_SAT       = 9,
    LIGHT_P_FX_INDEX  = 10,
    LIGHT_P_FX_SPEED  = 11,
    LIGHT_P_R         = 12,
    LIGHT_P_G         = 13,
    LIGHT_P_B         = 14,
    LIGHT_P_W         = 15,     // 暖白
    LIGHT_P_C         = 16,     // 冷白
    LIGHT_P_BATT_PCT  = 17,     // 电量 %
};

// 原固件 light_state（RAM 0x97E0，60 字节）。整块原样写进 flash，字段的位置和宽度不能动。
// 16 位字段一律声明成 int16_t，可以直接把地址交给 param_inc* / param_dec*（它们按有符号 16 位读写）；
// light_param_get 对其中大部分按无符号读，见各字段的注释。
typedef struct {
    int16_t  mode;          // +0x00 参数 2，无符号读
    int16_t  brightness;    // +0x02 参数 4，无符号读
    int16_t  cct;           // +0x04 参数 7，无符号读
    int16_t  gm;            // +0x06 参数 6，有符号读
    int16_t  hue;           // +0x08 参数 8，无符号读
    int16_t  sat;           // +0x0A 参数 9，无符号读
    int16_t  r;             // +0x0C 参数 12，无符号读
    int16_t  g;             // +0x0E 参数 13，无符号读
    int16_t  b;             // +0x10 参数 14，无符号读
    int16_t  w;             // +0x12 参数 15，无符号读
    int16_t  c;             // +0x14 参数 16，无符号读
    int16_t  fx_speed;      // +0x16 参数 11，无符号读
    int16_t  fx_index;      // +0x18 参数 10，无符号读
    int16_t  batt_bars;     // +0x1A 参数 5，有符号读
    int16_t  cursor;        // +0x1C 参数 3，有符号读
    uint8_t  rsv_1e[6];     // +0x1E 原固件没有代码访问
    int32_t  batt_percent;  // +0x24 参数 17（原固件 g_batt_percent）
    int32_t  power_on;      // +0x28 开机标志（g_power_on）
    float    batt_estimate; // +0x2C 电池电量估计值
    int32_t  set_state_a;   // +0x30 旧记录保留字段，运行时清零
    int32_t  set_state_b;   // +0x34 旧记录保留字段，运行时清零
    uint8_t  rsv_38[4];     // +0x38 原固件没有代码访问
} light_state_t;

_Static_assert(sizeof(light_state_t) == 60, "light_state 是 60 字节的 flash 记录");
_Static_assert(offsetof(light_state_t, cursor) == 0x1C && offsetof(light_state_t, batt_percent) == 0x24 &&
               offsetof(light_state_t, batt_estimate) == 0x2C &&
               offsetof(light_state_t, set_state_a) == 0x30 && offsetof(light_state_t, set_state_b) == 0x34,
               "light_state 字段偏移与原固件不符");

extern light_state_t light_state;

// 读参数（0x18043308）。id 不在 2–17 时返回 id − 2（原固件的 switch 落空，返回值寄存器里剩下的就是它）。
int light_param_get(int id);
// 写参数并限制在各自合法范围；未知 id 忽略。
void light_param_set(int id, int value);
// 恢复默认值（0x180452AC）。只重置灯光参数和光标，不动电池格数、电量、开机标志与 SET 页状态。
void light_param_default(void);
// 开机标志（0x18043A24）：原样返回 light_state.power_on，非 0 表示已开机。
// 原固件的输出级 pwm_channel_write、fx_task、ntc_temp_update、ota_ctrl_handle 经它读。
int get_power_on(void);

// P11先声明，实现归P5；light_param_load 0x18048160：无参数，读取0x3FA记录最多10次，失败则默认并保存，CCT<2700仅默认。
// 返回0表示成功（含非法CCT恢复默认），重试失败时返回light_param_save的tinyfs状态；加载覆盖整块60字节状态。
int light_param_load(void);
// P11先声明，实现归P5；light_param_save 0x180486D8：无参数，将60字节light_state写0x3FA并无条件write_through。
// 返回tinyfs_write状态，0成功；不去重、不限频（原版缺陷B01，TODO.md §9）。
int light_param_save(void);

// 编码器调参（key_event_handle 0x18043F7C 调用）。p 指向 light_state 里的 16 位字段，上下限见 app_config.h 的 LIGHT_*。
// wrap 为 0 时到头停住，非 0 时到头环绕；step 是编码器的加速倍数（1 或 10）。
// param_inc_signed、param_inc_wrap、param_dec_wrap 在 CCT 模式且 max ≥ 2800（调的是色温）时每格再 ×100。
// 环绕范围包含上下界；色温的步距为 100 K。
void param_inc(int16_t *p, int max, int min, int wrap);                     // 0x18047104，每次 1
void param_inc_signed(int16_t *p, int max, int min, int wrap);              // 0x180470A4，每次 1
void param_inc_limited(int16_t *p, int max, int min, int wrap, int step);   // 0x18047130
void param_inc_wrap(int16_t *p, int max, int min, int wrap, int step);      // 0x18047156
void param_dec(int16_t *p, int max, int min, int wrap);                     // 0x180471BE，每次 1
void param_dec_limited(int16_t *p, int max, int min, int wrap, int step);   // 0x180471EC
void param_dec_wrap(int16_t *p, int max, int min, int wrap, int step);      // 0x1804720E
