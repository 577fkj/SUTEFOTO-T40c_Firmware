// 灯光/FX 任务：独立推进静态模式渐变，FX 按原拍数渲染并检查参数变化。
#include "app/light/fx.h"
#include "app/light/light_output.h"
#include "app/app_power.h"
#include "bsp/bsp_sys.h"
#include "config/app_config.h"
#include "FreeRTOS.h"
#include "task.h"

// 原固件 0x18048964；TRNG 仅在 0x1804896A 初始化，轮末回跳 0x1804896E。
void fx_task(void *arg)
{
    static const fx_sources_t default_sources = {
        bsp_sys_rand, bsp_sys_tick_ms, bsp_sys_tick_elapsed_ms
    };
    const fx_sources_t *sources = arg != NULL ? (const fx_sources_t *)arg : &default_sources;

    bsp_sys_trng_init();
    for (;;) {
        if (g_pwm_init_pending != 0 || g_boot_state != 0) {
            vTaskDelay(FX_TASK_IDLE_TICKS);
            continue;
        }
        if (light_param_get(LIGHT_P_MODE) != LIGHT_MODE_FX) {
            vTaskSuspendAll();
            light_output_tick();
            (void)xTaskResumeAll();
            vTaskDelay(FX_TASK_IDLE_TICKS);
            continue;
        }
        if (get_power_on() != 0 && light_param_get(LIGHT_P_MODE) == LIGHT_MODE_FX) {
            int index = light_param_get(LIGHT_P_FX_INDEX);
            int speed = light_param_get(LIGHT_P_FX_SPEED);
            fx_seg_t seg;
            seg.time_ms = -1;
            uint32_t elapsed_ms = 0;
            uint32_t start_ms = sources->tick_ms();
            int32_t factor = fx_speed_factor(speed);
            fx_next_segment(index, &seg, factor, sources->rand);

            // 原版缺陷 B06：有符号负周期直接跳过，见 TODO.md §9。
            while ((uint32_t)seg.repeat * fx_duration_ms(&seg) > elapsed_ms) {
                vTaskSuspendAll();
                float brightness = (float)((double)light_param_get(LIGHT_P_BRI) / 100.0);
                fx_render(&seg, elapsed_ms, brightness, sources->rand);
                light_apply_channels_now();
                (void)xTaskResumeAll();
                vTaskDelay(FX_TASK_FRAME_TICKS);
                if (get_power_on() == 0 || g_boot_state != 0 || g_pwm_init_pending != 0 ||
                    light_param_get(LIGHT_P_FX_INDEX) != index ||
                    light_param_get(LIGHT_P_FX_SPEED) != speed ||
                    light_param_get(LIGHT_P_MODE) != LIGHT_MODE_FX)
                    break;
                elapsed_ms = sources->elapsed_ms(start_ms);
            }
        }
        vTaskDelay(FX_TASK_ROUND_TICKS);
    }
}
