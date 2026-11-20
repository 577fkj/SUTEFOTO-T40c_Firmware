// 界面大调度；比较任务快照，绘制数值仍读全局参数。
#include "app/ui/ui.h"
#include "app/ui/ui_assets.h"
#include "app/ui/ui_fx_name.h"
#include "app/ui/ui_pages.h"
#include "app/ui/ui_power.h"
#include "app/ui/ui_screens.h"
#include "app/ui/ui_status.h"
#include "app/app_power.h"
#include "app/app_tasks.h"
#include "app/input.h"
#include "app/light/thermal.h"
#include "app/power/power_mgr.h"
#include "bsp/bsp_pwm.h"
#include "bsp/bsp_sys.h"
#include "drivers/lcd/lcd_gfx.h"
#include "drivers/pd/pd_link.h"
#include <stdio.h>
#include <string.h>

uint8_t ui_force_redraw;       // 原 RAM 0x1454。
int32_t ui_title_redraw;       // 原 RAM 0x1460。
static uint16_t ui_previous[28]; // 原 RAM 0x1410，严格 56 字节。

// 0x1803DDC0 的局部数字片段：先取参数、格式化，随后绘字。
static void ui_refresh_number(int id, const char *format, uint16_t x, uint16_t y, uint16_t color)
{
    sprintf(ui_value_text, format, light_param_get(id));
    lcd_show_string(x, y, ui_value_text, 16, color, 0);
}

// 0x1803DDC0 的光标片段：格式化必须在底图之前，绘字在底图之后。
static void ui_refresh_panel(int id, const char *format, uint8_t x, uint16_t width,
                             const uint8_t *bitmap, uint16_t text_x, uint16_t color, uint16_t panel)
{
    sprintf(ui_value_text, format, light_param_get(id));
    ui_panel_draw(x, width, panel, bitmap);
    lcd_show_string(text_x, 30, ui_value_text, 16, color, 0);
}

// 0x1803DF9E / 0x1803E09E / 0x1803E17A：三个光标分支的色温栏。
static void ui_refresh_cct_panel(uint16_t panel)
{
    if (light_param_get(LIGHT_P_CCT) == LIGHT_CCT_MAX)
        sprintf(ui_value_text, "%d", light_param_get(LIGHT_P_CCT));
    else
        sprintf(ui_value_text, " %d", light_param_get(LIGHT_P_CCT));
    ui_panel_draw(0, 56, panel, ui_bmp_panel_cct);
    lcd_show_string(4, 30, ui_value_text, 16, 0xFFFF, 0);
    lcd_show_string(46, 34, "K", 12, 0xFFFF, 0);
}

// 0x1803E602–0x1803ED76 的 RGB 光标栏，仅选中项按静音状态变红。
static void ui_refresh_rgb_panel(int id, uint8_t x, const uint8_t *bitmap, int selected)
{
    uint16_t color = selected && g_limit_mode == 1 ? 0xF800 : 0xFFFF;
    ui_refresh_panel(id, "%3d", x, 32, bitmap, x + 4, color, selected ? 0x7FFF : 0x0A94);
}

// 0x1803DDC0，含 0x1803F04A–0x1803F062；0x1803F03C 为本函数共用复制/退栈尾声。
void ui_refresh(const light_state_t *snapshot)
{
    if (g_boot_state == 1)
        return;
    if (g_boot_state == 2) {
        ui_show_boot_animation();
        app_boot_transition(APP_BOOT_READY);
        light_param_set(LIGHT_P_CURSOR, 0);
        input_cursor = 0;
        input_cursor_rgb = 0;
        bsp_pwm_fan_init();
    }
    // 每轮消费 pd_task 发布的完整帧快照并更新电源状态；UART 收发由 pd_task 单独驱动。
    // 显示刷新仍由下面的 sample / 边沿判断节流，避免把链路抖动放大到界面。
    ui_power_refresh(battery_power_manage());
    ntc_temp_update();

    static uint32_t telemetry_ms;
    static bool telemetry_ready;
    uint32_t now = bsp_sys_tick_ms();
    bool sample = !telemetry_ready || now - telemetry_ms >= 300;
    if (sample) {
        telemetry_ready = 1;
        telemetry_ms = now;
    }
    if (light_state.power_on != 1)
        return;
    uint8_t rx[PD_RX_FRAME_LEN];
    uint32_t age_ms;
    const bool fresh = pd_uart_snapshot(rx, &age_ms) != 0 && age_ms <= PD_VALID_FRAME_TIMEOUT_MS;
    const uint16_t voltage = (uint16_t)((uint16_t)rx[8] << 8 | rx[9]);
    const uint8_t head = fresh ? rx[0] : 0;
    const uint8_t status = fresh ? rx[1] : 3;
    if (sample && battery_low_voltage_step(head, status, voltage, &battery_low_count)) {
        light_state.batt_estimate = 0.0f;
        app_power_off();
        return;
    }
    if (head == 0xA5 && status < 3
        && (uint32_t)voltage - BATT_LOW_SHUTDOWN_MIN_MV
           < BATT_LOW_SHUTDOWN_END_MV - BATT_LOW_SHUTDOWN_MIN_MV)
        return;

    if (ui_title_redraw != 0) {
        ui_status_invalidate();
        lcd_draw_bitmap(40, 0, 120, 18, 0x0A94, 0, ui_bmp_title_bar);
        lcd_draw_bitmap(0, 0, 40, 18, 0x5DFF, 0, ui_bmp_title_tab);
    }
    const bool full_redraw = (uint16_t)snapshot->mode != ui_previous[0]
                             || ui_force_redraw != 0 || ui_title_redraw != 0;
    if (full_redraw) {
        ui_title_redraw = 0;
        lcd_clear_body();
        ui_force_redraw = 0;
        ui_page_draw(snapshot);
        memcpy(ui_previous, snapshot, sizeof ui_previous);
        ui_previous[14] = UINT16_MAX;
    }
    ui_status_bar_draw();

    if ((uint16_t)snapshot->cursor != ui_previous[14] &&
        (uint16_t)snapshot->mode == LIGHT_MODE_SET)
        ui_page_draw(snapshot);

    // 原版缺陷 B83：见 TODO.md §9；CCT/HSI/FX 光标 2→1 不擦第二栏，可留双高亮（0x1803DF6C/E366/ED76）。
    switch ((uint16_t)snapshot->mode) {
    case LIGHT_MODE_CCT:
        // 原版缺陷 B82：见 TODO.md §9；静音且亮度<25 时光标重画白字，整页/单值刷新红字（0x1803E046/E2AC）。
        if ((uint16_t)snapshot->cursor != ui_previous[14]) {
            int cursor = light_param_get(LIGHT_P_CURSOR);
            ui_refresh_cct_panel(cursor == 1 ? 0x7FFF : 0x0A94);
            ui_refresh_panel(LIGHT_P_GM, "%2d ", 56, 48, ui_bmp_panel_gm, 68,
                             0xFFFF, cursor == 2 ? 0x7FFF : 0x0A94);
            ui_refresh_panel(LIGHT_P_BRI, "%3d%%", 104, 56, ui_bmp_panel_bri, 111,
                             g_limit_mode == 1 ? 0xF800 : 0xFFFF, cursor == 0 ? 0x7FFF : 0x0A94);
        }
        // 原版缺陷 B81：见 TODO.md §9；局部亮度/GM 的 y=53，整页/光标 y=54（0x1803E2A4–E366），保留一像素跳动。
        if ((uint16_t)snapshot->brightness != ui_previous[1])
            ui_refresh_number(LIGHT_P_BRI, "%3d%%", 111, 30, g_limit_mode == 1 ? 0xF800 : 0xFFFF);
        if ((uint16_t)snapshot->cct != ui_previous[2]) {
            if (light_param_get(LIGHT_P_CCT) == LIGHT_CCT_MAX)
                sprintf(ui_value_text, "%d", light_param_get(LIGHT_P_CCT));
            else
                sprintf(ui_value_text, " %d", light_param_get(LIGHT_P_CCT));
            lcd_show_string(4, 30, ui_value_text, 16, 0xFFFF, 0);
        }
        if ((uint16_t)snapshot->gm != ui_previous[3])
            ui_refresh_number(LIGHT_P_GM, "%2d ", 68, 30, 0xFFFF);
        break;
    case LIGHT_MODE_HSI:
        if ((uint16_t)snapshot->cursor != ui_previous[14]) {
            int cursor = light_param_get(LIGHT_P_CURSOR);
            ui_refresh_panel(LIGHT_P_HUE, "%3d", 0, 56, ui_bmp_panel_hue, 12, 0xFFFF,
                             cursor == 1 ? 0x7FFF : 0x0A94);
            ui_refresh_panel(LIGHT_P_SAT, "%3d", 56, 48, ui_bmp_panel_sat, 68, 0xFFFF,
                             cursor == 2 ? 0x7FFF : 0x0A94);
            ui_refresh_panel(LIGHT_P_BRI, "%3d%%", 104, 56, ui_bmp_panel_bri, 111,
                             g_limit_mode == 1 ? 0xF800 : 0xFFFF, cursor == 0 ? 0x7FFF : 0x0A94);
        }
        if ((uint16_t)snapshot->brightness != ui_previous[1])
            ui_refresh_number(LIGHT_P_BRI, "%3d%%", 111, 30, g_limit_mode == 1 ? 0xF800 : 0xFFFF);
        if ((uint16_t)snapshot->hue != ui_previous[4])
            ui_refresh_number(LIGHT_P_HUE, "%3d", 12, 30, 0xFFFF);
        if ((uint16_t)snapshot->sat != ui_previous[5])
            ui_refresh_number(LIGHT_P_SAT, "%3d", 68, 30, 0xFFFF);
        break;
    case LIGHT_MODE_RGBCW:
        if ((uint16_t)snapshot->cursor != ui_previous[14]) {
            static const struct { uint8_t id; const uint8_t *bitmap; } panels[] = {
                {LIGHT_P_R, ui_bmp_panel_r}, {LIGHT_P_G, ui_bmp_panel_g},
                {LIGHT_P_B, ui_bmp_panel_b}, {LIGHT_P_C, ui_bmp_panel_c},
                {LIGHT_P_W, ui_bmp_panel_w},
            };
            const unsigned count = sizeof panels / sizeof panels[0];
            const unsigned cursor = (unsigned)light_param_get(LIGHT_P_CURSOR);
            if (cursor < count)
                for (unsigned i = 0; i < count; ++i)
                    ui_refresh_rgb_panel(panels[i].id, (uint8_t)(32 * i), panels[i].bitmap, cursor == i);
        }
        if ((uint16_t)snapshot->r != ui_previous[6])
            ui_refresh_number(LIGHT_P_R, "%3d", 4, 30, g_limit_mode == 1 ? 0xF800 : 0xFFFF);
        if ((uint16_t)snapshot->g != ui_previous[7])
            ui_refresh_number(LIGHT_P_G, "%3d", 36, 30, g_limit_mode == 1 ? 0xF800 : 0xFFFF);
        if ((uint16_t)snapshot->b != ui_previous[8])
            ui_refresh_number(LIGHT_P_B, "%3d", 68, 30, g_limit_mode == 1 ? 0xF800 : 0xFFFF);
        if ((uint16_t)snapshot->c != ui_previous[10])
            ui_refresh_number(LIGHT_P_C, "%3d", 100, 30, g_limit_mode == 1 ? 0xF800 : 0xFFFF);
        if ((uint16_t)snapshot->w != ui_previous[9])
            ui_refresh_number(LIGHT_P_W, "%3d", 132, 30, g_limit_mode == 1 ? 0xF800 : 0xFFFF);
        break;
    case LIGHT_MODE_FX:
        if ((uint16_t)snapshot->cursor != ui_previous[14]) {
            int cursor = light_param_get(LIGHT_P_CURSOR);
            uint16_t fx_bg = cursor == 1 ? 0x7FFF : 0x0A94;
            ui_panel_draw(0, 72, fx_bg, ui_bmp_panel_fx);
            ui_show_fx_name(1, 34, (uint32_t)light_param_get(LIGHT_P_FX_INDEX), 0, 12);
            ui_refresh_panel(LIGHT_P_FX_SPEED, "%2d", 72, 32, ui_bmp_panel_speed, 78, 0xFFFF,
                             cursor == 2 ? 0x7FFF : 0x0A94);
            ui_refresh_panel(LIGHT_P_BRI, "%3d%%", 104, 56, ui_bmp_panel_bri, 111,
                             g_limit_mode == 1 ? 0xF800 : 0xFFFF, cursor == 0 ? 0x7FFF : 0x0A94);
        }
        if ((uint16_t)snapshot->brightness != ui_previous[1])
            ui_refresh_number(LIGHT_P_BRI, "%3d%%", 111, 30, g_limit_mode == 1 ? 0xF800 : 0xFFFF);
        if ((uint16_t)snapshot->fx_index != ui_previous[12])
            ui_show_fx_name(1, 34, (uint32_t)light_param_get(LIGHT_P_FX_INDEX), 0, 12);
        if ((uint16_t)snapshot->fx_speed != ui_previous[11])
            ui_refresh_number(LIGHT_P_FX_SPEED, "%2d", 78, 30, 0xFFFF);
        break;
    case LIGHT_MODE_INF:
        // 整页绘制已包含最新数值；停留期间仅在采样节拍刷新左侧两项。
        if (sample && !full_redraw)
            ui_page_inf_measurements_draw();
        break;
    default:
        break;
    }
    memcpy(ui_previous, snapshot, sizeof ui_previous);
}
