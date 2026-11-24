#pragma once

#include <stdint.h>

/* The power management state in g_pm, 1168 bytes. byte448 is copied into
 * the beacon filter field of BSSID 2 by hal_pwr and hal_mac. */
struct pm {
    uint8_t pad0[14];
    uint8_t byte14;
    uint8_t pad15[29];
    uint32_t word44;
    uint32_t word48;
    uint8_t pad52[228];
    uint32_t word280;
    uint8_t pad284[164];
    uint8_t byte448;
    uint8_t pad449[719];
};

extern struct pm g_pm;
