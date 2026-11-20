#pragma once
// 灯光与电池常量表的声明：标定曲线、CCT 比例、色相、特效段、特效时间倍率、电池曲线与保存窗口。
// 常量定义见 light_tables.c。
// 通道顺序一律是 R、G、B、CW（冷白）、WW（暖白），即 board_config.h 的 LED_CH_*。
// NTC 表和编码器表分别位于 drivers/ntc、drivers/encoder。
#include <stdint.h>
#include "config/board_config.h"    // LED_CH_NUM

#define LED_CURVE_POINTS        101
#define CCT_POINTS              73
#define HUE_POINTS              360
#define FX_SPEED_POINTS         10
#define BATT_CHG_POINTS         47
#define BATT_CHG_LOWBUS_POINTS  12
#define BATT_DIS_POINTS         20
#define BATT_SAVE_WINDOWS       4

// ---- 标定曲线（led_curve_lookup 0x18041368）：通道归一化输入 X（0–1）→ 占空比 Y，逐段线性插值 ----
// 各路 X 的末项都是 1.0；Y 的末项是各路最大占空比：R 0.114、G 0.204、B 0.330、CW 0.75、WW 0.75。
// 原固件里 X、Y 两张表相邻（0x18053C50、0x18054434），其后紧跟 cct_tbl_k100（0x18054C18，首项 28.0）。led_curve_lookup
// 不查上界（原版缺陷 B04）：1.0 < v ≤ 98.0 时 X 侧扫过后面各路的 X 和整张 Y（都不超过 1.0），停在 cct_tbl_k100 里，Y 侧这时
// 读的是 0x180553F8–0x18055517 的全 0 区，原固件返回 +0.0；v 再大，Y 侧读到的不再全是 0：0x18055518 处是 0xFF800000，
// 原固件的软浮点库不识别 inf/NaN，把它当 −2^128 算（98.5 得 0xFF000000，即 −2^127）。
// 这里三张表是各自独立的对象，镜像里不保证相邻，这些结果不能靠越界读取重现。
extern const float led_curve_x[LED_CH_NUM][LED_CURVE_POINTS];
extern const float led_curve_y[LED_CH_NUM][LED_CURVE_POINTS];

// ---- CCT（cct_ratio_lookup 0x18041900）：色温轴（单位 100 K，28–100）与五个亮度档的冷白比例 ----
extern const float cct_tbl_k100[CCT_POINTS];
extern const float cct_ratio_10[CCT_POINTS];
extern const float cct_ratio_30[CCT_POINTS];
extern const float cct_ratio_50[CCT_POINTS];
extern const float cct_ratio_75[CCT_POINTS];
extern const float cct_ratio_100[CCT_POINTS];

// ---- 色相（hsi_to_rgbw 0x18044718；fx_next_segment 0x18048DF4 的特效 8、19）：每度一项 0xFFRRGGBB，使用处只取低 24 位 ----
extern const uint32_t hue_rgb_tbl[HUE_POINTS];

// ---- 特效 ----
// 特效段，原固件每段 24 字节，字段偏移见 fx_render 0x18048700、fx_seg_fill 0x18048DA4。
// +0 在原固件里一律按有符号 16 位读（ldrsh：fx_render 0x18048740、0x18048838，fx_task 0x18048A16，fx_next_segment 0x180491A0），
// +2 按无符号读（ldrh：0x18048738、0x180491B0）。fx_next_segment（0x180491A0 起）把两者各乘速度倍率、除以 2、截成 16 位
// 写回段里，所以缩放后的周期超过 32767 时读回为负（3000 ms、倍率 30：45000 读回 −20536）。
typedef struct {
    int16_t  time_ms;   // +0  段周期（表里是速度缩放前的值），有符号
    uint16_t var_ms;    // +2  type 8 的点亮时长；也是随机附加周期的模（rand % var_ms）
    uint8_t  level_a;   // +4  电平 A（0–255）
    uint8_t  level_b;   // +5  电平 B
    uint32_t rgb_a;     // +8  颜色 A：0x00RRGGBB（最高字节不用）
    uint16_t white_a;   // +12 颜色 A：CW << 8 | WW
    uint32_t rgb_b;     // +16 颜色 B
    uint16_t white_b;   // +20
    uint8_t  type;      // +22 0 升余弦、1–4 四分之一正弦、5/6 线性、7 常亮、8 脉冲、9 反余弦
    uint8_t  repeat;    // +23 周期数
} fx_seg_t;

// 表驱动的特效，名字里的数字是特效序号（fx_next_segment 0x18048DF4 的分支）；右边是界面上的特效名，
// 照录原固件 0x1803D9D4 起的字符串（每项定宽 11 字符，下标 = 特效序号）。
// 其余序号的段由 fx_next_segment 在运行时生成，没有表：0、4、6–9、19、20、22、23；33 和 ≥36 落到 default，与 0 号同一分支。
extern const fx_seg_t fx_tbl_1[4];      // "2. Police  "
extern const fx_seg_t fx_tbl_2[2];      // "3.Firetruck"
extern const fx_seg_t fx_tbl_3[2];      // "4.Ambulance"
extern const fx_seg_t fx_tbl_5[6];      // "6.Firework1"
extern const fx_seg_t fx_tbl_10[1];     // "11.   RED  "
extern const fx_seg_t fx_tbl_11[1];     // "12.  GREEN "
extern const fx_seg_t fx_tbl_12[1];     // "13.  BLUE  "
extern const fx_seg_t fx_tbl_13[8];     // "14.Firework"
extern const fx_seg_t fx_tbl_14[6];     // "15.Firework"
extern const fx_seg_t fx_tbl_15[5];     // "16.  CLUB1 "
extern const fx_seg_t fx_tbl_16[4];     // "17.  CLUB2 "
extern const fx_seg_t fx_tbl_17[2];     // "18. ROMANTI"
extern const fx_seg_t fx_tbl_18[2];     // "19. CTCYCLE"
extern const fx_seg_t fx_tbl_21[2];     // 以下界面上没有，只能由 BLE 选中
extern const fx_seg_t fx_tbl_24[1];
extern const fx_seg_t fx_tbl_25[1];
extern const fx_seg_t fx_tbl_26[1];
extern const fx_seg_t fx_tbl_27[1];
extern const fx_seg_t fx_tbl_28[1];
extern const fx_seg_t fx_tbl_29[1];
extern const fx_seg_t fx_tbl_30[1];
extern const fx_seg_t fx_tbl_31[1];
extern const fx_seg_t fx_tbl_32[1];
extern const fx_seg_t fx_tbl_34[1];
extern const fx_seg_t fx_tbl_35[2];

// 特效时间倍率（fx_speed_factor 0x18049734），下标 = 10 − 速度（速度 1–10）。
extern const int32_t fx_speed_tbl[FX_SPEED_POINTS];

// ---- 电池（2 串锂电，单位 V 与 %）----
// 充电曲线（battery_curve_charge 0x18044A70）：常规一组，母线电压低时另一组；放电曲线（battery_curve_discharge 0x180449F4）。
extern const float batt_chg_volt[BATT_CHG_POINTS];
extern const float batt_chg_pct[BATT_CHG_POINTS];
extern const float batt_chg_lowbus_volt[BATT_CHG_LOWBUS_POINTS];
extern const float batt_chg_lowbus_pct[BATT_CHG_LOWBUS_POINTS];
extern const float batt_dis_pct[BATT_DIS_POINTS];
extern const float batt_dis_volt[BATT_DIS_POINTS];
// 电池电压（mV）落在这四个 [lo, hi) 窗口之一时，battery_power_manage 0x18043370 每轮保存一次参数。
extern const int32_t battery_save_windows[BATT_SAVE_WINDOWS][2];
