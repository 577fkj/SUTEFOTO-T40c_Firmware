// 事件前三字节匹配。
#include "app/input.h"
#include "drivers/encoder/encoder.h"
#include "drivers/key/key.h"

// 原固件 0x180451C0：id 按完整 32 位比较，不截为事件字节。
int32_t evt_is_encoder_inc(int32_t id, const app_event_t item)
{
    return item[0] == UI_EVT_INPUT && item[1] == id && item[2] == ENC_EVT_INC;
}

// 原固件 0x180451DA。
int32_t evt_is_key_long(int32_t id, const app_event_t item)
{
    return item[0] == UI_EVT_INPUT && item[1] == id && item[2] == KEY_EVT_LONG;
}

// 原固件 0x180451F4。
int32_t evt_is_encoder_dec(int32_t id, const app_event_t item)
{
    return item[0] == UI_EVT_INPUT && item[1] == id && item[2] == ENC_EVT_DEC;
}

// 原固件 0x1804520E。
int32_t evt_is_key_click(int32_t id, const app_event_t item)
{
    return item[0] == UI_EVT_INPUT && item[1] == id && item[2] == KEY_EVT_CLICK;
}
