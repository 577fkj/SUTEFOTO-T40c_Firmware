#pragma once
#include <stdbool.h>
#include <stdint.h>

// Derive the static BLE address; true means the SDK's stored MAC needs updating.
bool bsp_identity_addr_needs_update(uint8_t address[6]);
