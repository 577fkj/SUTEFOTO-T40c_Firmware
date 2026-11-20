// NTC 温度采样：ADC 环形缓冲、NTC 原始值读取、查表得温度。逐函数对应原固件。
#include "drivers/ntc/ntc.h"

#include "config/board_config.h"
#include "config/app_config.h"

// 原固件 adc_ring：RAM 0x9514，ADC_RING_GROUPS 组 × ADC_NBR_CONV 个 16 位采样（10 × 22 字节，上电初值全 0）
static uint16_t adc_ring[ADC_RING_GROUPS * ADC_NBR_CONV];
// 原固件 RAM 0x1380：下一次写入的组号，上电初值 0
static uint32_t adc_ring_idx;

// 原固件 ntc_adc_tbl：85 项 × 4 字节，0 ℃ … 84 ℃ 递减
// 镜像里第 86 项是 1170（85 ℃，0x18052CA4），原固件查表循环上限是 85、没有代码读它，不入表
static const int32_t ntc_adc_tbl[86] = {  // @0x18052B50[344]
    3085, 3069, 3053, 3037, 3021, 3005, 2989, 2973, 2957, 2941,
    2925, 2909, 2893, 2877, 2861, 2845, 2829, 2813, 2797, 2781,
    2765, 2748, 2731, 2714, 2697, 2680, 2665, 2650, 2635, 2620,
    2605, 2584, 2563, 2542, 2521, 2500, 2476, 2452, 2428, 2404,
    2380, 2354, 2328, 2302, 2276, 2250, 2223, 2196, 2169, 2142,
    2115, 2086, 2057, 2028, 1999, 1970, 1942, 1914, 1886, 1858,
    1830, 1800, 1770, 1740, 1710, 1680, 1649, 1618, 1587, 1556,
    1525, 1497, 1469, 1441, 1413, 1385, 1362, 1339, 1316, 1293,
    1270, 1252, 1239, 1216, 1193, 1170,
};

// 原固件 HAL_TIM_PeriodElapsedCallback 0x1803BF20–0x1803BF3E：
// qmemcpy(&adc_ring + 22 * idx, adc_dma_buf, 22); idx = (idx + 1) % 10
void ntc_ring_push(const uint16_t *samples)
{
    for (unsigned i = 0; i < ADC_NBR_CONV; ++i)
        adc_ring[adc_ring_idx * ADC_NBR_CONV + i] = samples[i];
    adc_ring_idx = (adc_ring_idx + 1) % ADC_RING_GROUPS;
}

// 原固件 adc_ntc_raw_get 0x18043A60：ldrh r0, [adc_ring + 178]（第 8 组的第 2 个采样）
// 原版缺陷 B21：固定组每 10 拍才更新，读值并非最新采样；见 TODO.md §9
uint16_t ntc_raw_get(void)
{
    return adc_ring[((adc_ring_idx + ADC_RING_GROUPS - 1) % ADC_RING_GROUPS) * ADC_NBR_CONV + ADC_NTC_SAMPLE_IDX];
}

// 原固件 adc_ntc_raw_clamped 0x18043A3C：ldrh r0, [adc_ring + 46]，无符号比较 < 0x816 则取 0x816
uint16_t ntc_raw_clamped(void)
{
    uint16_t v = ntc_raw_get();
    if (v < NTC_COMP_RAW_MIN)
        return NTC_COMP_RAW_MIN;
    return v;
}

// 原固件 ntc_temp_update 0x18047024 的查表循环（0x18047038–0x18047048）：
// i = 0..84，表[i] > v（ble 有符号 32 位比较）时写 g_temp_c = i，都没命中保持上一次值
// 原版缺陷 B76：见 TODO.md §9，循环上限 85 只查到 84 ℃，第 86 项（1170，85 ℃）永远查不到。
uint8_t ntc_temp_lookup(int32_t v, uint8_t prev)
{
    (void)prev;
    uint8_t result = 0;
    for (int32_t i = 0; i < NTC_TEMP_POINTS; ++i)
    {
        if (ntc_adc_tbl[i] > v)
            result = (uint8_t)i;
    }
    return result;
}
