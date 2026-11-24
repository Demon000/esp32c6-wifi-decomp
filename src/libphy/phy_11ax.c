#include "phy_api.h"
#include "wifi_phy_rate.h"
#include "wifi_phy_reg.h"

uint8_t rate_to_index(uint8_t rate)
{
    uint8_t mapped = wifi_11g_rate_chg_new(rate);

    if (rate < 8)
        return (rate >> 1) & 1;
    if (WIFI_PHY_RATE_CTRL_REG & WIFI_PHY_RATE_INDEX_ZERO_M)
        return 0;
    if (rate < 16)
        return (mapped >> 1) + 2;
    if (rate < 24)
        return ((rate & 0x0f) >> 1) + 6;
    return rate - 14;
}

int phy_get_max_pwr(uint8_t rate, struct phy_max_pwr *power)
{
    struct phy_max_pwr target;

    get_target_pwr(rate, &target);
    power->pwr0 = target.pwr0 >> 2;
    power->pwr1 = phy_param.byte80 > 9 ? target.pwr1 >> 2 : power->pwr0;
    return 0;
}

int phy_get_pwr_index(uint8_t rate)
{
    struct phy_max_pwr target;

    get_target_pwr(rate, &target);
    int8_t power = phy_param.byte286 ? target.pwr1 : target.pwr0;

    return (86 - power) >> 2;
}
