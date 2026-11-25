#pragma once

#include <stddef.h>
#include <stdint.h>

#include "ieee80211.h"

struct sta_assoc_response {
    struct ieee80211_frame header;
    uint16_t capinfo;
    uint16_t status;
    uint16_t associd;
    uint8_t ies[];
};

struct sta_assoc_timeout_ie {
    uint8_t id;
    uint8_t len;
    uint8_t type;
    uint32_t value;
} __attribute__((packed));

struct sta_assoc_vendor_ie {
    uint8_t id;
    uint8_t len;
    uint32_t oui_type;
} __attribute__((packed));

_Static_assert(offsetof(struct sta_assoc_response, ies) == 30, "association IE position");
_Static_assert(sizeof(struct sta_assoc_timeout_ie) == 7, "timeout IE size");
_Static_assert(sizeof(struct sta_assoc_vendor_ie) == 6, "vendor IE header size");
