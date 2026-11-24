#include <stdbool.h>
#include <stdint.h>

#include "pp_api.h"
#include "wifi_mac_reg.h"

/* WIFI_PROMIS_FILTER_MASK_FCSFAIL of ESP-IDF esp_wifi_types_generic.h. */
#define WIFI_PROMIS_FILTER_MASK_FCSFAIL BIT(6)

void hal_sniffer_enable(void)
{
    WIFI_MAC_SNIFFER_CONF_REG |= WIFI_MAC_SNIFFER_EN_M;
    WIFI_MAC_SNIFFER_CONF_REG &= ~BIT(0);
    WIFI_MAC_SNIFFER_CONF_REG &= ~BIT(1);
    WIFI_MAC_SNIFFER_CONF_REG &= ~BIT(2);
    WIFI_MAC_SNIFFER_CONF_REG &= ~BIT(3);
    WIFI_MAC_SNIFFER_CONF_REG &= ~BIT(8);
    WIFI_MAC_SNIFFER_CONF_REG &= ~(BIT(7) | BIT(9));
}

void hal_sniffer_disable(void)
{
    WIFI_MAC_SNIFFER_CONF_REG &= ~WIFI_MAC_SNIFFER_EN_M;
    WIFI_MAC_SNIFFER_CONF_REG |= BIT(0);
    WIFI_MAC_SNIFFER_CONF_REG |= BIT(1);
    WIFI_MAC_SNIFFER_CONF_REG |= BIT(2);
    WIFI_MAC_SNIFFER_CONF_REG |= BIT(3);
    WIFI_MAC_SNIFFER_CONF_REG |= BIT(8);
    WIFI_MAC_SNIFFER_CONF_REG |= BIT(7) | BIT(9);
}

void hal_sniffer_rx_clr_statistics(void)
{
    WIFI_MAC_PROMIS_STAT_REG |= WIFI_MAC_PROMIS_STAT_CLR_M;
    WIFI_MAC_PROMIS_STAT_REG &= ~WIFI_MAC_PROMIS_STAT_CLR_M;
}

void hal_sniffer_set_promis_misc_pkt(bool enable, uint32_t filter)
{
    if (enable) {
        WIFI_SET_FIELD(WIFI_MAC_PROMIS_MISC_REG, WIFI_MAC_PROMIS_MISC, 0x2c3);
        if (filter & WIFI_PROMIS_FILTER_MASK_FCSFAIL)
            WIFI_SET_FIELD(WIFI_MAC_PROMIS_MISC_REG, WIFI_MAC_PROMIS_MISC, 0x0c3);
    } else {
        WIFI_SET_FIELD(WIFI_MAC_PROMIS_MISC_REG, WIFI_MAC_PROMIS_MISC, 0x3c3);
    }
}
