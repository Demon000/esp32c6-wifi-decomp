#include "phy_api.h"

void txpwr_correct(bool bt, int8_t *power, const int16_t *limits, int16_t temperature, int16_t reference)
{
    int8_t previous = *power;

    if (limits[1] < temperature)
        *power = ram_temp_to_power(limits[1], reference, bt);
    else if (limits[0] > temperature)
        *power = ram_temp_to_power(limits[0], reference, bt);
    else
        *power = phy_param.byte290;
    if (*power == previous)
        return;
    if (bt)
        bt_set_tx_gain(0);
    else
        wifi_set_tx_gain(phy_param.half284, 0);
}
