#include "phy_api.h"
#include "wifi_phy_reg.h"

struct tsens_attribute {
    int8_t offset;
    uint8_t dac;
    int16_t low;
    int16_t high;
};

const struct tsens_attribute phy_tsens_attribute[] = {
    {-2, 5, 50, 125},
    {-1, 7, 20, 100},
    {0, 15, -10, 80},
    {1, 11, -30, 50},
    {2, 10, -40, 20},
};

int16_t ram_tsens_temp_read_new(void);

__attribute__((weak)) void phy_set_tsens_power(uint8_t power)
{
    WIFI_PHY_TSENS_POWER_REG = (WIFI_PHY_TSENS_POWER_REG & ~WIFI_PHY_TSENS_POWER_M) |
                              ((power << WIFI_PHY_TSENS_POWER_S) & WIFI_PHY_TSENS_POWER_M);
}

void tsens_read_init_new(void)
{
    WIFI_PHY_TSENS_CLOCK_REG |= WIFI_PHY_TSENS_CLOCK_BIT22_M;
    WIFI_PHY_TSENS_CLOCK_REG &= ~WIFI_PHY_TSENS_CLOCK_BIT23_M;
    WIFI_PHY_TSENS_CTRL_REG |= WIFI_PHY_TSENS_CTRL_BIT15_M;
    phy_set_tsens_power(1);
}

uint8_t tsens_dac_to_index(uint8_t dac)
{
    uint8_t index;

    if (dac == 5)
        index = 0;
    else if (dac == 7)
        index = 1;
    else if (dac == 15)
        index = 2;
    else if (dac == 11)
        index = 3;
    else if (dac == 10)
        index = 4;
    else
        index = 5;
    return index;
}

uint8_t tsens_dac_cal_new(int16_t temperature, uint8_t index)
{
    const struct tsens_attribute *attribute = &phy_tsens_attribute[index];

    if (temperature >= attribute->low && temperature <= attribute->high)
        return attribute->dac;
    uint8_t dac;

    if (temperature >= 100)
        dac = 5;
    else if (temperature >= 80)
        dac = 7;
    else if (temperature >= -9)
        dac = 15;
    else if (temperature < -29)
        dac = 10;
    else
        dac = 11;
    g_phyFuns->i2c_write_reg_mask(105, 0, 6, 3, 0, dac);
    return dac;
}

__attribute__((weak)) void phy_set_tsens_range(int32_t temperature)
{
    tsens_dac_cal_new(temperature, phy_param.byte22);
}

int16_t ram_tsens_temp_read_new(void)
{
    uint8_t dac = g_phyFuns->i2c_read_reg(105, 0, 6) & 0x0f;

    phy_param.byte22 = tsens_dac_to_index(dac);
    uint16_t code = tsens_code_read();
    int16_t temperature = code_to_temp(code, phy_tsens_attribute[phy_param.byte22].offset);

    tsens_dac_cal_new(temperature, phy_param.byte22);
    return temperature;
}

__attribute__((weak)) int16_t phy_get_tsens_value(void)
{
    return ram_tsens_temp_read_new();
}

int16_t tsens_temp_read_new(void)
{
    phy_param.half0 = phy_get_tsens_value();

    return phy_param.half0;
}

int8_t ram_temp_to_power(int16_t temperature, int16_t reference, bool bt)
{
    int16_t delta = temperature - reference;

    if (bt) {
        if (delta > 0)
            return delta >> 2;
        return delta / 5;
    }
    if (delta > 0)
        return delta / 6;
    return delta / 4;
}

void get_temp_init_new(bool track, bool init)
{
    tsens_temp_read_new();

    if (init) {
        phy_param.half302 = phy_param.half0;
        phy_param.half72 = phy_param.half0;
    }

    phy_param.half4 = phy_param.half302;
    if (track)
        phy_param.half304 = phy_param.half0;
}
