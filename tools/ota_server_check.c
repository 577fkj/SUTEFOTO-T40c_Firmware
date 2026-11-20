#include <assert.h>
#include <stdio.h>
#include "recovery/ota/ota_server.c"
struct ota_env ota_env;
struct AES_ctx ota_aes_ctx;
const uint8_t ota_aes_key[32] = {0};
uint8_t ota_aes_iv[16];
static unsigned added, registered, sent, reads;
void dev_manager_add_service(struct svc_decl *svc)
{ assert(svc->nb_att == 5 && svc->att[4].s.max_len == 516); ++added; }
void AES_init_ctx_iv(struct AES_ctx *ctx, const uint8_t *key, const uint8_t *iv)
{ assert(ctx == &ota_aes_ctx && key == ota_aes_key && iv == ota_aes_iv); }
void gatt_manager_svc_register(uint16_t h, uint8_t n, struct gatt_svc_env *svc)
{ assert(h == 20 && n == 5 && svc == &ota_svc_env); ++registered; }
uint16_t gatt_manager_get_svc_att_handle(struct gatt_svc_env *svc, uint8_t index)
{ assert(svc == &ota_svc_env); return 20 + index; }
void gatt_manager_server_send_indication(uint8_t idx, uint16_t h, uint8_t *data, uint16_t n, uint16_t *transaction)
{ assert(idx == 3 && h == 21 && n == 1 && *data == 7 && *transaction == sent); ++sent; }
void gatt_manager_server_read_req_reply(uint8_t idx, uint16_t h, uint8_t status, uint8_t *data, uint16_t n)
{ assert(idx == 3 && !status && ((h == 22 && n == 2 && data == (uint8_t *)&ota_env.cccd_config) ||
    (h == 24 && n == 27 && data == ota_env.ack))); ++reads; }
int main(void)
{
    ota_add_service(); ota_server_init(20);
    uint8_t value = 7;
    ota_send_indication(3, &value, 1); ota_send_indication(3, &value, 1);
    ota_read_req_ind(2, 3); ota_read_req_ind(4, 3);
    assert(added == 1 && registered == 1 && sent == 2 && reads == 2);
    puts("ota_server_check: Recovery service, indication sequence and read replies passed");
}
