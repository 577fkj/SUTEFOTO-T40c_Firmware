// 蓝牙协议栈的三个回调：协议栈初始化与加服务、广播、连接与配对、FFE0 读写请求、MTU、BASS 电量上报。各事件的处理顺序见 ble_app.h。
#include "ble/ble_app.h"
#include <stddef.h>
#include "builtin_timer.h"
#include "cpu.h"
#include "ls_dbg.h"
#include "prf_bass.h"
#include "ble/ble_adv.h"
#include "ble/ble_uart_svc.h"
#include "config/app_config.h"
#include "bsp/bsp_identity.h"

// 服务表与各参数块按原固件的字节写：SDK 结构体的布局要与原固件所用的 SDK 相同（枚举 1 字节，-fshort-enums）。
_Static_assert(sizeof(struct legacy_adv_obj_param) == 16, "广播参数在原固件里是 16 字节");
_Static_assert(sizeof(struct pair_feature) == 6, "配对参数在原固件里是 6 字节");
_Static_assert(sizeof(struct bas_db_cfg) == 3, "电池服务配置在原固件里是 3 字节");
_Static_assert(sizeof(struct att_decl) == 8, "属性声明在原固件里是 8 字节");
_Static_assert(sizeof(struct svc_decl) == 12, "服务声明在原固件里是 12 字节");
// 原固件读写事件成员的偏移（0x18042062、0x1804207E、0x1804314A、0x18043214、0x18043264–0x18043268）
_Static_assert(offsetof(struct profile_added_evt, id) == 2 && offsetof(struct obj_created_evt, status) == 1 &&
               offsetof(struct gap_dev_info_dev_name, value) == 4 && offsetof(struct gatt_server_read_req, att_idx) == 4 &&
               offsetof(struct gatt_server_write_req, value) == 4 && offsetof(struct gatt_server_write_req, length) == 14 &&
               offsetof(struct gatt_server_write_req, att_idx) == 16, "事件成员的偏移与原固件不同");

// FFE0 服务的属性序号
enum {
    UART_SVC_IDX_CHAR,      // 特征声明
    UART_SVC_IDX_VAL,       // FFE1 特征值
    UART_SVC_IDX_NTF_CFG,   // CCCD
    UART_SVC_ATT_NUM,
};

static const uint8_t ls_uart_svc_uuid_128[16] = {   // @0x1804CDA8[16]：0000FFE0-0000-1000-8000-00805F9B34FB，低字节在前
    0xFB, 0x34, 0x9B, 0x5F, 0x80, 0x00, 0x00, 0x80, 0x00, 0x10, 0x00, 0x00, 0xE0, 0xFF, 0x00, 0x00,
};
static const uint8_t ls_uart_char_uuid_128[16] = {  // @0x1804CDB8[16]：0000FFE1-…
    0xFB, 0x34, 0x9B, 0x5F, 0x80, 0x00, 0x00, 0x80, 0x00, 0x10, 0x00, 0x00, 0xE1, 0xFF, 0x00, 0x00,
};
static const uint8_t att_decl_char_array[2] = { 0x03, 0x28 };               // @0x1804CDC8[2]：0x2803
static const uint8_t att_desc_client_char_cfg_array[2] = { 0x02, 0x29 };    // @0x1804CDCA[2]：0x2902

// 属性表：原固件 0x1804CDCC
static const struct att_decl ls_uart_server_att_decl[UART_SVC_ATT_NUM] = {
    [UART_SVC_IDX_CHAR] = {
        .uuid = att_decl_char_array,
        .s.max_len = 0,
        .s.uuid_len = UUID_LEN_16BIT,
        .s.read_indication = 1,
        .char_prop.rd_en = 1,
    },
    [UART_SVC_IDX_VAL] = {
        .uuid = ls_uart_char_uuid_128,
        .s.max_len = BLE_UART_MAX_LEN,
        .s.uuid_len = UUID_LEN_128BIT,
        .s.read_indication = 1,
        .char_prop.rd_en = 1,
        .char_prop.wr_cmd = 1,
        .char_prop.wr_req = 1,
        .char_prop.ntf_en = 1,
    },
    [UART_SVC_IDX_NTF_CFG] = {
        .uuid = att_desc_client_char_cfg_array,
        .s.max_len = 0,
        .s.uuid_len = UUID_LEN_16BIT,
        .s.read_indication = 1,
        .char_prop.rd_en = 1,
        .char_prop.wr_req = 1,
    },
};

// 服务声明：原固件 0x1804CDF8
static const struct svc_decl ls_uart_server_svc = {
    .uuid = ls_uart_svc_uuid_128,
    .att = (struct att_decl *)ls_uart_server_att_decl,
    .nb_att = UART_SVC_ATT_NUM,
    .uuid_len = UUID_LEN_128BIT,
};

static struct gatt_svc_env uart_svc_env;        // 原固件 0x1158
static uint8_t  svc_added_step;                 // 加服务步骤计数：原固件 0x1106
static uint8_t  adv_obj_hdl = 0xFF;                    // 原固件 0x1108
static uint16_t cccd_value;                 // CCCD 的读应答，固件从不改写：原固件 0x110E
static void    *ls_uart_server_timer_inst;      // FFE1 发送定时器：原固件 0x111C
static void    *update_batt_timer_inst;         // 电量定时器：原固件 0x113C
static uint8_t  adv_addr[6];                    // start_adv 取到的地址：原固件 0x114C
static bool     adv_addr_type;                  // 原固件 0x1109

static bool adv_active, adv_pending, disconnect_pending;

// 0x18049B04（设备名与两段数据的打包在 ble_adv_fill）
static void start_adv(void)
{
    if (!ble_enabled || ble_con_idx != 0xFF || adv_obj_hdl == 0xFF || adv_active || adv_pending) return;
    adv_pending = true;
    dev_manager_get_identity_bdaddr(adv_addr, &adv_addr_type);
    uint8_t adv_len, rsp_len;
    ble_adv_fill(adv_data_pack, adv_addr, &adv_len, &rsp_len);
    dev_manager_start_adv(adv_obj_hdl, adv_data, adv_len, scan_rsp_data, rsp_len);
}

// ls_uart_server_send_notification 0x180457DC 里的 0x180457F2–0x1804582C
static void ls_uart_server_send(uint8_t *data, uint16_t len)
{
    uint16_t handle = gatt_manager_get_svc_att_handle(&uart_svc_env, UART_SVC_IDX_VAL);
    gatt_manager_server_send_notification(ble_con_idx, handle, data, len, NULL);
}

// 0x18045844
static void ls_uart_server_timer_cb(void *param)
{
    (void)param;
    if (!ble_enabled) {
        if (ble_con_idx != 0xFF && !disconnect_pending) {
            disconnect_pending = true;
            gap_manager_disconnect(ble_con_idx, 0x13);
        }
        if (ble_con_idx == 0xFF && adv_active && !adv_pending) {
            adv_pending = true;
            dev_manager_stop_adv(adv_obj_hdl);
        }
    } else if (ble_con_idx == 0xFF) {
        start_adv();
    }
    if (ble_enabled && ble_con_idx != 0xFF) {
        uint32_t cpu_stat = enter_critical();
        ls_uart_server_send_notification(ls_uart_server_send);
        exit_critical(cpu_stat);
    }
    if (ls_uart_server_timer_inst)
        builtin_timer_start(ls_uart_server_timer_inst, BLE_UART_TX_PERIOD_MS, NULL);
}

// 0x1804B258
static void update_batt_timer_cb(void *param)
{
    (void)param;
    // 原版缺陷 B16：见 TODO.md §9
    bas_batt_lvl_update(0, ble_battery_percent > 100 ? 100 : ble_battery_percent);
    builtin_timer_start(update_batt_timer_inst, BLE_BATT_PERIOD_MS, NULL);
}

// 0x1804739C：BASS 事件回调，空函数
static void prf_bass_server_callback(enum bass_evt_type type, union bass_evt_u *evt)
{
    (void)type;
    (void)evt;
}

// 0x18041FDC
void dev_manager_callback(enum dev_evt_type type, union dev_evt_u *evt)
{
    switch (type) {
    case STACK_INIT: {
        uint8_t address[6];
        if (bsp_identity_addr_needs_update(address)) dev_manager_set_mac_addr(address);
        struct ble_stack_cfg cfg = {
            .private_addr = true,
            .controller_privacy = false,
        };
        dev_manager_stack_init(&cfg);
        break;
    }
    case STACK_READY: {
        bool addr_type;
        dev_manager_get_identity_bdaddr(ble_bdaddr, &addr_type);
        ls_uart_server_timer_inst = builtin_timer_create(ls_uart_server_timer_cb);
        builtin_timer_start(ls_uart_server_timer_inst, BLE_UART_TX_PERIOD_MS, NULL);
        update_batt_timer_inst = builtin_timer_create(update_batt_timer_cb);
        dev_manager_add_service((struct svc_decl *)&ls_uart_server_svc);
        break;
    }
    case PROFILE_ADDED:
        if (evt->profile_added.id == PRF_BASS) {
            prf_bass_server_callback_init(prf_bass_server_callback);
            struct legacy_adv_obj_param adv_param = {   // 原固件 0x1804CE04
                .peer_addr = NULL,
                .prop.connectable = 1,
                .prop.scannable = 1,
                .adv_intv_min = BLE_ADV_INTERVAL,
                .adv_intv_max = BLE_ADV_INTERVAL,
                .own_addr_type = PUBLIC_OR_RANDOM_STATIC_ADDR,
                .peer_addr_type = PUBLIC_ADDR,
                .filter_policy = 0,
                .ch_map = 0x7,
                .disc_mode = ADV_MODE_GEN_DISC,
            };
            dev_manager_create_legacy_adv_object(&adv_param);
        }
        break;
    case SERVICE_ADDED:
        if (svc_added_step == 0) {
            gatt_manager_svc_register(evt->service_added.start_hdl, UART_SVC_ATT_NUM, &uart_svc_env);
            struct bas_db_cfg db_cfg = {    // 原固件 0x1804CDEC
                .ins_num = 1,
                .ntf_enable = { 1, 0 },
            };
            dev_manager_prf_bass_server_add(NO_SEC, &db_cfg, sizeof(db_cfg));
            svc_added_step = 1;
        }
        break;
    case ADV_STARTED:
        adv_active = true;
        adv_pending = false;
        break;
    case ADV_STOPPED:
        // 等待新一轮开播确认时，迟到的旧广播停止事件不能清除 pending。
        if (adv_pending && !adv_active) break;
        adv_active = false;
        adv_pending = false;
        // 连接也会停止广播；等本轮连接事件处理完，再由 20 ms 定时器决定是否重播。
        break;
    case ADV_OBJ_CREATED:
        LS_ASSERT(evt->obj_created.status == 0);
        adv_obj_hdl = evt->obj_created.handle;
        start_adv();
        break;
    default:
        break;
    }
}

// 0x180430DC
void gap_manager_callback(enum gap_evt_type type, union gap_evt_u *evt, uint8_t con_idx)
{
    switch (type) {
    case CONNECTED:
        disconnect_pending = false;
        ble_tx_reset();
        cccd_value = 0;
        ble_connected = 1;
        ble_con_idx = con_idx;
        builtin_timer_start(update_batt_timer_inst, BLE_BATT_PERIOD_MS, NULL);
        break;
    case DISCONNECTED:
        disconnect_pending = false;
        // 连接结束时旧广播已停止，不能依赖 ADV_STOPPED 才允许重新广播。
        adv_active = adv_pending = false;
        // 原版缺陷 B31：见 TODO.md §9
        ble_tx_reset();
        cccd_value = 0;
        ble_connected = 0;
        ble_con_idx = 0xFF;
        ble_mtu = BLE_MTU_DEFAULT;
        builtin_timer_stop(update_batt_timer_inst);
        start_adv();
        break;
    case MASTER_PAIR_REQ: {
        // 原版缺陷 B30：见 TODO.md §9
        struct pair_feature feat = {    // 原固件 0x1804CDF0
            .iocap = BLE_GAP_IO_CAPS_NONE,
            .oob = BLE_GAP_OOB_DISABLE,
            .auth = AUTH_BOND,
            .key_size = 16,
            .ikey_dist = KDIST_ENCKEY | KDIST_IDKEY,
            .rkey_dist = KDIST_ENCKEY | KDIST_IDKEY,
        };
        gap_manager_slave_pair_response_send(con_idx, true, &feat);
        break;
    }
    case GET_DEV_INFO_DEV_NAME:
        // 原版缺陷 B26：见 TODO.md §9
        evt->get_dev_name.value = (uint8_t *)adv_name;
        evt->get_dev_name.length = sizeof adv_name;
        break;
    case GET_DEV_INFO_APPEARANCE:
        evt->get_appearance.appearance = 0;
        break;
    default:
        break;
    }
}

// 0x180431D8
void gatt_manager_callback(enum gatt_evt_type type, union gatt_evt_u *evt, uint8_t con_idx)
{
    // 原版缺陷 B31：见 TODO.md §9
    if (ble_con_idx == 0xFF)
        return;
    switch (type) {
    case SERVER_READ_REQ:
        if (evt->server_read_req.svc == &uart_svc_env) {
            uint8_t att_idx = evt->server_read_req.att_idx;
            uint16_t zero = 0;
            uint8_t *data;
            if (att_idx == UART_SVC_IDX_NTF_CFG)
                data = (uint8_t *)&cccd_value;  // 原版缺陷 B15：见 TODO.md §9
            else if (att_idx == UART_SVC_IDX_VAL)
                data = (uint8_t *)&zero;
            else
                break;
            gatt_manager_server_read_req_reply(con_idx, gatt_manager_get_svc_att_handle(&uart_svc_env, att_idx), 0, data, 2);
        }
        break;
    case SERVER_WRITE_REQ:
        if (evt->server_write_req.svc == &uart_svc_env) {
            // 原版缺陷 B15：见 TODO.md §9
            if (evt->server_write_req.att_idx == UART_SVC_IDX_NTF_CFG && evt->server_write_req.length == 2) {
                cccd_value = evt->server_write_req.value[0] == 1 && evt->server_write_req.value[1] == 0 ? 1 : 0;
                ble_notify_enabled = (uint8_t)cccd_value;
            }
            if (evt->server_write_req.att_idx == UART_SVC_IDX_VAL && evt->server_write_req.length <= 18)
                ble_rx_write_ind(evt->server_write_req.value, (uint8_t)evt->server_write_req.length);
        }
        break;
    case SERVER_NOTIFICATION_DONE:
        ble_ntf_done = 1;
        break;
    case MTU_CHANGED_INDICATION: {
        ble_mtu = evt->mtu_changed_ind.mtu;
        struct gap_set_pkt_size dlen = { .pkt_size = BLE_PKT_SIZE };    // 原固件 0x1804CDE4
        gap_manager_set_pkt_size(con_idx, &dlen);
        break;
    }
    default:
        break;
    }
}
