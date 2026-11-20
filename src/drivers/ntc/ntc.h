#pragma once
// NTC 温度采样：ADC 环形缓冲、NTC 原始值读取、查表得温度。不依赖 RTOS。
// 环形缓冲 = 原固件 adc_ring（RAM 0x9514）：ADC_RING_GROUPS 组，每组 ADC_NBR_CONV 个 16 位采样（10 × 22 字节，初值全 0）；
// 下一次写入的组号 = 原固件 RAM 0x1380（初值 0）。两者都在 ntc.c 内，不对外。
// 温度表 = 原固件 ntc_adc_tbl 0x18052B50，也在 ntc.c 内。
#include <stdint.h>

// 存一轮采样 = 原固件 HAL_TIM_PeriodElapsedCallback 0x1803BF0C 里的 0x1803BF20–0x1803BF3E：
// 把 samples 的 ADC_NBR_CONV 项（22 字节）拷进环形缓冲的当前组，然后 组号 = (组号 + 1) % ADC_RING_GROUPS。
// 调用方是 app 的 BSTIM 回调（中断上下文），每拍：if (bsp_adc_ready()) { ntc_ring_push(bsp_adc_buf); bsp_adc_start(); }
void ntc_ring_push(const uint16_t *samples);

// 温度显示用的 NTC 原始值 = 原固件 adc_ntc_raw_get 0x18043A60：
// 环形缓冲第 ADC_NTC_GROUP_IDX 组的第 ADC_NTC_SAMPLE_IDX 个采样。固定读这一组，不管它是不是最新的
// （每 ADC_RING_GROUPS 拍 ≈ 5 s 才更新一次，原版缺陷 B21：见 TODO.md §9）。12 位 ADC 值；上电后这一组第一次写入之前是 0。
uint16_t ntc_raw_get(void);

// 低温补偿用的 NTC 原始值 = 原固件 adc_ntc_raw_clamped 0x18043A3C：
// 第 ADC_NTC_CLAMP_GROUP_IDX 组的同一个采样，小于 NTC_COMP_RAW_MIN 时返回 NTC_COMP_RAW_MIN。调用者：pwm_channel_write 0x18048B0C。
uint16_t ntc_raw_clamped(void);

// 查表得温度 = 原固件 ntc_temp_update 0x18047024 的查表循环（0x18047038–0x18047048）：
// i 从 0 到 NTC_TEMP_POINTS - 1，凡是 表[i] > v（32 位有符号比较）就把结果记成 i；一项都不满足时结果是 prev。
// v：NTC 原始值减去亮度百分比（调用方传 ntc_raw_get() - light_param_get(4)），可以是负数；prev：上一次的温度。
// 返回 ℃，0…NTC_TEMP_POINTS - 1。表是递减的（0 ℃ = 3085 … 84 ℃ = 1193）：v >= 3085 时保持 prev，v < 1193 时是 84。
// 原固件在循环里每命中一次就写一次 g_temp_c（RAM 0x13B9）；这里算完返回，由调用方一次写回。
// ntc_temp_update 的其余部分（温度图标、83 ℃ 关机）属于 app。
uint8_t ntc_temp_lookup(int32_t v, uint8_t prev);
