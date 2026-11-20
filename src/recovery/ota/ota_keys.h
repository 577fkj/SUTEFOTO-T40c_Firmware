#pragma once
// OTA：AES-256 密钥、CBC IV 初值、项目自己的 ECDSA P-256 验签公钥，各只定义一处。
#include <stdint.h>

// AES-256 密钥，32 字节（原固件 0x18055768，只读区）。定义在 ota_keys.c。
extern const uint8_t ota_aes_key[32];

// CBC IV 初值，16 字节。原固件放在 .data（RAM 0x14EC，上电时从镜像 0x18034E68 拷出），固件从不改写它；照原样不加 const。
// 服务初始化及每次开始 OTA 时传给 AES_init_ctx_iv。定义在 ota_keys.c。
extern uint8_t ota_aes_iv[16];

// ECDSA P-256 验签公钥，64 字节：X ‖ Y，各 32 字节、高字节在前（原固件 0x18055788）。
// 原样传给 uECC_verify / uECC_valid_public_key（SDK 的 uECC 是 uECC_VLI_NATIVE_LITTLE_ENDIAN = 0，字节串按大端解释）。
// 定义只在 pub_key.c（D2）；别处一律经这个声明引用，不许再写一份数值。
extern const uint8_t fotas_pub_key[64];
