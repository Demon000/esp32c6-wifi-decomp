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

void get_target_pwr(uint8_t rate, struct phy_max_pwr *power)
{
    int8_t values[18];

    wifi_get_target_power_new(phy_param.half284, values);

    uint8_t index = rate_to_index(rate);

    power->pwr[0] = values[index];
    if (index >= 6 && index <= 9)
        power->pwr[1] = values[index + 8];
    else
        power->pwr[1] = values[index];

    for (int i = 0; i < 2; i++) {
        if (power->pwr[i] > 84)
            power->pwr[i] = 84;
    }
}

int phy_get_max_pwr(uint8_t rate, struct phy_max_pwr *power)
{
    struct phy_max_pwr target;

    get_target_pwr(rate, &target);
    power->pwr[0] = target.pwr[0] >> 2;
    power->pwr[1] = phy_param.byte80 > 9 ? target.pwr[1] >> 2 : power->pwr[0];
    return 0;
}

int phy_get_pwr_index(uint8_t rate)
{
    struct phy_max_pwr target;

    get_target_pwr(rate, &target);
    int8_t power = phy_param.byte286 ? target.pwr[1] : target.pwr[0];

    return (86 - power) >> 2;
}
