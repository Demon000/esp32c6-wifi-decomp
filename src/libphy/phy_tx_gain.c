#include "phy_api.h"
#include "wifi_phy_reg.h"

void wifi_get_tx_tab(uint16_t channel, int8_t *power, uint16_t *bb_gain, uint16_t *rf_gain, uint8_t print);
void bt_get_tx_tab(uint16_t *rf_gain, uint16_t *bb_gain, int8_t *power, uint8_t print);
void set_tx_gain_mem(uint8_t bt, uint8_t count, const uint16_t *rf_gain,
                     const uint16_t *bb_gain, const int8_t *power,
                     const uint16_t *dc, const uint16_t *iq);
void force_txrx_off(uint8_t enable);
uint32_t txbbgain_to_index(uint32_t gain);
uint16_t bt_bb_to_index(uint16_t gain);
void write_gain_mem_new(uint32_t data0, uint32_t data1, uint32_t data2, uint8_t index);
int32_t get_data_sat(int16_t value, int16_t maximum, int16_t minimum);
uint8_t get_tx_gain_value_new(uint8_t index, int16_t power, uint16_t *gain0, uint16_t *gain1,
                              int16_t *residual, const uint16_t *values0, const uint16_t *values1,
                              const int16_t *powers, uint8_t count, int16_t correction, int16_t limit);
void wifi_get_tx_gain_new(uint16_t channel, const int8_t *offsets, int8_t arg2, int8_t arg3,
                          const uint16_t *values0, const uint16_t *values1, const int16_t *powers,
                          int8_t *power, uint16_t *bb_gain, uint16_t *rf_gain, uint8_t print);
void bt_get_tx_gain_new(const int8_t *offsets, int8_t arg1, int8_t arg2,
                        const uint16_t *values0, const uint16_t *values1, const int16_t *powers,
                        int8_t *power, uint16_t *bb_gain, uint16_t *rf_gain, int8_t arg9, int8_t arg10,
                        uint8_t print);
int set_channel_rfpll_freq(uint16_t frequency, uint8_t xtal, int16_t offset);
void bt_txdc_cal_new(void);
void bt_tx_pwctrl_init_new(void);
void get_rate_fcc_index(uint16_t channel, uint8_t *limits, const int8_t *arg2, const int8_t *arg3);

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

void set_tx_gain_mem(uint8_t bt, uint8_t count, const uint16_t *rf_gain,
                     const uint16_t *bb_gain, const int8_t *power,
                     const uint16_t *dc, const uint16_t *iq)
{
    uint8_t base = (bt ? 32 : 0) + (WIFI_PHY_REG_0410 >> 24);

    force_txrx_off(1);
    for (uint8_t i = 0; i < count; i++) {
        uint16_t dco[4];
        uint16_t gain;
        uint16_t index;
        uint16_t rf;

        if (bt) {
            gain = bb_gain[0];
            index = bt_bb_to_index(gain);
        } else {
            gain = bb_gain[i];
            index = txbbgain_to_index(gain);
        }
        for (int j = 0; j < 4; j++)
            dco[j] = dc[index * 4 + j];

        rf = rf_gain[i];
        uint8_t rf_low = rf & 7;
        uint8_t gain_high = gain >> 6;
        uint8_t gain_low = gain & 0x3f;
        uint32_t word2 = (power[i] << 7) | (rf_low >> 1);
        uint32_t word1 = (dco[0] << 8) | (dco[1] >> 1) | (gain_high << 17);
        uint32_t word0 = (dco[2] << 22) | (dco[1] << 31) | (dco[3] << 13);

        write_gain_mem_new((*iq & 0x1fff) | word0, word1 | (rf_low << 31) | (gain_low << 20) | 0x10000000,
                           word2 | ((rf >> 1) & 0x1c), base + i);
    }
    force_txrx_off(0);
}

void get_chan_target_power_new(uint16_t channel, int8_t power, int8_t *output, const int8_t *targets,
                              uint8_t fcc, const int8_t *arg5, const int8_t *arg6)
{
    uint8_t limits[4] = {84, 84, 84, 84};

    if (fcc == 1)
        get_rate_fcc_index(channel, limits, arg5, arg6);
    for (uint8_t i = 0; i < 18; i++) {
        int8_t target = targets[i];
        uint8_t limit;

        if (i < 2)
            limit = limits[0];
        else if (i < 6)
            limit = limits[1];
        else if (i < 14)
            limit = limits[2];
        else
            limit = limits[3];
        if (target <= (int8_t)limit)
            output[i] = target;
        else
            output[i] = limit;
        if (output[i] > power)
            output[i] = power;
    }
}

uint8_t get_tx_gain_value_new(uint8_t index, int16_t power, uint16_t *gain0, uint16_t *gain1,
                              int16_t *residual, const uint16_t *values0, const uint16_t *values1,
                              const int16_t *powers, uint8_t count, int16_t correction, int16_t limit)
{
    for (uint8_t attempts = 0; attempts < count; attempts++) {
        if (power >= powers[index]) {
            if (!index || power < powers[index - 1])
                break;
            index--;
        } else {
            if (index == count - 1)
                break;
            int16_t next = powers[index + 1];

            index++;
            if (power >= next)
                break;
        }
    }
    uint16_t difference = power - powers[index];

    *residual = difference;
    int16_t adjusted = difference + correction;

    if (adjusted > limit && index) {
        index--;
        *residual = power - powers[index];
    }
    *gain0 = values0[index];
    *gain1 = values1[index];
    return index;
}

void bt_get_tx_gain_new(const int8_t *offsets, int8_t arg1, int8_t arg2,
                        const uint16_t *values0, const uint16_t *values1, const int16_t *powers,
                        int8_t *power, uint16_t *bb_gain, uint16_t *rf_gain, int8_t arg9, int8_t arg10,
                        uint8_t print)
{
    uint16_t step = arg10 * 4;
    uint16_t temperature = arg9;
    uint8_t index = 0;

    for (int i = 0; i < 16; i++) {
        int16_t saturated = get_data_sat(temperature, 80, -60);
        uint16_t offset = offsets[1];
        int16_t level = arg2 - arg1 + saturated;
        int16_t residual;
        uint16_t gain0;
        uint16_t gain1;
        int16_t value;

        index = get_tx_gain_value_new(index, level, &gain0, &gain1, &residual, values0, values1, powers, 14,
                                      -offset, 12);
        value = residual - offset;
        rf_gain[i] = gain0;
        bb_gain[i] = gain1;
        if (value < -60)
            value = -60;
        if (value > 24)
            value = 24;
        power[i] = value;
        if (print)
            phy_printf("%d,0x%x,0x%x,%d, %d, power=%d, %d\n", i, rf_gain[i], bb_gain[i], value, residual,
                       saturated, level);
        temperature += step;
    }
}

void wifi_get_tx_gain_new(uint16_t channel, const int8_t *offsets, int8_t arg2, int8_t arg3,
                          const uint16_t *values0, const uint16_t *values1, const int16_t *powers,
                          int8_t *power, uint16_t *bb_gain, uint16_t *rf_gain, uint8_t print)
{
    uint16_t offset = g_phyFuns->set_chan_cal_interp(offsets, channel);
    int16_t negated_offset = -offset;
    uint8_t index = 0;

    for (int i = 0; i < 32; i++) {
        int8_t target = phy_param.byte6 - i * 4;
        int16_t level = target - arg2 + arg3;
        int16_t residual;
        uint16_t gain0;
        uint16_t gain1;

        index = get_tx_gain_value_new(index, level, &gain0, &gain1, &residual, values0, values1, powers, 16,
                                      negated_offset, -8);
        power[i] = residual - offset;
        bb_gain[i] = gain1;
        rf_gain[i] = gain0;
        if (print)
            phy_printf("%d,0x%x,0x%x,%d, %d, power=%d, %d\n", i, gain0, bb_gain[i], power[i], residual, target, level);
    }
}

void wifi_get_target_power_new(uint16_t channel, int8_t *output)
{
    get_chan_target_power_new(channel, phy_param.byte6, output, phy_param.data82,
                             phy_param.byte102, phy_param.data112, phy_param.data103);
}

void wifi_get_tx_tab(uint16_t channel, int8_t *power, uint16_t *bb_gain, uint16_t *rf_gain, uint8_t print)
{
    uint16_t values0[16] = { 63, 63, 47, 39, 31, 23, 14, 13, 12, 7, 5, 3, 2, 1, 0, 0 };
    uint16_t values1[16] = { [0] = 128, [14] = 128 };
    int16_t powers[16] = { 34, 26, 20, 15, 9, 0, -16, -22, -28, -35, -45, -59, -69, -83, -99, -107 };

    wifi_get_tx_gain_new(channel, phy_param.data241, phy_param.byte247, phy_param.byte291 - phy_param.byte8,
                         values0, values1, powers, power, bb_gain, rf_gain, print);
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

void bt_get_tx_tab(uint16_t *rf_gain, uint16_t *bb_gain, int8_t *power, uint8_t print)
{
    uint16_t values0[14] = { 63, 47, 31, 23, 15, 13, 7, 5, 3, 2, 1, 0, 0, 0 };
    uint16_t values1[14] = { 0 };
    int16_t powers[14] = { 27, 20, 9, 0, -12, -22, -35, -45, -56, -68, -81, -105, -105, -105 };

    bt_get_tx_gain_new(phy_param.data251, phy_param.byte254, phy_param.byte292 - phy_param.byte8,
                       values0, values1, powers, power, bb_gain, rf_gain, -96, 3, print);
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
