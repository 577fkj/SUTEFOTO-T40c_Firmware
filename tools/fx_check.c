#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include "app/light/light_tables.c"
#include "app/light/light_param.c"
#include "app/light/light_calc.c"
#include "app/light/fx_segment.c"
#include "app/light/fx.c"
static int32_t random_value;
static int32_t random_source(void) { return random_value; }
int main(void)
{
    const int32_t values[] = {0, -1, INT_MIN, INT_MAX, 123456};
    for (int index = 0; index <= 35; ++index)
        for (int speed = 1; speed <= 10; ++speed)
            for (unsigned j = 0; j < sizeof values / sizeof values[0]; ++j)
                for (int step_index = 0; step_index < 10; ++step_index) {
                    fx_seg_t seg;
                    random_value = values[j];
                    fx_next_segment(index, &seg, fx_speed_factor(speed), random_source);
                    assert(seg.time_ms > 0 && seg.repeat > 0 && seg.type <= 9);
                    assert(fx_duration_ms(&seg) > 0 && fx_duration_ms(&seg) <= 150000);
                }
    fx_seg_t seg;
    fx_next_segment(27, &seg, 45, random_source);
    assert(seg.time_ms == 3000 && fx_duration_ms(&seg) == 67500);
    puts("fx_check: all 36 effects, speeds, random boundaries and 32-bit timing passed");
}
