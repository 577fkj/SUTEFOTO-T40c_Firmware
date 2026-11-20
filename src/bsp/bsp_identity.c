#include "bsp_identity.h"
#include <string.h>
#include "spi_flash.h"
#include "tinycrypt/sha256.h"

// SDK libfw.o: MAC tag 1, success 0; no public NVDS header is shipped.
extern uint8_t nvds_get(uint8_t tag, uint8_t *length, uint8_t *value);

bool bsp_identity_addr_needs_update(uint8_t address[6])
{
    uint8_t uid[16], digest[32], stored[6], length = sizeof stored;
    struct tc_sha256_state_struct hash;
    spi_flash_read_unique_id(uid);
    tc_sha256_init(&hash);
    tc_sha256_update(&hash, uid, sizeof uid);
    tc_sha256_final(digest, &hash);
    memcpy(address, digest, 6);
    address[5] |= 0xc0; // BLE addresses are little-endian; static random has MSBs 11.
    static const uint8_t zero_random[6] = {0, 0, 0, 0, 0, 0xc0};
    static const uint8_t ones_random[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
    if (!memcmp(address, zero_random, 6) || !memcmp(address, ones_random, 6))
        address[0] ^= 1;
    return nvds_get(1, &length, stored) != 0 || length != sizeof stored ||
           memcmp(address, stored, sizeof stored) != 0;
}
