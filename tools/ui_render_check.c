volatile unsigned char ble_enabled = 1;
// 页面绘制、共享缓冲和分派自检；灯光页保持原固件，SET 检查 CCT 三栏布局，INF 检查原面板。
#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#define mkdir(path, mode) _mkdir(path)
#endif
#define lcd_fill render_fill
#include "lcd_fb.h"
#undef lcd_fill

// 复用 P3 帧缓冲、字库与绘图；只在页面入口前记录调用，不替换像素算法。
#define lcd_show_string render_string
#define lcd_draw_bitmap render_bitmap
#include "drivers/lcd/lcd_gfx.c"
#undef lcd_show_string
#undef lcd_draw_bitmap
#include "drivers/lcd/lcd_font.c"
#include "app/ui/ui_assets.c"
#include "ble/ble_adv.h"
#define light_param_get render_param_get
#include "app/light/light_param.c"
#undef light_param_get
#include "app/light/thermal.h"
#include "ble/ble_uart_svc.h"
#include "app/ui/ui_fx_name.h"

int32_t g_limit_mode, g_pd_in_mode;
uint8_t ble_bdaddr[6];
uint8_t g_temp_c = 25;
char adv_name[16] = "ST40CRGB-ABC123";
static const char *info_id = "40CRGB-ABC123";
static float info_battery_mv = 7840;
float battery_voltage_get(void) { return info_battery_mv; }

typedef struct {
    char kind;
    unsigned x, y, w, h, size, fg, bg;
    int value;
    const uint8_t *bitmap;
    uint8_t bitmap_copy[152 / 8 * 32];
    char text[24];
} draw_call_t;
static draw_call_t calls[32];
static size_t call_count, next_call;
static int trace;

static draw_call_t *record(char kind)
{
    assert(call_count < sizeof calls / sizeof calls[0]);
    draw_call_t *call = &calls[call_count++];
    memset(call, 0, sizeof *call);
    call->kind = kind;
    return call;
}

void lcd_fill(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2, uint16_t color)
{
    assert(x1 <= x2 && x2 < LCD_WIDTH && y1 <= y2 && y2 < LCD_HEIGHT);
    assert(y1 >= LCD_BODY_Y);
    draw_call_t *call = record('F');
    call->x = x1; call->y = y1;
    call->w = x2 - x1 + 1u; call->h = y2 - y1 + 1u;
    call->fg = color;
    render_fill(x1, y1, x2, y2, color);
}

void lcd_show_string(uint16_t x, uint16_t y, const char *s, uint8_t size,
                     uint16_t fg, uint16_t bg)
{
    assert(x < LCD_WIDTH && size / 2 <= LCD_WIDTH - x);
    const unsigned columns = (LCD_WIDTH - x) / (size / 2u);
    const unsigned rows = ((unsigned)strlen(s) + columns - 1u) / columns;
    assert(y + rows * size <= LCD_HEIGHT);
    assert(y == 0 ? size <= LCD_BODY_Y : y >= LCD_BODY_Y);
    draw_call_t *call = record('T');
    call->x = x; call->y = y;
    call->w = (unsigned)strlen(s) * (size / 2u); call->h = size;
    call->size = size; call->fg = fg; call->bg = bg;
    assert(strlen(s) < sizeof call->text);
    strcpy(call->text, s);
    render_string(x, y, s, size, fg, bg);
}

void lcd_draw_bitmap(uint8_t x, uint8_t y, uint16_t w, uint16_t h,
                     uint16_t fg, uint16_t bg, const uint8_t *data)
{
    assert(x + w <= LCD_WIDTH && y + h <= LCD_HEIGHT);
    assert(y >= LCD_BODY_Y);
    draw_call_t *call = record('B');
    call->x = x; call->y = y; call->w = w; call->h = h;
    call->fg = fg; call->bg = bg; call->bitmap = data;
    const size_t bytes = ((w + 7u) / 8u) * h;
    assert(bytes <= sizeof call->bitmap_copy);
    memcpy(call->bitmap_copy, data, bytes);
    render_bitmap(x, y, w, h, fg, bg, data);
}

int light_param_get(int id)
{
    draw_call_t *call = record('G');
    call->x = (unsigned)id;
    call->value = render_param_get(id);
    return call->value;
}

// 页面自检的 FX 入口桩；原函数 0x1803D854 的名称由已核对 dump 的 P1 表提供。
void ui_show_fx_name(uint16_t x, uint16_t y, uint32_t index, uint16_t bg, uint8_t size)
{
    draw_call_t *call = record('N');
    call->x = x; call->y = y; call->value = (int)index; call->bg = bg; call->size = size;
    if (index < UI_FX_NAME_COUNT)
        lcd_show_string(x, y, ui_fx_names[index], size, 0xFFFF, bg);
}

void led_pwm_all_off(void)
{
    record('O');
}

#include "app/ui/ui_pages.c"

// 默认值来自 light_param_default 0x180452AC；非默认与极值输入独立固定，不由被测函数生成。
static const light_state_t inputs[] = {
    {.mode = 0x81, .brightness = 5, .cct = 5600, .gm = 0, .hue = 300, .sat = 100,
     .fx_speed = 10, .fx_index = 0, .power_on = 1},
    {.mode = 0x81, .brightness = 25, .cct = 10000, .gm = -10, .hue = 359, .sat = 42,
     .r = 11, .g = 22, .b = 33, .w = 44, .c = 55, .fx_speed = 1, .fx_index = 20,
     .power_on = 1, .set_state_a = 3},
    {.mode = 0x81, .brightness = -1, .cct = -1, .gm = INT16_MIN, .hue = -1, .sat = -1,
     .r = -1, .g = -1, .b = -1, .w = -1, .c = -1, .fx_speed = -1, .fx_index = -1,
     .power_on = 1, .set_state_a = 4},
    {.mode = 0x81, .brightness = 25, .cct = 9999, .gm = 10, .hue = 0, .sat = 0,
     .r = 100, .g = 0, .b = 0, .w = 1, .c = 99, .fx_speed = 10, .fx_index = 256,
     .power_on = 1, .set_state_a = -1},
};
static const uint8_t addresses[][6] = {
    {0}, {0xAB, 0, 0xEF, 0x12, 0x34, 0x56}, {0xFF, 0x80, 1, 0, 0, 0}, {0, 1, 0x80, 0, 0, 0},
};
typedef struct {
    const char *bri, *cct, *gm, *hue, *sat, *rgb[5], *speed, *address;
} original_text_t;
static const original_text_t original_text[] = {
    {"  5%", " 5600", " 0 ", "300", "100", {"  0", "  0", "  0", "  0", "  0"}, "10", "40C-000000"},
    {" 25%", "10000", "-10 ", "359", " 42", {" 11", " 22", " 33", " 55", " 44"}, " 1", "40C-AB00EF"},
    {"65535%", " 65535", "-32768 ", "65535", "65535", {"65535", "65535", "65535", "65535", "65535"}, "65535", "40C-FF8001"},
    {" 25%", " 9999", "10 ", "  0", "  0", {"100", "  0", "  0", " 99", "  1"}, "10", "40C-000180"},
};
static const char *const titles[] = {" CCT ", " FX  ", " HSI ", " RGB ", " SET ", " INF "};

static const draw_call_t *expect(char kind)
{
    assert(next_call < call_count);
    const draw_call_t *call = &calls[next_call++];
    assert(call->kind == kind);
    return call;
}

static void expect_get(unsigned id, int value)
{
    const draw_call_t *call = expect('G');
    assert(call->x == id && call->value == value);
}

static void expect_text(unsigned x, unsigned y, const char *text, unsigned size, unsigned fg, unsigned bg)
{
    const draw_call_t *call = expect('T');
    assert(call->x == x && call->y == y && call->size == size);
    assert(call->w == strlen(text) * (size / 2) && call->h == size);
    assert(call->fg == fg && call->bg == bg && strcmp(call->text, text) == 0);
}

static void expect_bitmap(unsigned x, unsigned y, unsigned w, unsigned h, unsigned fg, const uint8_t *bitmap)
{
    const draw_call_t *call = expect('B');
    assert(call->x == x && call->y == y && call->w == w && call->h == h);
    assert(call->fg == fg && call->bg == 0 && call->bitmap == bitmap);
}

static void expect_panel(unsigned x, unsigned w, unsigned fg, const uint8_t *bitmap)
{
    for (unsigned segment = 0; segment < 2; ++segment) {
        const unsigned first = segment ? 59 : 0;
        const unsigned height = segment ? 5 : 56;
        const draw_call_t *call = &calls[next_call];
        expect_bitmap(x, segment ? 75 : 19, w, height, fg, bitmap + first * (w / 8));
        for (unsigned row = 0; row < height; ++row)
            for (unsigned column = 0; column < w; ++column) {
                const unsigned expected = (bitmap[(first + row) * (w / 8) + column / 8] >> (column % 8)) & 1u;
                assert(((call->bitmap_copy[row * (w / 8) + column / 8] >> (column % 8)) & 1u) == expected);
            }
    }
}

static void expect_cct_panel(void)
{
    for (unsigned segment = 0; segment < 2; ++segment) {
        const draw_call_t *call = expect('B');
        assert(call->x == 0 && call->y == (segment ? 75u : 19u) &&
               call->w == 48 && call->h == (segment ? 5u : 56u));
        assert(call->fg == 0x0A94 && call->bg == 0);
        for (unsigned row = 0; row < call->h; ++row) {
            const unsigned source_y = (segment ? 59 : 0) + row;
            for (unsigned column = 0; column < 48; ++column) {
                const unsigned source_x = column < 32 ? column : column + 8;
                const unsigned expected = (ui_bmp_panel_cct[source_y * 7 + source_x / 8] >> (source_x % 8)) & 1u;
                assert(((call->bitmap_copy[row * 6 + column / 8] >> (column % 8)) & 1u) == expected);
            }
        }
    }
}

static void expect_icon(unsigned x, unsigned y, unsigned w, unsigned color, const uint8_t *bitmap)
{
    const draw_call_t *call = expect('B');
    assert(call->x == x && call->y == y && call->w == w && call->h == 16);
    assert(call->fg == 0 && call->bg == color && call->bitmap == bitmap);
}

static void expect_fill(unsigned x1, unsigned y1, unsigned x2, unsigned y2, unsigned color)
{
    const draw_call_t *call = expect('F');
    assert(call->x == x1 && call->y == y1);
    assert(call->w == x2 - x1 + 1u && call->h == y2 - y1 + 1u);
    assert(call->fg == color);
}

// 灯光页保留原调用次序；SET/INF 只绘图，不改变应用状态或控制硬件。
static void verify_page(unsigned page, unsigned input, int32_t mute)
{
    const light_state_t *s = &inputs[input];
    const original_text_t *text = &original_text[input];
    const unsigned fg = mute == 1 ? 0xF800 : 0xFFFF;
    next_call = 0;
    assert(lcd_fb_fills == (page == 4 ? 3u : page == 5 ? 6u : 0u));
    expect_text(0, 0, titles[page], 16, 0xFFFF, 0x5DFF);
    if (page == 0 || page == 1 || page == 2) {
        expect_get(4, (uint16_t)s->brightness);
        expect_panel(104, 56, 0x7FFF, ui_bmp_panel_bri);
        expect_text(111, 30, text->bri, 16, fg, 0);
    }
    switch (page) {
    case 0:
        expect_get(7, (uint16_t)s->cct);
        expect_get(7, (uint16_t)s->cct);
        expect_panel(0, 56, 0x0A94, ui_bmp_panel_cct);
        expect_text(4, 30, text->cct, 16, 0xFFFF, 0);
        expect_text(46, 34, "K", 12, 0xFFFF, 0);
        expect_get(6, s->gm);
        expect_panel(56, 48, 0x0A94, ui_bmp_panel_gm);
        expect_text(68, 30, text->gm, 16, 0xFFFF, 0);
        assert(strcmp(ui_value_text, text->gm) == 0);
        break;
    case 1: {
        expect_get(11, (uint16_t)s->fx_speed);
        expect_panel(72, 32, 0x0A94, ui_bmp_panel_speed);
        expect_text(78, 30, text->speed, 16, 0xFFFF, 0);
        expect_panel(0, 72, 0x0A94, ui_bmp_panel_fx);
        expect_get(10, (uint16_t)s->fx_index);
        const draw_call_t *call = expect('N');
        assert(call->x == 1 && call->y == 34 && call->value == (uint16_t)s->fx_index);
        assert(call->bg == 0 && call->size == 12);
        if (input < 2)
            expect_text(1, 34, input == 0 ? "1.Lightning" : "21. CANDLE ", 12, 0xFFFF, 0);
        assert(strcmp(ui_value_text, text->speed) == 0);
        break;
    }
    case 2:
        expect_get(8, (uint16_t)s->hue);
        expect_panel(0, 56, 0x0A94, ui_bmp_panel_hue);
        expect_text(12, 30, text->hue, 16, 0xFFFF, 0);
        expect_get(9, (uint16_t)s->sat);
        expect_panel(56, 48, 0x0A94, ui_bmp_panel_sat);
        expect_text(68, 30, text->sat, 16, 0xFFFF, 0);
        assert(strcmp(ui_value_text, text->sat) == 0);
        break;
    case 3: {
        const unsigned ids[] = {12, 13, 14, 16, 15};
        const int values[] = {(uint16_t)s->r, (uint16_t)s->g, (uint16_t)s->b, (uint16_t)s->c, (uint16_t)s->w};
        const uint8_t *const bitmaps[] = {ui_bmp_panel_r, ui_bmp_panel_g, ui_bmp_panel_b, ui_bmp_panel_c, ui_bmp_panel_w};
        for (unsigned i = 0; i < 5; ++i) {
            expect_get(ids[i], values[i]);
            expect_panel(i * 32, 32, i == 0 ? 0x7FFF : 0x0A94, bitmaps[i]);
            expect_text(i * 32 + 4, 30, text->rgb[i], 16, i == 0 ? fg : 0xFFFF, 0);
        }
        assert(strcmp(ui_value_text, text->rgb[4]) == 0);
        break;
    }
    case 4: {
        const unsigned mute_color = light_state.cursor == 0 ? 0x7FFF : 0x0A94;
        const unsigned usb_color = light_state.cursor == 1 ? 0x7FFF : 0x0A94;
        const unsigned bt_color = light_state.cursor == 2 ? 0x7FFF : 0x0A94;
        expect_panel(0, 56, mute_color, ui_bmp_panel_cct);
        expect_fill(4, 56, 51, 76, mute_color);
        expect_icon(20, 59, 16, mute_color, ui_bmp_mute);
        expect_text(16, 30, mute ? "ON " : "OFF", 16, 0xFFFF, 0);
        expect_panel(56, 48, usb_color, ui_bmp_panel_gm);
        expect_fill(60, 56, 99, 76, usb_color);
        expect_icon(72, 59, 16, usb_color, ui_bmp_power);
        expect_text(68, 30, g_pd_in_mode ? "IN " : "OUT", 16, 0xFFFF, 0);
        expect_panel(104, 56, bt_color, ui_bmp_panel_bri);
        expect_fill(108, 56, 155, 76, bt_color);
        expect_icon(128, 59, 8, bt_color, ui_bmp_bt);
        expect_text(120, 30, ble_enabled ? "ON " : "OFF", 16, 0xFFFF, 0);
        assert(lcd_fb[19][5] == mute_color);
        assert(lcd_fb[19][80] == usb_color);
        assert(lcd_fb[19][150] == bt_color);
        break;
    }
    case 5: {
        expect_cct_panel();
        expect_fill(4, 23, 43, 48, 0x0A94);
        expect_fill(6, 25, 41, 46, 0);
        expect_fill(4, 27, 43, 44, 0);
        expect_fill(4, 51, 43, 79, 0x0A94);
        expect_fill(6, 56, 41, 74, 0);
        expect_fill(4, 58, 43, 72, 0);
        expect_bitmap(48, 19, 112, 32, 0x0A94, ui_bmp_set_ver);
        expect_bitmap(48, 51, 112, 21, 0x0A94, ui_bmp_set_id);
        expect_bitmap(48, 72, 112, 8, 0x0A94, ui_bmp_set_id + 24 * (112 / 8));
        expect_text(84, 28, APP_VERSION_STR, 16, 0xFFFF, 0);
        expect_text(77, 59, info_id, 12, 0xFFFF, 0);
        char expected[20];
        const uint32_t voltage_mv = (uint32_t)info_battery_mv;
        snprintf(expected, sizeof expected, "%lu.%02luV",
                 (unsigned long)(voltage_mv / 1000u),
                 (unsigned long)(voltage_mv % 1000u / 10u));
        expect_text(9, 30, expected, 12, 0xFFFF, 0);
        snprintf(expected, sizeof expected, "%2uC  ", (unsigned)g_temp_c);
        expect_text(9, 59, expected, 12, 0xFFFF, 0);
        break;
    }
    default:
        assert(0);
    }
    assert(next_call == call_count);
    // 绘制前已检查完整范围，帧缓冲的屏外区域也必须保持未写入。
    for (unsigned y = LCD_HEIGHT; y < 256; ++y)
        for (unsigned x = 0; x < 256; ++x)
            assert(lcd_fb[y][x] == 0);
}

static void check_info_page(void)
{
    static const char *const names[] = {"ST40CRGB-ABC123", "40CRGB-000000", "ST40CRGB-FFFFFF", ""};
    static const char *const ids[] = {"40CRGB-ABC123", "40CRGB-000000", "40CRGB-FFFFFF", ""};
    static const float voltages[] = {7840, 8000, 0, 7000};
    static const uint8_t temperatures[] = {25, 0, 84, 9};
    light_state = inputs[0];
    light_state.mode = LIGHT_MODE_INF;
    light_state.cursor = 0;
    g_limit_mode = g_pd_in_mode = 0;
    ble_enabled = 1;
    const light_state_t before = light_state;
    for (unsigned i = 0; i < sizeof names / sizeof names[0]; ++i) {
        strcpy(adv_name, names[i]);
        info_id = ids[i];
        info_battery_mv = voltages[i];
        g_temp_c = temperatures[i];
        call_count = 0;
        lcd_fb_clear(0);
        ui_page_draw(&light_state);
        verify_page(5, 0, 0);
        assert(memcmp(&light_state, &before, sizeof before) == 0);
        assert(g_limit_mode == 0 && g_pd_in_mode == 0 && ble_enabled == 1);
        assert(strcmp(adv_name, names[i]) == 0);
        assert(info_battery_mv == voltages[i] && g_temp_c == temperatures[i]);
    }
    strcpy(adv_name, names[0]);
    info_id = ids[0];
    info_battery_mv = voltages[0];
    g_temp_c = temperatures[0];
}

static unsigned bitmap_address(const uint8_t *bitmap)
{
    static const struct { const uint8_t *data; unsigned address, tail_offset; } originals[] = {
        {ui_bmp_panel_bri, 0x1804FF50, 7 * 59}, {ui_bmp_panel_cct, 0x18050150, 7 * 59},
        {ui_bmp_panel_gm, 0x18050350, 6 * 59}, {ui_bmp_panel_hue, 0x18050550, 7 * 59},
        {ui_bmp_panel_sat, 0x18050750, 6 * 59}, {ui_bmp_panel_speed, 0x18050950, 4 * 59},
        {ui_bmp_panel_fx, 0x18050B50, 9 * 59}, {ui_bmp_panel_r, 0x18050F50, 4 * 59},
        {ui_bmp_panel_g, 0x18051150, 4 * 59}, {ui_bmp_panel_b, 0x18051350, 4 * 59},
        {ui_bmp_panel_c, 0x18051550, 4 * 59}, {ui_bmp_panel_w, 0x18051750, 4 * 59},
        {ui_bmp_set_mute, 0x18051950, 0}, {ui_bmp_set_ver, 0x18051B50, 0},
        {ui_bmp_set_id, 0x18051D50, 14 * 24}, {ui_bmp_power, 0x1804FB50, 0},
        {ui_bmp_bt, 0x1804F750, 0}, {ui_bmp_mute, 0x18052CA8, 0},
        {ui_bmp_batt4, 0x1804F550, 0}, {ui_bmp_temp, 0x1804F950, 0},
    };
    for (unsigned i = 0; i < sizeof originals / sizeof originals[0]; ++i) {
        if (bitmap == originals[i].data)
            return originals[i].address;
        if (originals[i].tail_offset && bitmap == originals[i].data + originals[i].tail_offset)
            return originals[i].address + originals[i].tail_offset;
    }
    assert(0);
    return 0;
}

static void print_trace(void)
{
    for (size_t i = 0; i < call_count; ++i) {
        const draw_call_t *call = &calls[i];
        switch (call->kind) {
        case 'T':
            printf("T|%u|%u|%u|%u|%u|%04X|%04X|%s\n", call->x, call->y, call->w, call->h,
                   call->size, call->fg, call->bg, call->text);
            break;
        case 'B': {
            const uint8_t *bitmap = call->x == 0 && call->w == 48 && (call->h == 56 || call->h == 5) ?
                ui_bmp_panel_cct + (call->h == 5 ? 7 * 59 : 0) : call->bitmap;
            printf("B|%u|%u|%u|%u|%04X|%04X|%08X\n", call->x, call->y, call->w, call->h,
                   call->fg, call->bg, bitmap_address(bitmap));
            break;
        }
        case 'F':
            printf("F|%u|%u|%u|%u|%04X\n", call->x, call->y, call->w, call->h, call->fg);
            break;
        case 'G': printf("G|%u|%d\n", call->x, call->value); break;
        case 'N': printf("N|%u|%u|%d|%04X|%u\n", call->x, call->y, call->value, call->bg, call->size); break;
        case 'O': puts("O"); break;
        default: assert(0);
        }
    }
}

static void write_ppm(unsigned page, unsigned input, int32_t mute)
{
    static const char *const names[] = {"cct", "fx", "hsi", "rgb", "set", "inf"};
    char path[64];
    const int length = page == 4 ?
        snprintf(path, sizeof path, "build/ppm/ui_page_set_cursor%d_state%u.ppm", light_state.cursor, input) :
        snprintf(path, sizeof path, "build/ppm/ui_page_%s_%s_mute%d.ppm", names[page],
                 input == 0 ? "default" : "nondefault", (int)mute);
    assert(length > 0 && (size_t)length < sizeof path);
    FILE *file = fopen(path, "wb");
    assert(file != NULL);
    assert(fprintf(file, "P6\n%u %u\n255\n", (unsigned)LCD_WIDTH, (unsigned)LCD_HEIGHT) > 0);
    for (unsigned y = 0; y < LCD_HEIGHT; ++y) {
        for (unsigned x = 0; x < LCD_WIDTH; ++x) {
            const unsigned color = lcd_fb[y][x];
            const uint8_t rgb[] = {(uint8_t)(((color >> 11) & 31) * 255 / 31),
                                   (uint8_t)(((color >> 5) & 63) * 255 / 63),
                                   (uint8_t)((color & 31) * 255 / 31)};
            assert(fwrite(rgb, 1, sizeof rgb, file) == sizeof rgb);
        }
    }
    assert(fclose(file) == 0);
}

static void check_set_pages(void)
{
    for (unsigned cursor = 0; cursor < 3; ++cursor) {
        for (unsigned state = 0; state < 8; ++state) {
            light_state = inputs[0];
            light_state.mode = LIGHT_MODE_SET;
            light_state.cursor = (int16_t)cursor;
            const light_state_t before = light_state;
            g_limit_mode = state & 1u;
            g_pd_in_mode = (state >> 1) & 1u;
            ble_enabled = (state >> 2) & 1u;
            lcd_fb_clear(0);
            call_count = 0;
            ui_page_draw(&light_state);
            assert(memcmp(&light_state, &before, sizeof before) == 0);
            assert(g_limit_mode == (int32_t)(state & 1u));
            assert(g_pd_in_mode == (int32_t)((state >> 1) & 1u));
            assert(ble_enabled == ((state >> 2) & 1u));
            verify_page(4, 0, state & 1u);
            if (!trace)
                write_ppm(4, state, state & 1u);
        }
    }
}

static void check_pages(void)
{
    const int32_t mutes[] = {0, 1, 2, -1};
    for (unsigned input = 0; input < sizeof inputs / sizeof inputs[0]; ++input) {
        for (unsigned m = 0; m < sizeof mutes / sizeof mutes[0]; ++m) {
            for (unsigned page = 0; page < 6; ++page) {
                light_state = inputs[input];
                // 输入对象的其余字段故意不同：分派只读它的 mode，页面仍读全局参数。
                light_state_t selected;
                memset(&selected, 0xA5, sizeof selected);
                selected.mode = (int16_t)(0x81 + page);
                light_state.mode = 0x86;
                g_limit_mode = mutes[m];
                memcpy(ble_bdaddr, addresses[input], sizeof ble_bdaddr);
                strcpy(ui_value_text, "unchanged");
                call_count = 0;
                lcd_fb_clear(0);
                ui_page_draw(&selected);
                verify_page(page, input, mutes[m]);
                if (trace) {
                    printf("CASE|%u|%d|%u\n", input, (int)mutes[m], page);
                    print_trace();
                } else if (input < 2 && m < 2) {
                    write_ppm(page, input, mutes[m]);
                }
            }
        }
    }
}

static void check_dispatch(void)
{
    light_state = inputs[0];
    g_limit_mode = 0;
    // 0x1803F096 ldrh + 完整 r3 比较：穷举所有 uint16_t mode，包括相同低 8 位的别名。
    for (int32_t power = 0; power <= 2; ++power) {
        light_state.power_on = power;
        for (uint32_t mode = 0; mode <= UINT16_MAX; ++mode) {
            light_state_t selected = inputs[1];
            selected.mode = (int16_t)mode;
            call_count = 0;
            light_state.cursor = 0;
            ui_page_draw(&selected);
            if (power == 1 && mode >= 0x81 && mode <= 0x86) {
                assert(call_count != 0 && calls[0].kind == 'T');
                assert(strcmp(calls[0].text, titles[mode - 0x81]) == 0);
                assert(call_count == (mode == 0x81 ? 15u : mode == 0x82 ? 14u :
                                      mode == 0x83 ? 13u : mode == 0x84 ? 21u : 16u));
            } else {
                assert(call_count == 0);
            }
        }
    }
    // 原版先判断全局开机标志，关机时不解引用传入对象。
    light_state.power_on = 0;
    ui_page_draw(NULL);
    light_state.power_on = 2;
    ui_page_draw(NULL);
    assert(call_count == 0);
}

int main(int argc, char **argv)
{
    trace = argc == 2 && strcmp(argv[1], "--trace") == 0;
    if (!trace) {
        const int build_created = mkdir("build", 0777);
        assert(build_created == 0 || errno == EEXIST);
        const int ppm_created = mkdir("build/ppm", 0777);
        assert(ppm_created == 0 || errno == EEXIST);
    }
    for (unsigned i = 0; i < sizeof ui_value_text; ++i)
        assert(ui_value_text[i] == 0);
    check_pages();
    check_set_pages();
    check_info_page();
    check_dispatch();
    if (!trace)
        puts("ui_render_check: 96 page cases, 24 SET states, 4 INF names, 196608 dispatch cases, 44 build/ppm/ui_page_*.ppm; OK");
    return 0;
}
