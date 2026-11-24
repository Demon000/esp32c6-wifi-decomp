#include "phy_api.h"

void write_gain_mem_new(uint32_t data0, uint32_t data1, uint32_t data2, uint8_t index);

uint16_t phy_get_interp_data(const uint16_t *values, const uint16_t *positions, uint16_t position)
{
    if (position <= positions[0])
        return values[0];
    if (position >= positions[1])
        return values[1];
    return values[0] + (values[1] - values[0]) * (position - positions[0]) /
           (positions[1] - positions[0]);
}

void phy_rx_table_init(void)
{
    phy_param.half288 = 0x4f4f;
    for (uint32_t i = 0; i < 79; i++)
        write_gain_mem_new(0x40200000, 0x10080, 0, i);
    phy_reg_init();
    enable_agc();
}
