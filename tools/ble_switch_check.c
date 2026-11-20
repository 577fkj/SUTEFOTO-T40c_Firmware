// 执行真实 BLE 回调；只替换 SDK 边界，覆盖广播停止与连接事件的先后次序。
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
// ARM32 布局断言由固件构建验证；主机测试使用本机指针宽度。
#define _Static_assert(condition, message)
#include "ble/ble_app.c"
#undef _Static_assert
#include "ble/ble_adv.c"
#include "ble/ble_uart_svc.c"
#include "ble_identity_fixture.h"

static unsigned starts, stops, disconnects;
static bool radio_adv, radio_link, starting, stopping;
static int tx_timer, batt_timer;

uint32_t enter_critical(void) { return 0; }
void exit_critical(uint32_t state) { (void)state; }
uint32_t bsp_sys_enter_critical(void) { return 0; }
void bsp_sys_exit_critical(uint32_t state) { (void)state; }
void ls_assert(const char *e, const char *f, int l)
{ (void)e; (void)f; (void)l; assert(0); }
void *builtin_timer_create(void (*cb)(void *))
{ return cb == ls_uart_server_timer_cb ? &tx_timer : &batt_timer; }
void builtin_timer_start(void *timer, uint32_t timeout, void *param)
{
    assert(!param);
    assert((timer == &tx_timer && timeout == BLE_UART_TX_PERIOD_MS) ||
           (timer == &batt_timer && timeout == BLE_BATT_PERIOD_MS));
}
void builtin_timer_stop(void *timer) { assert(timer == &batt_timer); }
uint8_t *adv_data_pack(uint8_t *buf, uint8_t fields, ...)
{
    va_list args;
    va_start(args, fields);
    while (fields--) {
        (void)va_arg(args, int);
        (void)va_arg(args, const void *);
        buf += va_arg(args, int) + 2;
    }
    va_end(args);
    return buf;
}
void dev_manager_start_adv(uint8_t h, uint8_t *data, uint8_t len, uint8_t *rsp, uint8_t rsp_len)
{
    assert(h == adv_obj_hdl && data == adv_data && len && rsp == scan_rsp_data && rsp_len);
    assert(ble_enabled && ble_con_idx == 0xFF);
    assert(!radio_adv && !radio_link && !starting && !stopping);
    assert(!strcmp(adv_name, "ST40CRGB-BE45CB"));
    assert(!memcmp(adv_addr, stored_mac, 6) && adv_addr_type);
    starting = true;
    ++starts;
}
void dev_manager_stop_adv(uint8_t h)
{
    assert(h == adv_obj_hdl && radio_adv && !radio_link && !starting && !stopping);
    stopping = true;
    ++stops;
}
void gap_manager_disconnect(uint8_t idx, uint8_t reason)
{ assert(idx == ble_con_idx && radio_link && reason == 0x13); ++disconnects; }

void dev_manager_stack_init(struct ble_stack_cfg *cfg)
{
    assert(cfg->private_addr && !cfg->controller_privacy && stored_mac_valid);
    memcpy(stack_mac, stored_mac, 6);
}
void dev_manager_add_service(struct svc_decl *svc) { assert(svc == &ls_uart_server_svc); }
void dev_manager_create_legacy_adv_object(struct legacy_adv_obj_param *p) { (void)p; assert(0); }
void dev_manager_prf_bass_server_add(uint8_t sec, struct bas_db_cfg *cfg, uint16_t n)
{ (void)sec; (void)cfg; (void)n; assert(0); }
void prf_bass_server_callback_init(void (*cb)(enum bass_evt_type, union bass_evt_u *))
{ (void)cb; assert(0); }
void bas_batt_lvl_update(uint8_t idx, uint8_t level) { (void)idx; (void)level; assert(0); }
void gatt_manager_svc_register(uint16_t h, uint8_t n, struct gatt_svc_env *svc)
{ (void)h; (void)n; (void)svc; assert(0); }
uint16_t gatt_manager_get_svc_att_handle(struct gatt_svc_env *svc, uint8_t idx)
{ (void)svc; (void)idx; assert(0); return 0; }
void gatt_manager_server_send_notification(uint8_t idx, uint16_t h, uint8_t *data, uint16_t n, uint16_t *id)
{ (void)idx; (void)h; (void)data; (void)n; (void)id; assert(0); }
void gatt_manager_server_read_req_reply(uint8_t idx, uint16_t h, uint8_t status, uint8_t *data, uint16_t n)
{ (void)idx; (void)h; (void)status; (void)data; (void)n; assert(0); }
void gap_manager_slave_pair_response_send(uint8_t idx, uint8_t accept, struct pair_feature *feat)
{ (void)idx; (void)accept; (void)feat; assert(0); }
void gap_manager_set_pkt_size(uint8_t idx, struct gap_set_pkt_size *p) { (void)idx; (void)p; assert(0); }
static void tick(void) { ls_uart_server_timer_cb(NULL); }
static void started(void)
{
    assert(starting);
    starting = false;
    radio_adv = !radio_link;
    union dev_evt_u evt = { .started = { .handle = adv_obj_hdl } };
    dev_manager_callback(ADV_STARTED, &evt);
}
static void stopped(void)
{
    radio_adv = stopping = false;
    union dev_evt_u evt = { .stopped = { .handle = adv_obj_hdl } };
    dev_manager_callback(ADV_STOPPED, &evt);
}
static void boot(uint8_t enabled)
{
    starts = stops = disconnects = 0;
    radio_adv = radio_link = starting = stopping = false;
    adv_active = adv_pending = disconnect_pending = false;
    adv_obj_hdl = ble_con_idx = 0xFF;
    ble_connected = 0;
    ble_enabled = enabled;
    ble_tx_reset();
    dev_manager_callback(STACK_INIT, NULL);
    dev_manager_callback(STACK_READY, NULL);
    union dev_evt_u evt = { .obj_created = { .handle = 3, .status = 0 } };
    dev_manager_callback(ADV_OBJ_CREATED, &evt);
}

int main(void)
{
    check_uid_derivation();
    dev_manager_callback(STACK_INIT, NULL); assert(mac_writes == 1);
    dev_manager_callback(STACK_INIT, NULL); assert(mac_writes == 1);
    stored_mac[0] ^= 1;
    dev_manager_callback(STACK_INIT, NULL); assert(mac_writes == 2);
    boot(0);
    tick(); assert(!starts);
    ble_enabled = 1; tick(); assert(starts == 1);
    tick(); assert(starts == 1);
    ble_enabled = 0; tick(); assert(!stops); // 开播确认尚未返回。
    started(); tick(); assert(stops == 1);
    tick(); assert(stops == 1);
    ble_enabled = 1; tick(); assert(starts == 1); // 等待关闭确认。
    stopped(); assert(starts == 1);
    tick(); assert(starts == 2);
    started();
    for (unsigned i = 0; i < 20; ++i) {
        ble_enabled = 0; tick(); tick(); assert(stops == i + 2);
        stopped(); tick(); assert(starts == i + 2);
        ble_enabled = 1; tick(); tick(); assert(starts == i + 3);
        started();
    }

    // 手机主动断开或链路超时：恢复广播不能依赖额外的 STOPPED 事件。
    boot(1); started();
    for (unsigned i = 0; i < 20; ++i) {
        radio_link = true; radio_adv = false;
        gap_manager_callback(CONNECTED, NULL, 0);
        tick(); assert(starts == i + 1);
        radio_link = false;
        gap_manager_callback(DISCONNECTED, NULL, 0);
        assert(starts == i + 2 && !stops && !disconnects);
        tick(); assert(starts == i + 2);
        started(); tick(); assert(starts == i + 2);
    }

    // STOPPED 可先于 CONNECTED、晚于 CONNECTED，或晚于 DISCONNECTED。
    for (unsigned order = 0; order < 3; ++order) {
        boot(1); started();
        radio_link = true; radio_adv = false;
        if (order == 0) stopped();
        assert(starts == 1); // 不能在连接事件之前重新广播。
        gap_manager_callback(CONNECTED, NULL, 0);
        tick(); assert(starts == 1);
        ble_enabled = 0; tick(); tick();
        assert(disconnects == 1 && stops == 0);
        if (order == 1) stopped();
        ble_enabled = 1; tick(); assert(starts == 1);
        radio_link = false;
        gap_manager_callback(DISCONNECTED, NULL, 0);
        assert(starts == 2);
        if (order == 2) {
            // 旧广播停止通知可能晚于新的开播请求。
            stopped();
        }
        tick(); assert(starts == 2);
        started(); tick(); assert(starts == 2);
    }

    // CONNECTED 比开播确认更早到达时，也必须等旧广播停止。
    boot(1);
    radio_link = true;
    gap_manager_callback(CONNECTED, NULL, 0);
    started();
    ble_enabled = 0; tick(); assert(disconnects == 1 && stops == 0);
    stopped();
    radio_link = false;
    gap_manager_callback(DISCONNECTED, NULL, 0);
    tick(); assert(starts == 1);
    ble_enabled = 1; tick(); assert(starts == 2);
    started();

    // 自动停止早于开播确认，断开后仍须恢复广播。
    boot(1);
    radio_link = true;
    gap_manager_callback(CONNECTED, NULL, 0);
    stopped(); started();
    radio_link = false;
    gap_manager_callback(DISCONNECTED, NULL, 0);
    tick(); assert(starts == 2);
    started(); tick(); assert(starts == 2);
    assert(mac_writes == 2);
    puts("ble_switch_check: repeated toggles/reconnects, delayed acknowledgements and connection/stop ordering passed");
    puts("ble_switch_check: UID-derived static MAC/name and write-on-change initialization passed");
    return 0;
}
