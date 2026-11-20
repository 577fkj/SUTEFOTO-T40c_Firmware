// 按键与参数输入状态机；分支顺序、共享出口及倍率复位照原固件。
#include "app/input.h"
#include <stddef.h>
#include "app/app_power.h"
#include "app/app_tasks.h"
#include "app/light/light_output.h"
#include "app/light/light_param.h"
#include "app/light/thermal.h"
#include "app/power/power_mgr.h"
#include "app/ui/ui.h"
#include "app/ui/ui_power.h"
#include "app/ui/ui_screens.h"
#include "app/ui/ui_assets.h"
#include "bsp/bsp_gpio.h"
#include "ble/ble_uart_svc.h"
#include "bsp/bsp_sys.h"
#include "config/app_config.h"
#include "config/board_config.h"
#include "drivers/encoder/encoder.h"
#include "drivers/key/key.h"
#include "drivers/lcd/lcd_gfx.h"
#include "drivers/lcd/lcd_st7735.h"
#include "drivers/pd/pd_link.h"
#include "drivers/led/led_pwm.h"

int32_t input_cursor;                  // RAM 0x1464
int32_t input_cursor_rgb;              // RAM 0x1468
int32_t g_save_flag;                   // RAM 0x1484
uint32_t input_last_event_ms;          // RAM 0x147C
int32_t input_power_long_held;         // RAM 0x14A0
uint8_t input_inout_long_held;         // RAM 0x145B
int32_t input_unlock_count;            // RAM 0x14AC

static const uint8_t mode_output_params[] = {
    LIGHT_P_BRI, LIGHT_P_R, LIGHT_P_G, LIGHT_P_B, LIGHT_P_W, LIGHT_P_C
};
static int16_t mode_output_saved[sizeof mode_output_params];
static uint8_t mode_output_off;

static void set_adjust(int enabled)
{
    if (light_state.cursor == 0) {
        g_limit_mode = enabled;
        if (enabled) {
            if (light_state.brightness > LIGHT_LIMIT_BRI_MAX) light_state.brightness = LIGHT_LIMIT_BRI_MAX;
            for (int id = LIGHT_P_R; id <= LIGHT_P_C; ++id)
                if (light_param_get(id) > LIGHT_LIMIT_BRI_MAX) light_param_set(id, LIGHT_LIMIT_BRI_MAX);
        }
    } else if (light_state.cursor == 2) {
        ble_enabled = (uint8_t)enabled;
    } else {
        g_pd_in_mode = enabled;
        pd_rx_flag = 1;
    }
    ui_force_redraw = 1;
}

// 原固件 key_event_handle 0x18043F7C（共享块跨越字面池，末尾 0x18044698）。
int32_t key_event_handle(const app_event_t item)
{
    input_last_event_ms = bsp_sys_tick_ms();
    // 松开必须与长按在同一队列中依次处理，避免绘屏期间先清零又被长按置回。
    if (item[0] == UI_EVT_INPUT && item[1] == EVT_ID_KEY_POWER &&
        (item[2] == KEY_EVT_CLICK || item[2] == KEY_EVT_LONG_UP))
        input_power_long_held = 0;
    if (item[0] == UI_EVT_INPUT && item[1] == EVT_ID_KEY_MODE &&
        (item[2] == KEY_EVT_CLICK || item[2] == KEY_EVT_LONG_UP))
        input_inout_long_held = 0;
    // 无外部供电时，松手即可能掉电；按下阶段先保持电源，短按事件再开启 5 秒显示。
    if (light_state.power_on != 1 && item[0] == UI_EVT_INPUT &&
        item[1] == EVT_ID_KEY_POWER && item[2] == KEY_EVT_PRESS) {
        power_idle_ticks = 0;
        if (!pd_external_present)
            bsp_gpio_clr(PIN_LCD_BL);
        bsp_gpio_set(PIN_PWR_HOLD);
        goto save;
    }
    if (item[1] == EVT_ID_ENC_A || item[1] == EVT_ID_ENC_B)
        app_event_encoder_cursor(item[1]);
    if (evt_is_key_long(EVT_ID_KEY_POWER, item)) {
        mode_output_off = 0;
        if (light_state.power_on == 1 && input_power_long_held == 0) {
            input_power_long_held = 1;
            bsp_gpio_clr(PIN_PD_EN);
            app_power_off();
            app_boot_transition(APP_BOOT_READY);
            pd_rx_flag = 1;
            power_charge_complete = 0;
        } else if ((light_state.power_on | input_power_long_held) == 0) {
            input_power_long_held = 1;
            pd_external_present = 0;
            app_boot_transition(APP_BOOT_UNLOCKING);
            lcd_clear_all();
            bsp_gpio_set(PIN_PWR_HOLD);
            // 背光不要在 app_power_on() 清屏之前点亮：否则会先亮出上一帧残留（关机充电信息/残影），
            // 表现为长按开机时闪一下才进入解锁提示。app_power_on() 内部已在清屏后点亮背光。
            app_power_on();
            ui_title_redraw = 1;
            light_state.power_on = 1;
        }
    }

    if (light_state.power_on == 1 && evt_is_key_long(EVT_ID_KEY_MODE, item)) {
        // 蓝牙或编码器可以重新点亮，不能继续使用旧灭灯标志。
        for (unsigned i = 0; i < sizeof mode_output_params; ++i)
            if (light_param_get(mode_output_params[i]) != 0)
                mode_output_off = 0;
        if (!mode_output_off) {
            for (unsigned i = 0; i < sizeof mode_output_params; ++i)
                mode_output_saved[i] = (int16_t)light_param_get(mode_output_params[i]);
            mode_output_off = 1;
            for (unsigned i = 0; i < sizeof mode_output_params; ++i)
                light_param_set(mode_output_params[i], 0);
            led_pwm_all_off();
        } else {
            for (unsigned i = 0; i < sizeof mode_output_params; ++i)
                light_param_set(mode_output_params[i], mode_output_saved[i]);
            mode_output_off = 0;
        }
        g_light_updated = 0;
        ui_force_redraw = 1;
    } else if (light_state.power_on != 1 && evt_is_key_long(EVT_ID_KEY_MODE, item)) {
        input_inout_long_held = 1;
        g_pd_in_mode = g_pd_in_mode == 1 ? 0 : 1;
        pd_rx_flag = 1;
        ui_charge_redraw = 1;
        power_charge_complete = 0;
        power_idle_ticks = 0;
        bsp_gpio_set(PIN_PWR_HOLD);
        bsp_gpio_set(PIN_LCD_BL);
    }

    // 未插线时也通过现有充电页显示当前电量；5 秒窗口由电源管理器计时。
    if (light_state.power_on != 1 && evt_is_key_click(EVT_ID_KEY_POWER, item)) {
        ui_power_refresh(power_mgr_show_battery());
        goto save;
    }

    // 0x1804407E：PA11 单击只在刷新完成时移动光标/切静音。
    if (light_state.power_on == 1) {
        if (evt_is_key_click(EVT_ID_KEY_POWER, item)) {
            if (light_param_get(LIGHT_P_MODE) == LIGHT_MODE_SET) {
                int enabled = light_state.cursor == 0 ? g_limit_mode :
                              light_state.cursor == 2 ? ble_enabled : g_pd_in_mode;
                set_adjust(!enabled);
            } else if (light_param_get(LIGHT_P_MODE) != LIGHT_MODE_INF) {
                if (light_param_get(LIGHT_P_MODE) == LIGHT_MODE_RGBCW) {
                    input_cursor_rgb = (int32_t)((uint32_t)input_cursor_rgb + 1u);
                    if (input_cursor_rgb > 4)
                        input_cursor_rgb = 0;
                    light_param_set(LIGHT_P_CURSOR, input_cursor_rgb);
                } else {
                    input_cursor = (int32_t)((uint32_t)input_cursor + 1u);
                    if (input_cursor > 2)
                        input_cursor = 0;
                    light_param_set(LIGHT_P_CURSOR, input_cursor);
                }
            }
            g_light_updated = 0;
        }
        // 0x180441AA：独立重新读取开机状态；switch8 的索引仍是完整参数值。
        if (light_state.power_on == 1 && evt_is_key_click(EVT_ID_KEY_MODE, item)) {
            input_cursor = 0;
            input_cursor_rgb = 0;
            int next_mode = 0;
            switch (light_param_get(LIGHT_P_MODE)) {
            case LIGHT_MODE_CCT:   next_mode = LIGHT_MODE_HSI; break;
            case LIGHT_MODE_FX:    next_mode = LIGHT_MODE_SET; break;
            case LIGHT_MODE_HSI:   next_mode = LIGHT_MODE_RGBCW; break;
            case LIGHT_MODE_RGBCW: next_mode = LIGHT_MODE_FX; break;
            case LIGHT_MODE_SET:   next_mode = LIGHT_MODE_INF; break;
            case LIGHT_MODE_INF:   next_mode = LIGHT_MODE_CCT; break;
            default: break;
            }
            light_param_set(LIGHT_P_MODE, next_mode);
            (void)light_param_get(LIGHT_P_MODE);
            light_param_set(LIGHT_P_CURSOR, 0);
        }
    }

    if (light_state.power_on != 1 || g_boot_state != 0) goto save;

    // 编码器 B 统一选择参数；RGBCW 光标顺序 R/G/B/C/W。
    const bool b_inc = evt_is_encoder_inc(EVT_ID_ENC_B, item);
    if (b_inc || evt_is_encoder_dec(EVT_ID_ENC_B, item)) {
        int16_t *param = NULL;
        const int mode = light_param_get(LIGHT_P_MODE);
        if (mode == LIGHT_MODE_RGBCW) {
            switch (light_param_get(LIGHT_P_CURSOR)) {
            case 0: param = &light_state.r; break;
            case 1: param = &light_state.g; break;
            case 2: param = &light_state.b; break;
            case 3: param = &light_state.c; break;
            case 4: param = &light_state.w; break;
            default: break;
            }
        } else if (mode != LIGHT_MODE_SET && mode != LIGHT_MODE_INF) {
            param = &light_state.brightness;
        }
        if (param != NULL) {
            if (g_limit_mode != 0) {
                if (b_inc) param_inc(param, LIGHT_LIMIT_BRI_MAX, 0, 0);
                else param_dec(param, LIGHT_LIMIT_BRI_MAX, 0, 0);
            } else {
                if (b_inc) param_inc_limited(param, g_bri_max, 0, 0, encoder_mult_b);
                else param_dec_limited(param, g_bri_max, 0, 0, encoder_mult_b);
                encoder_mult_b = 1;
            }
        }
    }

    if (light_state.mode == LIGHT_MODE_SET &&
        (evt_is_encoder_inc(EVT_ID_ENC_A, item) || evt_is_encoder_dec(EVT_ID_ENC_A, item))) {
        light_state.cursor = (int16_t)((light_state.cursor +
            (evt_is_encoder_inc(EVT_ID_ENC_A, item) ? 1 : 2)) % 3);
        ui_force_redraw = 1;
    }
    // 0x18044478：A 增。GM 不使用倍率，也不复位倍率；其它有效分支使用后复位。
    if (evt_is_encoder_inc(EVT_ID_ENC_A, item) && g_boot_state == 0) {
        if (light_param_get(LIGHT_P_MODE) == LIGHT_MODE_CCT) {
            if (light_param_get(LIGHT_P_CURSOR) == 1) {
                param_inc_wrap(&light_state.cct, LIGHT_CCT_MAX, LIGHT_CCT_MIN, 0, encoder_mult_a);
            } else {
                if (light_param_get(LIGHT_P_CURSOR) == 2)
                    param_inc_signed(&light_state.gm, LIGHT_GM_MAX, LIGHT_GM_MIN, 0);
                goto a_dec;
            }
        } else if (light_param_get(LIGHT_P_MODE) == LIGHT_MODE_HSI) {
            if (light_param_get(LIGHT_P_CURSOR) == 1) {
                // 原版缺陷 B47：直接保留 P4 的 max+step 环绕，见 TODO.md §9。
                param_inc_wrap(&light_state.hue, LIGHT_HUE_MAX, 0, 1, encoder_mult_a);
            } else if (light_param_get(LIGHT_P_CURSOR) == 2) {
                param_inc_wrap(&light_state.sat, LIGHT_SAT_MAX, 0, 0, encoder_mult_a);
            } else {
                goto a_dec;
            }
        } else if (light_param_get(LIGHT_P_MODE) == LIGHT_MODE_FX) {
            if (light_param_get(LIGHT_P_CURSOR) == 1) {
                param_inc_wrap(&light_state.fx_index, LIGHT_FX_INDEX_MAX, 0, 1, encoder_mult_a);
            } else if (light_param_get(LIGHT_P_CURSOR) == 2) {
                param_inc_wrap(&light_state.fx_speed, LIGHT_FX_SPEED_MAX, LIGHT_FX_SPEED_MIN, 1, encoder_mult_a);
            } else {
                goto a_dec;
            }
        } else {
            goto a_dec;
        }
        encoder_mult_a = 1;
    }
a_dec:
    // 0x180445C0：A 减，包括带倍率的 GM；FX 速度下限停住而非环绕。
    if (evt_is_encoder_dec(EVT_ID_ENC_A, item) && g_boot_state == 0) {
        if (light_param_get(LIGHT_P_MODE) == LIGHT_MODE_CCT) {
            if (light_param_get(LIGHT_P_CURSOR) == 1) {
                param_dec_wrap(&light_state.cct, LIGHT_CCT_MAX, LIGHT_CCT_MIN, 0, encoder_mult_a);
            } else if (light_param_get(LIGHT_P_CURSOR) == 2) {
                param_dec_wrap(&light_state.gm, LIGHT_GM_MAX, LIGHT_GM_MIN, 0, encoder_mult_a);
            } else {
                goto save;
            }
        } else if (light_param_get(LIGHT_P_MODE) == LIGHT_MODE_HSI) {
            if (light_param_get(LIGHT_P_CURSOR) == 1) {
                param_dec_wrap(&light_state.hue, LIGHT_HUE_MAX, 0, 1, encoder_mult_a);
            } else if (light_param_get(LIGHT_P_CURSOR) == 2) {
                param_dec_wrap(&light_state.sat, LIGHT_SAT_MAX, 0, 0, encoder_mult_a);
            } else {
                goto save;
            }
        } else if (light_param_get(LIGHT_P_MODE) == LIGHT_MODE_FX) {
            if (light_param_get(LIGHT_P_CURSOR) == 1) {
                param_dec_wrap(&light_state.fx_index, LIGHT_FX_INDEX_MAX, 0, 1, encoder_mult_a);
            } else if (light_param_get(LIGHT_P_CURSOR) == 2) {
                param_dec_wrap(&light_state.fx_speed, LIGHT_FX_SPEED_MAX, LIGHT_FX_SPEED_MIN, 0, encoder_mult_a);
            } else {
                goto save;
            }
        } else {
            goto save;
        }
        encoder_mult_a = 1;
    }
save:
    g_save_flag = 2;
    return 2;
}
