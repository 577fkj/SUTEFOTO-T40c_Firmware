#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include "app/light/fx.h"
#define INC_FREERTOS_H
#define INC_TASK_H
typedef uint32_t TickType_t;
void vTaskDelay(TickType_t ticks);
void vTaskSuspendAll(void);
int xTaskResumeAll(void);
#include "app/light/fx_task.c"
static jmp_buf stop;
static int mode, index, speed = 1;
static unsigned renders, outputs, next_calls, delays, lock_depth, scenario, smoothing;
static uint32_t now;
int32_t g_boot_state, g_pwm_init_pending;
int light_param_get(int id)
{ return id == LIGHT_P_MODE ? mode : id == LIGHT_P_FX_INDEX ? index : id == LIGHT_P_FX_SPEED ? speed : 50; }
int get_power_on(void) { return 1; }
void bsp_sys_trng_init(void) {}
int32_t bsp_sys_rand(void) { return 1; }
uint32_t bsp_sys_tick_ms(void) { return now; }
uint32_t bsp_sys_tick_elapsed_ms(uint32_t start) { return now - start; }
int32_t fx_speed_factor(int s) { assert(s == speed); return 45; }
uint32_t fx_duration_ms(const fx_seg_t *seg) { assert(seg->time_ms == 3000); return 67500; }
int32_t fx_next_segment(int i, fx_seg_t *seg, int32_t f, fx_rand_fn random)
{ assert(i == index && f == 45 && random); ++next_calls; seg->time_ms = 3000; seg->repeat = 1; return 1; }
void fx_render(const fx_seg_t *seg, uint32_t elapsed, float bri, fx_rand_fn random)
{ assert(seg && elapsed < 67500 && bri == .5f && random && lock_depth == 1 && !g_boot_state && !g_pwm_init_pending); ++renders; }
void light_apply_channels_now(void) { assert(lock_depth == 1); ++outputs; }
void light_output_tick(void)
{ assert(lock_depth == 1 && mode != LIGHT_MODE_FX && !g_boot_state && !g_pwm_init_pending); ++smoothing; }
void vTaskSuspendAll(void) { ++lock_depth; }
int xTaskResumeAll(void) { assert(lock_depth == 1); --lock_depth; return 1; }
void vTaskDelay(TickType_t ticks)
{
    assert(ticks == 1 && lock_depth == 0); now += 10; ++delays;
    if (scenario == 0 && renders == 1) mode = LIGHT_MODE_HSI;
    if (scenario == 1 && renders == 1) index = 2;
    if (scenario == 3 && delays == 3) mode = LIGHT_MODE_FX;
    if (scenario == 4 && delays == 2) g_pwm_init_pending = 0;
    if (scenario == 4 && delays == 3) g_boot_state = 0;
    if (scenario == 5 && renders == 1) g_boot_state = 1;
    if (delays == 5) longjmp(stop, 1);
}
int main(void)
{
    _Static_assert(TASK_FX_PRIO > TASK_UI_PRIO, "Lighting must preempt LCD drawing without time slicing");
    for (scenario = 0; scenario < 6; ++scenario) {
        renders = outputs = delays = next_calls = lock_depth = smoothing = 0;
        mode = scenario < 2 || scenario == 5 ? LIGHT_MODE_FX : LIGHT_MODE_HSI; index = 0;
        g_boot_state = g_pwm_init_pending = scenario == 4;
        now = UINT32_MAX - 20;
        if (!setjmp(stop)) fx_task(NULL);
        assert(renders == outputs && !lock_depth);
        if (!scenario) assert(renders == 1 && next_calls == 1 && smoothing == 3);
        else if (scenario == 1) assert(next_calls == 2 && renders >= 3 && !smoothing);
        else if (scenario == 2) assert(!renders && !next_calls && smoothing == 5);
        else if (scenario == 3) assert(renders == 2 && next_calls == 1 && smoothing == 3);
        else if (scenario == 4) assert(!renders && !next_calls && smoothing == 2);
        else assert(renders == 1 && next_calls == 1 && !smoothing);
    }
    puts("fx_task_check: independent 10ms dimming, FX handoff and atomic render/output passed");
}
