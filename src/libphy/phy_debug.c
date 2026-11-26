#include <stdio.h>
#include <string.h>
#include "rom/ets_sys.h"
#include "phy_types.h"
#include "wifi_phy_reg.h"

int phy_printf(const char *format, ...);
void pbus_debugmode(void);
void pbus_workmode(void);
uint16_t get_sar2_vol_new(uint8_t mode);
uint32_t phy_get_rf_cal_version(void);
void wifi_get_tx_tab(uint16_t channel, int8_t *power, uint16_t *bb_gain, uint16_t *rf_gain, uint8_t print);
void chip_v7_set_chan(uint16_t channel, int8_t bandwidth);
uint16_t read_pll_cap(void);
void bt_get_tx_tab(uint16_t *rf_gain, uint16_t *bb_gain, int8_t *power, uint8_t print);
int read_hw_noisefloor(void);
int16_t tsens_temp_read_new(void);
void get_iq_value(int8_t *iq, uint32_t word);
void wifi_set_tx_gain(uint16_t channel, uint8_t arg1);

char phy_version_str[40] = {0};

#define DUMP_REGS(label, base, end) \
    do { \
        for (uint32_t address = (base); address != (end); address += 4) \
            phy_printf(label " 0x%x: 0x%x\n", address - (base), WIFI_MAC_REG(address)); \
    } while (0)

#define DUMP_I2C(label, block, host, first, end) \
    do { \
        for (uint32_t reg = (first); reg != (end); reg++) { \
            uint8_t value = g_phyFuns->i2c_read_reg(block, host, reg); \
            phy_printf(label " %02d: 0x%x\n", reg, value); \
        } \
    } while (0)

char *get_phy_version_str(void)
{
    sprintf(phy_version_str, "%d,%s,%s,%s", phy_get_rf_cal_version(),
            "552b044", "Jul 14 2026", "10:37:00");
    return phy_version_str;
}

void phy_version_print(void)
{
    phy_printf("phy_version: %d, %s, %s, %s\n", phy_get_rf_cal_version(),
               "552b044", "Jul 14 2026", "10:37:00");
}

void phy_reg_check(void)
{
    DUMP_REGS("pmu", 0x600b0000, 0x600b01a4);
    DUMP_REGS("i2c_mst", 0x600af800, 0x600af838);
    DUMP_REGS("FECTRL", 0x600a0800, 0x600a09cc);
    DUMP_REGS("FECOEX", 0x600a0000, 0x600a00e8);
    DUMP_REGS("FEDATA", 0x600a0400, 0x600a04a4);
    DUMP_REGS("PCR", 0x60096000, 0x60096128);
    DUMP_REGS("MODEM_SYSCON", 0x600a9800, 0x600a9828);
    DUMP_REGS("MODEM_LPCON", 0x600af000, 0x600af030);
    DUMP_REGS("agc", 0x600a7000, 0x600a71e4);
    DUMP_REGS("bb", 0x600a7c00, 0x600a7cf0);
    DUMP_REGS("bbtx", 0x600a7400, 0x600a743c);
    DUMP_REGS("brx", 0x600a8000, 0x600a809c);
    DUMP_REGS("nrx", 0x600a7800, 0x600a7a2c);
    DUMP_REGS("btagc", 0x600a2800, 0x600a28fc);
    DUMP_REGS("bt_v3_2", 0x600a2000, 0x600a2158);
    DUMP_REGS("btmac", 0x600a1000, 0x600a1b30);
    DUMP_REGS("802154_reg", 0x600a3000, 0x600a3184);
    DUMP_REGS("zbbb", 0x600a2c00, 0x600a2c4c);
    DUMP_REGS("apb", 0x6000e000, 0x6000e06c);
}

void phy_i2c_check(void)
{
    DUMP_I2C("i2c_bias", 0x6a, 1, 0, 4);
    DUMP_I2C("i2c_bbpll", 0x66, 0, 0, 11);
    DUMP_I2C("i2c_txrf", 0x6b, 1, 1, 16);
    DUMP_I2C("i2c_bbtop", 0x67, 1, 0, 57);
    DUMP_I2C("i2c_rfpll", 0x62, 1, 0, 19);
    DUMP_I2C("i2c_rfpll_sdm", 0x63, 1, 0, 7);
    DUMP_I2C("i2c_dig_reg", 0x6d, 0, 0, 15);
    DUMP_I2C("i2c_ulp", 0x61, 0, 0, 11);
    DUMP_I2C("i2c_perif", 0x69, 0, 0, 9);
}

void get_dc_value(uint16_t *output, uint32_t data)
{
    output[0] = data >> 16;
    output[1] = data;
}

void phy_tx_gain_print(void)
{
    int8_t bt_power[16];
    uint16_t bt_rf_gain[16];
    uint16_t bt_bb_gain[16];
    int8_t power[32];
    uint16_t bb_gain[32];
    uint16_t rf_gain[32];
    int i;

    wifi_get_tx_tab(phy_param.half284, power, bb_gain, rf_gain, 0);
    bt_get_tx_tab(bt_rf_gain, bt_bb_gain, bt_power, 0);

    phy_printf("wifi_init_power:");
    for (i = 0; i < 18; i++)
        phy_printf("%d,", phy_param.data82[i]);
    phy_printf("\nwifi_pagain:");
    for (i = 0; i < 32; i++)
        phy_printf("0x%x,", rf_gain[i]);
    phy_printf("\nwifi_bbgain:");
    for (i = 0; i < 32; i++)
        phy_printf("0x%x,", bb_gain[i]);
    phy_printf("\nwifi_diggain:");
    for (i = 0; i < 32; i++)
        phy_printf("%d,", power[i]);
    phy_printf("\nwifi_correct_power:%d\n", phy_param.byte291);

    phy_printf("bt_pagain:");
    for (i = 0; i < 16; i++)
        phy_printf("0x%x,", bt_rf_gain[i]);
    phy_printf("\nbt_bbgain:");
    for (i = 0; i < 16; i++)
        phy_printf("0x%x,", bt_bb_gain[i]);
    phy_printf("\nbt_diggain:");
    for (i = 0; i < 16; i++)
        phy_printf("%d,", bt_power[i]);
    phy_printf("\nbt_correct_power:%d\n", phy_param.byte292);
}

int get_bias_ref_code(void)
{
    return 0;
}

uint16_t phy_get_vdd33(void)
{
    pbus_debugmode();
    g_phyFuns->callback116(5, 1, 128);
    g_phyFuns->i2c_write_reg_mask(0x6b, 1, 13, 7, 7, 1);
    int32_t voltage = get_sar2_vol_new(3);
    g_phyFuns->i2c_write_reg_mask(0x6b, 1, 13, 7, 7, 0);
    g_phyFuns->callback116(5, 1, 0);
    pbus_workmode();
    return voltage * 206 / 100;
}

void rfpll_cap_check(uint32_t print)
{
    uint16_t capacitance[14];
    uint8_t dac[14];

    for (uint32_t channel = 1; channel < 15; channel++) {
        chip_v7_set_chan(channel, 0);
        capacitance[channel - 1] = read_pll_cap();
        dac[channel - 1] = g_phyFuns->i2c_read_reg(0x62, 1, 6);
    }
    if (!print)
        return;
    phy_printf("ir_cap_ext:");
    for (int i = 0; i < 14; i++)
        phy_printf("%d,", capacitance[i]);
    phy_printf("\n");
    phy_printf("ir_dac_ext:");
    for (int i = 0; i < 14; i++)
        phy_printf("%d,", dac[i]);
    phy_printf("\n");
}

void pbus_print(void)
{
    uint32_t a = g_phyFuns->callback120(0, 1);
    uint32_t b = g_phyFuns->callback120(0, 2);
    phy_printf("rfrx:0x%x,0x%x;", a, b);
    a = g_phyFuns->callback120(4, 1);
    b = g_phyFuns->callback120(4, 2);
    uint32_t c = g_phyFuns->callback120(5, 1);
    phy_printf("rftx:0x%x,0x%x,0x%x;", a, b, c);
    a = g_phyFuns->callback120(1, 1);
    b = g_phyFuns->callback120(1, 2);
    phy_printf("bb:0x%x,0x%x;", a, b);
    a = g_phyFuns->callback120(2, 1);
    b = g_phyFuns->callback120(3, 1);
    c = g_phyFuns->callback120(2, 2);
    uint32_t d = g_phyFuns->callback120(3, 2);
    phy_printf("dco:%d,%d,%d,%d\n", a, b, c, d);
}

void debug_print_line(const char *text, int value)
{
    phy_printf("%s, %d\n", text, value);
}
