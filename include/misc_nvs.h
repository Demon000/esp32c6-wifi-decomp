#pragma once

#include <stdint.h>

/* The settings of libcore kept in the "misc" namespace of NVS, 60 bytes. */
struct misc_nvs {
    uint32_t word0;
    uint32_t wps_type;
    uint32_t wps_status;
    uint8_t pad12[44];
    uint32_t handle;
};

_Static_assert(sizeof(struct misc_nvs) == 60, "misc_nvs size");

extern struct misc_nvs *g_misc_nvs;
