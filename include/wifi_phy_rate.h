#pragma once

#include <stdint.h>

struct phy_max_pwr {
    int8_t pwr0;
    int8_t pwr1;
};

#include "esp_wifi_types_generic.h"

#define WIFI_PHY_RATE_MCS_COUNT 20
