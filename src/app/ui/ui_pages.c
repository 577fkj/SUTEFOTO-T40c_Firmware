// 灯光、设置与设备信息页面。
#include "app/ui/ui_pages.h"
#include "app/ui/ui_assets.h"
#include "app/ui/ui_fx_name.h"
#include "app/light/thermal.h"
#include "app/power/power_mgr.h"
#include "ble/ble_adv.h"
#include "ble/ble_uart_svc.h"
#include "config/app_config.h"
#include "drivers/lcd/lcd_gfx.h"
#include "drivers/lcd/lcd_st7735.h"
#include <stdio.h>
#include <string.h>

char ui_value_text[20]; // 原固件 RAM 0x965C，P10 共用。

void ui_panel_draw(uint8_t x, uint16_t width, uint16_t color, const uint8_t *bitmap)
{
    // 图标下方省去 3 行重复底色，保留底部 5 行圆角。
    lcd_draw_bitmap(x, 19, width, 56, color, 0, bitmap);
    lcd_draw_bitmap(x, 75, width, 5, color, 0, bitmap + width / 8 * 59);
}

// 原固件 0x1803D008。
void ui_page_cct_draw(void)
{
    lcd_show_string(0, 0, " CCT ", 16, 0xFFFF, 0x5DFF);
    const uint16_t color = g_limit_mode == 1 ? 0xF800 : 0xFFFF;
    sprintf(ui_value_text, "%3d%%", light_param_get(LIGHT_P_BRI));
    ui_panel_draw(104, 56, 0x7FFF, ui_bmp_panel_bri);
    lcd_show_string(111, 30, ui_value_text, 16, color, 0);
    if (light_param_get(LIGHT_P_CCT) == LIGHT_CCT_MAX)
        sprintf(ui_value_text, "%d", light_param_get(LIGHT_P_CCT));
    else
        sprintf(ui_value_text, " %d", light_param_get(LIGHT_P_CCT));
    ui_panel_draw(0, 56, 0x0A94, ui_bmp_panel_cct);
    lcd_show_string(4, 30, ui_value_text, 16, 0xFFFF, 0);
    lcd_show_string(46, 34, "K", 12, 0xFFFF, 0);
    sprintf(ui_value_text, "%2d ", light_param_get(LIGHT_P_GM));
    ui_panel_draw(56, 48, 0x0A94, ui_bmp_panel_gm);
    lcd_show_string(68, 30, ui_value_text, 16, 0xFFFF, 0);
}

// 原固件 0x1803D178。
void ui_page_hsi_draw(void)
{
    lcd_show_string(0, 0, " HSI ", 16, 0xFFFF, 0x5DFF);
    const uint16_t color = g_limit_mode == 1 ? 0xF800 : 0xFFFF;
    sprintf(ui_value_text, "%3d%%", light_param_get(LIGHT_P_BRI));
    ui_panel_draw(104, 56, 0x7FFF, ui_bmp_panel_bri);
    lcd_show_string(111, 30, ui_value_text, 16, color, 0);
    sprintf(ui_value_text, "%3d", light_param_get(LIGHT_P_HUE));
    ui_panel_draw(0, 56, 0x0A94, ui_bmp_panel_hue);
    lcd_show_string(12, 30, ui_value_text, 16, 0xFFFF, 0);
    sprintf(ui_value_text, "%3d", light_param_get(LIGHT_P_SAT));
    ui_panel_draw(56, 48, 0x0A94, ui_bmp_panel_sat);
    lcd_show_string(68, 30, ui_value_text, 16, 0xFFFF, 0);
}

// 原固件 0x1803D2A8。
void ui_page_rgb_draw(void)
{
    lcd_show_string(0, 0, " RGB ", 16, 0xFFFF, 0x5DFF);
    const uint16_t color = g_limit_mode == 1 ? 0xF800 : 0xFFFF;
    sprintf(ui_value_text, "%3d", light_param_get(LIGHT_P_R));
    ui_panel_draw(0, 32, 0x7FFF, ui_bmp_panel_r);
    lcd_show_string(4, 30, ui_value_text, 16, color, 0);
    sprintf(ui_value_text, "%3d", light_param_get(LIGHT_P_G));
    ui_panel_draw(32, 32, 0x0A94, ui_bmp_panel_g);
    lcd_show_string(36, 30, ui_value_text, 16, 0xFFFF, 0);
    sprintf(ui_value_text, "%3d", light_param_get(LIGHT_P_B));
    ui_panel_draw(64, 32, 0x0A94, ui_bmp_panel_b);
    lcd_show_string(68, 30, ui_value_text, 16, 0xFFFF, 0);
    sprintf(ui_value_text, "%3d", light_param_get(LIGHT_P_C));
    ui_panel_draw(96, 32, 0x0A94, ui_bmp_panel_c);
    lcd_show_string(100, 30, ui_value_text, 16, 0xFFFF, 0);
    sprintf(ui_value_text, "%3d", light_param_get(LIGHT_P_W));
    ui_panel_draw(128, 32, 0x0A94, ui_bmp_panel_w);
    lcd_show_string(132, 30, ui_value_text, 16, 0xFFFF, 0);
}

// SET 三栏复用 CCT 的面板轮廓，上方显示状态，下方显示对应图标。
static void ui_set_panel_draw(uint8_t x, uint8_t width, const uint8_t *panel,
                              uint16_t color, const uint8_t *icon, uint8_t icon_width,
                              const char *value)
{
    ui_panel_draw(x, width, color, panel);
    lcd_fill(x + 4, 56, x + width - 5, 76, color);
    lcd_draw_bitmap(x + (width - icon_width) / 2, 59, icon_width, 16, 0, color, icon);
    lcd_show_string(x + (width - 24) / 2, 30, value, 16, 0xFFFF, 0);
}

// 原固件 0x1803D448。
void ui_page_set_draw(void)
{
    lcd_show_string(0, 0, " SET ", 16, 0xFFFF, 0x5DFF);
    const uint16_t mute_color = light_state.cursor == 0 ? 0x7FFF : 0x0A94;
    const uint16_t usb_color = light_state.cursor == 1 ? 0x7FFF : 0x0A94;
    const uint16_t bt_color = light_state.cursor == 2 ? 0x7FFF : 0x0A94;
    ui_set_panel_draw(0, 56, ui_bmp_panel_cct, mute_color, ui_bmp_mute, 16,
                      g_limit_mode ? "ON " : "OFF");
    ui_set_panel_draw(56, 48, ui_bmp_panel_gm, usb_color, ui_bmp_power, 16,
                      g_pd_in_mode ? "IN " : "OUT");
    ui_set_panel_draw(104, 56, ui_bmp_panel_bri, bt_color, ui_bmp_bt, 8,
                      ble_enabled ? "ON " : "OFF");
}

static void ui_info_left_panel_draw(void)
{
    // 与 CCT 左栏使用同一位图，只压缩空白中段以给右栏留出 112 像素。
    uint8_t panel[48 / 8 * 64];
    for (unsigned row = 0; row < 64; ++row) {
        const uint8_t *src = ui_bmp_panel_cct + row * (56 / 8);
        uint8_t *dst = panel + row * (48 / 8);
        memcpy(dst, src, 4);
        memcpy(dst + 4, src + 5, 2);
    }
    ui_panel_draw(0, 48, 0x0A94, panel);
}

static void ui_info_value_box_draw(uint8_t y, uint8_t height)
{
    // 黑色数值框，四角各裁 2 像素。
    lcd_fill(6, y, 41, y + height - 1, 0);
    lcd_fill(4, y + 2, 43, y + height - 3, 0);
}

static void ui_info_panels_draw(void)
{
    ui_info_left_panel_draw();
    lcd_fill(4, 23, 43, 48, 0x0A94);
    ui_info_value_box_draw(25, 22);
    lcd_fill(4, 51, 43, 79, 0x0A94);
    ui_info_value_box_draw(56, 19);
    lcd_draw_bitmap(48, 19, 112, 32, 0x0A94, 0, ui_bmp_set_ver);
    // 数值框底部省去 3 行重复底色，保留内外圆角。
    lcd_draw_bitmap(48, 51, 112, 21, 0x0A94, 0, ui_bmp_set_id);
    lcd_draw_bitmap(48, 72, 112, 8, 0x0A94, 0, ui_bmp_set_id + 24 * (112 / 8));
}

void ui_page_inf_measurements_draw(void)
{
    // 整数格式化毫伏，避免嵌入式 printf 的浮点支持开销。
    const uint32_t voltage_mv = (uint32_t)battery_voltage_get();
    snprintf(ui_value_text, sizeof ui_value_text, "%lu.%02luV",
             (unsigned long)(voltage_mv / 1000u),
             (unsigned long)(voltage_mv % 1000u / 10u));
    lcd_show_string(9, 30, ui_value_text, 12, 0xFFFF, 0);
    // 补齐到五字符，让温度与电压的黑色背景等宽。
    snprintf(ui_value_text, sizeof ui_value_text, "%2uC  ", (unsigned)g_temp_c);
    lcd_show_string(9, 59, ui_value_text, 12, 0xFFFF, 0);
}

void ui_page_inf_draw(void)
{
    lcd_show_string(0, 0, " INF ", 16, 0xFFFF, 0x5DFF);
    ui_info_panels_draw();
    lcd_show_string(84, 28, APP_VERSION_STR, 16, 0xFFFF, 0);
    const char *id = strncmp(adv_name, "ST", 2) == 0 ? adv_name + 2 : adv_name;
    lcd_show_string(77, 59, id, 12, 0xFFFF, 0);
    ui_page_inf_measurements_draw();
}

// 原固件 0x1803D5AC。
void ui_page_fx_draw(void)
{
    lcd_show_string(0, 0, " FX  ", 16, 0xFFFF, 0x5DFF);
    const uint16_t color = g_limit_mode == 1 ? 0xF800 : 0xFFFF;
    sprintf(ui_value_text, "%3d%%", light_param_get(LIGHT_P_BRI));
    ui_panel_draw(104, 56, 0x7FFF, ui_bmp_panel_bri);
    lcd_show_string(111, 30, ui_value_text, 16, color, 0);
    sprintf(ui_value_text, "%2d", light_param_get(LIGHT_P_FX_SPEED));
    ui_panel_draw(72, 32, 0x0A94, ui_bmp_panel_speed);
    lcd_show_string(78, 30, ui_value_text, 16, 0xFFFF, 0);
    ui_panel_draw(0, 72, 0x0A94, ui_bmp_panel_fx);
    ui_show_fx_name(1, 34, light_param_get(LIGHT_P_FX_INDEX), 0, 12);
}

// 原固件 0x1803F08C；switch8 指表项宽度，0x1803FF80 比较完整 r3，不截低 8 位。
void ui_page_draw(const light_state_t *state)
{
    if (light_state.power_on != 1)
        return;
    switch ((uint32_t)(uint16_t)state->mode - 0x81u) {
    case 0: ui_page_cct_draw(); break;
    case 1: ui_page_fx_draw(); break;
    case 2: ui_page_hsi_draw(); break;
    case 3: ui_page_rgb_draw(); break;
    case 4: ui_page_set_draw(); break;
    case 5: ui_page_inf_draw(); break;
    default: break;
    }
}
