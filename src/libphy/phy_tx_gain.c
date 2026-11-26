#include "phy_api.h"

void wifi_get_tx_tab(uint16_t channel, int8_t *power, uint16_t *bb_gain, uint16_t *rf_gain, uint8_t print);
void bt_get_tx_tab(uint16_t *rf_gain, uint16_t *bb_gain, int8_t *power, uint8_t print);
void set_tx_gain_mem(uint8_t bt, uint8_t count, const uint16_t *rf_gain,
                     const uint16_t *bb_gain, const int8_t *power,
                     const uint16_t *dc, const uint16_t *iq);
void set_channel_rfpll_freq(uint16_t frequency, uint8_t xtal, int16_t offset);
void bt_txdc_cal_new(void);
void bt_tx_pwctrl_init_new(void);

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

void wifi_set_tx_gain(uint16_t channel, uint8_t print)
{
    uint16_t dc[8] = {
        phy_param.data398[0], phy_param.data398[1], 256, 256,
        phy_param.data398[2], phy_param.data398[3], 256, 256,
    };
    int8_t power[32];
    uint16_t bb_gain[32];
    uint16_t rf_gain[32];

    wifi_get_tx_tab(channel, power, bb_gain, rf_gain, print);
    if (!phy_param.byte7)
        set_tx_gain_mem(0, 32, rf_gain, bb_gain, power, dc, &phy_param.half208);
}

void bt_set_tx_gain(uint8_t print)
{
    int8_t power[16];
    uint16_t rf_gain[16];
    uint16_t bb_gain[16];

    bt_get_tx_tab(rf_gain, bb_gain, power, print);
    set_tx_gain_mem(1, 16, rf_gain, bb_gain, power, phy_param.data260, &phy_param.half208);
}

void bt_tx_gain_init(void)
{
    set_channel_rfpll_freq(2437, phy_param.byte81, 0);
    g_phyFuns->callback100(phy_param.data220, 6);
    bt_txdc_cal_new();
    bt_tx_pwctrl_init_new();
    bt_set_tx_gain(0);
}
