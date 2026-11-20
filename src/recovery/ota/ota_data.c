// 0x7001: continuous CBC stream; the first segment contains size + digest.
#include <stdint.h>
#include <string.h>
#include "third_party/tiny_aes/aes.h"
#include "spi_flash.h"
#include "config/app_config.h"
#include "recovery/ota/ota_server.h"

struct AES_ctx ota_aes_ctx;
static uint8_t seg_buf[512];

void ota_data_write(const uint8_t *value, uint16_t length)
{
    uint16_t n = ota_env.segment_len;
    if (ota_env.state != OTA_STATE_BUSY ||
        (n != 64 && n != 128 && n != 256 && n != 512) || length != n + 1)
        return;
    uint8_t seg = value[0];
    if (seg >= 4096u / n || (ota_new_sector ? seg != 0 :
        (ota_env.ack[26] != 0x80 || seg != ota_env.ack[25] + 1)))
        return;
    uint32_t stream_offset = (uint32_t)ota_env.current_sector * 4096u + (uint32_t)seg * n;
    if (ota_env.image_base != OTA_APP_BASE || ota_env.image_size == 0 ||
        ota_env.image_size > OTA_IMAGE_MAX_SIZE || stream_offset >= ota_env.image_size + n)
        return;

    ota_tick_refresh();
    memcpy(seg_buf, value + 1, n);
    AES_CBC_decrypt_buffer(&ota_aes_ctx, seg_buf, n);
    if (stream_offset == 0) {
        uint32_t size;
        memcpy(&size, seg_buf, sizeof size);
        // The encrypted header must match the authenticated metadata.
        if (size != ota_env.image_size || memcmp(seg_buf + 4, ota_env.digest, 32) != 0) {
            ota_state_set(OTA_STATE_TIMEOUT);
            return;
        }
    } else {
        uint32_t offset = stream_offset - n;
        uint32_t remaining = ota_env.image_size - offset;
        if (remaining < n)
            n = (uint16_t)remaining;
        ota_progress = (uint8_t)((offset + n) * 100u / ota_env.image_size);
        offset += OTA_APP_BASE - OTA_FLASH_BASE;
        uint8_t *data = seg_buf;
        while (n != 0) {
            uint16_t count = 256u - (offset & 255u);
            if (count > n)
                count = n;
            spi_flash_multi_io_page_program(offset, data, count);
            offset += count;
            data += count;
            n -= count;
        }
    }
    ota_new_sector = 0;
    ota_env.ack[seg >> 3] |= (uint8_t)(1u << (seg & 7));
    ota_env.ack[25] = seg;
    ota_env.ack[26] = 0x80;
}
