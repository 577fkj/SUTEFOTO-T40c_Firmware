// 电池电压/电流的七帧环形采样与中值，保持原固件的写入和比较顺序。
#include "battery.h"
#include <string.h>

battery_samples_t battery_samples;

// 0x1804B278：先写电压、再写电流，写位置模7，有效样本数饱和。
void battery_sample_push(float voltage_mv, float current_ma)
{
    uint32_t index = battery_samples.write_index;
    battery_samples.voltage_mv[index] = voltage_mv;
    battery_samples.current_ma[index] = current_ma;
    battery_samples.write_index = (index + 1u) % BATT_SAMPLE_COUNT;
    if (battery_samples.count < BATT_SAMPLE_COUNT) {
        ++battery_samples.count;
    }
}

// 0x180496F4：插入排序；比较键照0x180357A0的位型变换，保留NaN和正负零的顺序。
void sort_float(float *samples, uint32_t count)
{
    for (uint32_t i = 1; i < count; ++i) {
        uint32_t value;
        memcpy(&value, &samples[i], sizeof(value));
        uint32_t key = (value & 0x80000000u) ? value : 0x80000000u - value;
        uint32_t position = i;
        while (position > 0) {
            uint32_t previous;
            memcpy(&previous, &samples[position - 1u], sizeof(previous));
            uint32_t previous_key = (previous & 0x80000000u) ? previous : 0x80000000u - previous;
            if (previous_key >= key) {
                break;
            }
            memcpy(&samples[position], &previous, sizeof(previous));
            --position;
        }
        memcpy(&samples[position], &value, sizeof(value));
    }
}

// 0x18043AF8：原版32字节栈缓冲，复制后排序，偶数样本取上中值。
float median_filter_get(const float *samples, uint32_t count)
{
    if (!samples || count == 0) return 0.0f;
    if (count > BATT_SAMPLE_COUNT) count = BATT_SAMPLE_COUNT;
    float sorted[BATT_SAMPLE_COUNT];
    memcpy(sorted, samples, count * sizeof(float));
    sort_float(sorted, count);
    return sorted[count / 2u];
}

// 0x18043AB0：电压缓冲中值，单位 mV。
float battery_voltage_get(void)
{
    return median_filter_get(battery_samples.voltage_mv, battery_samples.count);
}

// 0x18043A98：电流缓冲中值，单位 mA。
float battery_current_get(void)
{
    return median_filter_get(battery_samples.current_ma, battery_samples.count);
}
