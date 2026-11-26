#include "phy_api.h"

uint8_t get_data_sat(int16_t value, uint8_t reference, uint8_t arg2);

void rc_cal_new(const uint8_t *reference, const uint8_t *divisors, const uint8_t *filter_divisors)
{
    if (phy_param.word164 & 0x800000)
        return;
    uint8_t dout = get_rc_dout();

    phy_param.byte232 = dout;
    int value = dout > 40 ? 40 : dout;

    value += 56;
    phy_param.byte233 = get_data_sat(value * 82 / (divisors[0] * 10) - 8, reference[0], 2);
    phy_param.byte234 = get_data_sat(value * 82 / (divisors[1] * 10) - 8, reference[1], 2);
    for (uint32_t i = 0; i < 4; i++)
        phy_param.data237[i] = get_data_sat(value * 820 / (filter_divisors[i] * 104) - 8,
                                          reference[2 + (i & 1)], 0);
    phy_param.word164 |= 0x800000;
}
