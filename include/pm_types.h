#pragma once

#include <stdint.h>

/* The power management state in g_pm, 1168 bytes. byte448 is copied into
 * bits 16 to 26 of WIFI_MAC_REG_0014 when the broadcast wakeup changes. */
struct pm {
    uint8_t pad0[448];
    uint8_t byte448;
    uint8_t pad449[719];
};

extern struct pm g_pm;
