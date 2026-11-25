#include <stdio.h>
#include <string.h>
#include "phy_types.h"
#include "wifi_phy_reg.h"

void ets_delay_us(uint32_t delay);
int32_t linear_to_db(int32_t value, uint8_t arg1);
int8_t txiq_set_reg(int8_t value, uint8_t gain);
void get_iq_value(int8_t *iq, uint32_t word);
void rxiq_cover_mg_mp_new(uint8_t shift, uint8_t *gain, uint8_t *phase, uint8_t print);
void pbus_debugmode(void);
void pbus_workmode(void);
void pbus_set_dco(const uint16_t *data);

void phy_force_rx_gain_trig(void)
{
    if (!(WIFI_PHY_PBUS_FORCE_REG & 1))
        return;
    WIFI_PHY_RX_GAIN_CTRL_REG = (WIFI_PHY_RX_GAIN_CTRL_REG & 0x00ffffff) | 0x46000000;
    WIFI_PHY_RX_GAIN_CTRL_REG |= 0x00800000;
    ets_delay_us(1);
    WIFI_PHY_RX_GAIN_CTRL_REG &= ~0x00800000;
}

void ram_iq_est_enable(uint32_t mode, uint32_t samples)
{
    uint16_t *count = &phy_param.half418;

    *count = 0;
    WIFI_PHY_REG_0470 = (WIFI_PHY_REG_0470 & ~0x0c000000) | 0x04000000;
    WIFI_PHY_REG_0474 = (WIFI_PHY_REG_0474 & ~0x00180000) | 0x00100000;
    WIFI_PHY_REG_0474 = (WIFI_PHY_REG_0474 & ~0x0001fffc) | ((samples << 2) & 0x1fffc);
    WIFI_PHY_REG_0474 |= 1;
    ets_delay_us(1);
    WIFI_PHY_REG_0474 |= 2;
    phy_force_rx_gain_trig();
    while (!(WIFI_PHY_REG_04A0 & 0x00010000)) {
        if (((WIFI_PHY_REG_708C >> 12) & 0x7f) < 70)
            (*count)++;
    }
}

void dc_iq_est_high(uint32_t mode, int32_t samples, int32_t *result)
{
    g_phyFuns->callback160(mode, samples);
    int32_t count = samples + 1;
    int32_t i = (((int32_t)WIFI_PHY_REG_0488) >> 6) / count;
    result[0] = i;
    int32_t q = (((int32_t)WIFI_PHY_REG_048C) >> 6) / count;
    result[1] = q;
    int32_t power = ((int32_t)WIFI_PHY_REG_0490) / count;
    power = power * 8 - (i * i + q * q);
    if (power < 0)
        power = 0;
    result[2] = linear_to_db(power, 0) + 8;
    g_phyFuns->callback164();
}

void rfcal_rxiq_new(uint8_t shift, uint16_t tone, uint8_t attenuation,
                     uint8_t *output, uint8_t print)
{
    uint8_t gain;
    uint8_t phase;

    WIFI_PHY_REG_0450 |= 0x20000000;
    WIFI_PHY_REG_0450 &= ~0x40000000;
    g_phyFuns->callback152(1, tone, attenuation, 0, 0, 0);
    rxiq_cover_mg_mp_new(shift, &gain, &phase, print);
    g_phyFuns->callback156(1);
    output[0] = gain;
    output[1] = phase;
}

void set_lb_txiq_new(uint32_t word)
{
    int8_t iq[2];

    get_iq_value(iq, word);
    txiq_set_reg(iq[0], 1);
    txiq_set_reg((int8_t)(iq[1] - 4), 0);
}

void phy_check_rx_sat(void)
{
    uint16_t dco[4] = {256, 256, 256, 256};
    uint16_t count = 0;

    pbus_debugmode();
    g_phyFuns->pbus_xpd_rx_on(0);
    pbus_set_dco(dco);
    phy_force_rx_gain_trig();
    ets_delay_us(5);
    for (int16_t remaining = 100; remaining; remaining--) {
        if (((WIFI_PHY_REG_708C >> 12) & 0x7f) < 70)
            count++;
    }
    if (count)
        phy_param.byte420 = 1;
    pbus_workmode();
}
