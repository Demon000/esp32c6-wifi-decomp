#include "phy_api.h"

uint8_t wifi_11g_rate_chg_new(uint8_t rate)
{
    switch (rate) {
    case 8: return 6;
    case 9: return 4;
    case 10: return 2;
    case 11: return 0;
    case 12: return 7;
    case 13: return 5;
    case 14: return 3;
    case 15: return 1;
    default: return 0;
    }
}

void wifi_get_target_power_new(uint16_t channel, int8_t *output)
{
    get_chan_target_power_new(channel, phy_param.byte6, output, phy_param.data82,
                             phy_param.byte102, phy_param.data112, phy_param.data103);
}
