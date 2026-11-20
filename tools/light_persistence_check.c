#include <assert.h>
#include <stdio.h>
#include "app/light/light_param.c"
#include "app/light/light_persistence.c"
static light_state_t flash;
static unsigned writes, flushes, read_error, write_error, short_record;
uint8_t bsp_nv_read(uint16_t key, uint8_t *data, uint16_t *len)
{ assert(key == 0x3fa); if (read_error) return 1; memcpy(data, &flash, sizeof flash); *len = short_record ? 10 : sizeof flash; return 0; }
uint8_t bsp_nv_write(uint16_t key, uint8_t *data, uint16_t len)
{ assert(key == 0x3fa && len == sizeof flash); ++writes; if (!write_error) memcpy(&flash, data, len); return (uint8_t)write_error; }
void bsp_nv_write_through(void) { ++flushes; }
int main(void)
{
    assert(light_param_save() != 0 && !writes);
    light_param_default(); flash = light_state; flash.brightness = 73; flash.power_on = 1;
    flash.set_state_a = 3; flash.set_state_b = 2;
    light_state.power_on = 0; assert(light_param_load() == 0 && light_state.brightness == 73 && light_state.power_on == 0);
    assert(sizeof light_state == 60 && !light_state.set_state_a && !light_state.set_state_b);
    for (int i = 0; i < 1000; ++i) { light_state.cursor = (int16_t)(i % 3); light_state.batt_estimate = .7f; assert(!light_param_save()); }
    assert(writes == 0);
    light_state.brightness = 74; assert(!light_param_save() && writes == 1 && flushes == 1);
    light_state.brightness = 75; write_error = 1; assert(light_param_save() && flushes == 1);
    write_error = 0; assert(!light_param_save() && flash.brightness == 75);
    short_record = 1; assert(!light_param_load() && light_state.brightness == LIGHT_BRI_DEFAULT);
    puts("light_persistence_check: no pre-load write, deduplication, retries and short record rejection passed");
}
