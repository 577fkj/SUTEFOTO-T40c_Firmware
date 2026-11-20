// 电量曲线、两套估计器及电池门限的纯逻辑；加载、保存、绘图、断电由调用方执行。
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "config/app_config.h"

typedef struct {
    float charging_voltage_v;   // 原0x13C4，初值0，0.05/0.95滤波
    float charging_percent;     // 原0x13C8，初值-1.0，关机估计累计值
    int32_t charge_loaded;      // 原0x13CC，初值0，开机输入分支清0
    int32_t previous_direction; // 原0x13D8，初值-1，0放电/1充电
    int32_t hold_after_change;  // 原0x13DC，初值0，切向后等曲线接近旧估计
    int32_t last_saved_percent; // 原0x13E0，初值-1，上次保存的截断整数
    float on_voltage_v;         // 原0x13E4，初值0，0.1/0.9滤波
    float on_percent;           // 原0x13E8，初值0，开机估计结果
} battery_estimator_t;
extern battery_estimator_t battery_estimator; // battery_estimate.c定义，初值按上注

typedef struct {
    int32_t stable_bars; // 原0x13C0，初值4；保存窗口分支只下调，满电写4
    int32_t hysteresis;  // 原0x13F0，初值0；充电只升，放电按原分支下降
} battery_bars_t;
extern battery_bars_t battery_bars; // battery_estimate.c定义
extern int32_t battery_low_count; // 原0x1400，初值0，battery_estimate.c定义，P10低电检查使用

enum { BATTERY_CHARGE_REJECTED = 0, BATTERY_CHARGE_WAITING = 1, BATTERY_CHARGE_COMPLETE = 2 };

// 0x180449F4：电池voltage_v（V）查20点放电曲线，按原顺序线性插值，返回0–100%。
float battery_curve_discharge(float voltage_v);
// 0x18044A70：voltage_v（V）查充电曲线，返回0–100%；bus_mv为0–65535 mV。
// 4501<=bus_mv<6000选batt_chg_lowbus_*（12点），其余选batt_chg_*（47点）。
// 开机估计器原版将亮度当第二参数传来，仍照传，不改成真实母线电压。
float battery_curve_charge(float voltage_v, int bus_mv);
// 0x18042CA4：开机估计；voltage_v为V，charging为0/1，brightness_pct为0–100%。
// 先0.1/0.9滤波，放电加0.3*(1-brightness/100)，充电加0.2*brightness/100，端点按原分支。
// 返回并写on_percent（0–100%）；不使用电流，没有每轮±1/单向约束，不做持久化。
float battery_percent_estimate(float voltage_v, uint8_t charging, int brightness_pct);
// 0x18042AEC初始化段：charge_loaded==0且未开机时，调用方先light_param_load，再传记录中的saved_percent。
// 电压V、母线mV；无效保存值或与未补偿充电曲线相差>80%时重播种，置charge_loaded=1。
// 仅差值>80%返回true，须将纠偏值复制到light_state.batt_estimate并立即保存；不执行I/O。
bool battery_charge_seed(float voltage_v, int bus_mv, float saved_percent);
// 0x18042AEC滤波段：voltage_v（V）、current_a（A）、charging（0/1）、bus_mv（mV），须先按上注播种。
// 0.05/0.95滤波后充电减I*0.043、放电加I*0.043；切向等待<=0.5%、单向约束、每轮±1按原版。
// 返回并写charging_percent；负值封0，达到100改99；不加载/保存，调用方写g_battery_estimate_pct。
// 关机时更新light_state.batt_estimate；截断整数变化时保存，成功后更新last_saved_percent。
float battery_percent_estimate_chg(float voltage_v, float current_a, uint8_t charging, int bus_mv);
// 0x18043370格数段：voltage_mv为截断中值mV，charging为0/1，seconds=get_tick_ms()/1000。
// 返回显示的0–4格并更新battery_bars；充电须先通过5001<=V<8600有效窗口。
// 充电只升：>8170至少3、>7400至少2、>7050至少1；<=7050不把非负迟滞值清零。
// 放电：7401<=V<8600且旧值非1/2=>3；否则V>6900且旧值>=2=>2；否则V>=6300且旧值非0=>1；其余0。
// 充电显示seconds%(5-hysteresis)+hysteresis；放电非零且seconds偶数时少1格。
// 满电由调用方仅写stable_bars=4，不将hysteresis写4，避免改变原版闪烁除数。
int battery_bars_update(int voltage_mv, uint8_t charging, uint32_t seconds);
// 0x18043370满电段：8301<=V<8600且(double)power_w <= (double)brightness*0.4*0.94+3.0。
// brightness_pct为0–100%，power_w为旧解码字段算出的float瓦数；返回是否直接显示4格/100%。
// asm在0x18043548调反向比较__aeabi_cdrcmple后BHI跳过满电，原版实际为<=（分析摘要写成>=）。
bool battery_is_full(int voltage_mv, float power_w, int brightness_pct);
// 0x18043370/表0x18053120：V（mV）落在四个[lo,hi)保存窗口时返回下标0–3，否则-1。
// 复用light_tables.h的battery_save_windows，不另定义表。
int battery_save_window(int voltage_mv);
// 0x18043370充满段：(P<11 && V>8370 && pct>98)或(P<6 && V>8200 && pct>85)。
// counter/done非NULL，是原0x13B7/0x13B4；counter按uint8_t环绕，条件真时++，>10置done=1。
// 条件假仅清counter，不清done；返回REJECTED/WAITING/COMPLETE（uint8_t，不依赖枚举宽度）。
// counter也用于外部电源去抖，调用前仍按原版先增一次，不拆成两只计数器。
uint8_t battery_charge_complete_step(int voltage_mv, float power_w, float estimate_pct,
                                     uint8_t *counter, uint8_t *done);
// 0x1803DDC0低电段，供P10已开机路径调用；raw_voltage_mv为ui_refresh入口缓存的原word_1114。
// head==A5且status<3时，5001<=V<5800则++*counter，>10返回true，窗外清counter；其它首字节/状态保留计数。
// counter非NULL、初值0；true后P10清保存估计并调app_power_off；本函数不调用上层。
bool battery_low_voltage_step(uint8_t head, uint8_t status, uint16_t raw_voltage_mv, int32_t *counter);
