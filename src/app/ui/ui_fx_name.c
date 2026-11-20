#include "ui_fx_name.h"
#include "ui_assets.h"
#include "config/app_config.h"
#include "drivers/lcd/lcd_gfx.h"

// 0x1803D854：有效序号画 P1 定宽原名，白色前景；其它序号不绘制。
void ui_show_fx_name(uint16_t x, uint16_t y, uint32_t index, uint16_t bg, uint8_t size)
{
    const char *name;
    if (index < UI_FX_NAME_COUNT) {
        name = ui_fx_names[index];
    } else {
        switch (index) {
        case 21: name = "22.WW Flash"; break;
        case 22: name = "23.CW Burst"; break;
        case 23: name = "24.WW Burst"; break;
        case 24: name = "25.CyanWave"; break;
        case 25: name = "26.Mag Wave"; break;
        case 26: name = "27.Yel Wave"; break;
        case 27: name = "28.Red Hold"; break;
        case 28: name = "29.Grn Hold"; break;
        case 29: name = "30.Blu Hold"; break;
        case 30: name = "31.Cyn Hold"; break;
        case 31: name = "32.Mag Hold"; break;
        case 32: name = "33.Yel Hold"; break;
        case 33: name = "34.Lightng "; break;
        case 34: name = "35.Org Wave"; break;
        case 35: name = "36.CW Wave "; break;
        default: return;
        }
    }
    lcd_show_string(x, y, name, size, 0xFFFF, bg);
}
