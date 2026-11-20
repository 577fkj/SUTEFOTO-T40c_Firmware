// 电量曲线、两套估计器与电量阈值的回归测试。
#include <assert.h>
#include <stdio.h>
#include "app/power/battery.c"
#include "app/light/light_tables.c"
#include "app/power/battery_estimate.c"

static void reset_estimator(void)
{
    battery_estimator = (battery_estimator_t){
        .charging_percent = -1.0f, .previous_direction = -1, .last_saved_percent = -1,
    };
}

static void check_samples_and_curves(void)
{
    // 0x1804B278/0x18043AF8：七次采样取上中值，直接复用采样实现。
    const float volts[] = {7600, 6300, 8000, 5001, 7400, 6900, 8599};
    const float currents[] = {1600, 1100, 1300, 1000, 1500, 1200, 1400};
    for (unsigned i = 0; i < 7; ++i)
        battery_sample_push(volts[i], currents[i]);
    assert(battery_samples.count == 7 && battery_samples.write_index == 0);
    assert(battery_voltage_get() == 7400 && battery_current_get() == 1300);
    assert(memcmp(battery_samples.voltage_mv, volts, sizeof(volts)) == 0);

    // P4表分别来自0x18053080、0x18052F64、0x18053050；所有节点均照原表。
    for (unsigned i = 0; i < BATT_DIS_POINTS; ++i)
        assert(battery_curve_discharge(batt_dis_volt[i]) == batt_dis_pct[i]);
    for (unsigned i = 0; i < BATT_CHG_POINTS; ++i)
        assert(battery_curve_charge(batt_chg_volt[i], 12000) == batt_chg_pct[i]);
    for (unsigned i = 0; i < BATT_CHG_LOWBUS_POINTS; ++i)
        assert(battery_curve_charge(batt_chg_lowbus_volt[i], 5000) == batt_chg_lowbus_pct[i]);

    // 0x180449F4/0x18044A70：原固件r0位型，覆盖插值、端点和端点外封顶。
    const struct { float v; uint32_t dis, low, normal; } curves[] = {
        {5.9f,    0x00000000, 0x00000000, 0x00000000},
        {6.6f,    0x413D8C27, 0x00000000, 0x00000000},
        {6.9f,    0x419B1492, 0x40C00008, 0x00000000},
        {7.1f,    0x420D8862, 0x41200000, 0x40000000},
        {7.3f,    0x42576336, 0x41B40006, 0x40A00006},
        {7.85f,   0x42B8FFFE, 0x425C0000, 0x4233FFFA},
        {8.31f,   0x42C80000, 0x42BF999C, 0x42B90010},
        {8.35f,   0x42C80000, 0x42C60000, 0x42C60000},
        {8.3501f, 0x42C80000, 0x42C80000, 0x42C80000},
        {8.6f,    0x42C80000, 0x42C80000, 0x42C80000},
    };
    for (unsigned i = 0; i < sizeof(curves) / sizeof(curves[0]); ++i) {
        assert(battery_float_bits(battery_curve_discharge(curves[i].v)) == curves[i].dis);
        assert(battery_float_bits(battery_curve_charge(curves[i].v, 5000)) == curves[i].low);
        assert(battery_float_bits(battery_curve_charge(curves[i].v, 12000)) == curves[i].normal);
    }
    const int buses[] = {-1, 0, 4500, 4501, 5999, 6000, 65535};
    const float expected[] = {2, 2, 2, 10, 10, 2, 2};
    for (unsigned i = 0; i < sizeof(buses) / sizeof(buses[0]); ++i)
        assert(battery_curve_charge(7.1f, buses[i]) == expected[i]);
}

static void check_estimators(void)
{
    // 0x180351A4→0x18035204：两套滤波乘法把±0电压变为+0，不影响累计百分比负零。
    const float zeros[] = {0.0f, -0.0f};
    for (unsigned old = 0; old < 2; ++old) {
        for (unsigned input = 0; input < 2; ++input) {
            reset_estimator();
            battery_estimator.on_voltage_v = zeros[old];
            battery_estimator.charging_voltage_v = zeros[old];
            battery_estimator.charging_percent = 50.0f;
            assert(battery_percent_estimate(zeros[input], 0, 0) == 0.0f);
            assert(battery_float_bits(battery_estimator.on_voltage_v) == UINT32_C(0));
            assert(battery_percent_estimate_chg(zeros[input], 0.0f, 0, 12000) == 49.0f);
            assert(battery_float_bits(battery_estimator.charging_voltage_v) == UINT32_C(0));
        }
    }

    // 0x18042CA4连续调用；读原0x13E4/0x13E8。充电曲线第二参数确为亮度。
    const struct { float v; uint8_t charging; int brightness; uint32_t filtered, percent; } on[] = {
        {7.2f, 0,  50, 0x40E66665, 0x4269D65F},
        {7.8f, 0,  50, 0x40E851EA, 0x427FFE0B},
        {7.5f, 1,  50, 0x40E91685, 0x40C665E4},
        {7.5f, 1,   0, 0x40E9C777, 0x40A23D50},
        {7.5f, 1, 100, 0x40EA66B8, 0x415E0BE7},
        {7.5f, 0,   0, 0x40EAF60C, 0x429B76E9},
        {7.5f, 0, 100, 0x40EB770A, 0x426CE4B3},
    };
    reset_estimator();
    for (unsigned i = 0; i < sizeof(on) / sizeof(on[0]); ++i) {
        assert(battery_float_bits(battery_percent_estimate(on[i].v, on[i].charging,
                                                          on[i].brightness)) == on[i].percent);
        assert(battery_float_bits(battery_estimator.on_voltage_v) == on[i].filtered);
        assert(battery_float_bits(battery_estimator.on_percent) == on[i].percent);
    }

    // 0x18042AEC：关闭加载/保存路径，写初态后调用并读0x13C4/0x13C8/0x13DC。
    const struct {
        float old_v, old_pct; int32_t previous, hold;
        float v, current; uint8_t charging;
        uint32_t filtered, percent; int32_t next_hold;
    } off[] = {
        {7.2f, 50,   0, 0, 7.2f, 0, 0, 0x40E66666, 0x42440000, 0}, // 放电每轮-1
        {7.2f, 40,   0, 0, 8.6f, 0, 0, 0x40E8A3D6, 0x42200000, 0}, // 放电不升
        {7.0f, 40,   1, 0, 7.0f, 0, 1, 0x40E00000, 0x42200000, 0}, // 充电不降
        {8.6f, 40,   1, 0, 8.6f, 0, 1, 0x4109999A, 0x42240000, 0}, // 充电每轮+1
        {7.5f,  7,   1, 0, 7.5f, 2, 1, 0x40F00000, 0x40F66662, 0}, // 充电减I*0.043
        {7.5f, 76,   0, 0, 7.5f, 2, 0, 0x40F00000, 0x42963FC3, 0}, // 放电加I*0.043
        {7.5f, 50,   0, 0, 7.5f, 0, 1, 0x40F00000, 0x42480000, 1}, // 切向等待
        {7.5f, 50,   1, 1, 7.5f, 0, 1, 0x40F00000, 0x42480000, 1}, // 后续轮仍等待
        {7.9f, 50,   1, 1, 7.9f, 0, 1, 0x40FCCCCD, 0x42480000, 0}, // 曲线追上，解除
        {7.9f, 49.5f,0, 0, 7.9f, 0, 1, 0x40FCCCCD, 0x42480000, 0}, // 差+0.5可通过
        {7.9f, 50.5f,0, 0, 7.9f, 0, 1, 0x40FCCCCD, 0x42480000, 0}, // 切向轮允许下降
        {7.9f, 50.5001f,0,0,7.9f,0,1, 0x40FCCCCD, 0x424A001A, 1}, // 差稍大于0.5等待
        {8.6f, 99,   1, 0, 8.6f, 0, 1, 0x4109999A, 0x42C60000, 0}, // 达100改99
        {5.9f,  0.5f,0, 0, 5.9f, 0, 0, 0x40BCCCCD, 0x00000000, 0}, // 负值封0
        {7.5f, -0.0f,1, 1, 7.5f, 0, 1, 0x40F00000, 0x80000000, 1}, // 原soft-float保留负零
    };
    for (unsigned i = 0; i < sizeof(off) / sizeof(off[0]); ++i) {
        reset_estimator();
        battery_estimator.charging_voltage_v = off[i].old_v;
        battery_estimator.charging_percent = off[i].old_pct;
        battery_estimator.previous_direction = off[i].previous;
        battery_estimator.hold_after_change = off[i].hold;
        assert(battery_float_bits(battery_percent_estimate_chg(off[i].v, off[i].current,
                                                              off[i].charging, 12000)) == off[i].percent);
        assert(battery_float_bits(battery_estimator.charging_voltage_v) == off[i].filtered);
        assert(battery_estimator.previous_direction == off[i].charging);
        assert(battery_estimator.hold_after_change == off[i].next_hold);
        assert(battery_estimator.last_saved_percent == -1); // 本单元无持久化动作
    }
    // 从原始0V滤波初值开始的连续0.05/0.95滤波。
    reset_estimator();
    battery_estimator.charging_percent = 50;
    const float inputs[] = {7.2f, 7.8f, 7.5f};
    const uint32_t filtered[] = {0x40E66666, 0x40E75C28, 0x40E7CABF};
    for (unsigned i = 0; i < 3; ++i) {
        assert(battery_percent_estimate_chg(inputs[i], i == 2 ? 2.0f : 1.0f, 0, 12000) == 49);
        assert(battery_float_bits(battery_estimator.charging_voltage_v) == filtered[i]);
    }
    // 原加载纠偏条件严格>80；负数和>100先替换为未补偿曲线值。
    const float saved[] = {-1, 100.1f, 80, 80.5f};
    const float seeded[] = {0, 0, 80, 0};
    for (unsigned i = 0; i < 4; ++i) {
        reset_estimator();
        assert(battery_charge_seed(6.0f, 12000, saved[i]) == (i == 3));
        assert(battery_estimator.charging_percent == seeded[i]);
        assert(battery_estimator.charge_loaded == 1);
    }
}

static void check_bars_and_windows(void)
{
    // 0x1804356C/0x18043654：seconds=1，初始stable_bars=2；边界期望直接按asm推得。
    const struct { int v; uint8_t charging; int32_t old_h, h, stable; int display; } bars[] = {
        {5000,1,0,0,2,2}, {5001,1,0,0,2,1}, {8598,1,0,3,3,4},
        {8599,1,0,3,3,4}, {8600,1,0,0,2,2},
        {7050,1,0,0,2,1}, {7051,1,0,1,1,2}, {7400,1,0,1,1,2},
        {7401,1,0,2,2,3}, {8170,1,0,2,2,3}, {8171,1,0,3,3,4},
        {5001,1,3,3,2,4}, {7051,1,2,2,2,3},
        {7049,1,-1,0,0,1}, {7050,1,-1,-1,2,0},
        {6299,0,3,0,2,0}, {6300,0,3,1,2,1}, {6300,0,0,0,2,0},
        {6899,0,3,1,2,1}, {6900,0,3,1,2,1}, {6901,0,3,2,2,2},
        {7400,0,3,2,2,2}, {7401,0,3,3,2,3}, {8599,0,3,3,2,3},
        {8600,0,3,2,2,2}, {8599,0,2,2,2,2}, {8599,0,1,1,2,1},
        {7401,0,0,3,2,3}, {7000,0,-1,2,2,2},
    };
    for (unsigned i = 0; i < sizeof(bars) / sizeof(bars[0]); ++i) {
        battery_bars = (battery_bars_t){.stable_bars = 2, .hysteresis = bars[i].old_h};
        assert(battery_bars_update(bars[i].v, bars[i].charging, 1) == bars[i].display);
        assert(battery_bars.hysteresis == bars[i].h && battery_bars.stable_bars == bars[i].stable);
    }
    battery_bars = (battery_bars_t){.stable_bars = 2, .hysteresis = 2};
    const int blink[] = {2, 3, 4, 2, 3, 4};
    for (uint32_t s = 0; s < 6; ++s)
        assert(battery_bars_update(8000, 1, s) == blink[s]);
    assert(battery_bars_update(7000, 0, 0) == 1);
    assert(battery_bars_update(7000, 0, 1) == 2);
    assert(battery_bars_update(5001, 0, 0) == 0);

    // 0x18053120：四个半开窗口，7400直接进入第四窗。
    const struct { int v, window; } windows[] = {
        {5001,-1}, {5899,-1}, {5900,0}, {6399,0}, {6400,-1},
        {6499,-1}, {6500,1}, {6899,1}, {6900,-1},
        {6999,-1}, {7000,2}, {7399,2}, {7400,3}, {7699,3}, {7700,-1}, {8599,-1},
    };
    for (unsigned i = 0; i < sizeof(windows) / sizeof(windows[0]); ++i)
        assert(battery_save_window(windows[i].v) == windows[i].window);
}

static void check_full_and_complete(void)
{
    // 0x1804350C–0x1804354C：8301–8599，P<=brightness*0.4*0.94+3（double）。
    const int volts[] = {5001, 8300, 8301, 8598, 8599, 8600};
    for (unsigned i = 0; i < 6; ++i)
        assert(battery_is_full(volts[i], 3.0f, 0) == (i >= 2 && i <= 4));
    assert(!battery_is_full(8500, nextafterf(3.0f, INFINITY), 0));
    assert(battery_is_full(8500, 21.8f, 50));
    assert(!battery_is_full(8500, nextafterf(21.8f, INFINITY), 50));
    assert(battery_is_full(8500, 40.6f, 100));
    assert(!battery_is_full(8500, nextafterf(40.6f, INFINITY), 100));

    // 0x1804372E/0x180437E8：11W/8370mV/98%、6W/8200mV/85%全是严格比较。
    const struct { int v; float p, pct; uint8_t result; } complete[] = {
        {8371,10,99,1}, {8371,11,99,0}, {8370,10,99,0}, {8371,10,98,0},
        {8201, 5,86,1}, {8201, 6,86,0}, {8200, 5,86,0}, {8201, 5,85,0},
        {8300,6.5f,95,0},
    };
    for (unsigned i = 0; i < sizeof(complete) / sizeof(complete[0]); ++i) {
        uint8_t counter = 0, done = 0;
        assert(battery_charge_complete_step(complete[i].v, complete[i].p, complete[i].pct,
                                             &counter, &done) == complete[i].result);
        assert(counter == complete[i].result && done == 0);
    }
    for (unsigned group = 0; group < 2; ++group) {
        uint8_t counter = 0, done = 0;
        for (unsigned round = 1; round <= 11; ++round) {
            uint8_t result = battery_charge_complete_step(group ? 8201 : 8371, group ? 5 : 10,
                                                          group ? 86 : 99, &counter, &done);
            assert(counter == round && done == (round > 10));
            assert(result == (round > 10 ? BATTERY_CHARGE_COMPLETE : BATTERY_CHARGE_WAITING));
        }
        assert(battery_charge_complete_step(8200, 6, 85, &counter, &done) == BATTERY_CHARGE_REJECTED);
        assert(counter == 0 && done == 1); // 条件失败不清done
    }
    uint8_t counter = UINT8_MAX, done = 0;
    assert(battery_charge_complete_step(8371, 10, 99, &counter, &done) == BATTERY_CHARGE_WAITING);
    assert(counter == 0 && done == 0); // 原uxtb环绕
    for (unsigned round = 1; round <= 6; ++round) {
        counter = (uint8_t)(counter + 1u); // 0x18043424：外部供电去抖先增同一只计数
        uint8_t result = battery_charge_complete_step(8371, 10, 99, &counter, &done);
        assert(counter == 2 * round && done == (round == 6));
        assert(result == (round == 6 ? BATTERY_CHARGE_COMPLETE : BATTERY_CHARGE_WAITING));
    }
}

static void check_low_voltage(void)
{
    // ui_refresh 0x1803DEB0–0x1803DEE2：合格帧5001–5799连续第11轮关机。
    const uint16_t inside[] = {5001, 5799};
    for (unsigned i = 0; i < 2; ++i) {
        int32_t counter = 0;
        for (int32_t round = 1; round <= 11; ++round) {
            assert(battery_low_voltage_step(0xA5, (uint8_t)(round % 3), inside[i], &counter) == (round > 10));
            assert(counter == round);
        }
        assert(!battery_low_voltage_step(0xFF, 0, 5800, &counter) && counter == 11);
        assert(!battery_low_voltage_step(0xA5, 3, 5800, &counter) && counter == 11);
        assert(!battery_low_voltage_step(0xA5, 0, 5800, &counter) && counter == 0);
        counter = 10;
        assert(!battery_low_voltage_step(0xA5, 2, 5000, &counter) && counter == 0);
    }
    int32_t counter = INT32_MAX;
    assert(!battery_low_voltage_step(0xA5, 0, 5001, &counter) && counter == INT32_MIN);
}

int main(void)
{
    assert(battery_estimator.charging_voltage_v == 0 && battery_estimator.charging_percent == -1);
    assert(battery_estimator.charge_loaded == 0 && battery_estimator.previous_direction == -1);
    assert(battery_estimator.hold_after_change == 0 && battery_estimator.last_saved_percent == -1);
    assert(battery_estimator.on_voltage_v == 0 && battery_estimator.on_percent == 0);
    assert(battery_bars.stable_bars == 4 && battery_bars.hysteresis == 0 && battery_low_count == 0);
    check_samples_and_curves();
    check_estimators();
    check_bars_and_windows();
    check_full_and_complete();
    check_low_voltage();
    puts("battery_check: median, curves, filters, direction, bars, full, windows, counters, low voltage OK");
    return 0;
}
