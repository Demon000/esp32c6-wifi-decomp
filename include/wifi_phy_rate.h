#pragma once

#include <stdint.h>

struct phy_max_pwr {
    int8_t pwr[2];
};

#include "esp_wifi_types_generic.h"

#define WIFI_PHY_RATE_MCS_COUNT 20
