#pragma once

#include <stdint.h>

struct ieee80211_beacon_offsets {
    uint8_t pad0[12];
    uint8_t *bo_tim;
    uint8_t pad16[4];
    uint8_t *bo_tim_trailer;
    uint16_t bo_tim_len;
    uint16_t bo_tim_trailer_len;
    uint8_t pad28[24];
};
