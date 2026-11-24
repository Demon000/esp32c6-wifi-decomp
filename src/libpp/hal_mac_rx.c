#include <stdint.h>

#include "pp_api.h"
#include "wifi_mac_reg.h"

uint32_t hal_mac_rx_get_end_state(void)
{
    return WIFI_MAC_RX_END_REG >> WIFI_MAC_RX_END_STATE_S;
}

WIFI_SLP_RX_IRAM_SECTION(2) uint32_t hal_mac_rx_get_last_dscr(void)
{
    return (WIFI_MAC_RX_LAST_DSCR_REG & WIFI_MAC_RX_LAST_DSCR_LO_M) |
           (WIFI_MAC_RX_LAST_DSCR_HI_REG & WIFI_MAC_RX_LAST_DSCR_HI_M);
}

uint32_t hal_mac_rx_is_dscr_reload(void)
{
    return WIFI_MAC_RX_CTRL_REG & WIFI_MAC_RX_CTRL_DSCR_RELOAD_M;
}

void hal_mac_rx_set_dscr_reload(void)
{
    WIFI_MAC_RX_CTRL_REG |= WIFI_MAC_RX_CTRL_DSCR_RELOAD_M;
}

void hal_mac_rx_get_end_info(uint32_t *info0, uint32_t *info1, uint32_t *end_info,
                             uint32_t *info3, uint32_t *info4, uint32_t *info5)
{
    *info0 = WIFI_MAC_RX_END_INFO0_REG;
    *info1 = WIFI_MAC_RX_END_INFO1_REG;
    *end_info = WIFI_MAC_RX_END_REG & WIFI_MAC_RX_END_INFO_M;
    *info3 = WIFI_MAC_RX_END_INFO3_REG;
    *info4 = WIFI_MAC_RX_END_INFO4_REG;
    *info5 = WIFI_MAC_RX_END_INFO5_REG;
}
