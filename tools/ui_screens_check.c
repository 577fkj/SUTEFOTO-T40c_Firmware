#include <assert.h>
#include <stdio.h>
#include "lcd_fb.h"
#include "drivers/lcd/lcd_font.c"
#include "drivers/lcd/lcd_gfx.c"
#include "app/ui/ui_assets.c"
#include "app/ui/ui_screens.c"
uint8_t power_charge_complete;
static unsigned delay_ms, off_calls;
void bsp_sys_delay_ms(int32_t ms) { delay_ms += (unsigned)ms; }
void led_pwm_all_off(void) { ++off_calls; }
int main(void)
{
    lcd_fb_clear(123); ui_charge_redraw = 1; lcd_show_charge_percent(50);
    assert(!ui_charge_redraw && lcd_fb_fills == 1 && lcd_fb[79][159] == 0 && lcd_fb[80][0] == 123);
    assert(lcd_fb_window[1] == 32 && lcd_fb_window[3] == 47);
    ui_show_unlock();
    assert(lcd_fb_window[0] == 35 && lcd_fb_window[1] == 11 && lcd_fb_window[3] == 74);
    ui_show_boot_animation(); assert(delay_ms == 1300);
    assert(lcd_fb_window[1] == 34 && lcd_fb_window[3] == 41 && lcd_fb[80][0] == 123);
    puts("ui_screens_check: charge and animation passed");
}
