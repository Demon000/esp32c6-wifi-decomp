#include "phy_api.h"
#include "wifi_phy_reg.h"

void phy_set_most_tpw(int8_t power)
{
    phy_param.byte6 = power;
    wifi_set_tx_gain(phy_param.half284, 0);
}

int8_t phy_get_most_tpw(void)
{
    int8_t maximum = -100;
    int8_t powers[18];

    for (uint16_t channel = 1; channel < 15; channel++) {
        get_chan_target_power_new(channel, phy_param.byte6, powers, phy_param.data82,
                                 phy_param.byte102, phy_param.data112, phy_param.data103);
        for (uint32_t rate = 0; rate < 18; rate++) {
            if (powers[rate] > maximum)
                maximum = powers[rate];
        }
    }
    return maximum;
}

uint32_t phy_ftm_comp(void)
{
    uint32_t compensation;

    if (phy_param.byte287 == 0)
        compensation = 253;
    else if (phy_param.byte287 == 1)
        compensation = 199;
    else
        compensation = 151;
    return compensation;
}

int8_t phy_get_cca(void)
{
    return WIFI_PHY_CCA_REG;
}

void phy_set_cca_cnt(uint32_t count, bool enable)
{
    WIFI_PHY_CCA_CTRL_REG = (WIFI_PHY_CCA_CTRL_REG & ~WIFI_PHY_CCA_COUNT_M) | (count & WIFI_PHY_CCA_COUNT_M);
    if (enable)
        WIFI_PHY_CCA_CTRL_REG |= WIFI_PHY_CCA_ENABLE_M;
}

int phy_get_cca_cnt(uint32_t *counts)
{
    counts[0] = WIFI_PHY_CCA_COUNT0_REG & WIFI_PHY_CCA_COUNT_M;
    counts[1] = WIFI_PHY_CCA_COUNT1_REG & WIFI_PHY_CCA_COUNT_M;
    return (WIFI_PHY_CCA_COUNT0_REG >> WIFI_PHY_CCA_STATUS_S) & 1;
}

int16_t phy_get_rssi(void)
{
    int noise_floor = phy_get_noise_floor();

    return (noise_floor >> 2) + ((WIFI_PHY_RSSI_REG >> WIFI_PHY_RSSI_S) & 0xff);
}
