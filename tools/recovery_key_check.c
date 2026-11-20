#include <assert.h>
#include <stdio.h>
#include "recovery/power_key.h"

int main(void)
{
    struct recovery_power_key key = {0};
    assert(!recovery_key_held(&key, true, 0));
    assert(!recovery_key_held(&key, true, 5000)); // Entry hold never exits Recovery.
    assert(!recovery_key_held(&key, false, 6000));
    assert(!recovery_key_held(&key, true, 6001));
    assert(!recovery_key_held(&key, true, 7500));
    assert(recovery_key_held(&key, true, 7501));
    assert(!recovery_key_held(&key, true, 10000));
    assert(!recovery_key_held(&key, false, UINT32_MAX - 1000));
    assert(!recovery_key_held(&key, true, UINT32_MAX - 1000));
    assert(recovery_key_held(&key, true, 499));
    puts("recovery_key_check: power key timing and rollover passed");
}
