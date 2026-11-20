// Recovery OTA：ECDSA P-256 验签与唯一 APP 分区的 SHA-256 读回校验。
#include <string.h>

#include "config/app_config.h"
#include "recovery/ota/ota_keys.h"
#include "recovery/ota/ota_server.h"
#include "spi_flash.h"
#include "uECC.h"
#include "tinycrypt/sha256.h"

// 0x180430B8（32 字节）：uECC_verify(fotas_pub_key, digest, 0x20, signature, uECC_secp256r1())。
// 原固件里曲线取自被内联的辅助函数 0x1804A7D8（返回 &uecc_curve_p256）。签名 r ‖ s、公钥 X ‖ Y
// 都是大端字节串（SDK 的 uECC_VLI_NATIVE_LITTLE_ENDIAN = 0）。通过返回 1（真）。
bool fw_signature_check(const uint8_t *digest, const uint8_t *signature)
{
    return uECC_verify(fotas_pub_key, digest, 0x20u, signature, uECC_secp256r1()) != 0;
}

// 先检查 APP 边界，再每次读取最多 64 字节计算摘要。
bool fw_digest_verify(void)
{
    struct tc_sha256_state_struct hash;
    uint8_t chunk[64];
    uint8_t digest[TC_SHA256_DIGEST_SIZE];
    uint32_t offset;
    uint32_t remain;

    tc_sha256_init(&hash);
    remain = ota_env.image_size;
    offset = ota_env.image_base - OTA_FLASH_BASE;
    if (remain > OTA_IMAGE_MAX_SIZE || offset < OTA_APP_BASE - OTA_FLASH_BASE ||
        offset > OTA_APP_BASE - OTA_FLASH_BASE + OTA_IMAGE_MAX_SIZE ||
        offset + remain > OTA_APP_BASE - OTA_FLASH_BASE + OTA_IMAGE_MAX_SIZE)
        return false;
    while (remain != 0)
    {
        uint16_t n;
        if (remain <= 0x40)
        {
            n = (uint16_t)remain;   // 原固件 (unsigned __int16)v0：int 截断，remain ≤ 0x40 时等值
            remain = 0;
        }
        else
        {
            n = 64;
            remain -= 64;
        }
        spi_flash_quad_io_read(offset, chunk, n);
        tc_sha256_update(&hash, chunk, n);
        offset += n;
    }
    tc_sha256_final(digest, &hash);
    return memcmp(digest, ota_env.digest, TC_SHA256_DIGEST_SIZE) == 0;
}
