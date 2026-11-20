#pragma once
// tiny-AES-c（kokke/tiny-AES-c，公有领域）里原固件用到的那一部分：AES-256 的 CBC 解密（F42）。名字与上游一致。
#include <stddef.h>
#include <stdint.h>

#define AES_BLOCKLEN    16      // 分组长度，字节
#define AES_KEYLEN      32      // AES-256 的密钥长度，字节
#define AES_keyExpSize  240     // 展开后的轮密钥字节数：16 × (14 轮 + 1)

// 原固件的 ota_aes_ctx（RAM 0x9ADC，256 字节）：轮密钥在 +0，IV 在 +240（AES_init_ctx_iv 0x18039FD0 里 memcpy 的目的地址）。
struct AES_ctx {
    uint8_t RoundKey[AES_keyExpSize];
    uint8_t Iv[AES_BLOCKLEN];
};

// 原固件里 aes.c 的全部内容（上游同名的 static 函数和表，实现时逐个对上）：
//   KeyExpansion 0x1803C964、AddRoundKey 0x18039FE8、InvSubBytes 0x1803C93C、InvShiftRows 0x1803C908、
//   InvMixColumns 0x1803C554（Multiply 是宏，所以有 948 字节）、xtime 0x1804CD28、XorWithIv 0x1803FEA8；
//   InvCipher 被内联进 0x18039F50。
//   表：sbox 0x180557C8（256 字节）、rsbox 0x180558C8（256 字节）、Rcon 0x180559C8（11 字节）。
// 加密一侧（Cipher、SubBytes、ShiftRows、MixColumns、AES_CBC_encrypt_buffer）以及 ECB、CTR 原固件里没有，不写。

// 0x18039FD0：把 key（AES_KEYLEN 字节）展开进 ctx->RoundKey，再把 iv（AES_BLOCKLEN 字节）拷进 ctx->Iv。
void AES_init_ctx_iv(struct AES_ctx *ctx, const uint8_t *key, const uint8_t *iv);

// 0x18039F50：就地解密 buf。length：字节数，必须是 16 的倍数（不检查；0 时什么都不做）。
// 逐块：先存下密文块 → InvCipher → 与 ctx->Iv 异或 → 把存下的密文块放进 ctx->Iv。
// 所以返回后 ctx->Iv 是最后一个密文块，下一次调用接着同一条 CBC 链解密（OTA 的数据段靠这一点跨段连续解密）。
void AES_CBC_decrypt_buffer(struct AES_ctx *ctx, uint8_t *buf, size_t length);
