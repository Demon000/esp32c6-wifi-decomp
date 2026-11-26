#include "phy_api.h"
#include "wifi_phy_reg.h"

#include "phy_types.h"

void phy_param_addr(struct phy_params *params);
struct phy_functions *phy_get_romfuncs(void);
uint32_t ram_pbus_rd_addr(uint8_t block, uint8_t reg);
uint32_t ram_pbus_rd_shift(uint8_t block, uint8_t reg);
void pbus_debugmode(void);
void pbus_workmode(void);
void pbus_set_dco(const uint16_t *dc);
void set_rxclk_en(uint32_t enable);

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

void phy_get_adc_rand(uint32_t enable)
{
    phy_param_addr(&phy_param);
    struct phy_functions *functions = phy_get_romfuncs();

    functions->callback108 = ram_pbus_rd_addr;
    g_phyFuns = functions;
    functions->callback112 = ram_pbus_rd_shift;
    if (enable) {
        WIFI_PHY_REG_B0154 |= 0xf0000000;
        WIFI_PHY_REG_B00CC |= 0x10000000;
        WIFI_PHY_REG_9804 |= 0x80000000;
        WIFI_PHY_REG_9814 |= 0x1e400;
        WIFI_PHY_REG_980C = (WIFI_PHY_REG_980C & ~0xf000) | 0x4000;
        WIFI_PHY_REG_980C = (WIFI_PHY_REG_980C & ~0xf000000) | 0x4000000;
        WIFI_PHY_REG_980C = (WIFI_PHY_REG_980C & 0xfffffff) | 0x40000000;
        set_rxclk_en(1);
        WIFI_PHY_REG_0914 |= 0x100000;
        pbus_debugmode();
        g_phyFuns->callback116(4, 1, 0);
        g_phyFuns->callback116(4, 2, 1);
        g_phyFuns->callback116(5, 1, 0);
        g_phyFuns->callback116(0, 1, 0);
        g_phyFuns->callback116(0, 2, 0);
        g_phyFuns->callback116(1, 1, 393);
        g_phyFuns->callback116(1, 2, 256);
        uint16_t dc[4] = {256, 256, 256, 256};

        pbus_set_dco(dc);
    } else {
        functions->callback128();
        pbus_workmode();
        set_rxclk_en(0);
    }
}

uint32_t phy_internal_delay(void)
{
    return 0;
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

void phy_11p_set(uint32_t enable, uint32_t arg1)
{
    phy_param.byte40 = enable;
    phy_param.byte41 = arg1;
    if (enable) {
        uint32_t mode = arg1 ? 5 : 4;
        int32_t divisor = arg1 ? 50 : 100;

        WIFI_PHY_WIFI_ENABLE_REG = (WIFI_PHY_WIFI_ENABLE_REG & ~0x1c) | (mode << 2);
        WIFI_PHY_REG_7030 &= ~0x20;
        int32_t value = ((phy_param.byte232 + 56) * 103) / divisor - 8;

        if (value > 63)
            value = 63;
        uint8_t encoded = value;

        g_phyFuns->callback88(103, 1, 4, encoded);
        g_phyFuns->callback88(103, 1, 5, encoded);
        g_phyFuns->callback88(103, 1, 6, encoded);
        g_phyFuns->callback88(103, 1, 7, encoded);
        g_phyFuns->callback88(103, 1, 12, encoded);
        g_phyFuns->callback88(103, 1, 13, encoded);
        g_phyFuns->callback88(103, 1, 14, encoded);
        g_phyFuns->callback88(103, 1, 15, encoded);
    } else {
        WIFI_PHY_WIFI_ENABLE_REG &= ~0x1c;
        WIFI_PHY_REG_7030 |= 0x20;
        g_phyFuns->callback88(103, 1, 4, phy_param.byte233);
        g_phyFuns->callback88(103, 1, 5, phy_param.byte233);
        g_phyFuns->callback88(103, 1, 6, phy_param.byte234);
        g_phyFuns->callback88(103, 1, 7, phy_param.byte234);
        g_phyFuns->callback88(103, 1, 12, phy_param.byte233);
        g_phyFuns->callback88(103, 1, 13, phy_param.byte233);
        g_phyFuns->callback88(103, 1, 14, phy_param.byte234);
        g_phyFuns->callback88(103, 1, 15, phy_param.byte234);
    }
}

void phy_freq_mem_backup(void)
{
}

uint32_t phy_dig_reg_backup_new(uint32_t backup, uint32_t *registers)
{
    if (backup) {
        registers[0] = WIFI_PHY_REG_790C;
        registers[1] = WIFI_PHY_CHANNEL_OFFSET_REG;
        registers[2] = WIFI_PHY_REG_7904;
        registers[3] = WIFI_PHY_REG_7074;
        registers[4] = WIFI_PHY_REG_711C;
        registers[5] = WIFI_PHY_REG_08B0;
        registers[6] = WIFI_PHY_REG_08B4;
        registers[7] = WIFI_PHY_REG_08B8;
        registers[8] = WIFI_PHY_REG_08BC;
        registers[9] = WIFI_PHY_RX_GAIN_CTRL_REG;
        registers[10] = WIFI_PHY_NOISE_FLOOR_CTRL_REG;
        registers[11] = WIFI_PHY_CCA_REG;
        registers[12] = WIFI_PHY_REG_7010;
        registers[13] = WIFI_PHY_REG_7014;
        registers[14] = WIFI_PHY_REG_7044;
        registers[15] = WIFI_PHY_REG_7108;
        registers[16] = WIFI_PHY_REG_70CC;
        registers[17] = WIFI_PHY_REG_7124;
        if (WIFI_PHY_REG_9814 & 4) {
            registers[18] = WIFI_PHY_RATE_CTRL_REG;
            registers[19] = WIFI_PHY_REG_807C;
            return 20;
        }
    } else {
        WIFI_PHY_REG_790C = registers[0];
        WIFI_PHY_CHANNEL_OFFSET_REG = registers[1];
        WIFI_PHY_REG_7904 = registers[2];
        WIFI_PHY_REG_7074 = registers[3];
        WIFI_PHY_REG_711C = registers[4];
        WIFI_PHY_REG_08B0 = registers[5];
        WIFI_PHY_REG_08B4 = registers[6];
        WIFI_PHY_REG_08B8 = registers[7];
        WIFI_PHY_REG_08BC = registers[8];
        WIFI_PHY_RX_GAIN_CTRL_REG = registers[9];
        WIFI_PHY_NOISE_FLOOR_CTRL_REG = registers[10];
        WIFI_PHY_CCA_REG = registers[11];
        WIFI_PHY_REG_7010 = registers[12];
        WIFI_PHY_REG_7014 = registers[13];
        WIFI_PHY_REG_7044 = registers[14];
        WIFI_PHY_REG_7108 = registers[15];
        WIFI_PHY_REG_70CC = registers[16];
        WIFI_PHY_REG_7124 = registers[17];
        if (WIFI_PHY_REG_9814 & 4) {
            WIFI_PHY_RATE_CTRL_REG = registers[18];
            WIFI_PHY_REG_807C = registers[19];
            return 20;
        }
    }
    return 18;
}

void phy_set_rate(void)
{
}

int16_t phy_get_rx_freq(uint8_t rate, uint32_t data)
{
    int16_t raw;
    int16_t value;

    if (rate < 8) {
        raw = data;
        value = raw & 0x7fff;
        if ((raw >> 14) & 1)
            value -= 0x8000;
        return value / -48;
    }
    raw = data >> 15;
    value = raw & 0x7fff;
    if ((raw >> 14) & 1)
        value -= 0x8000;
    return value * -5 / 128;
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

int16_t phy_get_noise_floor(void)
{
    int16_t noise_floor = WIFI_PHY_NOISE_FLOOR_REG & 0x3ff;

    return noise_floor - 0x400;
}

int16_t phy_get_rssi(void)
{
    int noise_floor = phy_get_noise_floor();

    return (noise_floor >> 2) + ((WIFI_PHY_RSSI_REG >> WIFI_PHY_RSSI_S) & 0xff);
}
