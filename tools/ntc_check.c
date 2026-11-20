#include <assert.h>
#include <stdio.h>
#include "drivers/ntc/ntc.c"
int main(void)
{
    uint16_t sample[ADC_NBR_CONV] = {0};
    for (unsigned i = 0; i < 30; ++i) {
        sample[ADC_NTC_SAMPLE_IDX] = (uint16_t)(2000 + i);
        ntc_ring_push(sample); assert(ntc_raw_get() == 2000 + i && ntc_raw_clamped() == NTC_COMP_RAW_MIN);
    }
    sample[ADC_NTC_SAMPLE_IDX] = 3000; ntc_ring_push(sample); assert(ntc_raw_clamped() == 3000);
    assert(ntc_temp_lookup(1169, 0) == 85);
    assert(ntc_temp_lookup(0, 0) == 85);
    assert(ntc_temp_lookup(4000, 85) == 0);
    uint8_t last = 0;
    for (int raw = 4000; raw >= 0; --raw) { uint8_t temp = ntc_temp_lookup(raw, last); assert(temp >= last && temp <= 85); last = temp; }
    puts("ntc_check: latest sample, compensation clamp and full calibrated temperature range passed");
}
