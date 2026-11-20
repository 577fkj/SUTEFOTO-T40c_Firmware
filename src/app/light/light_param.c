// 灯光参数：按参数号读写、默认值、编码器用的增减函数（纯逻辑，不含 flash 读写）。
#include "app/light/light_param.h"
#include <stdbool.h>
#include "config/app_config.h"

light_state_t light_state;      // 原固件 0x97E0，上电全 0

// 0x18043308
int light_param_get(int id)
{
    switch (id) {
    case LIGHT_P_MODE:      return (uint16_t)light_state.mode;
    case LIGHT_P_CURSOR:    return light_state.cursor;
    case LIGHT_P_BRI:       return (uint16_t)light_state.brightness;
    case LIGHT_P_BATT_BARS: return light_state.batt_bars;
    case LIGHT_P_GM:        return light_state.gm;
    case LIGHT_P_CCT:       return (uint16_t)light_state.cct;
    case LIGHT_P_HUE:       return (uint16_t)light_state.hue;
    case LIGHT_P_SAT:       return (uint16_t)light_state.sat;
    case LIGHT_P_FX_INDEX:  return (uint16_t)light_state.fx_index;
    case LIGHT_P_FX_SPEED:  return (uint16_t)light_state.fx_speed;
    case LIGHT_P_R:         return (uint16_t)light_state.r;
    case LIGHT_P_G:         return (uint16_t)light_state.g;
    case LIGHT_P_B:         return (uint16_t)light_state.b;
    case LIGHT_P_W:         return (uint16_t)light_state.w;
    case LIGHT_P_C:         return (uint16_t)light_state.c;
    case LIGHT_P_BATT_PCT:  return light_state.batt_percent;
    default:                return id - 2;
    }
}

// 0x18048CE0
void light_param_set(int id, int value)
{
    int min = 0, max = 0;
    switch (id) {
    case LIGHT_P_MODE: min = LIGHT_MODE_CCT; max = LIGHT_MODE_INF; break;
    case LIGHT_P_CURSOR: max = 4; break;
    case LIGHT_P_CCT: min = LIGHT_CCT_MIN; max = LIGHT_CCT_MAX; break;
    case LIGHT_P_GM: min = LIGHT_GM_MIN; max = LIGHT_GM_MAX; break;
    case LIGHT_P_HUE: max = LIGHT_HUE_MAX; break;
    case LIGHT_P_FX_INDEX: max = LIGHT_FX_INDEX_MAX; break;
    case LIGHT_P_FX_SPEED: min = LIGHT_FX_SPEED_MIN; max = LIGHT_FX_SPEED_MAX; break;
    case LIGHT_P_BATT_BARS: max = 4; break;
    case LIGHT_P_BRI: case LIGHT_P_SAT: case LIGHT_P_R: case LIGHT_P_G:
    case LIGHT_P_B: case LIGHT_P_W: case LIGHT_P_C: case LIGHT_P_BATT_PCT: max = 100; break;
    default: return;
    }
    value = value < min ? min : value > max ? max : value;
    int16_t v = (int16_t)value;
    switch (id) {
    case LIGHT_P_MODE:      light_state.mode = v; break;
    case LIGHT_P_CURSOR:    light_state.cursor = v; break;
    case LIGHT_P_BRI:       light_state.brightness = v; break;
    case LIGHT_P_BATT_BARS: light_state.batt_bars = v; break;
    case LIGHT_P_GM:        light_state.gm = v; break;
    case LIGHT_P_CCT:       light_state.cct = v; break;
    case LIGHT_P_HUE:       light_state.hue = v; break;
    case LIGHT_P_SAT:       light_state.sat = v; break;
    case LIGHT_P_FX_INDEX:  light_state.fx_index = v; break;
    case LIGHT_P_FX_SPEED:  light_state.fx_speed = v; break;
    case LIGHT_P_R:         light_state.r = v; break;
    case LIGHT_P_G:         light_state.g = v; break;
    case LIGHT_P_B:         light_state.b = v; break;
    case LIGHT_P_W:         light_state.w = v; break;
    case LIGHT_P_C:         light_state.c = v; break;
    case LIGHT_P_BATT_PCT:  light_state.batt_percent = value; break;
    default:                break;
    }
}

// 0x180452AC
void light_param_default(void)
{
    light_state.cct = LIGHT_CCT_DEFAULT;
    light_state.gm = 0;
    light_state.hue = LIGHT_HUE_DEFAULT;
    light_state.sat = LIGHT_SAT_DEFAULT;
    light_state.mode = LIGHT_MODE_CCT;
    light_state.brightness = LIGHT_BRI_DEFAULT;
    light_state.b = 0;
    light_state.g = 0;
    light_state.r = 0;
    light_state.c = 0;
    light_state.w = 0;
    light_state.fx_index = 0;
    light_state.fx_speed = LIGHT_FX_SPEED_DEFAULT;
    light_state.cursor = 0;
}

// 0x18043A24
int get_power_on(void)
{
    return light_state.power_on;
}

// CCT 模式下上限 ≥ 2800，即调的是色温：一格是 100 K。
static bool adjusting_cct(int max)
{
    return light_param_get(LIGHT_P_MODE) == LIGHT_MODE_CCT && max >= LIGHT_CCT_MIN;
}

static void param_step(int16_t *p, int max, int min, int wrap, int step, int unit)
{
    if (!p || max < min) return;
    int value = *p + step;
    if (wrap) {
        int span = max - min + unit;
        value = min + ((value - min) % span + span) % span;
    }
    *p = (int16_t)(value < min ? min : value > max ? max : value);
}

void param_inc(int16_t *p, int max, int min, int wrap)
{ param_step(p, max, min, wrap, 1, 1); }
void param_inc_signed(int16_t *p, int max, int min, int wrap)
{ int unit = adjusting_cct(max) ? LIGHT_CCT_STEP : 1; param_step(p, max, min, wrap, unit, unit); }
void param_inc_limited(int16_t *p, int max, int min, int wrap, int step)
{ param_step(p, max, min, wrap, step, 1); }
void param_inc_wrap(int16_t *p, int max, int min, int wrap, int step)
{ int unit = adjusting_cct(max) ? LIGHT_CCT_STEP : 1; param_step(p, max, min, wrap, step * unit, unit); }
void param_dec(int16_t *p, int max, int min, int wrap)
{ param_step(p, max, min, wrap, -1, 1); }
void param_dec_limited(int16_t *p, int max, int min, int wrap, int step)
{ param_step(p, max, min, wrap, -step, 1); }
void param_dec_wrap(int16_t *p, int max, int min, int wrap, int step)
{ int unit = adjusting_cct(max) ? LIGHT_CCT_STEP : 1; param_step(p, max, min, wrap, -step * unit, unit); }
