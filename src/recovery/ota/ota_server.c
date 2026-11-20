// Recovery-only OTA service; polling and power controls live in recovery/main.c.
#include <stdint.h>

#include "ls_ble.h"

#include "third_party/tiny_aes/aes.h"
#include "recovery/ota/ota_keys.h"
#include "recovery/ota/ota_server.h"

// ---- OTA 服务声明（数值逐字节取自原始 dump，SDK 例程 examples/ble/ble_fota_server/fota_svc_server.c 的写法）----
// UUID 数组是原固件 0x18055728–0x18055731 的 5 个 2 字节数组，16 位 UUID 低字节在前。

static const uint8_t att_decl_char_uuid[2] = { 0x03, 0x28 };    // @0x18055728[2]  0x2803 特征声明
static const uint8_t att_cccd_uuid[2]     = { 0x02, 0x29 };    // @0x1805572A[2]  0x2902 CCCD
static const uint8_t ota_svc_uuid_16[2]   = { 0x00, 0x26 };    // @0x1805572C[2]  0x2600 服务 UUID
static const uint8_t ota_ctrl_char_uuid[2] = { 0x00, 0x70 };   // @0x1805572E[2]  0x7000 控制特征
static const uint8_t ota_data_char_uuid[2] = { 0x01, 0x70 };   // @0x18055730[2]  0x7001 数据特征

// 属性表，原固件镜像 0x18055734–0x18055767（5 个 8 字节的 struct att_decl + 12 字节的 struct svc_decl）：
//   [0] uuid 0x18055728、s = 0x8000（read_indication = 1）、char_prop = 0x02（rd_en）
//   [1] uuid 0x1805572E、s = 0x8016（max_len 22 + read_indication）、char_prop = 0x28（wr_req | ind_en）
//   [2] uuid 0x1805572A、s = 0x8000、char_prop = 0x0A（rd_en | wr_req）
//   [3] uuid 0x18055728、s = 0x8000、char_prop = 0x02（rd_en）
//   [4] uuid 0x18055730、s = 0x8204（max_len 516 + read_indication）、char_prop = 0x06（rd_en | wr_cmd）
//   服务 uuid 0x1805572C、att 指向 0x18055734、nb_att 5、uuid_len = UUID_LEN_16BIT
static const struct att_decl ota_att_decl[5] =
{
    [0] = {
        .uuid = att_decl_char_uuid,
        .s.max_len = 0,  .s.uuid_len = UUID_LEN_16BIT, .s.read_indication = 1,
        .char_prop.rd_en = 1,
    },
    [1] = {
        .uuid = ota_ctrl_char_uuid,
        .s.max_len = 22, .s.uuid_len = UUID_LEN_16BIT, .s.read_indication = 1,
        .char_prop.wr_req = 1,
        .char_prop.ind_en = 1,
    },
    [2] = {
        .uuid = att_cccd_uuid,
        .s.max_len = 0,  .s.uuid_len = UUID_LEN_16BIT, .s.read_indication = 1,
        .char_prop.rd_en = 1,
        .char_prop.wr_req = 1,
    },
    [3] = {
        .uuid = att_decl_char_uuid,
        .s.max_len = 0,  .s.uuid_len = UUID_LEN_16BIT, .s.read_indication = 1,
        .char_prop.rd_en = 1,
    },
    [4] = {
        .uuid = ota_data_char_uuid,
        .s.max_len = 516, .s.uuid_len = UUID_LEN_16BIT, .s.read_indication = 1,
        .char_prop.rd_en = 1,
        .char_prop.wr_cmd = 1,
    },
};
static const struct svc_decl ota_svc_decl =
{
    .uuid = ota_svc_uuid_16,
    .att = (struct att_decl *)ota_att_decl,     // .att 不是 const（SDK 结构如此）；原固件镜像里整块都在只读区
    .nb_att = 5,
    .uuid_len = UUID_LEN_16BIT,
};

static struct gatt_svc_env ota_svc_env;         // 原固件 RAM 0x14E4：gatt_manager_svc_register 登记
static uint16_t ota_transaction_id;             // 原固件 RAM 0x14D8：indication 事务号，上电为 0

// Recovery adds only this OTA service.
void ota_add_service(void)
{
    dev_manager_add_service((struct svc_decl *)&ota_svc_decl);
}

// Recovery 唯一的 SERVICE_ADDED 事件初始化 AES 上下文并注册服务。
// op 0x02 成功开始时也会重置 CBC 链。
void ota_server_init(uint16_t start_hdl)
{
    AES_init_ctx_iv(&ota_aes_ctx, ota_aes_key, ota_aes_iv);
    gatt_manager_svc_register(start_hdl, 5, &ota_svc_env);
}

// ota_send_indication 0x18046CC0：从 0x7000 发 indication，然后事务号加 1（0x18046CE6–0x18046CEA）。
void ota_send_indication(uint8_t con_idx, const uint8_t *data, uint16_t length)
{
    uint16_t handle = gatt_manager_get_svc_att_handle(&ota_svc_env, 1);
    gatt_manager_server_send_indication(con_idx, handle, (uint8_t *)data, length, &ota_transaction_id);
    ota_transaction_id++;
}

// ota_read_reply 0x18046CF4：读请求应答。status 固定传 0（0x18046D08 的 movs r2, #0）。
static void ota_read_reply(uint8_t con_idx, uint8_t att_idx, const uint8_t *data, uint16_t length)
{
    uint16_t handle = gatt_manager_get_svc_att_handle(&ota_svc_env, att_idx);
    gatt_manager_server_read_req_reply(con_idx, handle, 0, (uint8_t *)data, length);
}

// Recovery 的 GATT 回调转发本服务的读请求。
// att_idx 2（0x7000 的 CCCD）应答 ota_env.cccd_config 的 2 字节（原固件字面量 0x9ABC − 2 = 0x9ABA）；
// att_idx 4（0x7001）应答 ota_env.ack 的 27 字节；其它不应答。
void ota_read_req_ind(uint8_t att_idx, uint8_t con_idx)
{
    if (att_idx == 2)
        ota_read_reply(con_idx, 2, (const uint8_t *)&ota_env.cccd_config, 2);
    else if (att_idx == 4)
        ota_read_reply(con_idx, 4, ota_env.ack, 27);
}
