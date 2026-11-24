#pragma once

#include <stdint.h>

/* The IEEE 802.11 MAC header, with the field names of the BSD net80211. */
struct ieee80211_frame {
    uint8_t i_fc[2];
    uint16_t i_dur;
    uint8_t i_addr1[6];
    uint8_t i_addr2[6];
    uint8_t i_addr3[6];
    uint16_t i_seq;
};

#define IEEE80211_FC1_ORDER 0x80

#define IEEE80211_ADDR_LEN 6
