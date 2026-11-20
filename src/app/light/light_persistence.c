// 参数记录保持原 60 字节布局；仅持久内容变化时写入。
#include "app/light/light_param.h"
#include "bsp/bsp_nv.h"
#include <string.h>
#include <math.h>

static light_state_t saved_state;
static int saved_valid, params_loaded;

static light_state_t persistent_state(void)
{
    light_state_t state = light_state;
    state.power_on = state.cursor = state.batt_bars = state.batt_percent = 0;
    state.set_state_a = state.set_state_b = 0;
    memset(state.rsv_1e, 0, sizeof state.rsv_1e);
    memset(state.rsv_38, 0, sizeof state.rsv_38);
    if (!isfinite(state.batt_estimate) || state.batt_estimate < 0) state.batt_estimate = 0;
    if (state.batt_estimate > 100) state.batt_estimate = 100;
    state.batt_estimate = (float)(int)state.batt_estimate;
    return state;
}

int light_param_save(void)
{
    if (!params_loaded) return 1; // 未读入用户参数时不能覆盖记录。
    light_state_t state = persistent_state();
    if (saved_valid && !memcmp(&saved_state, &state, sizeof state)) return 0;
    uint8_t status = bsp_nv_write(0x3FA, (uint8_t *)&state, sizeof state);
    if (status == 0) {
        bsp_nv_write_through();
        saved_state = state;
        saved_valid = 1;
    }
    return status;
}

int light_param_load(void)
{
    light_state_t stored;
    int power_on = light_state.power_on;
    for (int attempt = 0; attempt < 10; ++attempt) {
        uint16_t length = sizeof stored;
        if (bsp_nv_read(0x3FA, (uint8_t *)&stored, &length) == 0 && length == sizeof stored) {
            light_state = stored;
            for (int id = LIGHT_P_MODE; id <= LIGHT_P_BATT_PCT; ++id)
                light_param_set(id, light_param_get(id));
            light_state.power_on = power_on;
            light_state.set_state_a = light_state.set_state_b = 0;
            saved_state = persistent_state();
            saved_valid = params_loaded = 1;
            return 0;
        }
    }
    light_param_default();
    params_loaded = 1;
    return light_param_save();
}
