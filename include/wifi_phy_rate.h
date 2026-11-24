#pragma once

/* wifi_phy_rate_t from ESP-IDF esp_wifi_types_generic.h, as configured for
 * the ESP32-C6 (CONFIG_SOC_WIFI_HE_SUPPORT, so MCS8 and MCS9 exist). */
enum wifi_phy_rate {
    WIFI_PHY_RATE_1M_L = 0x00,
    WIFI_PHY_RATE_2M_L = 0x01,
    WIFI_PHY_RATE_5M_L = 0x02,
    WIFI_PHY_RATE_11M_L = 0x03,
    WIFI_PHY_RATE_2M_S = 0x05,
    WIFI_PHY_RATE_5M_S = 0x06,
    WIFI_PHY_RATE_11M_S = 0x07,
    WIFI_PHY_RATE_48M = 0x08,
    WIFI_PHY_RATE_24M = 0x09,
    WIFI_PHY_RATE_12M = 0x0a,
    WIFI_PHY_RATE_6M = 0x0b,
    WIFI_PHY_RATE_54M = 0x0c,
    WIFI_PHY_RATE_36M = 0x0d,
    WIFI_PHY_RATE_18M = 0x0e,
    WIFI_PHY_RATE_9M = 0x0f,
    WIFI_PHY_RATE_MCS0_LGI = 0x10,
    WIFI_PHY_RATE_MCS9_LGI = 0x19,
    WIFI_PHY_RATE_MCS0_SGI = 0x1a,
    WIFI_PHY_RATE_MCS9_SGI = 0x23,
    WIFI_PHY_RATE_LORA_250K = 0x29,
    WIFI_PHY_RATE_LORA_500K = 0x2a,
    WIFI_PHY_RATE_MAX,
};

#define WIFI_PHY_RATE_MCS_COUNT 20
