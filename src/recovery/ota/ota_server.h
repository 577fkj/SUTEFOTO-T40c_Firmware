#pragma once
// Recovery-only service 0x2600: control 0x7000, data 0x7001.
#include <stdbool.h>
#include <stdint.h>
struct gatt_server_write_req;
struct AES_ctx;
enum { OTA_STATE_IDLE, OTA_STATE_BUSY, OTA_STATE_TIMEOUT, OTA_STATE_DONE, OTA_STATE_MAX };

struct ota_env {
    uint8_t  state;
    uint8_t  signature[64];
    uint8_t  digest[32];
    uint32_t image_base;
    uint32_t image_size;
    uint16_t segment_len;
    uint16_t start_hdl;
    uint16_t current_sector;
    uint16_t cccd_config;
    uint8_t  ack[27];
    uint8_t  conidx;
};
extern struct ota_env ota_env;
extern struct AES_ctx ota_aes_ctx;
extern uint8_t ota_new_sector, ota_progress;

void ota_add_service(void);
void ota_server_init(uint16_t start_hdl);
void ota_read_req_ind(uint8_t att_idx, uint8_t con_idx);
void ota_write_req_ind(const struct gatt_server_write_req *req, uint8_t con_idx);
void ota_send_indication(uint8_t con_idx, const uint8_t *data, uint16_t length);
uint8_t ota_state_get(void);
void ota_state_set(uint32_t state);
void ota_tick_refresh(void);
uint8_t ota_progress_get(void);
bool ota_start_timeout(void);
bool ota_done_timeout(void);
uint8_t ota_countdown_sec(void);
// 00/01: signature/digest fragments; 0A: random CBC IV; 02: base,size+256,segment.
// 04: next sequential transport sector; 05: integrity; 07: verify + commit; 2B/2D: version/entry.
// Base 0 or legacy 0x18058000 selects the sole APP bank; arbitrary destinations are rejected.
uint8_t ota_ctrl_handle(const uint8_t *pkt, uint16_t length, uint8_t con_idx);
void ota_data_write(const uint8_t *value, uint16_t length);
bool fw_signature_check(const uint8_t *digest, const uint8_t *signature);
bool fw_digest_verify(void);
