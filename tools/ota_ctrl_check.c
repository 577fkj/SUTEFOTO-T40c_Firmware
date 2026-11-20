// Recovery OTA control: authenticated entry, single-bank writes, commit failures and protocol timing.
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "recovery/ota/ota_keys.h"

// ---- 假函数与可编状态（ota_ctrl.c 属本单元，直接编入；ota_data.c 不是）----
static uint32_t fake_tick32;
static uint8_t fake_sig_ok;           // fw_signature_check 的返回值
static uint8_t fake_digest_ok;        // fw_digest_verify 的返回值
static uint32_t erase_offsets[36];
static unsigned erase_count;
static uint8_t commit_called;
static uint32_t committed_size;
static bool begin_ok, commit_ok;
static unsigned ind_count;
static uint8_t ind_data[8][27];
static uint16_t ind_len[8];
static unsigned data_write_count;
static const uint8_t *data_write_value;
static uint16_t data_write_length;
static uint8_t ind_conidx[8];
static unsigned ls_assert_count;

static uint32_t fake_bsp_sys_tick_ms(void) { return fake_tick32; }
static void fake_ota_send_indication(uint8_t con_idx, const uint8_t *data, uint16_t length)
{
    assert(ind_count < 8);
    ind_conidx[ind_count] = con_idx;
    assert(length <= sizeof ind_data[0]);
    memcpy(ind_data[ind_count], data, length);
    ind_len[ind_count] = length;
    ind_count++;
}
static bool fake_fw_signature_check(const uint8_t *digest, const uint8_t *signature)
{
    (void)digest; (void)signature;
    return fake_sig_ok;
}
static bool fake_fw_digest_verify(void) { return fake_digest_ok; }
static void fake_spi_flash_sector_erase(uint32_t offset)
{
    assert(erase_count < 36);
    erase_offsets[erase_count++] = offset;
}
bool bsp_boot_begin_ota(void) { return begin_ok; }
void bsp_sys_wdt_feed(void) {}
bool bsp_boot_commit_app(uint32_t size, const uint8_t digest[32], const uint8_t signature[64])
{
    (void)digest; (void)signature;
    commit_called = 1;
    committed_size = size;
    return commit_ok;
}
static void fake_ls_assert(const char *expr, const char *file, int line)
{
    ls_assert_count++;
    printf("ls_assert: %s at %s:%d\n", expr, file, line);
}
static void fake_ota_data_write(const uint8_t *value, uint16_t length)
{
    data_write_count++;
    data_write_value = value;
    data_write_length = length;
}

// 用宏把依赖换成假函数，再编入被测实现（写 req 时 ota_data_write/ota_send_indication 等
// 都是 ota_ctrl.c 的外部符号，主机上必须可编）。
#define bsp_sys_tick_ms fake_bsp_sys_tick_ms
#define ota_send_indication fake_ota_send_indication
#define fw_signature_check fake_fw_signature_check
#define fw_digest_verify fake_fw_digest_verify
#define spi_flash_sector_erase fake_spi_flash_sector_erase
#define ls_assert fake_ls_assert
#define ota_data_write fake_ota_data_write
#include "recovery/ota/ota_ctrl.c"
#undef bsp_sys_tick_ms
#undef ota_send_indication
#undef fw_signature_check
#undef fw_digest_verify
#undef spi_flash_sector_erase
#undef ls_assert
#undef ota_data_write

#include "third_party/tiny_aes/aes.c"
#include "recovery/ota/ota_keys.c"
struct AES_ctx ota_aes_ctx;

// 构造一次写请求：value 拷进 0 页缓冲，att_idx、con_idx 可配；返回 *return_status
static uint8_t do_write(uint8_t att_idx, const uint8_t *value, uint16_t length, uint8_t con_idx)
{
    uint8_t status = 0xAA;
    struct gatt_server_write_req req = {
        .value = value,
        .return_status = &status,
        .length = length,
        .att_idx = att_idx,
    };
    ota_write_req_ind(&req, con_idx);
    return status;
}

static void reset_all(void)
{
    memcpy(session_iv, ota_aes_iv, AES_BLOCKLEN);
    session_iv_received = true;
    memset(&ota_env, 0, sizeof ota_env);
    ota_new_sector = 0;
    ota_progress = 0;
    ota_last_tick = 0;
    ota_done_base = 0;
    fake_tick32 = 0;
    ls_assert_count = 0;
    fake_sig_ok = 1;
    fake_digest_ok = 1;
    erase_count = 0;
    commit_called = 0;
    begin_ok = commit_ok = true;
    ind_count = 0;
    data_write_count = 0;
    data_write_value = NULL;
    data_write_length = 0;
}

int main(void)
{
    static const uint8_t fa_cc[2] = { 0xFA, 0xCC };
    uint8_t pkt[24];

    // ---- op 0x2B 查版本：应答 FA CC 2C 80 + "40C_V2.2"（8 字节 → 总长 12），
    // 带 / 不带 FA CC 前缀结果相同（emu：两次都是 b'\xfa\xcc,\x8040C_V2.2'，len 12）----
    pkt[0] = 0x2B;
    reset_all();
    assert(do_write(1, pkt, 1, 7) == 0);
    assert(ind_count == 1 && ind_len[0] == 4 + strlen(APP_VERSION_STR));
    assert(memcmp(ind_data[0], "\xFA\xCC\x2C\x80" APP_VERSION_STR, 4 + strlen(APP_VERSION_STR)) == 0);

    reset_all();
    memcpy(pkt, fa_cc, 2);
    pkt[2] = 0x2B;
    assert(do_write(1, pkt, 3, 7) == 0);
    assert(ind_count == 1 && ind_len[0] == 4 + strlen(APP_VERSION_STR));
    assert(memcmp(ind_data[0], "\xFA\xCC\x2C\x80" APP_VERSION_STR, 4 + strlen(APP_VERSION_STR)) == 0);

    // Recovery entry is accepted without power or battery telemetry.
    reset_all();
    pkt[0] = 0x2D;
    assert(do_write(1, pkt, 1, 7) == 0);
    assert(ind_count == 1 && ind_len[0] == 4);
    assert(memcmp(ind_data[0], "\xFA\xCC\x2E\x80", 4) == 0);

    reset_all();
    begin_ok = false;
    memset(pkt, 0, sizeof pkt); pkt[0] = 2; pkt[6] = 0x11; pkt[9] = 128;
    assert(do_write(1, pkt, 11, 7) == 0 && ind_data[0][3] == 3);
    assert(!erase_count && ota_env.state == OTA_STATE_IDLE);
    reset_all();
    commit_ok = false;
    ota_env.state = OTA_STATE_BUSY; ota_env.conidx = 7;
    memset(pkt, 0, sizeof pkt); pkt[0] = 7; pkt[1] = 7;
    assert(do_write(1, pkt, 17, 7) == 1 && ota_env.state == OTA_STATE_BUSY);

    // Start and malformed requests: no erase before all checks pass.
    for (unsigned failure = 0; failure < 6; ++failure) {
        reset_all();
        memset(pkt, 0, sizeof pkt);
        pkt[0] = 2; pkt[6] = 0x11; pkt[9] = 128;
        if (failure == 0) fake_sig_ok = 0;
        if (failure == 1) pkt[9] = 0;
        if (failure == 2) pkt[6] = 0;
        if (failure == 3) begin_ok = false;
        if (failure == 4) { pkt[2] = 0xc0; pkt[3] = 7; pkt[4] = 0x18; }
        if (failure == 5) pkt[8] = 1;
        assert(do_write(1, pkt, 11, 7) == 0);
        assert(ind_count == 1 && ind_data[0][3] != 0);
        assert(erase_count == 0 && ota_env.state == OTA_STATE_IDLE);
    }
    reset_all();
    memset(pkt, 0, sizeof pkt);
    pkt[0] = 2; pkt[6] = 0x21; pkt[5] = 1; pkt[9] = 128;
    assert(do_write(1, pkt, 11, 7) == 0);
    assert(ota_env.state == OTA_STATE_BUSY && ota_env.image_size == 8193);
    assert(erase_count == 3 && erase_offsets[2] == 0x36000);
    assert(ind_count == 1 && ind_data[0][3] == 0);
    assert(memcmp(ota_aes_ctx.Iv, ota_aes_iv, 16) == 0);
    assert(do_write(1, pkt, 11, 7) == 1);
    pkt[0] = 4; pkt[1] = 0; pkt[2] = 0;
    assert(do_write(1, pkt, 3, 8) == 1); // Wrong connection.
    assert(do_write(1, pkt, 3, 7) == 0);
    assert(ota_new_sector == 1);
    assert(do_write(1, pkt, 3, 7) == 1); // Duplicate sector control.
    pkt[1] = 1;
    assert(do_write(1, pkt, 3, 7) == 1); // Previous sector incomplete.
    ota_env.ack[25] = 31; ota_env.ack[26] = 0x80;
    assert(do_write(1, pkt, 3, 7) == 0);
    assert(ota_env.current_sector == 1 && ota_env.ack[26] == 0);

    // No NULL result pointer; failed integrity or signature cannot schedule copy.
    for (unsigned valid = 0; valid < 3; ++valid) {
        reset_all();
        ota_env.state = OTA_STATE_BUSY; ota_env.conidx = 7;
        ota_env.image_size = 8193;
        fake_digest_ok = valid != 0;
        fake_sig_ok = valid != 1;
        pkt[0] = 5;
        assert(do_write(1, pkt, 1, 7) == 0);
        assert(ind_data[0][3] == (fake_digest_ok ? 0 : 0x80));
        memset(pkt, 0xff, sizeof pkt); // Client addresses must not select another partition.
        pkt[0] = 7; pkt[1] = 7;
        assert(do_write(1, pkt, 17, 7) == (valid == 2 ? 0 : 1));
        assert(commit_called == (valid == 2));
        if (valid == 2) {
            assert(committed_size == 8193);
            assert(ota_env.state == OTA_STATE_DONE);
        }
    }
    reset_all();
    memset(pkt, 0, sizeof pkt); pkt[0] = 7;
    assert(do_write(1, pkt, 17, 7) == 0);
    assert(ota_env.state == OTA_STATE_TIMEOUT && !commit_called);

    reset_all();
    assert(do_write(1, pkt, 0, 7) == 1);
    for (unsigned op = 0; op < 2; ++op) {
        pkt[0] = (uint8_t)op; pkt[1] = 1;
        memset(pkt + 2, 0xa5, 16);
        assert(do_write(1, pkt, 17, 7) == 1);
        assert(do_write(1, pkt, 18, 7) == 0);
        assert((op ? ota_env.digest[16] : ota_env.signature[16]) == 0xa5);
        pkt[1] = op ? 2 : 4;
        assert(do_write(1, pkt, 18, 7) == 1);
    }
    pkt[0] = 0xfa; pkt[1] = 0xcc;
    assert(do_write(1, pkt, 2, 7) == 1);
    assert(do_write(2, pkt, 1, 7) == 1);
    pkt[0] = 2; pkt[1] = 0;
    assert(do_write(2, pkt, 2, 7) == 0 && ota_env.cccd_config == 2);
    ota_env.conidx = 7;
    assert(do_write(4, pkt, 1, 7) == 0 && data_write_count == 1);
    assert(do_write(4, pkt, 1, 8) == 1 && data_write_count == 1);
    pkt[0] = 0xff;
    assert(do_write(1, pkt, 1, 7) == 1 && ls_assert_count == 0);

    // ---- 状态与计时函数（假 bsp_sys_tick_ms；期望取自原函数仿真）----
    // ota_state_get / ota_state_set（0x18046FBC / 0x18046FC8）
    reset_all();
    ota_state_set(OTA_STATE_BUSY);
    assert(ota_state_get() == OTA_STATE_BUSY);
    assert(ls_assert_count == 0);

    // 0x18046FCC 比较完整 r0；断言返回后 0x18046FDC 才存低 8 位，不能先截断。
    static const uint32_t state_inputs[] = {
        0, 1, 2, 3, 4, 0xFF, 0x100, 0x101, 0x103, 0x10000, 0xFFFFFFFFu
    };
    for (unsigned i = 0; i < sizeof state_inputs / sizeof state_inputs[0]; i++)
    {
        reset_all();
        ota_state_set(state_inputs[i]);
        assert(ls_assert_count == (unsigned)(state_inputs[i] >= OTA_STATE_MAX));
        assert(ota_state_get() == (uint8_t)state_inputs[i]);
    }

    // ota_tick_refresh（0x18047014）：0x14DC = 当前时刻
    reset_all();
    ota_state_set(OTA_STATE_BUSY);
    fake_tick32 = 12345;
    ota_tick_refresh();
    fake_tick32 = 12345 + OTA_START_TIMEOUT_MS - 1;
    assert(ota_start_timeout() == false);
    fake_tick32++;
    assert(ota_start_timeout() == true);   // 0x18046C48：BUSY 且 ≥ 10 s

    // 非 BUSY 不超时
    reset_all();
    ota_state_set(OTA_STATE_IDLE);
    fake_tick32 = 100000;
    assert(ota_start_timeout() == false);

    // ota_done_timeout（0x18046B94）：非 TIMEOUT/DONE 时刷新倒计时起点、返回假
    reset_all();
    ota_state_set(OTA_STATE_IDLE);
    fake_tick32 = 5000;
    assert(ota_done_timeout() == false);
    ota_state_set(OTA_STATE_TIMEOUT);
    fake_tick32 = 5000 + OTA_DONE_TIMEOUT_MS - 1;
    assert(ota_done_timeout() == false);
    fake_tick32++;
    assert(ota_done_timeout() == true);

    // ota_countdown_sec（0x18046C10）：6..0，越界钳到 0
    reset_all();
    fake_tick32 = 6000;
    ota_done_timeout();          // 状态 IDLE：刷新倒计时起点 = 6000
    ota_state_set(OTA_STATE_DONE);
    fake_tick32 = 6000;
    assert(ota_countdown_sec() == 6);
    fake_tick32 = 6000 + 1000;
    assert(ota_countdown_sec() == 5);
    fake_tick32 = 6000 + 5999;
    assert(ota_countdown_sec() == 0);   // (6000-5999)/1000 = 0
    fake_tick32 = 6000 + 5000;
    assert(ota_countdown_sec() == 1);
    fake_tick32 = 6000 + 4999;
    assert(ota_countdown_sec() == 1);   // (6000-4999)/1000 = 1001/1000 = 1
    fake_tick32 = 6000 + 6000;
    assert(ota_countdown_sec() == 0);
    fake_tick32 = 6000 + 10000;  // 超过 6 s：钳到 0
    assert(ota_countdown_sec() == 0);

    // 32 位时钟回绕（原函数：起点 0xFFFFF000，10 s / 6 s 的边界不变）
    reset_all();
    fake_tick32 = 0xFFFFF000u;
    ota_tick_refresh();
    ota_state_set(OTA_STATE_BUSY);
    fake_tick32 = 0xFFFFF000u + 9999u;
    assert(ota_start_timeout() == false);
    fake_tick32++;
    assert(ota_start_timeout() == true);
    ota_state_set(OTA_STATE_IDLE);
    fake_tick32 = 0xFFFFF000u;
    assert(ota_done_timeout() == false);
    ota_state_set(OTA_STATE_DONE);
    fake_tick32 = 0xFFFFF000u + 5999u;
    assert(ota_done_timeout() == false && ota_countdown_sec() == 0);
    fake_tick32++;
    assert(ota_done_timeout() == true && ota_countdown_sec() == 0);

    // ota_progress_get（0x18046C3C）
    reset_all();
    ota_progress = 77;
    assert(ota_progress_get() == 77);

    reset_all(); session_iv_received = false;
    memset(pkt, 0, sizeof pkt); pkt[0] = 2; pkt[6] = 0x11; pkt[9] = 128;
    assert(do_write(1, pkt, 11, 7) == 1 && !erase_count);
    uint8_t iv_packet[17]; memset(iv_packet, 0xa5, sizeof iv_packet); iv_packet[0] = 0x0a;
    assert(do_write(1, iv_packet, 16, 7) == 1);
    assert(do_write(1, iv_packet, 17, 7) == 0);
    assert(do_write(1, pkt, 11, 7) == 0 && !session_iv_received);
    assert(!memcmp(ota_aes_ctx.Iv, iv_packet + 1, 16));
    assert(do_write(1, iv_packet, 17, 7) == 1);

    printf("ota_ctrl_check: all assertions passed\n");
    return 0;
}
