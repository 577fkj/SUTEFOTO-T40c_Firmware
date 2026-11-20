// 主机自检：light_param 的默认值、读写、增减函数与原固件逐项相同。
// 期望值在 light_orig_vectors.inc，是在仿真器里执行原固件函数得到的；各张表的取值方法见 light_orig_vectors.h。
#undef NDEBUG       // 全靠 assert 判定，不能被 Release 配置编译掉
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "app/light/light_param.c"
#include "light_orig_vectors.h"

int main(void)
{
    uint8_t *raw = (uint8_t *)&light_state;
    int bad = 0;

    assert(sizeof orig_param_default == sizeof light_state && sizeof orig_param_set == sizeof light_state);
    assert(ORIG_COUNT(orig_param_get) != 0 && ORIG_COUNT(orig_incdec) != 0);

    // 默认值：只写灯光参数和光标，其余字节保持 0xEE
    memset(&light_state, 0xEE, sizeof light_state);
    light_param_default();
    assert(memcmp(&light_state, orig_param_default, sizeof light_state) == 0);

    // 读：60 个字节各不相同，取错字段、宽度或符号都会露出来
    for (int i = 0; i < (int)sizeof light_state; i++)
        raw[i] = (uint8_t)(0x80 + i);
    for (int k = 0; k < ORIG_COUNT(orig_param_get); k++) {
        const orig_param_get_row_t *r = &orig_param_get[k];
        int v = light_param_get(r->id);
        if (v != r->value) {
            printf("orig_param_get[%d]：id %d 读到 %d，原固件 %d\n", k, r->id, v, r->value);
            bad++;
        }
    }
    // get_power_on 0x18043A24 取 light_state.power_on（+0x28 的 32 位字）；同样的填充下原固件返回 0xABAAA9A8
    assert((uint32_t)get_power_on() == 0xABAAA9A8u);

    light_param_set(LIGHT_P_CCT, -1); assert(light_state.cct == 2800);
    light_param_set(LIGHT_P_CCT, 65535); assert(light_state.cct == 10000);
    light_param_set(LIGHT_P_HUE, 500); assert(light_state.hue == 359);
    light_param_set(LIGHT_P_GM, -100); assert(light_state.gm == -10);

    for (int min = -10; min <= 1; ++min) {
        for (int max = 10; max <= 359; max += 349) {
            for (int start = min; start <= max; ++start) {
                for (int step = 1; step <= 10; ++step) {
                    int16_t value = (int16_t)start;
                    light_state.mode = LIGHT_MODE_HSI;
                    param_inc_wrap(&value, max, min, 1, step);
                    assert(value >= min && value <= max);
                    param_dec_wrap(&value, max, min, 1, step);
                    assert(value == start);
                    param_inc_limited(&value, max, min, 0, step);
                    assert(value == (start + step > max ? max : start + step));
                }
            }
        }
    }
    assert(bad == 0);
    puts("light_param_check: defaults, storage layout, bounded increments and wrap passed");
    return 0;
}
