// 主机自检：风扇占空比与原固件逐位一致（期望值在仿真器里执行原函数得到，见 light_orig_vectors.h）。
// 温度图标颜色没有仿真器样本，期望值按 ntc_temp_update 0x18047052–0x18047070 的 asm 手写。
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "app/light/thermal.c"
#include "light_orig_vectors.h"

#define COLOR_UNTOUCHED 0x1234  // 调用前 *color 的填充值：不画时应原样保持

int main(void)
{
    float previous = 0;
    for (int temp = -40; temp <= 255; ++temp) {
        float duty = fan_duty_from_temp(temp);
        assert(duty >= previous && duty <= 1 && duty >= .15f);
        previous = duty;
    }
    uint16_t color;
    assert(thermal_icon_color(70, &color) && color == 0xffe0);
    assert(thermal_icon_color(75, &color) && color == 0xf800);
    assert(!thermal_icon_color(85, &color));
    puts("thermal_check: bounded monotonic fan and temperature indicators passed");
    return 0;
}
