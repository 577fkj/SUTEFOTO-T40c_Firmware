#include "recovery_sync.h"
#include <stdio.h>
#include "recovery/boot/bsp_boot.h"
#include "bsp/bsp_gpio.h"
#include "bsp/bsp_pwm.h"
#include "bsp/bsp_sys.h"
#include "config/app_config.h"
#include "config/board_config.h"
#include "drivers/lcd/lcd_gfx.h"
#include "drivers/lcd/lcd_st7735.h"

static void show_progress(unsigned percent)
{
    static unsigned previous = 101;
    if (previous == percent) return;
    previous = percent;
    char text[8];
    snprintf(text, sizeof text, "%3u%%", percent);
    lcd_show_string(10, 24, text, 16, 0xffff, 0);
}

void app_recovery_sync(void)
{
    if (bsp_boot_recovery_version_matches()) return;
    bsp_gpio_init();
    bsp_gpio_enc_exti_disable();
    bsp_pwm_pins_low();
    lcd_init();
    lcd_clear_all();
    lcd_show_string(10, 0, "Recovery update", 16, 0xffff, 0);
    bsp_gpio_set(PIN_LCD_BL);
    bool ok = bsp_boot_sync_recovery(show_progress);
    lcd_show_string(10, 48, ok ? "Complete" : "Failed", 16, 0xffff, 0);
    if (!ok) {
        static const char *const errors[] = {
            "", "Image invalid", "Boot storage", "Copy record",
            "Flash readback", "Final verify", "Copy cleanup",
        };
        lcd_show_string(10, 68, errors[bsp_boot_sync_error()], 12, 0xffff, 0);
    }
    if (ok) {
        bsp_sys_reset(FW_RESET_SYNC);
        for (;;) {}
    }
    (void)bsp_boot_mark_running();
    bsp_sys_delay_ms(1000);
    bsp_gpio_clr(PIN_LCD_BL);
}
