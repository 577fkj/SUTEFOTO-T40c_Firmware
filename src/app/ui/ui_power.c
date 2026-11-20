#include "app/ui/ui_power.h"
#include "app/ui/ui_screens.h"
#include "app/ui/ui_status.h"
#include "bsp/bsp_gpio.h"

static bool power_info_visible;

void ui_power_refresh(power_display_t display)
{
    if (display.preview_only && power_info_visible) {
        display.redraw_charge = true;
        if (display.percent < 0)
            display.percent = light_param_get(LIGHT_P_BATT_PCT);
    }
    if (display.redraw_charge) {
        ui_charge_redraw = 1;
        power_info_visible = false;
    }
    if (display.percent >= 0)
        lcd_show_charge_percent(display.percent);
    if (display.bars >= 0)
        lcd_show_battery_icon(display.bars, display.input);
    if (display.show_power) {
        ui_show_inout_fan(display.watts, display.input ? "In " : "Out");
        power_info_visible = true;
    }
    if (display.backlight_on)
        bsp_gpio_set(PIN_LCD_BL);
}
