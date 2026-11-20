#include <assert.h>
#include <math.h>
#include <stdio.h>
#include "app/light/light_tables.c"
#include "app/light/light_param.c"
#include "app/light/light_calc.c"
#include "app/light/fx_segment.c"
#include "app/light/fx.c"
#include "app/light/fx_render.c"
static int32_t random_source(void) { return 123456; }
int main(void)
{
    for (int index = 0; index <= 35; ++index)
        for (int speed = 1; speed <= 10; ++speed) {
            fx_seg_t seg;
            fx_next_segment(index, &seg, fx_speed_factor(speed), random_source);
            for (uint32_t ms = 0; ms < fx_duration_ms(&seg); ms += 113) {
                fx_render(&seg, ms, 0, random_source);
                for (int ch = 0; ch < LED_CH_NUM; ++ch) assert(light_ch[ch] == 0);
                fx_render(&seg, ms, .5f, random_source);
                float half[5];
                for (int ch = 0; ch < 5; ++ch) half[ch] = light_ch[ch];
                fx_render(&seg, ms, 1, random_source);
                for (int ch = 0; ch < 5; ++ch) {
                    assert(isfinite(light_ch[ch]) && light_ch[ch] >= 0 && light_ch[ch] <= .5f);
                    assert(fabsf(light_ch[ch] - half[ch] * 2) < 1e-6f);
                }
            }
        }
    for (int ch = 0; ch < 5; ++ch) light_ch[ch] = NAN;
    fx_normalize_power(1);
    for (int ch = 0; ch < 5; ++ch) assert(light_ch[ch] == 0);
    puts("fx_render_check: every effect/speed finite, zero output and linear brightness passed");
}
