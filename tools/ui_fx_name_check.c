// 主机自检：0x1803D854 的 21 个定宽原名、参数转发和完整 32 位序号。
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "app/ui/ui_assets.c"
#include "app/ui/ui_fx_name.c"

// 期望文字来自原固件 0x1803D9D4..0x1803DAD0，每项 12 字节（含 NUL）。
// 最后一项 0x1803DAC4 被伪代码误判为函数，以原始字节和 asm 为准。
static const char original_names[21][12] = {
    "1.Lightning",
    "2. Police  ",
    "3.Firetruck",
    "4.Ambulance",
    "5.  Fire   ",
    "6.Firework1",
    "7.Faultbulb",
    "8.   TV    ",
    "9.RGBCircle",
    "10.Paparazz",
    "11.   RED  ",
    "12.  GREEN ",
    "13.  BLUE  ",
    "14.Firework",
    "15.Firework",
    "16.  CLUB1 ",
    "17.  CLUB2 ",
    "18. ROMANTI",
    "19. CTCYCLE",
    "20.  PARTY ",
    "21. CANDLE ",
};

static uint16_t expected_x, expected_y, expected_bg;
static uint32_t expected_index;
static uint8_t expected_size;
static unsigned int calls;

void lcd_show_string(uint16_t x, uint16_t y, const char *s, uint8_t size,
                     uint16_t fg, uint16_t bg)
{
    assert(expected_index <= 35);
    assert(++calls == 1);
    assert(x == expected_x && y == expected_y);
    assert(size == expected_size && fg == 0xFFFF && bg == expected_bg);
    if (expected_index < 21) assert(s == ui_fx_names[expected_index]);
    assert(strlen(s) == 11);
    for (unsigned int ch = 0; expected_index < 21 && ch < 12; ++ch)
        assert(s[ch] == original_names[expected_index][ch]);
}

int main(void)
{
    static const struct {
        uint16_t x, y, bg;
        uint8_t size;
    } args[] = {
        {1, 58, 0, 12}, // 原调用 ui_page_fx_draw。
        {0, 0, 0xFFFF, 8},
        {0xFFFF, 0x8000, 0x1234, 255},
        {179, 119, 0x8000, 0},
        {23, 17, 0x07E0, 24},
    };
    for (unsigned int a = 0; a < sizeof args / sizeof args[0]; ++a) {
        expected_x = args[a].x;
        expected_y = args[a].y;
        expected_bg = args[a].bg;
        expected_size = args[a].size;
        // 穷举 0..65536：含合法名、20/21 边界、255/256/260 和 65535/65536。
        for (uint32_t index = 0; index <= 65536u; ++index) {
            expected_index = index;
            calls = 0;
            ui_show_fx_name(expected_x, expected_y, index,
                            expected_bg, expected_size);
            assert(calls == (expected_index <= 35 ? 1u : 0u));
        }
        expected_index = UINT32_MAX;
        calls = 0;
        ui_show_fx_name(expected_x, expected_y, expected_index,
                        expected_bg, expected_size);
        assert(calls == 0);
    }
    puts("ui_fx_name_check: 21 original names, indices 0..65536 and UINT32_MAX passed");
    return 0;
}
