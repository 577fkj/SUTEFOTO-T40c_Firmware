// 电池采样与读数访问函数的回归测试。
#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "app/power/battery.c"

int main(void)
{
    assert(median_filter_get(NULL, 0) == 0.0f);
    float empty[7] = {0};
    assert(median_filter_get(empty, 0) == 0.0f);
    static const float voltage[] = {
        7200, 6800, 8300, 6500, 7100, 9000, 6000, 8700,
        5000, 8000, 0, 7500, 65535, 7000, 7300, 7800
    };
    static const float current[] = {
        600, 100, 400, 200, 300, 0, 500, 50,
        250, 65535, 350, 450, 150, 700, 0, 650
    };
    static const float voltage_median[] = {
        7200, 7200, 7200, 7200, 7100, 7200, 7100, 7100,
        7100, 7100, 7100, 7500, 7500, 7500, 7300, 7500
    };
    static const float current_median[] = {
        600, 600, 400, 400, 300, 300, 300, 200,
        250, 250, 300, 350, 350, 350, 350, 450
    };
    static const float voltage_slots[] = {7300, 7800, 8000, 0, 7500, 65535, 7000};
    static const float current_slots[] = {0, 650, 65535, 350, 450, 150, 700};
    static const float voltage_sorted[] = {6000, 6500, 6800, 7100, 7200, 8300, 9000};
    float work[BATT_SAMPLE_COUNT];

    assert(battery_samples.write_index == 0 && battery_samples.count == 0);
    for (uint32_t i = 0; i < BATT_SAMPLE_COUNT; ++i) {
        assert(battery_samples.voltage_mv[i] == 0 && battery_samples.current_ma[i] == 0);
    }
    for (uint32_t n = 1; n <= BATT_SAMPLE_COUNT; ++n) {
        memcpy(work, voltage, sizeof(work));
        assert(median_filter_get(work, n) == voltage_median[n - 1u]);
        assert(memcmp(work, voltage, sizeof(work)) == 0);
        memcpy(work, current, sizeof(work));
        assert(median_filter_get(work, n) == current_median[n - 1u]);
        assert(memcmp(work, current, sizeof(work)) == 0);
    }
    memcpy(work, voltage, sizeof(work));
    sort_float(work, BATT_SAMPLE_COUNT);
    assert(memcmp(work, voltage_sorted, sizeof(work)) == 0);

    for (size_t i = 0; i < sizeof(voltage) / sizeof(voltage[0]); ++i) {
        uint32_t slot = battery_samples.write_index;
        battery_sample_push(voltage[i], current[i]);
        assert(battery_samples.voltage_mv[slot] == voltage[i]);
        assert(battery_samples.current_ma[slot] == current[i]);
        assert(battery_samples.write_index == (i + 1u) % BATT_SAMPLE_COUNT);
        assert(battery_samples.count == (i < BATT_SAMPLE_COUNT ? i + 1u : BATT_SAMPLE_COUNT));
        battery_samples_t before = battery_samples;
        assert(battery_voltage_get() == voltage_median[i]);
        assert(battery_current_get() == current_median[i]);
        assert(memcmp(battery_samples.voltage_mv, before.voltage_mv, sizeof(work)) == 0);
        assert(memcmp(battery_samples.current_ma, before.current_ma, sizeof(work)) == 0);
        assert(battery_samples.write_index == before.write_index && battery_samples.count == before.count);
    }
    assert(memcmp(battery_samples.voltage_mv, voltage_slots, sizeof(work)) == 0);
    assert(memcmp(battery_samples.current_ma, current_slots, sizeof(work)) == 0);

    // 原版0x180357A0位型比较：负数、正负零、无穷、正负NaN。
    const uint32_t unordered[] = {
        0xbf800000u, 0x80000000u, 0, 0xff800000u, 0x7f800000u, 0xffc01234u, 0x7fc01234u
    };
    const uint32_t unordered_sorted[] = {
        0xffc01234u, 0xff800000u, 0xbf800000u, 0x80000000u, 0, 0x7f800000u, 0x7fc01234u
    };
    uint32_t bits[BATT_SAMPLE_COUNT];
    memcpy(work, unordered, sizeof(unordered));
    sort_float(work, BATT_SAMPLE_COUNT);
    memcpy(bits, work, sizeof(bits));
    assert(memcmp(bits, unordered_sorted, sizeof(bits)) == 0);
    puts("battery_sample_check: 1-7, upper median, 16 pushes, saturation, unchanged input, NaN OK");
    return 0;
}
