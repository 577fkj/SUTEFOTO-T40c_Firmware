#pragma once
#include <stdbool.h>
#include <stdint.h>

struct recovery_power_key { bool released, down; uint32_t started; };

static inline bool recovery_key_held(struct recovery_power_key *key, bool pressed, uint32_t now)
{
    if (!pressed) { key->released = true; key->down = false; }
    else if (key->released) {
        if (!key->down) { key->started = now; key->down = true; }
        else if (now - key->started >= 1500u) {
            key->released = key->down = false;
            return true;
        }
    }
    return false;
}
