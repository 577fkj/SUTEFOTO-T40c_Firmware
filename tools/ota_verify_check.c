// OTA 验签与摘要自检：scons host-test 用 python-ecdsa 现生成测试密钥、镜像、签名与独立摘要。
#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "config/app_config.h"
#include "recovery/ota/ota_server.h"
#include "recovery/ota/ota_keys.h"

struct ota_env ota_env;
enum { IMAGE_SIZE = 641 };
static struct {
    uint8_t image[IMAGE_SIZE];
    uint8_t digest[32];
    uint8_t signature[64];
    uint8_t public_key[64];
    uint8_t changed_digest[32];
    uint8_t empty_digest[32];
} vectors;
static uint8_t flash[0x80000];
static unsigned flash_reads;

static void fake_spi_flash_quad_io_read(uint32_t offset, uint8_t *data, uint16_t length)
{
    // 0x18043078：offset 逐块递增，r2 是 64 或最后剩余的字节数。
    uint32_t remaining = ota_env.image_size - flash_reads * 64u;
    assert(offset == ota_env.image_base - OTA_FLASH_BASE + flash_reads * 64u);
    assert(length == (remaining > 64u ? 64u : remaining));
    assert(length != 0 && length <= 64u);
    assert(offset <= sizeof flash && length <= sizeof flash - offset);
    memcpy(data, flash + offset, length);
    ++flash_reads;
}

#define fotas_pub_key vectors.public_key
#define spi_flash_quad_io_read fake_spi_flash_quad_io_read
#include "recovery/ota/ota_verify.c"
#undef spi_flash_quad_io_read
#undef fotas_pub_key
#include "recovery/ota/pub_key.c"

int main(int argc, char **argv)
{
    assert(argc == 2);
    FILE *input = fopen(argv[1], "rb");
    assert(input != NULL);
    assert(fread(&vectors, 1, sizeof vectors, input) == sizeof vectors);
    assert(fgetc(input) == EOF && !ferror(input));
    assert(fclose(input) == 0);

    assert(uECC_valid_public_key(vectors.public_key, uECC_secp256r1()) == 1);
    assert(uECC_valid_public_key(fotas_pub_key, uECC_secp256r1()) == 1);
    assert(fw_signature_check(vectors.digest, vectors.signature));
    uint8_t signature[64];
    memcpy(signature, vectors.signature, sizeof signature);
    signature[33] ^= 0x80;
    assert(!fw_signature_check(vectors.digest, signature));

    ota_env.image_base = OTA_APP_BASE;
    ota_env.image_size = IMAGE_SIZE;
    memcpy(ota_env.digest, vectors.digest, sizeof ota_env.digest);
    memcpy(flash + OTA_APP_BASE - OTA_FLASH_BASE, vectors.image, IMAGE_SIZE);
    assert(fw_digest_verify());
    assert(flash_reads == 11); // 原固件：10 次 64 字节，尾块 1 字节。

    flash[OTA_APP_BASE - OTA_FLASH_BASE + 100] ^= 1;
    flash_reads = 0;
    assert(!fw_digest_verify());
    assert(!fw_signature_check(vectors.changed_digest, vectors.signature));

    // 原固件允许镜像恰好到暂存区末端（offset + size == 0x7C000）。
    ota_env.image_base = OTA_APP_BASE + OTA_IMAGE_MAX_SIZE - IMAGE_SIZE;
    memcpy(flash + ota_env.image_base - OTA_FLASH_BASE, vectors.image, IMAGE_SIZE);
    flash_reads = 0;
    assert(fw_digest_verify() && flash_reads == 11);

    const uint32_t invalid[][2] = {
        {OTA_APP_BASE, OTA_IMAGE_MAX_SIZE + 1u},
        {OTA_APP_BASE, UINT32_MAX},
        {OTA_APP_BASE - 1u, IMAGE_SIZE},
        {OTA_APP_BASE + OTA_IMAGE_MAX_SIZE + 1u, IMAGE_SIZE},
        {OTA_APP_BASE + OTA_IMAGE_MAX_SIZE - 1u, IMAGE_SIZE},
        {OTA_FLASH_BASE - 1u, IMAGE_SIZE},
    };
    for (unsigned i = 0; i < sizeof invalid / sizeof invalid[0]; ++i) {
        ota_env.image_base = invalid[i][0];
        ota_env.image_size = invalid[i][1];
        flash_reads = 0;
        assert(!fw_digest_verify() && flash_reads == 0);
    }

    // 0x18043068/0x18043092：零长度在合法基址上仍终结 SHA-256，不读 flash。
    ota_env.image_base = OTA_APP_BASE + OTA_IMAGE_MAX_SIZE;
    ota_env.image_size = 0;
    memcpy(ota_env.digest, vectors.empty_digest, sizeof ota_env.digest);
    assert(fw_digest_verify() && flash_reads == 0);
    ota_env.digest[0] ^= 1;
    assert(!fw_digest_verify() && flash_reads == 0);

    puts("ota_verify_check: fresh P-256 signature, tampering, 64+1 reads, bounds and empty image passed");
    return 0;
}
