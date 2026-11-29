#include <stdio.h>
#include <string.h>
#include "phy_types.h"
#include "wifi_phy_reg.h"

void ets_delay_us(uint32_t delay);
int32_t linear_to_db(int32_t value, uint8_t arg1);
int8_t txiq_set_reg(int8_t value, uint8_t gain);
void get_iq_value(int8_t *iq, uint32_t word);
void rxiq_cover_mg_mp_new(uint8_t shift, int8_t *gain, int8_t *phase, uint8_t print);
void pbus_debugmode(void);
void pbus_workmode(void);
void pbus_set_dco(const uint16_t *data);
int8_t rxiq_set_reg(int8_t value, uint8_t gain);
int32_t get_data_sat(int16_t value, int16_t maximum, int16_t minimum);
void rxiq_get_mis_new(uint8_t shift, int8_t *mismatch, uint8_t print);
int abs_temp(int value);
int phy_printf(const char *format, ...);
void chip_v7_set_chan_ana(uint16_t channel);
void set_rxclk_en(uint32_t enable);
void set_txclk_en(uint32_t enable);
void rx_pbus_reset(uint32_t enable);
void pbus_rx_dco_cal_1step_new(uint8_t bt, uint8_t step, uint32_t samples, int16_t *dco, uint8_t *state);
void dc_iq_est(uint32_t mode, int32_t samples, int32_t *result);
int16_t get_dco_comp(uint8_t first, uint8_t mode, int16_t estimate, int16_t previous, uint8_t ones, uint8_t high);
void pbus_rx_dco_cal(uint32_t samples, int16_t *dco, uint8_t arg2, uint8_t arg3, uint8_t print);
uint16_t get_rfcal_rxiq_data_new(uint16_t gain, uint8_t attenuation, uint8_t print);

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

void dc_iq_est_new(uint32_t mode, int32_t samples, int32_t *result, uint8_t high)
{
    uint8_t shift = high ? 4 : 6;

    ram_iq_est_enable(mode, samples);

    int32_t count = samples + 1;
    int32_t i = ((int32_t)WIFI_PHY_REG_0488 >> shift) / count;

    result[0] = i;

    int32_t q = ((int32_t)WIFI_PHY_REG_048C >> shift) / count;

    result[1] = q;

    int32_t power = (int32_t)WIFI_PHY_REG_0490 / count * 8;
    int32_t dc = i * i + q * q;

    if (high)
        dc >>= 4;
    power -= dc;
    if (power < 0)
        power = 0;
    result[2] = (linear_to_db(power, 0) + 8) >> 4;
    g_phyFuns->callback164();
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

void rxiq_get_mis_new(uint8_t shift, int8_t *mismatch, uint8_t print)
{
    int32_t i0;
    int32_t q0;
    int32_t i1;
    int32_t q1;
    int32_t sum_i;
    int32_t sum_q;
    int32_t diff_i;
    int32_t diff_q;
    int64_t power;
    int64_t gain;
    int64_t phase;
    int8_t gain_mismatch;
    int8_t phase_mismatch;
    uint16_t samples = 1 << shift;

    g_phyFuns->callback160(1, samples);
    i0 = WIFI_PHY_REG_0478;
    q1 = WIFI_PHY_REG_0484;
    i1 = WIFI_PHY_REG_0480;
    q0 = WIFI_PHY_REG_047C;
    i0 >>= shift - 2;
    q1 >>= shift - 2;
    i1 >>= shift - 2;
    q0 >>= shift - 2;
    diff_i = i0 - q1;
    diff_q = q0 + i1;
    sum_i = i0 + q1;
    sum_q = q0 - i1;

    power = (int64_t)sum_i * sum_i + (int64_t)sum_q * sum_q;
    gain = (int64_t)sum_i * diff_i - (int64_t)sum_q * diff_q;
    phase = (int64_t)sum_q * diff_i + (int64_t)sum_i * diff_q;
    if (!power)
        power = 1;

    gain_mismatch = (gain << 9) / power;
    gain_mismatch = (gain_mismatch + 1) >> 1;
    phase_mismatch = (phase << 10) / power;
    phase_mismatch = (phase_mismatch + 1) >> 1;
    mismatch[0] = gain_mismatch;
    mismatch[1] = phase_mismatch;
    if (print)
        phy_printf("%d, %d-%d, ", (int32_t)WIFI_PHY_REG_0490 >> (shift - 3), mismatch[0], mismatch[1]);
    g_phyFuns->callback164();
}

void rxiq_cover_mg_mp_new(uint8_t shift, int8_t *gain_out, int8_t *phase_out, uint8_t print)
{
    int8_t gain = 0;
    int8_t phase = 0;
    int8_t mismatch[2];

    for (uint8_t remaining = 2; remaining; remaining--) {
        gain = rxiq_set_reg(gain, 1);
        phase = rxiq_set_reg(phase, 0);
        rxiq_get_mis_new(shift, mismatch, print);
        gain += mismatch[0];
        phase -= mismatch[1];
    }

    gain = get_data_sat(gain, 31, -31);
    phase = get_data_sat(phase, 63, -63);
    rxiq_set_reg(gain, 1);
    rxiq_set_reg(phase, 0);

    *gain_out = gain;
    *phase_out = phase;
}

void rfcal_rxiq_new(uint8_t shift, uint16_t tone, uint8_t attenuation,
                     int8_t *output, uint8_t print)
{
    int8_t gain;
    int8_t phase;

    WIFI_PHY_REG_0450 |= 0x20000000;
    WIFI_PHY_REG_0450 &= ~0x40000000;
    g_phyFuns->callback152(1, tone, attenuation, 0, 0, 0);
    rxiq_cover_mg_mp_new(shift, &gain, &phase, print);
    g_phyFuns->callback156(1);
    output[0] = gain;
    output[1] = phase;
}

uint16_t get_rfcal_rxiq_data_new(uint16_t gain, uint8_t attenuation, uint8_t print)
{
    int8_t output[2];
    int16_t sum_gain = 0;
    int16_t sum_phase = 0;
    int i = 0;
    int8_t last_gain = 0;
    int8_t last_phase = 0;
    int8_t average_gain;
    int8_t average_phase;

    for (; i < 4; i++) {
        rfcal_rxiq_new(14, gain, attenuation, output, print);
        if (print)
            phy_printf("%d_%d_%d\n", i, output[0], output[1]);
        if (i && abs_temp(last_gain - output[0]) <= 1 && abs_temp(last_phase - output[1]) <= 1)
            break;
        last_gain = output[0];
        last_phase = output[1];
        sum_gain += last_gain;
        sum_phase += last_phase;
    }
    if (i == 4) {
        average_gain = (sum_gain + 2) >> 2;
        average_phase = (sum_phase + 2) >> 2;
    } else {
        average_gain = (last_gain + output[0] + 1) >> 1;
        average_phase = (last_phase + output[1] + 1) >> 1;
    }

    int8_t gain_out = get_data_sat(average_gain, 31, -31);
    uint8_t phase_out = get_data_sat(average_phase, 63, -63);

    return (gain_out << 8) | phase_out;
}

void rxdc_est_min_new(int32_t samples, uint8_t arg1, int32_t *output, uint8_t high)
{
    uint8_t count;
    int32_t minimum = 100;
    int32_t sample[3];

    for (count = 0; count < 8; count++) {
        dc_iq_est_new(1, samples, sample, high);
        if (sample[2] < minimum && (!phy_param.half418 || phy_param.byte420 == 1)) {
            output[2] = sample[2];
            output[0] = sample[0];
            output[1] = sample[1];
            minimum = sample[2];
        }
        if (minimum < 48 && (count > 1 || minimum < 36))
            return;
    }
    output[2] = 56;
}

void pbus_rx_dco_cal_1step_new(uint8_t bt, uint8_t step, uint32_t samples, int16_t *dco, uint8_t *state)
{
    uint8_t print = (phy_param.half16 >> 3) & 1;
    uint8_t stage = step == 1;
    int32_t est[3];
    int32_t low[3] = { 0 };
    int32_t high[3] = { 0 };
    uint8_t iterations = step == 1 ? 8 : 12;
    int16_t start_i = dco[0];
    int16_t start_q = dco[1];
    uint8_t gain = g_phyFuns->callback120(1, 2);
    uint8_t ones = 0;
    int32_t peak;
    int16_t dc_i;
    int16_t dc_q;
    int16_t corr_i;
    int16_t corr_q;
    uint8_t threshold;
    uint8_t shift;

    for (int i = 0; i < 6; i++)
        ones += (gain >> i) & 1;
    if (step != 1)
        threshold = bt ? 24 : 4;
    else
        threshold = (ones < 2 ? 2 : ones) - 1;

    *state = 0;
    dc_i = start_i;
    dc_q = start_q;
    for (uint8_t n = 0; n < iterations; n++) {
        dco[0] = dc_i;
        dco[1] = dc_q;
        g_phyFuns->callback116(2, stage + 1, dco[0]);
        g_phyFuns->callback116(3, stage + 1, dco[1]);
        if (step == 1) {
            ets_delay_us(10);
            rxdc_est_min_new(samples, 1, est, 0);
            shift = (ones < 2 ? 2 : ones) - 2;
            peak = est[2];
        } else {
            g_phyFuns->callback116(1, 2, 0);
            ets_delay_us(10);
            rxdc_est_min_new(samples, 1, low, 1);
            g_phyFuns->callback116(1, 2, 32);
            ets_delay_us(10);
            rxdc_est_min_new(samples, 1, high, 1);
            est[0] = high[0] - low[0];
            est[1] = high[1] - low[1];
            peak = high[2] < low[2] ? low[2] : high[2];
            shift = bt ? 5 : 2;
        }

        corr_i = 0;
        if (abs_temp(est[0]) >= threshold)
            corr_i = est[0] >> shift;
        corr_q = 0;
        if (abs_temp(est[1]) >= threshold)
            corr_q = est[1] >> shift;
        if (corr_i == 0) {
            if (abs_temp(low[0]) < 50)
                corr_i = est[0] > 0 ? 1 : (est[0] < 0 ? -1 : 0);
            else
                corr_i = low[0] >> shift;
        }
        if (corr_q == 0) {
            if (abs_temp(low[1]) < 50)
                corr_q = est[1] > 0 ? 1 : (est[1] < 0 ? -1 : 0);
            else
                corr_q = low[1] >> shift;
        }
        if (step != 1) {
            if (peak > 44) {
                corr_i = 0;
                corr_q = 0;
            } else if (abs_temp(est[0]) < 10 && abs_temp(est[1]) < 10) {
                /* The vendor evaluates this test and leaves the branch empty. */
            }
            if (step == 2) {
                corr_i = get_data_sat(corr_i, 5, -5);
                corr_q = get_data_sat(corr_q, 5, -5);
            }
        }
        if (print)
            phy_printf("stage=%d,rfrx=0x%x,bb2=0x%x; i=%d, dco: %d,%d,%d,%d; res dc: %d,%d,%d; %d,%d,%d; %d,%d;,"
                       "scale=%d,%d\n", stage, g_phyFuns->callback120(0, 1), g_phyFuns->callback120(1, 2), n,
                       g_phyFuns->callback120(2, 1), g_phyFuns->callback120(3, 1),
                       g_phyFuns->callback120(2, 2), g_phyFuns->callback120(3, 2), low[0], low[1], low[2],
                       high[0], high[1], high[2], est[0], est[1], corr_i, corr_q);
        if (abs_temp(est[0]) <= threshold && abs_temp(est[1]) <= threshold && peak <= 45) {
            *state = 1;
            break;
        }
        if (abs_temp(est[0]) > threshold)
            dc_i -= corr_i;
        if (abs_temp(est[1]) > threshold)
            dc_q -= corr_q;
        dc_i = dc_i > 511 ? 511 : dc_i;
        dc_i = dc_i < 0 ? 0 : dc_i;
        dc_q = dc_q > 511 ? 511 : dc_q;
        dc_q = dc_q < 0 ? 0 : dc_q;
    }
    if (!*state && step != 1) {
        dco[0] = start_i;
        dco[1] = start_q;
    }
    if (dco[0] < 0)
        dco[0] = 0;
    else if (dco[0] > 511)
        dco[0] = 511;
    if (dco[1] < 0)
        dco[1] = 0;
    else if (dco[1] > 511)
        dco[1] = 511;
    g_phyFuns->callback116(2, stage + 1, dco[0]);
    g_phyFuns->callback116(3, stage + 1, dco[1]);
}

void get_iq_value(int8_t *iq, uint32_t word)
{
    int8_t high = word >> 7;
    int8_t low;
    int i = high;
    int q;
    int value = i & 0x3f;

    if (!(i & 0x20))
        iq[0] = value;
    else
        iq[0] = value - 0x40;

    low = word;
    q = low;
    value = q & 0x7f;
    if (!(q & 0x40))
        iq[1] = value;
    else
        iq[1] = value - 0x80;
}

void set_lb_txiq_new(uint32_t word)
{
    int8_t iq[2];

    get_iq_value(iq, word);
    txiq_set_reg(iq[0], 1);
    txiq_set_reg((int8_t)(iq[1] - 4), 0);
}

void set_rx_gain_cal_iq_new(uint8_t bt, uint16_t gain, uint16_t *output, uint8_t print)
{
    int16_t dco[4] = { 256, 256, 256, 256 };
    uint8_t debug = (phy_param.half16 >> 3) & 1;
    uint8_t saved = 0;
    int16_t attenuation = 48;
    uint16_t bb_gain = 32;

    if (bt) {
        saved = g_phyFuns->callback92(103, 1, 3, 2, 2);
        g_phyFuns->i2c_write_reg_mask(103, 1, 3, 2, 2, 0);
    }

    dco[0] = 256;
    dco[1] = 256;
    g_phyFuns->set_loopback_gain(0, 67, bb_gain);
    set_lb_txiq_new(phy_param.txiq[0]);
    pbus_rx_dco_cal(4000, dco, 10, 0, debug);

    for (int i = 0; i < 2; i++) {
        int32_t power;

        g_phyFuns->callback116(1, 1, 0);
        g_phyFuns->callback116(1, 1, 505);
        g_phyFuns->callback152(1, gain, attenuation, 0, 0, 0);
        g_phyFuns->callback160(1, 1023);
        power = (int32_t)WIFI_PHY_REG_0490 >> 7;
        if (print)
            phy_printf("total_pwr=%ld, min=%ld, max=%ld, rftx=0x%x, bb=0x%x, rfrx2=%x,att=%d, dc_i=%d, dc_q=%d\n",
                       power, 0x1000, 0x20000, g_phyFuns->callback120(5, 1), g_phyFuns->callback120(1, 2),
                       g_phyFuns->callback120(0, 2), attenuation, (int32_t)WIFI_PHY_REG_0488 >> 16,
                       (int32_t)WIFI_PHY_REG_048C >> 16);
        g_phyFuns->callback164();
        g_phyFuns->callback156(1);

        if (power > 0x20000) {
            if (bb_gain)
                bb_gain = 0;
            else
                attenuation += 24;
        } else if (power < 0x1000) {
            attenuation -= 24;
        } else {
            break;
        }

        g_phyFuns->set_loopback_gain(0, 67, bb_gain);
        pbus_rx_dco_cal(4000, dco, 10, 0, debug);
        if (attenuation < 0)
            attenuation = 0;
        if (attenuation > 120)
            attenuation = 120;
    }

    if (print)
        phy_printf("rxiq: rftx=0x%x, rfrx=x%x, att=%d, bb=0x%x\n", 0, 260, attenuation, bb_gain);
    *output = get_rfcal_rxiq_data_new(gain, attenuation, print);
    if (bt)
        g_phyFuns->i2c_write_reg_mask(103, 1, 3, 2, 2, saved);
}

void rx_chan_dc_sort(struct phy_rx_dc *dc, const uint8_t *state)
{
    uint8_t count = 0;
    uint8_t target;

    for (int8_t i = 0; i < 7; i++) {
        if (state[i] == 1)
            count++;
    }

    target = count ? 1 : 2;
    for (int8_t i = 0; i < 7; i++) {
        int8_t distance = 20;
        int8_t nearest = i;

        if (state[i])
            continue;

        for (int8_t j = 0; j < 7; j++) {
            if (state[j] == target) {
                int8_t d = abs_temp(i - j);

                if (d < distance) {
                    distance = d;
                    nearest = j;
                }
            }
        }
        int16_t dc_i = dc[nearest].i;
        int16_t dc_q = dc[nearest].q;

        dc[i].i = dc_i;
        dc[i].q = dc_q;
    }
}

int64_t phy_corr_get_pwr(void)
{
    int32_t i0 = (int32_t)WIFI_PHY_REG_0478 >> 12;
    int32_t q0 = (int32_t)WIFI_PHY_REG_047C >> 12;
    int32_t i1 = (int32_t)WIFI_PHY_REG_0480 >> 12;
    int32_t q1 = (int32_t)WIFI_PHY_REG_0484 >> 12;
    int32_t re = i0 + q1;
    int32_t im = q0 - i1;
    int64_t power = (int64_t)re * re + (int64_t)im * im;

    re = i0 - q1;
    im = q0 + i1;
    power += (int64_t)re * re + (int64_t)im * im;

    return power;
}

void set_rx_gain_cal_dc_new(uint8_t mode, uint8_t bt, struct phy_rx_dc *dc, struct phy_rx_dc *reference,
                            struct phy_rx_dc *channel_dc)
{
    int16_t dco[4] = { 256, 256, 256, 256 };
    int16_t dco_reference[4] = { 256, 256, 256, 256 };
    uint16_t wifi_gains[8] = { 0x40, 0x41, 0x43, 0x6b, 0x77, 0x79, 0x7b, 0x7f };
    uint16_t bt_gains[7] = { 0x41, 0x43, 0x6b, 0x77, 0x79, 0x7b, 0x7f };
    uint8_t gain_count = bt ? 7 : 8;
    uint16_t channels[7] = { 1, 3, 5, 7, 9, 11, 13 };
    uint8_t state;
    uint8_t channel_count = mode ? 7 : 1;

    if (mode == 1)
        gain_count = 1;

    for (uint8_t i = 0; i < channel_count; i++) {
        chip_v7_set_chan_ana(mode ? channels[i] : 14);
        pbus_debugmode();
        g_phyFuns->callback136();
        g_phyFuns->callback128();
        g_phyFuns->pbus_xpd_rx_on(0);
        set_rxclk_en(1);
        set_txclk_en(1);

        if (bt)
            g_phyFuns->i2c_write_reg_mask(103, 1, 3, 2, 2, 0);
        if (mode == 1) {
            dco[0] = dc[2].i;
            dco[1] = dc[2].q;
        } else if (!i && !mode && !bt) {
            g_phyFuns->callback124(0x43000);
            rx_pbus_reset(0);
            g_phyFuns->callback116(2, 2, 256);
            g_phyFuns->callback116(3, 2, 256);
            pbus_rx_dco_cal_1step_new(0, 0, 0x800, dco, &state);
            pbus_rx_dco_cal_1step_new(0, 1, 0x800, dco_reference, &state);
            reference->i = dco_reference[0];
            reference->q = dco_reference[1];
        }

        for (uint8_t j = 0; j < gain_count; j++) {
            uint16_t gain;

            if (bt)
                gain = bt_gains[j];
            else if (mode)
                gain = 127;
            else
                gain = wifi_gains[j];
            g_phyFuns->callback124(gain << 12);
            rx_pbus_reset(bt);
            if (bt == 1) {
                g_phyFuns->callback116(2, 2, 256);
                g_phyFuns->callback116(3, 2, 256);
            } else {
                g_phyFuns->callback116(2, 2, reference->i);
                g_phyFuns->callback116(3, 2, reference->q);
            }

            int step = mode == 1 ? 2 : 0;

            pbus_rx_dco_cal_1step_new(bt, step, 0x800, dco, &state);
            if (!mode) {
                dc[j].i = dco[0];
                dc[j].q = dco[1];
            } else {
                channel_dc[i].i = dco[0];
                channel_dc[i].q = dco[1];
            }
        }

        if (bt)
            g_phyFuns->i2c_write_reg_mask(103, 1, 3, 2, 2, 1);
        set_rxclk_en(0);
        set_txclk_en(0);
        g_phyFuns->callback128();
        pbus_workmode();
    }
}

uint8_t ram_bb_gain_index(uint32_t value)
{
    uint16_t table[7] = { 0, 0x20, 0x30, 0x38, 0x3c, 0x3e, 0x3f };
    uint8_t index = 0;

    for (; index < 7; index++) {
        if (table[index] == value)
            break;
    }

    return index;
}

uint8_t rfrx_gain_index_new(uint8_t bt, uint16_t gain)
{
    uint16_t wifi_gains[8] = { 0x40, 0x41, 0x43, 0x6b, 0x77, 0x79, 0x7b, 0x7f };
    uint16_t bt_gains[7] = { 0x41, 0x43, 0x6b, 0x77, 0x79, 0x7b, 0x7f };
    uint8_t count = bt ? 7 : 8;
    uint8_t i;

    for (i = 0; i < count; i++) {
        uint16_t value = bt ? bt_gains[i] : wifi_gains[i];

        if (value == gain)
            break;
    }

    return i;
}

void phy_check_rx_sat(void)
{
    int16_t dco[4] = {256, 256, 256, 256};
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

void pbus_rx_dco_cal_new(uint32_t samples, int16_t *dco, uint32_t delay, uint8_t mode, uint8_t print, uint8_t step)
{
    uint16_t gain = g_phyFuns->callback120(1, 2);
    uint32_t bits = gain & 63;
    uint8_t high = gain >> 6;
    uint8_t ones = 0;
    uint8_t threshold;

    while (bits) {
        ones += bits & 1;
        bits >>= 1;
    }
    g_phyFuns->callback116(2, 1, dco[0]);
    g_phyFuns->callback116(3, 1, dco[1]);
    g_phyFuns->callback116(2, 2, 256);
    g_phyFuns->callback116(3, 2, 256);
    if (mode)
        threshold = ones ? ones * 20 : 10;
    else
        threshold = ones > 2 ? (ones + 1) * 2 : ones * 2;

    for (uint8_t stage = step; stage <= step; stage++) {
        int index = stage;
        int16_t dc_i;
        int16_t dc_q;
        uint8_t iterations;
        int32_t est[3];
        int32_t prev[2];
        uint8_t n;

        if (index == 0) {
            dc_i = dco[0];
            dc_q = dco[1];
            iterations = 12;
        } else {
            dc_i = dco[2];
            dc_q = dco[3];
            iterations = 8;
        }

        for (n = 0; n != iterations; n++) {
            dco[index * 2] = dc_i;
            dco[index * 2 + 1] = dc_q;
            g_phyFuns->callback116(2, index + 1, dco[index * 2]);
            g_phyFuns->callback116(3, index + 1, dco[index * 2 + 1]);
            ets_delay_us(delay);
            dc_iq_est(1, samples, est);
            if (print) {
                phy_printf(" (%d,%d) ", dco[index * 2], dco[index * 2 + 1]);
                phy_printf("%d,%d ", est[0], est[1]);
            }
            if (abs_temp(est[0]) <= threshold && abs_temp(est[1]) <= threshold)
                break;
            if (n == 0) {
                prev[0] = est[0];
                prev[1] = est[1];
            }
            if (abs_temp(est[0]) > threshold)
                dc_i -= get_dco_comp(index == 0, mode, est[0], prev[0], ones, high);
            if (abs_temp(est[1]) > threshold)
                dc_q -= get_dco_comp(index == 0, mode, est[1], prev[1], ones, high);
            dc_i = get_data_sat(dc_i, 500, 20);
            dc_q = get_data_sat(dc_q, 500, 20);
            prev[0] = est[0];
            prev[1] = est[1];
        }
        dco[index * 2] = dc_i;
        dco[index * 2 + 1] = dc_q;
        if (print) {
            register int stage_register __asm__("s7") = index;

            __asm__ volatile ("" : "+r"(stage_register));
            index = stage_register;
            phy_printf("stage %d: bb=0x%x (%d,%d) %d; ", index + 1, gain, est[0], est[1], n);
            phy_printf("\n");
        }
    }
    if (print)
        phy_printf("\n");
}
