#pragma once
// 蓝牙协议栈的三个回调（包含协议栈头文件，只给 main.c 用）：协议栈初始化与加服务、广播、连接与配对、FFE0 读写请求、MTU、BASS 电量上报。
// 应用层用的连接状态、收发接口、事件回调在 ble/ble_uart_svc.h，广播内容在 ble/ble_adv.h，两者都不依赖协议栈。
#include "ls_ble.h"

// main.c 照原固件 main 0x18045AAC 的顺序把三个回调交给 dev_manager_init、gap_manager_init、gatt_manager_init。
// 三个回调都在 BLE 任务上下文执行；下面没列出的事件不处理。「→」表示先后顺序，照原固件。
//
// ble_app.c 的内部状态（static）与初值：
//   uart_svc_env（struct gatt_svc_env）0x1158；加服务步骤计数（uint8_t，0）0x1106；adv_obj_hdl（uint8_t，0）0x1108；
//   CCCD 值（uint16_t，1，固件从不改写）0x110E；FFE1 发送定时器句柄 0x111C；电量定时器句柄 0x113C；
//   start_adv 取地址用的 6 字节缓冲 0x114C 与地址类型（bool）0x1109。
//
// FFE0 服务（服务声明 0x1804CDF8，属性表 0x1804CDCC）：主服务，128 位 UUID 0000FFE0-0000-1000-8000-00805F9B34FB
// （0x1804CDA8，16 字节，低字节在前），sec_lvl 0，3 个属性；三个属性都是 read_indication = 1、char_perm 全 0：
//   [0] 特征声明 0x2803（0x1804CDC8，2 字节）：max_len 0，rd_en
//   [1] 特征值，128 位 UUID 0000FFE1-…（0x1804CDB8，16 字节）：max_len BLE_UART_MAX_LEN（244），rd_en | wr_cmd | wr_req | ntf_en
//   [2] CCCD 0x2902（0x1804CDCA，2 字节）：max_len 0，rd_en | wr_req
//
// 内部函数（static）：
//   start_adv（0x18049B04）               断言 adv_obj_hdl != 0xFF → dev_manager_get_identity_bdaddr(0x114C 的缓冲, 0x1109)
//                                         → ble_adv_fill(adv_data_pack, 地址, &adv_len, &rsp_len)
//                                         → dev_manager_start_adv(adv_obj_hdl, adv_data, adv_len, scan_rsp_data, rsp_len)
//   ls_uart_server_timer_cb（0x18045844） ble_con_idx != 0xFF 时：enter_critical → ls_uart_server_send_notification(发送函数) → exit_critical；
//                                         按 ble_enabled 断开连接/停止广播，或在未连接且广播空闲时重播；
//                                         然后句柄非空就重新启动 BLE_UART_TX_PERIOD_MS（20 ms）
//   发送函数（0x180457F2–0x1804582C）     gatt_manager_server_send_notification(ble_con_idx,
//                                         gatt_manager_get_svc_att_handle(&uart_svc_env, 1), data, len, NULL)
//   update_batt_timer_cb（0x1804B258）    bas_batt_lvl_update(0, BLE_BATT_LEVEL) → 重新启动 BLE_BATT_PERIOD_MS（1000 ms）（原版缺陷 B16）
//   BASS 事件回调（0x1804739C）           空函数

// 设备事件（0x18041FDC）：
//   STACK_INIT       dev_manager_stack_init，private_addr = controller_privacy = false
//   STACK_READY      dev_manager_get_identity_bdaddr(ble_bdaddr, 局部 bool)
//                    → 建 FFE1 发送定时器并启动 20 ms → 建电量定时器（不启动）→ dev_manager_add_service(FFE0 服务)
//   SERVICE_ADDED    按步骤计数：0 时 gatt_manager_svc_register(start_hdl, 3, &uart_svc_env)
//                    → dev_manager_prf_bass_server_add(NO_SEC, {ins_num 1, ntf_enable {1, 0}}（0x1804CDEC）, 3) → 计数 = 1。
//   PROFILE_ADDED    id == PRF_BASS 时 prf_bass_server_callback_init(空回调) → dev_manager_create_legacy_adv_object(广播参数)。
//                    广播参数（0x1804CE04，16 字节）：peer_addr NULL，prop 只有 connectable、scannable 为 1，
//                    adv_intv_min = adv_intv_max = BLE_ADV_INTERVAL（0xA0），own_addr_type PUBLIC_OR_RANDOM_STATIC_ADDR，
//                    peer_addr_type PUBLIC_ADDR，filter_policy 0，ch_map 7，disc_mode ADV_MODE_GEN_DISC
//   ADV_OBJ_CREATED  断言 status == 0 → adv_obj_hdl = handle → start_adv()
//   ADV_STARTED / ADV_STOPPED 更新广播状态；停止事件内不重播，由定时器等待本轮连接事件处理完毕。
void dev_manager_callback(enum dev_evt_type type, union dev_evt_u *evt);

// 连接事件（0x180430DC）：
//   CONNECTED                ble_connected = 1 → ble_con_idx = con_idx → 启动电量定时器 1000 ms
//   DISCONNECTED             ble_connected = 0 → ble_con_idx = 0xFF
//                            → ble_mtu = BLE_MTU_DEFAULT → 停电量定时器 → 立即恢复广播
//   MASTER_PAIR_REQ          gap_manager_slave_pair_response_send(con_idx, 1, 配对参数)。配对参数（0x1804CDF0，6 字节 03 00 05 10 03 03）：
//                            iocap BLE_GAP_IO_CAPS_NONE，oob BLE_GAP_OOB_DISABLE，auth AUTH_BOND | AUTH_MITM，key_size 16，
//                            ikey_dist = rkey_dist = KDIST_ENCKEY | KDIST_IDKEY
//   GET_DEV_INFO_DEV_NAME    evt->get_dev_name.value = adv_name，length = 16（含结尾 0）
//   GET_DEV_INFO_APPEARANCE  evt->get_appearance.appearance = 0
void gap_manager_callback(enum gap_evt_type type, union gap_evt_u *evt, uint8_t con_idx);

// GATT 事件（0x180431D8）。ble_con_idx == 0xFF 时全部忽略。「是 FFE0」指事件里的 svc == &uart_svc_env。
//   SERVER_READ_REQ           是 FFE0：att_idx 1 应答 2 字节 00 00；att_idx 2 应答 CCCD 值 2 字节（01 00）；
//                             其它 att_idx 不应答。应答 = gatt_manager_server_read_req_reply(con_idx,
//                             gatt_manager_get_svc_att_handle(&uart_svc_env, att_idx), 0, 数据, 2)
//                             不是 FFE0：忽略。
//   SERVER_WRITE_REQ          是 FFE0：att_idx == 1 时 ble_rx_write_ind(value, (uint8_t)length)；其它 att_idx（含 CCCD）忽略（原版缺陷 B15）
//                             不是 FFE0：忽略。
//   SERVER_NOTIFICATION_DONE  ble_ntf_done = 1
//   MTU_CHANGED_INDICATION    ble_mtu = evt->mtu_changed_ind.mtu → gap_manager_set_pkt_size(con_idx, {pkt_size BLE_PKT_SIZE（251，0x1804CDE4）})
void gatt_manager_callback(enum gatt_evt_type type, union gatt_evt_u *evt, uint8_t con_idx);
