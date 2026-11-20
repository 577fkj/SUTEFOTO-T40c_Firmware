// Recovery OTA 控制、写请求分派、状态与计时；校验签名、长度和 APP 分区范围。
// 0x7000 的控制包应答一律 ota_send_indication（定义在 ota_server.c）。
#include <stdint.h>
#include <string.h>

#include "ls_ble.h"
#include "spi_flash.h"
#include "recovery/boot/bsp_boot.h"
#include "bsp/bsp_sys.h"
#include "ls_dbg.h"
#include "recovery/ota/ota_keys.h"
#include "recovery/ota/ota_server.h"
#include "config/app_config.h"
#include "third_party/tiny_aes/aes.h"

// Recovery 会话状态。
struct ota_env ota_env;
// 0x14D4：op 0x04 置 1，随后的第一个数据段清 0
uint8_t ota_new_sector;
// 0x14D5：进度百分比 0–100
uint8_t ota_progress;
// 0x14DC：最近一次收到 OTA 包的时刻；0x14E0：TIMEOUT / DONE 的倒计时起点
static uint32_t ota_last_tick;
static uint32_t ota_done_base;
static uint8_t session_iv[AES_BLOCKLEN];
static bool session_iv_received;

// 0x18046FBC（符号表起点 0x18046FB8 多算了 4 字节字面量 'ERAS'）
uint8_t ota_state_get(void)
{
    return ota_env.state;
}

// 0x18046FC8
void ota_state_set(uint32_t state)
{
    LS_ASSERT(state < OTA_STATE_MAX);
    ota_env.state = (uint8_t)state;
}

// 0x18047014
void ota_tick_refresh(void)
{
    ota_last_tick = bsp_sys_tick_ms();
}

// 0x18046C3C
uint8_t ota_progress_get(void)
{
    return ota_progress;
}

// 0x18046C48
bool ota_start_timeout(void)
{
    return ota_env.state == OTA_STATE_BUSY &&
           bsp_sys_tick_ms() - ota_last_tick >= OTA_START_TIMEOUT_MS;
}

// 0x18046B94
bool ota_done_timeout(void)
{
    if (ota_env.state != OTA_STATE_TIMEOUT && ota_env.state != OTA_STATE_DONE)
    {
        ota_done_base = bsp_sys_tick_ms();
        return false;
    }
    return bsp_sys_tick_ms() - ota_done_base >= OTA_DONE_TIMEOUT_MS;
}

// 0x18046C10
uint8_t ota_countdown_sec(void)
{
    uint32_t e = bsp_sys_tick_ms() - ota_done_base;
    if (e >= OTA_DONE_TIMEOUT_MS)
        e = OTA_DONE_TIMEOUT_MS;
    return (uint8_t)((OTA_DONE_TIMEOUT_MS - e) / 1000);
}

// 0x18046870。pkt[0] 是操作码，length 不包含可选前缀，应答见 ota_server.h。
// 非零返回值拒绝 GATT 写请求；协议应答里的状态码单独返回。
// 开始成功时仅应答一次，并重置本次传输的 CBC 状态。
uint8_t ota_ctrl_handle(const uint8_t *pkt, uint16_t length, uint8_t con_idx)
{
    uint8_t code = 0;   // 应答里的状态码
    uint8_t reply[19];
    if (!pkt || length == 0)
        return 1;
    if (ota_env.state == OTA_STATE_BUSY && con_idx != ota_env.conidx)
        return 1;
    ota_tick_refresh();
    switch (pkt[0])
    {
    case 0x00:
        if (length != 18 || pkt[1] >= 4 || ota_env.state != OTA_STATE_IDLE)
            return 1;
        memcpy(&ota_env.signature[16u * pkt[1]], &pkt[2], 16);
        break;
    case 0x01:
        if (length != 18 || pkt[1] >= 2 || ota_env.state != OTA_STATE_IDLE)
            return 1;
        memcpy(&ota_env.digest[16u * pkt[1]], &pkt[2], 16);
        break;
    case 0x0A: // 每次传输的随机 CBC IV。
        if (length != 17 || ota_env.state != OTA_STATE_IDLE) return 1;
        memcpy(session_iv, pkt + 1, AES_BLOCKLEN);
        session_iv_received = true;
        break;
    case 0x02:  // 开始
        if (length != 11 || ota_env.state != OTA_STATE_IDLE || !session_iv_received)
            return 1;
        ota_progress = 0;
        ota_env.conidx = con_idx;
        {
            uint32_t base = (uint32_t)pkt[1] | (uint32_t)pkt[2] << 8 |
                            (uint32_t)pkt[3] << 16 | (uint32_t)pkt[4] << 24;
            // Accept the old staging address on the wire, but always write the single APP bank.
            ota_env.image_base = (base == 0 || base == 0x18058000u || base == OTA_APP_BASE)
                ? OTA_APP_BASE : 0;
        }
        ota_env.image_size = (uint32_t)pkt[5] | (uint32_t)pkt[6] << 8 |
                             (uint32_t)pkt[7] << 16 | (uint32_t)pkt[8] << 24;
        ota_env.image_size -= 256;
        ota_env.segment_len = (uint16_t)((uint16_t)pkt[9] | (uint16_t)pkt[10] << 8);
        if (!fw_signature_check(ota_env.digest, ota_env.signature))
        {
            code = 1;
        }
        if (ota_env.image_size == 0 || ota_env.image_size > OTA_IMAGE_MAX_SIZE ||
            ota_env.image_base != OTA_APP_BASE ||
            (ota_env.segment_len != 64 && ota_env.segment_len != 128 &&
             ota_env.segment_len != 256 && ota_env.segment_len != 512))
            code = 2;
        if (code == 0 && !bsp_boot_begin_ota()) code = 3;
        if (code == 0)
        {
            // 已提交“升级未完成”记录，仅擦除唯一 APP 分区内覆盖新镜像的扇区。
            uint32_t off = ota_env.image_base - OTA_FLASH_BASE;
            uint32_t left = ota_env.image_size;
            if (off >= OTA_APP_BASE - OTA_FLASH_BASE &&
                off <= OTA_APP_BASE - OTA_FLASH_BASE + OTA_IMAGE_MAX_SIZE &&
                off + ota_env.image_size <= OTA_APP_BASE - OTA_FLASH_BASE + OTA_IMAGE_MAX_SIZE)
            {
                while (left != 0)
                {
                    spi_flash_sector_erase(off);
                    bsp_sys_wdt_feed();
                    if (left <= FLASH_SECTOR_SIZE)
                        break;
                    left -= FLASH_SECTOR_SIZE;
                    off += FLASH_SECTOR_SIZE;
                }
            }
        }
        if (code == 0) {
            AES_init_ctx_iv(&ota_aes_ctx, ota_aes_key, session_iv);
            session_iv_received = false;
            ota_env.current_sector = 0;
            memset(ota_env.ack, 0, sizeof(ota_env.ack));
            ota_new_sector = 0;
            ota_state_set(OTA_STATE_BUSY);
        }
        reply[0] = 0xFA; reply[1] = 0xCC; reply[2] = 0x03; reply[3] = code;
        ota_send_indication(con_idx, reply, 4);
        break;
    case 0x04:  // 新扇区
        if (length != 3 || ota_env.state != OTA_STATE_BUSY)
            return 1;
        {
            uint16_t sector = (uint16_t)((uint16_t)pkt[1] | (uint16_t)pkt[2] << 8);
            // CBC 链只允许依次进入下一个扇区；重复控制包不能重置去重状态。
            if ((sector == 0 && (ota_new_sector || ota_env.ack[26])) ||
                (sector != 0 && (sector != ota_env.current_sector + 1 ||
                 ota_env.ack[26] != 0x80 ||
                 ota_env.ack[25] != 4096u / ota_env.segment_len - 1)) ||
                (uint32_t)sector * 4096u >= ota_env.image_size + ota_env.segment_len)
                return 1;
        }
        ota_new_sector = 1;
        ota_env.current_sector = (uint16_t)((uint16_t)pkt[1] | (uint16_t)pkt[2] << 8);
        memset(ota_env.ack, 0, sizeof(ota_env.ack));
        break;
    case 0x05:  // 完整性
    {
        bool ok = ota_env.state == OTA_STATE_BUSY && fw_digest_verify();
        reply[0] = 0xFA; reply[1] = 0xCC; reply[2] = 0x06; reply[3] = ok ? 0x00 : 0x80;
        ota_send_indication(con_idx, reply, 4);
        break;
    }
    case 0x07:  // 结束
        if (length < 17)
            return 1;
        if ((pkt[1] & 0x03) == 0x03)
        {
            // 写启动记录前再次核验，不能仅信任客户端报告的成功标志。
            if (ota_env.state != OTA_STATE_BUSY || !fw_digest_verify() ||
                !fw_signature_check(ota_env.digest, ota_env.signature)) {
                const uint8_t failed[] = {0xFA, 0xCC, 0x08, 0x00};
                ota_send_indication(con_idx, failed, sizeof failed);
                return 1;
            }
            if (!bsp_boot_commit_app(ota_env.image_size, ota_env.digest, ota_env.signature))
                return 1;
            reply[0] = 0xFA; reply[1] = 0xCC; reply[2] = 0x08; reply[3] = 0x80;
            ota_send_indication(con_idx, reply, 4);
            ota_state_set(OTA_STATE_DONE);
        }
        else
        {
            ota_state_set(OTA_STATE_TIMEOUT);
        }
        break;
    case 0x2B:  // 查版本：FA CC 2C 80 + 版本串的前 min(strlen, 14) 个字符
    {
        size_t n = strlen(APP_VERSION_STR);
        if (n > 14)
            n = 14;
        reply[0] = 0xFA; reply[1] = 0xCC; reply[2] = 0x2C; reply[3] = 0x80;
        memcpy(&reply[4], APP_VERSION_STR, n);
        ota_send_indication(con_idx, reply, (uint16_t)(4 + n));
        break;
    }
    case 0x2D:  // 请求进入
        reply[0] = 0xFA; reply[1] = 0xCC; reply[2] = 0x2E; reply[3] = 0x80;
        ota_send_indication(con_idx, reply, 4);
        break;
    default:
        return 1;
    }
    return 0;
}

// 0x18046D44。按 req->att_idx 分派，最后 *req->return_status = 状态（原固件第 188 行的回填）。
void ota_write_req_ind(const struct gatt_server_write_req *req, uint8_t con_idx)
{
    uint8_t status = 0;
    const uint8_t *value = req->value;

    if (req->att_idx == 1)
    {
        // 控制包：去除可选 FA CC 前缀。
        if (req->length >= 2 && value[0] == 0xFA && value[1] == 0xCC)
            status = ota_ctrl_handle(value + 2, req->length - 2, con_idx);
        else
            status = ota_ctrl_handle(value, req->length, con_idx);
    }
    else if (req->att_idx == 2)
    {
        if (req->length == 2)
            memcpy(&ota_env.cccd_config, value, req->length);
        else
            status = 1;
    }
    else if (req->att_idx == 4)
    {
        if (con_idx == ota_env.conidx)
            ota_data_write(value, req->length);
        else
            status = 1;
    }
    *req->return_status = status;
}
