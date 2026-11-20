// Replay the Python client's writes through the real C OTA receiver and crypto.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "prf_fotas.h"
#include "recovery/ota/ota_ctrl.c"
#include "recovery/ota/ota_data.c"
#include "recovery/ota/ota_verify.c"
#include "recovery/ota/ota_keys.c"
#include "recovery/ota/pub_key.c"
#include "third_party/tiny_aes/aes.c"

static uint8_t flash[OTA_IMAGE_MAX_SIZE];
static struct fota_copy_info copied;
static unsigned copy_count;
uint32_t bsp_sys_tick_ms(void) { return 0; }
void ls_assert(const char *expr, const char *file, int line)
{
    fprintf(stderr, "%s:%d: %s\n", file, line, expr);
    abort();
}
void ota_send_indication(uint8_t con_idx, const uint8_t *data, uint16_t length)
{
    (void)con_idx; (void)data; (void)length;
}
static unsigned offset_checked(uint32_t offset, unsigned length)
{
    offset -= OTA_APP_BASE - OTA_FLASH_BASE;
    assert(offset <= sizeof flash && length <= sizeof flash - offset);
    return offset;
}
void spi_flash_sector_erase(uint32_t offset)
{
    memset(flash + offset_checked(offset, 4096), 0xff, 4096);
}
void spi_flash_multi_io_page_program(uint32_t offset, uint8_t *data, uint16_t length)
{
    assert((offset & 255u) + length <= 256);
    memcpy(flash + offset_checked(offset, length), data, length);
}
void spi_flash_quad_io_read(uint32_t offset, uint8_t *data, uint16_t length)
{
    memcpy(data, flash + offset_checked(offset, length), length);
}
void bsp_sys_wdt_feed(void) {}
bool bsp_boot_begin_ota(void) { return true; }
bool bsp_boot_commit_app(uint32_t size, const uint8_t digest[32], const uint8_t signature[64])
{
    (void)digest; (void)signature;
    if (!bsp_boot_vectors_valid(OTA_APP_BASE, size)) return false;
    copied.fw_copy_size = size;
    ++copy_count;
    return true;
}
bool bsp_boot_vectors_valid(uint32_t address, uint32_t size)
{
    uint32_t vectors[2]; memcpy(vectors, flash, sizeof vectors);
    return address == OTA_APP_BASE && vectors[0] <= 0xc000 && (vectors[0] & 7u) == 0 &&
        (vectors[1] & 1u) && vectors[1] - address < size;
}

int main(int argc, char **argv)
{
    assert(argc == 3);
    FILE *input = fopen(argv[1], "rb");
    assert(input);
    memset(flash, 0xff, sizeof flash);
    uint8_t header[3], packet[513];
    while (fread(header, 1, 3, input) == 3) {
        uint16_t length = (uint16_t)(header[1] | (unsigned)header[2] << 8);
        assert(length <= sizeof packet && fread(packet, 1, length, input) == length);
        uint8_t status;
        struct gatt_server_write_req req = {
            .value = packet, .length = length, .att_idx = header[0], .return_status = &status,
        };
        ota_write_req_ind(&req, 0);
    }
    assert(feof(input));
    fclose(input);
    if (copy_count != 1 || ota_env.state != OTA_STATE_DONE)
        return 2;
    FILE *output = fopen(argv[2], "wb");
    assert(output);
    assert(fwrite(flash, 1, copied.fw_copy_size, output) == copied.fw_copy_size);
    fclose(output);
    return 0;
}
