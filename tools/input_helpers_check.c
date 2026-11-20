// 四个输入事件谓词的自检；tools/*_check.c 自动接入 scons host-test。
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "app/input_helpers.c"


static void expect_event(int32_t (*predicate)(int32_t, const app_event_t),
                         int32_t id, const app_event_t item, int32_t expected)
{
    app_event_t before;
    memcpy(before, item, sizeof before);
    assert(predicate(id, item) == expected);
    assert(memcmp(item, before, sizeof before) == 0);
}

int main(void)
{
    // 原固件 0x180451C0/0x180451DA/0x180451F4/0x1804520E：
    // LDRB type==2、LDRB id 与完整 r0 比较、code==5/2/6/1；返回精确的 0/1。
    static const struct {
        int32_t (*predicate)(int32_t, const app_event_t);
        uint8_t code;
    } predicates[] = {
        { evt_is_encoder_inc, 5 }, { evt_is_key_long, 2 },
        { evt_is_encoder_dec, 6 }, { evt_is_key_click, 1 }
    };
    for (size_t i = 0; i < sizeof predicates / sizeof predicates[0]; ++i) {
        app_event_t item;
        memset(item, 0xA5, sizeof item);
        item[1] = 8;
        item[2] = predicates[i].code;
        for (unsigned type = 0; type < 256; ++type) {
            item[0] = (uint8_t)type;
            expect_event(predicates[i].predicate, 8, item, type == 2);
        }
        item[0] = 2;
        for (unsigned code = 0; code < 256; ++code) {
            item[2] = (uint8_t)code;
            expect_event(predicates[i].predicate, 8, item, code == predicates[i].code);
        }
        item[2] = predicates[i].code;
        for (int32_t id = 0; id < 256; ++id) {
            item[1] = (uint8_t)id;
            expect_event(predicates[i].predicate, id, item, 1);
            expect_event(predicates[i].predicate, (id + 1) & 255, item, 0);
            expect_event(predicates[i].predicate, id + 256, item, 0);
            expect_event(predicates[i].predicate, -1, item, 0);
            expect_event(predicates[i].predicate, INT32_MIN, item, 0);
            expect_event(predicates[i].predicate, INT32_MAX, item, 0);
        }
    }

    puts("input_helpers_check: 8192 predicate cases passed");
    return 0;
}
