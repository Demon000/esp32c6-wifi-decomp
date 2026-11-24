#include "phy_api.h"

void ram_rfpll_set_freq(uint16_t frequency, uint8_t xtal, int32_t offset, uint8_t *output)
{
    int32_t step = phy_param.byte423 ? 10 : 1;
    int64_t adjusted = (int64_t)offset * 1048576 / 1000 / step + (frequency * 1048576u);
    int32_t divisor;

    if (xtal == 1)
        divisor = 26;
    else if (xtal == 2)
        divisor = 32;
    else
        divisor = 40;
    uint32_t data = adjusted / (divisor * 3) - 0x1000000;

    output[4] = (data >> 27) & 1;
    output[3] = data >> 19;
    output[2] = data >> 11;
    output[1] = data >> 3;
    output[0] = data & 7;
}

int16_t rfpll_cap_correct_new(bool print)
{
    uint8_t status = (g_phyFuns->i2c_read_reg(98, 1, 12) >> 2) & 3;
    int16_t correction;
    int16_t before = 0;
    int16_t after = 0;

    if (status == 1)
        correction = 2;
    else if (status == 2)
        correction = -2;
    else
        correction = 0;
    if (correction) {
        before = read_pll_cap();
        after = before + correction;
        write_pll_cap(after);
        pll_cap_mem_update_new(correction);
    }
    if (print)
        phy_printf("%d,%d,%d\n", correction, before, after);
    return correction;
}

int16_t phy_rfpll_cap_correct_new(bool print)
{
    int16_t correction = phy_rfpll_cap_init_cal_new();

    if (correction)
        pll_cap_mem_update_new(correction);
    if (print)
        phy_printf("%d\n", correction);
    return correction;
}

void phy_set_freq(uint16_t frequency, int16_t offset)
{
    phy_param.half32 = offset;
    set_rf_freq_offset(phy_param.byte81, frequency, offset);
}

int set_chanfreq(uint16_t frequency, uint8_t bandwidth)
{
    chip_v7_set_chan(mhz2ieee(frequency), bandwidth);
    return 0;
}
