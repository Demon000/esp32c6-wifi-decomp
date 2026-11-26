#include "phy_api.h"
#include "wifi_phy_reg.h"

void txpwr_cal_track(bool bt, uint8_t update, uint8_t print);
void rfpll_cap_track(uint8_t print);
void phy_rfpll_cap_track_new(uint8_t print);
void phy_cal_param_track(uint8_t print);
int abs_temp(int value);
int32_t get_data_sat(int16_t value, int16_t maximum, int16_t minimum);
void phy_bbpll_cal(uint8_t enable);
void phy_dis_hw_set_freq_new(void);
void phy_en_hw_set_freq_new(void);
int16_t phy_rfpll_cap_correct_new(uint8_t print);
void force_txrx_off(uint8_t enable);
void pbus_clear_reg(void);
void set_rx_gain_table(uint16_t value, uint8_t mode);
void txiq_cal_init_new(void);
void txdc_cal_pwdet_init(uint8_t arg0, uint8_t retain);

void phy_rfpll_cap_track_new(uint8_t print)
{
    uint8_t threshold = 15;
    int16_t delta;

    if (phy_param.byte421 & 1)
        threshold = phy_param.byte422;
    if (abs_temp(phy_param.half0 - phy_param.half304) < threshold || phy_param.byte412)
        return;

    phy_param.byte412 = 1;
    phy_dis_hw_set_freq_new();
    delta = phy_rfpll_cap_correct_new(phy_param.byte9);
    if (print)
        phy_printf("temp=%d,%d,delta=%d\n", phy_param.half0, phy_param.half304, delta);
    phy_param.half304 = phy_param.half0;
    phy_en_hw_set_freq_new();
    phy_param.byte412 = 0;
}

void txpwr_correct(bool bt, int8_t *power, const int16_t *limits, int16_t temperature, int16_t reference)
{
    int8_t previous = *power;

    if (limits[1] < temperature)
        *power = ram_temp_to_power(limits[1], reference, bt);
    else if (limits[0] > temperature)
        *power = ram_temp_to_power(limits[0], reference, bt);
    else
        *power = phy_param.byte290;
    if (*power == previous)
        return;
    if (bt)
        bt_set_tx_gain(0);
    else
        wifi_set_tx_gain(phy_param.half284, 0);
}

void txpwr_cal_track(bool bt, uint8_t update, uint8_t print)
{
    int16_t reference = phy_param.half302;
    int16_t temperature;
    int8_t power;
    int threshold;

    threshold = abs_temp(phy_param.half0 - reference) < 8 ? 2 : 4;
    if (phy_param.byte416)
        threshold = 10;

    if (bt)
        temperature = get_data_sat(phy_param.half0, 105, -60);
    else
        temperature = get_data_sat(phy_param.half0, 80, -60);
    if (abs_temp(temperature - phy_param.half4) >= threshold)
        power = ram_temp_to_power(temperature, reference, bt);
    else
        power = phy_param.byte290;

    if (!update)
        return;
    if (bt) {
        if (phy_param.byte292 == power)
            return;
    } else if (phy_param.byte291 == power) {
        return;
    }

    phy_bbpll_cal(1);
    phy_param.byte290 = power;
    phy_param.half4 = phy_param.half0;
    if (bt) {
        phy_param.byte292 = power;
        bt_set_tx_gain(0);
    } else {
        phy_param.byte291 = power;
        wifi_set_tx_gain(phy_param.half284, 0);
    }
    if (print)
        phy_printf("correct_power=%d,%d,temp=%d %d\n", phy_param.byte292, phy_param.byte291, phy_param.half0, reference);
    phy_bbpll_cal(0);
}

void tx_i2c_track(void)
{
    if (phy_param.half0 <= 0) {
        if (phy_param.byte77 == 1)
            goto normal;
        g_phyFuns->i2c_write_reg_mask(107, 1, 3, 3, 0, 10);
        g_phyFuns->i2c_write_reg_mask(107, 1, 3, 7, 4, 3);
        g_phyFuns->i2c_write_reg_mask(107, 1, 7, 3, 0, 5);
        g_phyFuns->i2c_write_reg_mask(107, 1, 4, 7, 4, 6);
        phy_param.byte77 = 1;
    }
    if (phy_param.half0 > 54 && phy_param.byte77 != 2) {
        g_phyFuns->i2c_write_reg_mask(107, 1, 3, 3, 0, 11);
        g_phyFuns->i2c_write_reg_mask(107, 1, 3, 7, 4, 4);
        if (phy_param.half284 < 13)
            g_phyFuns->i2c_write_reg_mask(107, 1, 7, 3, 0, 7);
        else
            g_phyFuns->i2c_write_reg_mask(107, 1, 7, 3, 0, 5);
        g_phyFuns->i2c_write_reg_mask(107, 1, 4, 7, 4, 10);
        phy_param.byte77 = 2;
    }
normal:
    if ((uint16_t)(phy_param.half0 - 1) < 54 && phy_param.byte77 != 0) {
        g_phyFuns->i2c_write_reg_mask(107, 1, 3, 3, 0, 11);
        g_phyFuns->i2c_write_reg_mask(107, 1, 3, 7, 4, 3);
        if (phy_param.half284 < 13)
            g_phyFuns->i2c_write_reg_mask(107, 1, 7, 3, 0, 8);
        else
            g_phyFuns->i2c_write_reg_mask(107, 1, 7, 3, 0, 5);
        g_phyFuns->i2c_write_reg_mask(107, 1, 4, 7, 4, 10);
        phy_param.byte77 = 0;
    }
}

void phy_txpwr_track_slow(uint8_t enable)
{
    phy_param.byte416 = enable;
}

void bt_track_tx_power(uint8_t update, uint8_t print)
{
    txpwr_cal_track(1, update, print);
}

void wifi_track_tx_power(uint8_t update, uint8_t print)
{
    txpwr_cal_track(0, update, print);
}

void phy_param_track(uint8_t update, uint8_t print)
{
    uint32_t saved = g_phyFuns->callback0();

    if (!phy_param.byte23) {
        tsens_temp_read_new();
        if (phy_param.byte10)
            rfpll_cap_track(phy_param.byte9);
        wifi_track_tx_power(update, print);
        bt_track_tx_power(update, print);
    }
    g_phyFuns->callback4(saved);
}

void phy_cal_param_track(uint8_t print)
{
    uint8_t threshold;

    threshold = 30;
    if (phy_param.byte421 & 2)
        threshold = phy_param.byte422;
    if (abs_temp(phy_param.half408 - phy_param.half0) >= threshold) {
        uint32_t saved;
        uint32_t enable;
        uint16_t channel;
        int8_t bandwidth;

        phy_dis_hw_set_freq_new();
        force_txrx_off(1);
        pbus_clear_reg();
        channel = phy_param.half284;
        bandwidth = phy_param.byte287;
        if (print)
            phy_printf("cal:%d,%d\n", phy_param.half408, phy_param.half0);
        saved = WIFI_PHY_WIFI_ENABLE_REG;
        WIFI_PHY_WIFI_ENABLE_REG &= ~WIFI_PHY_WIFI_ENABLE_M;
        phy_param.word164 &= ~0x280;
        set_rx_gain_table(0x985, 0);
        chip_v7_set_chan(channel, bandwidth);
        enable = WIFI_REG_GET_FIELD(saved, WIFI_PHY_WIFI_ENABLE);
        enable |= WIFI_REG_GET_FIELD(WIFI_PHY_WIFI_ENABLE_REG, WIFI_PHY_WIFI_ENABLE);
        WIFI_REG_SET_FIELD(WIFI_PHY_WIFI_ENABLE_REG, WIFI_PHY_WIFI_ENABLE, enable);
        force_txrx_off(0);
        phy_en_hw_set_freq_new();
        phy_param.half408 = phy_param.half0;
    }

    threshold = 40;
    if (phy_param.byte421 & 2)
        threshold = phy_param.byte422;
    if (abs_temp(phy_param.half72 - phy_param.half0) < threshold)
        return;

    phy_dis_hw_set_freq_new();
    force_txrx_off(1);
    pbus_clear_reg();

    uint32_t enable = WIFI_REG_GET_FIELD(WIFI_PHY_WIFI_ENABLE_REG, WIFI_PHY_WIFI_ENABLE);
    uint16_t channel = phy_param.half284;
    int8_t bandwidth = phy_param.byte287;

    WIFI_PHY_WIFI_ENABLE_REG &= ~WIFI_PHY_WIFI_ENABLE_M;
    if (print)
        phy_printf("cal:%d,%d\n", phy_param.half72, phy_param.half0);
    g_phyFuns->bb_bss_cbw40(0);
    txiq_cal_init_new();
    txdc_cal_pwdet_init(0, 0);
    wifi_set_tx_gain(channel, 0);
    phy_param.half72 = phy_param.half0;
    g_phyFuns->bb_bss_cbw40(bandwidth);
    enable |= WIFI_REG_GET_FIELD(WIFI_PHY_WIFI_ENABLE_REG, WIFI_PHY_WIFI_ENABLE);
    WIFI_REG_SET_FIELD(WIFI_PHY_WIFI_ENABLE_REG, WIFI_PHY_WIFI_ENABLE, enable);
    force_txrx_off(0);
    phy_en_hw_set_freq_new();
}

void phy_param_track_tot(uint8_t wifi, uint8_t bt)
{
    uint32_t saved = g_phyFuns->callback0();

    if (!phy_param.byte23 && !phy_param.byte413) {
        if (phy_param.byte10)
            phy_rfpll_cap_track_new(phy_param.byte9);
        if (bt)
            bt_track_tx_power(phy_param.byte11, phy_param.byte9);
        if (wifi) {
            tx_i2c_track();
            wifi_track_tx_power(1, phy_param.byte9);
            if (!phy_param.byte410)
                phy_cal_param_track(phy_param.byte9);
        }
        tsens_temp_read_new();
    }
    g_phyFuns->callback4(saved);
}

void bt_track_pll_cap(void)
{
    phy_param_track_tot(0, 1);
}

void tx_pwctrl_background_(void)
{
    phy_param_track_tot(1, 0);
}
