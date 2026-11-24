#include "phy_api.h"
#include "wifi_phy_reg.h"

int8_t ram_set_chan_cal_interp(const int8_t *values, uint16_t channel)
{
    channel--;
    if (channel < 6)
        return values[0] + (values[1] - values[0]) * channel / 5;
    if (channel < 11)
        return values[1] + (values[2] - values[1]) * (channel - 5) / 5;
    if (channel == 11)
        return values[2];
    return values[2] + 2;
}

void ram_bb_bss_cbw40(uint32_t offset)
{
    mac_tx_chan_offset_new(offset);
    if (!offset) {
        bb_bss_cbw40_dig(0);
        wifi_fbw_sel(0);
        return;
    }
    bb_bss_cbw40_dig(1);
    if (offset == 1) {
        cbw2040_cfg(1);
        wifi_fbw_sel(1);
    } else {
        cbw2040_cfg(0);
        wifi_fbw_sel(1);
        if (offset == 3) {
            WIFI_PHY_CHANNEL_OFFSET_REG |= WIFI_PHY_CHANNEL_OFFSET_M;
            return;
        }
    }
    WIFI_PHY_CHANNEL_OFFSET_REG &= ~WIFI_PHY_CHANNEL_OFFSET_M;
}

void chan14_mic_cfg(uint8_t enable)
{
    if (enable == 1) {
        WIFI_PHY_REG_7400 = (WIFI_PHY_REG_7400 & ~0x6000) | 0x2000;
        phy_set_most_tpw(phy_param.byte36);
    } else {
        WIFI_PHY_REG_7400 |= 0x6000;
        phy_set_most_tpw(phy_param.byte6);
    }
}

void chan14_mic_enable(uint8_t enable, int8_t power)
{
    phy_param.byte38 = enable;
    if (!enable)
        chan14_mic_cfg(0);
    else
        phy_param.byte36 = power > 48 ? 48 : power;
}
