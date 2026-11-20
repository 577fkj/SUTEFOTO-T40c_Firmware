// 解锁、开机动画、充电 画面，绘制顺序照原固件。
#include "app/ui/ui_screens.h"
#include "app/ui/ui_assets.h"
#include "bsp/bsp_sys.h"
#include "config/app_config.h"
#include "drivers/lcd/lcd_gfx.h"
#include "drivers/led/led_pwm.h"
#include <stdio.h>
#include <string.h>

char ui_power_text[20];       // 原 RAM 0x9648，初值全 0。
int32_t ui_charge_redraw;     // 原 RAM 0x14BC，初值 0。

// 原固件 app_power_on 0x1803F10A–0x1803F122：只取解锁绘图片段。
void ui_show_unlock(void)
{
    lcd_draw_bitmap(35, 11, 64, 64, 0xFFFF, 0, ui_bmp_unlock);
}

// 原固件 ui_refresh 0x1803DDDC–0x1803DE84：只取动画与忙等片段。
// 五色条查表循环，颜色/延时顺序与原版逐拍一致。
void ui_show_boot_animation(void)
{
    static const uint16_t bar_colors[5] = {0xF800, 0x07E0, 0x001F, 0xFFFF, 0xFFE0};
    lcd_clear_all();
    lcd_draw_bitmap(25, 10, 112, 64, 0xFFFF, 0, ui_bmp_logo);
    for (unsigned i = 0; i < 5; ++i) {
        bsp_sys_delay_ms(UI_BOOT_STEP_MS);
        lcd_draw_bitmap((uint8_t)(20 + 24 * i), 34, 24, 8, bar_colors[i], 0, ui_bmp_boot_bar);
    }
    bsp_sys_delay_ms(UI_BOOT_HOLD_MS);
}

// 充电页首次清屏并画圆环，之后只重画数字。
void lcd_show_charge_percent(int32_t percent)
{
    if (ui_charge_redraw != 0) {
        lcd_clear_all();
        ui_charge_redraw = 0;
        // 电量圆环靠左，右侧留给 2×2 数据网格。
        lcd_draw_bitmap(2, 8, 64, 64, 0xFFFF, 0, ui_bmp_charge_ring);
    }
    sprintf(ui_power_text, "%3d%%", (int)percent);
    int x = 16;
    if (percent >= 100) {
        x = 18;
    }
    lcd_show_string(x, 32, ui_power_text, 16, 0xFFFF, 0);
}
