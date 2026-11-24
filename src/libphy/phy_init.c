#include <string.h>

#include "phy_api.h"
#include "wifi_phy_reg.h"

struct phy_params phy_param = {
    .words = {
        [0] = 0x20bf0000,
        [1] = 0x00540000,
        [2] = 0x01010000,
        [3] = 0x016a0000,
        [4] = 0x17160000,
        [5] = 0x00024001,
        [6] = 0x00000050,
        [9] = 0x00000030,
        [104] = 1,
    },
};

PHY_IRAM void reg_set_new(void)
{
    WIFI_PHY_REG_08F8 = (WIFI_PHY_REG_08F8 & ~0xff) | 4;
    WIFI_PHY_REG_044C |= 0x08000000;
    WIFI_PHY_REG_046C &= ~0x20000000;
    WIFI_PHY_REG_0450 |= 0x80008000;
    WIFI_PHY_REG_7428 = (WIFI_PHY_REG_7428 & ~0x3f00) | 0x1500;
}

void rc_cal_init(void)
{
    uint8_t reference[4];
    uint8_t divisors[2];
    uint8_t filter_divisors[4];

    reference[0] = 40;
    reference[1] = 20;
    reference[2] = 30;
    reference[3] = 20;
    divisors[0] = 20;
    divisors[1] = 40;
    filter_divisors[0] = 36;
    filter_divisors[1] = 50;
    filter_divisors[2] = 22;
    filter_divisors[3] = 32;
    rc_cal_new(reference, divisors, filter_divisors);
}

void register_chipv7_phy_init_param(const uint8_t *data)
{
    phy_param.byte80 = data[0];
    for (uint32_t i = 0; i < 18; i++)
        phy_param.data82[i] = data[i + 2];
    phy_param.byte102 = data[24];
    for (uint32_t i = 0; i < 14; i++)
        phy_param.data112[i] = data[i + 25];
    for (uint32_t i = 0; i < 14; i++)
        phy_param.data112[i + 14] = data[i + 39];
    for (uint32_t i = 0; i < 14; i++)
        phy_param.data112[i + 28] = data[i + 53];
    for (uint32_t i = 0; i < 9; i++)
        phy_param.data103[i] = data[i + 67];
}

void phy_set_mac_data(uint8_t *output, uint32_t data)
{
    uint8_t mac[8] = {0};

    output[0] = data;
    output[1] = data >> 8;
    output[2] = data >> 16;
    output[3] = data >> 24;
    phy_get_mac_addr(mac);
    for (uint32_t i = 0; i < sizeof(mac); i++)
        output[i + 4] = mac[i];
}

void rf_cal_data_recovery(const struct phy_cal_data *data)
{
    memcpy(&phy_param.word164, data->data176, sizeof(data->data176));
    phy_param.half26 = data->half38;
    phy_param.half28 = data->half40;
}

int rf_cal_data_backup(struct phy_cal_data *data)
{
    phy_rfcal_data_sub(data, 1);
    return 0;
}
