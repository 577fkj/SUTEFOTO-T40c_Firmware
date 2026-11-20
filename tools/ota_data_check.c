// Staging boundaries, sequential packets, duplicate/short rejection and header authentication.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "recovery/ota/ota_data.c"

struct ota_env ota_env;
uint8_t ota_new_sector, ota_progress;
static uint8_t flash[OTA_IMAGE_MAX_SIZE + 16];
static unsigned writes, decryptions;
void ota_tick_refresh(void) {}
void ota_state_set(uint32_t state) { ota_env.state = (uint8_t)state; }
void AES_CBC_decrypt_buffer(struct AES_ctx *ctx, uint8_t *buf, size_t length)
{
    assert(ctx == &ota_aes_ctx && buf == seg_buf && length == ota_env.segment_len);
    ++decryptions;
}
void spi_flash_multi_io_page_program(uint32_t offset, uint8_t *data, uint16_t length)
{
    offset -= OTA_APP_BASE - OTA_FLASH_BASE;
    assert(offset + length <= ota_env.image_size);
    assert((offset & 255u) + length <= 256);
    memcpy(flash + offset, data, length);
    ++writes;
}
static void setup(unsigned segment, unsigned size)
{
    memset(&ota_env, 0, sizeof ota_env);
    memset(flash, 0xff, sizeof flash);
    ota_env.state = OTA_STATE_BUSY;
    ota_env.image_base = OTA_APP_BASE;
    ota_env.image_size = size;
    ota_env.segment_len = (uint16_t)segment;
    ota_new_sector = 1;
    ota_progress = writes = decryptions = 0;
}
int main(void)
{
    static const unsigned sizes[] = {1, 127, 128, 129, 3968, 4096, 4097, OTA_IMAGE_MAX_SIZE};
    static const unsigned segments[] = {64, 128, 256, 512};
    uint8_t packet[513];
    for (unsigned k = 0; k < sizeof segments / sizeof *segments; ++k) {
        unsigned n = segments[k];
        for (unsigned i = 0; i < sizeof sizes / sizeof *sizes; ++i) {
            setup(n, sizes[i]);
            for (unsigned pos = 0; pos < sizes[i] + n; pos += n) {
                unsigned seg = pos % 4096 / n;
                if (pos % 4096 == 0) {
                    ota_env.current_sector = (uint16_t)(pos / 4096);
                    ota_new_sector = 1;
                    memset(ota_env.ack, 0, sizeof ota_env.ack);
                }
                memset(packet, 0, sizeof packet);
                packet[0] = (uint8_t)seg;
                if (pos == 0) memcpy(packet + 1, &ota_env.image_size, 4);
                else for (unsigned j = 0; j < n; ++j) packet[j + 1] = (uint8_t)((pos - n + j) * 7);
                unsigned before = decryptions;
                ota_data_write(packet, (uint16_t)n); // Truncation cannot change CBC state.
                assert(decryptions == before);
                ota_data_write(packet, (uint16_t)(n + 1));
                assert(decryptions == before + 1 && ota_env.ack[25] == seg);
                ota_data_write(packet, (uint16_t)(n + 1)); // Retransmit is idempotent.
                assert(decryptions == before + 1);
            }
            assert(ota_progress == 100);
            for (unsigned j = 0; j < sizes[i]; ++j) assert(flash[j] == (uint8_t)(j * 7));
            for (unsigned j = sizes[i]; j < sizeof flash; ++j) assert(flash[j] == 0xff);
        }
    }
    setup(128, 4097);
    memset(packet, 0, sizeof packet);
    packet[0] = 255;
    ota_data_write(packet, 129);
    assert(decryptions == 0 && writes == 0);
    packet[0] = 0; packet[1] = 1; // Mismatched authenticated size.
    ota_data_write(packet, 129);
    assert(ota_env.state == OTA_STATE_TIMEOUT && writes == 0 && ota_env.ack[26] == 0);
    setup(0, 4097);
    ota_data_write(packet, 0);
    assert(decryptions == 0);
    setup(128, 4097);
    ota_env.state = OTA_STATE_IDLE;
    ota_data_write(packet, 129);
    assert(decryptions == 0);
    setup(128, 4097);
    ota_env.image_base = 0x1807c000;
    ota_data_write(packet, 129);
    assert(decryptions == 0 && writes == 0);
    puts("ota_data_check: staging, tail, replay and malformed packet checks passed");
    return 0;
}
