// 温度相关的状态与公式（纯逻辑）。
#include "app/light/thermal.h"
#include <string.h>
#include "config/app_config.h"

uint8_t g_temp_c;
int32_t g_limit_mode;
int32_t g_bri_max;

// 0x1804188C
float fan_duty_from_temp(int temp_c)
{
    double slope;
    if (temp_c < FAN_TEMP_MIN_C)
        temp_c = FAN_TEMP_MIN_C;
    if (temp_c <= FAN_TEMP_BAND1_C) {
        slope = FAN_DUTY_SLOPE1;
    } else if (temp_c <= FAN_TEMP_BAND2_C) {
        slope = FAN_DUTY_SLOPE2;
    } else if (temp_c <= FAN_TEMP_BAND3_C) {
        slope = FAN_DUTY_SLOPE3;
    } else {
        return 1.0f;
    }
    float duty = (float)((temp_c - FAN_TEMP_MIN_C) * slope + FAN_DUTY_BASE);
    return duty > 1.0f ? 1.0f : duty;
}

// ntc_temp_update 0x18047052–0x18047070
bool thermal_icon_color(uint8_t temp_c, uint16_t *color)
{
    if (temp_c >= TEMP_ICON_HIDE_C)
        return false;
    if (temp_c < TEMP_ICON_YELLOW_C)
        *color = 0xFFFF;    // 白
    else if (temp_c < TEMP_ICON_RED_C)
        *color = 0xFFE0;    // 黄
    else
        *color = 0xF800;    // 红
    return true;
}
