// 完整电池电源编排与共享状态，保留原版保存和发送时序。
#pragma once
#include <stdbool.h>
#include <stdint.h>

// 原固件 RAM 0x13FC：power_calc_watts 0x1803DD14 写入的整数功率，单位 W，初值 0。
// 原版计算为 电压毫伏/1000 × 电流毫安/1000 后向零取整，正常非负；light_output 的关机风扇判断读取此值。
// 由 P11 的 power_mgr.c 唯一定义；本头文件只有声明，P5 不写电源管理实现或默认桩。
// P9 ui_show_inout_power 0x180494C2–0x180494C8 在 Out 且亮度>65（RGB 任一路>65）时把本变量改为 1。
extern int32_t g_power_w;

#include "app/power/battery.h"
#include "app/power/battery_estimate.h"
#include "app/power/pd_frame.h"
#include "app/power/pd_task.h"

extern int32_t g_pd_in_mode;          // 上电默认为输入，1 输入、0 输出。
extern float g_power_frac_w;
extern float g_battery_estimate_pct; // power_mgr.c：原0x13F4，初值0，估计输出，关机复制到light_state
extern uint8_t power_charge_complete;
extern uint8_t pd_external_present;
extern uint8_t pd_fast_charge_active;
extern int32_t power_state_previous; // power_mgr.c：原0x13BC，初值-1，P12开关机写-1

typedef struct {
    uint8_t status;
    uint8_t input;
    uint8_t connect_count;
    uint8_t disconnect_count;
    uint8_t fast_charge;
    uint8_t charge_active;
    uint16_t bus_mv;
} power_mgr_debug_t;
extern power_mgr_debug_t power_mgr_debug;

typedef struct {
    int16_t percent, bars; // -1 表示本轮不刷新。
    int32_t watts;
    bool input, redraw_charge, preview_only, show_power, backlight_on;
} power_display_t;

// 关机短按电源键：开始 5 秒电量预览，返回本轮显示快照。
power_display_t power_mgr_show_battery(void);
// 采样并更新电源状态，绘制由 UI 消费返回的快照。
power_display_t battery_power_manage(void);

// g_pd_in_mode 与 power_charge_complete 的 P9 调用语义见上方唯一声明；定义均归 P11。
