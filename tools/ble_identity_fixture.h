#include "bsp/bsp_identity.c"

static uint8_t identity_uid[16] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
static uint8_t stored_mac[6], stack_mac[6];
static bool stored_mac_valid;
static unsigned mac_writes;

void spi_flash_read_unique_id(uint8_t uid[16]) { memcpy(uid, identity_uid, 16); }
uint8_t nvds_get(uint8_t tag, uint8_t *length, uint8_t *value)
{
    assert(tag == 1 && *length >= 6);
    if (!stored_mac_valid) return 1;
    *length = 6;
    memcpy(value, stored_mac, 6);
    return 0;
}
void dev_manager_set_mac_addr(uint8_t *address)
{
    memcpy(stored_mac, address, 6);
    stored_mac_valid = true;
    ++mac_writes;
}
void dev_manager_get_identity_bdaddr(uint8_t *address, bool *random)
{ memcpy(address, stack_mac, 6); *random = true; }

static void check_uid_derivation(void)
{
    static const uint8_t expected[6] = {0xbe, 0x45, 0xcb, 0x26, 0x05, 0xff};
    uint8_t first[6], again[6];
    assert(bsp_identity_addr_needs_update(first));
    assert(!memcmp(first, expected, 6)); // Independent hashlib SHA-256 fixture.
    assert(bsp_identity_addr_needs_update(again) && !memcmp(first, again, 6));
    for (unsigned i = 0; i < sizeof identity_uid; ++i) {
        identity_uid[i] ^= 1;
        assert(bsp_identity_addr_needs_update(again));
        assert(memcmp(first, again, 6) && (again[5] & 0xc0) == 0xc0);
        identity_uid[i] ^= 1;
    }
    assert(!mac_writes); // Derivation and comparison never write by themselves.
}
