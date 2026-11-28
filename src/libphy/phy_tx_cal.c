#include <stdio.h>
#include <string.h>
#include "phy_types.h"
#include "wifi_phy_reg.h"

int32_t get_data_sat(int32_t value, int16_t maximum, int16_t minimum);
int phy_printf(const char *format, ...);
uint16_t index_to_txbbgain(uint8_t index);
void pbus_debugmode(void);
void pbus_workmode(void);
int set_channel_rfpll_freq(uint16_t frequency, uint8_t xtal, int16_t offset);
void txcal_work_mode(void);
void dc_iq_est_high(uint32_t mode, int32_t samples, int32_t *result);
void dc_iq_est(uint32_t mode, int32_t samples, int32_t *result);
void pbus_set_dco(const uint16_t *dc);
void ets_delay_us(uint32_t delay);
void set_txclk_en(uint32_t enable);
int32_t get_power_atten(int16_t tone, int8_t attenuation, uint8_t gain, uint16_t reference, uint8_t arg4);
int8_t txiq_set_reg(int8_t value, uint8_t gain);
void txiq_get_mis_pwr(uint8_t mode, uint8_t power, int16_t tone, int16_t *pwr1, int16_t *pwr2);
uint32_t get_tone_sar_dout(uint8_t mode);
int abs_temp(int value);
void txiq_cover_new(uint8_t power, int16_t tone, int8_t *mismatch, uint8_t print_history, uint8_t print);
uint32_t bt_bb_to_index(uint16_t gain);
void pbus_rx_dco_cal(uint32_t samples, int16_t *dco, uint8_t arg2, uint8_t arg3, uint8_t print);
void pwdet_ref_code(uint16_t value);
void txdc_cal_new(uint16_t *data);
void txdc_cal_pwdet(uint16_t *dc, uint8_t print);
void rfcal_txiq_new(uint8_t arg0, uint16_t *dco, uint16_t *output,
                     uint16_t tone, int8_t attenuation, uint8_t mode);
int16_t get_power_db(uint16_t tone);
void rfcal_pwrctrl_new(uint8_t gain, uint8_t *base, uint8_t count, int8_t offset, int8_t *output, uint16_t tone,
                       int8_t attenuation, uint8_t print);
void tx_pwctrl_init_cal_new(uint8_t bt, int8_t *attenuation, int8_t *power, int8_t *calibration);

void txdc_cal_pwdet(uint16_t *dc, uint8_t print)
{
    uint16_t dco[4] = { dc[0], dc[1], 256, 256 };
    uint16_t code[100];
    uint8_t stop[2];

    for (uint8_t k = 0; k < 2; k++) {
        uint8_t step_n = 10;
        uint8_t step_p = 10;
        uint16_t off_p;
        uint16_t off_n;
        uint8_t i;
        uint8_t count = 0;
        uint16_t diff;
        uint8_t margin;
        uint16_t lowest;
        int16_t best_p;
        int16_t best_n;

        for (int j = 0; j < 2; j++) {
            uint32_t pos;
            uint32_t neg;

            dco[k] = dc[k] + step_p;
            pbus_set_dco(dco);
            ets_delay_us(10);
            pos = get_tone_sar_dout(2);
            dco[k] = dc[k] - step_n;
            pbus_set_dco(dco);
            ets_delay_us(10);
            neg = get_tone_sar_dout(2);
            if (pos > neg + 20)
                step_p -= 5;
            else if (neg > pos + 20)
                step_n -= 5;
            else
                break;
        }

        int direction;

        for (uint8_t dir = 0; (direction = dir) < 2; dir++) {
            uint32_t min = 0xffff;

            for (i = 0; i < 50; i++) {
                uint32_t value;

                off_p = step_p;
                off_n = step_n;
                dco[k] = dc[k] + (dir ? -(off_n + i) : off_p + i);
                pbus_set_dco(dco);
                ets_delay_us(10);
                value = get_tone_sar_dout(2);
                code[count++] = value;
                if (value < min)
                    min = value;
                stop[dir] = i;
                if (print)
                    phy_printf("%d,%d,%d, dco %d,%d, code %d,%d\n", k, dir, i, dco[0], dco[1], value, min);
                if (i > 5 && value > min + 30)
                    break;
            }
        }

        for (uint8_t n = 0; n < count; n++) {
            if (n == 0 || n == stop[0] + 1) {
                if (code[n + 1] < code[n])
                    code[n] = code[n + 1];
            } else if (code[n] < code[n - 1]) {
                code[n] = code[n - 1];
            }
        }

        diff = abs_temp(code[0] - code[stop[0] + 1]);
        margin = diff < 20 ? 20 : diff;
        lowest = code[stop[0] + 1] < code[0] ? code[stop[0] + 1] : code[0];
        best_p = dc[k] + off_p;
        best_n = dc[k] - off_n;
        for (uint8_t n = 0; n < count; n++) {
            uint32_t threshold = margin + lowest;
            int16_t cand_p;
            int16_t cand_n;

            if (code[n] > threshold)
                continue;
            cand_p = dc[k] + off_p + n;
            cand_n = dc[k] - off_n - (n - (stop[0] + 1));
            if (n <= stop[0])
                best_p = cand_p;
            else
                best_n = cand_n;
            if (print)
                phy_printf("%d,%d,%d, %d,%d, %d, %d,%d, %d,%d\n", n, count, stop[0], cand_p, cand_n, code[n], best_p,
                           best_n, lowest, margin);
        }
        dco[k] = (best_p + best_n + 1) / 2 + 1;
        if (print)
            phy_printf("%d,%d,%d\n", dco[0], dco[1], dco[k]);
    }
    dc[0] = dco[0];
    dc[1] = dco[1];
    pbus_set_dco(dco);
}

void txdc_cal_pwdet_init(uint8_t arg0, uint8_t retain)
{
    uint8_t print = (phy_param.half16 >> 4) & 1;
    uint8_t saved_081c;
    uint32_t saved_ctrl;
    uint16_t *entry = phy_param.data398;
    uint16_t dc[2];

    phy_param.data398[0] = phy_param.data168[0];
    phy_param.data398[1] = phy_param.data168[1];
    phy_param.data398[2] = phy_param.data168[4];
    phy_param.data398[3] = phy_param.data168[5];
    saved_081c = WIFI_PHY_REG_081C;
    saved_ctrl = WIFI_PHY_PWDET_CTRL_REG;
    WIFI_PHY_REG_081C = (WIFI_PHY_REG_081C & ~0xff) | 0xf0;
    WIFI_PHY_PWDET_CTRL_REG = (WIFI_PHY_PWDET_CTRL_REG & ~0xff0) | 0x780;
    set_txclk_en(1);
    g_phyFuns->callback28();
    pbus_debugmode();
    g_phyFuns->callback136();
    g_phyFuns->callback128();
    g_phyFuns->callback152(1, 512, 120, 0, 0, 0);
    ets_delay_us(1);
    g_phyFuns->callback140(63, 0);

    for (int i = 0; i < 2; i++, entry += 2) {
        uint16_t gain;

        dc[0] = entry[0];
        dc[1] = entry[1];
        gain = index_to_txbbgain(i);
        g_phyFuns->callback116(1, 2, gain);
        if (i == 0) {
            uint16_t sum[2] = { 0, 0 };

            for (uint8_t n = 0; n < 4; n++) {
                txdc_cal_pwdet(dc, print);
                sum[0] += dc[0];
                sum[1] += dc[1];
            }
            entry[0] = (sum[0] + 2) >> 2;
            entry[1] = (sum[1] + 2) >> 2;
        } else {
            txdc_cal_pwdet(dc, print);
            entry[0] = dc[0];
            entry[1] = dc[1];
        }
    }

    if (retain)
        return;

    uint16_t dco[4] = { 256, 256, 256, 256 };

    pbus_set_dco(dco);
    g_phyFuns->callback136();
    g_phyFuns->callback152(0, 128, 120, 0, 0, 0);
    pbus_workmode();
    set_txclk_en(0);
    WIFI_PHY_REG_081C = (WIFI_PHY_REG_081C & ~0xff) | saved_081c;
    WIFI_PHY_PWDET_CTRL_REG = (saved_ctrl & 0xff0) | (WIFI_PHY_PWDET_CTRL_REG & ~0xff0);
}

void txdc_cal_new(uint16_t *data)
{
    int16_t dc_i = 256;
    int16_t dc_q = 256;
    uint8_t n;
    int16_t step = 124;
    int16_t sum_i = 0;
    int16_t sum_q = 0;

    g_phyFuns->callback116(2, 2, 256);
    g_phyFuns->callback116(3, 2, 256);
    data[2] = 256;
    data[3] = 256;
    set_txclk_en(1);
    g_phyFuns->callback152(1, 600, 120, 0, 0, 0);

    for (n = 0; n < 12; n++) {
        bool high_i;
        bool high_q;

        g_phyFuns->callback116(3, 1, dc_q);
        g_phyFuns->callback116(2, 1, dc_i);
        ets_delay_us(2);
        WIFI_PHY_REG_0418 |= 2;
        WIFI_PHY_REG_0418 &= ~1;
        WIFI_PHY_REG_0418 |= 1;
        while (!(WIFI_PHY_REG_0418 & BIT(22)))
            ;
        high_i = WIFI_PHY_REG_0418 & BIT(29);
        high_q = WIFI_PHY_REG_0418 & BIT(28);

        if (!high_i) {
            dc_i += step;
            if (dc_i > 511)
                dc_i = 511;
        } else {
            dc_i -= step;
            if (dc_i < 0)
                dc_i = 0;
        }
        if (!high_q) {
            dc_q += step;
            if (dc_q > 511)
                dc_q = 511;
        } else {
            dc_q -= step;
            if (dc_q < 0)
                dc_q = 0;
        }
        if (step == 2)
            step = 1;
        else
            step = (step >> 1) + 1;
        if (n > 7) {
            sum_i += dc_i;
            sum_q += dc_q;
        }
    }

    dc_q = (sum_q + 2) >> 2;
    g_phyFuns->callback116(3, 1, dc_q);
    dc_i = (sum_i + 2) >> 2;
    g_phyFuns->callback116(2, 1, dc_i);
    data[0] = dc_i;
    data[1] = dc_q;
    WIFI_PHY_REG_0418 &= ~2;
    WIFI_PHY_REG_0418 &= ~1;
    g_phyFuns->callback152(0, 600, 120, 0, 0, 0);
}

void bt_txdc_cal_new(void)
{
    if (phy_param.word164 & 0x1000)
        return;
    pbus_debugmode();
    g_phyFuns->callback140(15, 0);
    void (*write)(uint8_t, uint8_t, uint16_t) = g_phyFuns->callback116;
    uint16_t value = g_phyFuns->callback120(1, 1);
    write(1, 1, value | 2);
    g_phyFuns->callback116(4, 2, phy_param.byte20 << 3);
    txdc_cal_new(&phy_param.data260[0]);
    g_phyFuns->pbus_xpd_rx_on(0);
    pbus_workmode();
    phy_param.word164 |= 0x1000;
}

void txdc_cal_init_new(uint16_t *dc, uint8_t gain, uint8_t mode, uint8_t loopback)
{
    uint8_t print = (phy_param.half16 >> 4) & 1;

    pbus_debugmode();
    g_phyFuns->callback140(gain, mode);
    if (loopback) {
        void (*write)(uint8_t, uint8_t, uint16_t) = g_phyFuns->callback116;
        uint16_t value = g_phyFuns->callback120(1, 1);

        write(1, 1, value | 2);
    }
    if (print)
        phy_printf("%d txdc: ", loopback);
    for (uint8_t i = 0; i < 5; i++) {
        uint16_t *entry = &dc[i * 4];
        uint16_t bb_gain = index_to_txbbgain(i);

        g_phyFuns->callback116(1, 2, bb_gain);
        txdc_cal_new(entry);
        if (print)
            phy_printf("bb=0x%x,%d,%d,%d,%d,", bb_gain, entry[0], entry[1], entry[2], entry[3]);
    }
    g_phyFuns->pbus_xpd_rx_on(0);
    pbus_workmode();
    if (print)
        phy_printf("\n");
}

void txiq_cover_new(uint8_t power, int16_t tone, int8_t *mismatch, uint8_t print_history, uint8_t print)
{
    int8_t low_power = power - 12;
    int8_t history[10][2];
    uint8_t n;
    int8_t count = 0;
    int8_t iq_i = 0;
    int8_t iq_q = 0;
    int8_t sum_i = 0;
    int8_t sum_q = 0;

    if (low_power < 0)
        low_power = 0;

    for (n = 0; n < 7; n++) {
        int16_t pwr1;
        int16_t pwr2;
        int16_t divisor;
        int32_t diff;

        iq_i = txiq_set_reg(iq_i, 1);
        iq_q = txiq_set_reg(iq_q, 0);

        txiq_get_mis_pwr(1, low_power, tone, &pwr1, &pwr2);
        divisor = pwr1 < pwr2 ? pwr1 : pwr2;
        if (divisor == 0)
            divisor = 1;
        diff = (((pwr2 - pwr1) << 11) / divisor + 16) >> 5;
        mismatch[0] = diff;
        if (print)
            phy_printf("sar_code=%d, pwr1=%d, pwr2=%d, diff_pwr=%d, mis_data[0]=%d\n", get_tone_sar_dout(1), pwr1,
                       pwr2, diff, mismatch[0]);

        txiq_get_mis_pwr(0, power, tone, &pwr1, &pwr2);
        diff = (pwr1 - pwr2) << 12;
        divisor = pwr1 + pwr2;
        if (divisor == 0)
            divisor = 1;
        diff = (diff / divisor + 8) >> 4;
        mismatch[1] = diff;
        if (print)
            phy_printf("sar_code=%d, pwr1=%d, pwr2=%d, diff_pwr=%d, mis_data[1]=%d\n", get_tone_sar_dout(1), pwr1,
                       pwr2, diff, mismatch[1]);

        if (n < 3) {
            iq_i -= mismatch[0];
            iq_q -= mismatch[1];
        } else {
            sum_i += mismatch[0];
            sum_q += mismatch[1];
            if (n == 6) {
                iq_i -= (sum_i + 2) >> 2;
                iq_q -= (sum_q + 2) >> 2;
            }
        }
        history[count][0] = mismatch[0];
        history[count][1] = mismatch[1];
        count++;
    }
    txiq_set_reg(iq_i, 1);
    txiq_set_reg(iq_q, 0);
    mismatch[0] = iq_i;
    mismatch[1] = iq_q;
    history[count][0] = iq_i;
    history[count][1] = iq_q;
    count++;

    if (print_history) {
        uint8_t k;

        for (k = 0; k < count; k++)
            phy_printf("%d,%d; ", history[k][0], history[k][1]);
        phy_printf("\n");
    }
}

void rfcal_txiq_new(uint8_t arg0, uint16_t *dco, uint16_t *output,
                     uint16_t tone, int8_t attenuation, uint8_t mode)
{
    uint8_t gain = 64 - phy_param.byte43;
    uint16_t reference = phy_param.half14;
    int8_t mismatch[2];
    uint32_t saved;
    uint8_t power;

    WIFI_PHY_REG_0450 |= 0x2000;
    WIFI_PHY_REG_0450 &= ~0x4000;
    g_phyFuns->callback148();
    g_phyFuns->callback116(1, 2, 0);
    if (mode == 1) {
        void (*write)(uint8_t, uint8_t, uint16_t) = g_phyFuns->callback116;
        uint16_t value = g_phyFuns->callback120(1, 1);

        write(1, 1, value | 2);
    }
    if (mode == 2) {
        g_phyFuns->callback12(1);
        txdc_cal_new(dco);
    } else {
        pbus_set_dco(dco);
    }

    saved = WIFI_PHY_TX_TONE0_REG;
    power = get_power_atten(tone, attenuation, gain, reference, 0);
    txiq_cover_new(power, tone, mismatch, 0, 0);
    txcal_work_mode();
    mismatch[0] = get_data_sat(mismatch[0], 31, -31);
    mismatch[1] = get_data_sat(mismatch[1], 63, -63);
    *output = ((mismatch[0] & 0x3f) << 7) | (mismatch[1] & 0x7f);
    WIFI_PHY_TX_TONE0_REG = saved;
    if (mode == 2)
        g_phyFuns->callback12(0);
    WIFI_PHY_REG_0450 |= 0x4000;
}

void txiq_cal_init_new(void)
{
    if (phy_param.word164 & 0x4000)
        return;
    int16_t attenuation = phy_param.byte24;
    int8_t selected = attenuation < 0 ? 0 : attenuation;
    uint16_t dco[4];

    rfcal_txiq_new(0, &phy_param.data168[0], phy_param.txiq, 128, selected, 0);
    if (attenuation < 0)
        attenuation = 0;
    selected = get_data_sat((int16_t)(attenuation - 20), 120, 0);
    rfcal_txiq_new(0, dco, &phy_param.half230, 128, selected, 2);
    phy_param.word164 |= 0x4000;
}

void rfcal_pwrctrl_new(uint8_t gain, uint8_t *base, uint8_t count, int8_t offset, int8_t *output, uint16_t tone,
                       int8_t attenuation, uint8_t print)
{
    int16_t servo = 0;

    for (int8_t i = count - 1; i >= 0; i--) {
        uint16_t target = base[i];
        int16_t att;
        int16_t err_last = 2;

        if (i < count - 1)
            servo = servo + base[i + 1] - target;
        for (uint8_t iter = 0; iter < 10; iter++) {
            int8_t correction = -servo;
            int16_t want = attenuation - correction;
            int16_t power;
            int16_t err;

            att = want < 0 ? 0 : want;
            att = att > 100 ? 100 : att;
            g_phyFuns->callback152(1, gain, att, 0, 0, 0);
            power = get_power_db(tone) + get_power_db(tone);
            power = (power + 4) >> 3;
            if (power < 0)
                power = 0;
            err = power - target;
            if (err > 24)
                err = 24;
            else if (err < -24)
                err = -24;
            if (print)
                phy_printf("i=%02d  acc=%03d  tgt=%03d  err=%03d  ser=%03d att=%03d\n", iter, power, target, err,
                           servo, att);
            bool done = (err == 0 && iter != 0) || (err == -1 && err_last == 1) || err_last == 0;

            if (done)
                break;
            if (want <= 0 && err < 0) {
                att = 0;
                break;
            }
            if (want >= 100 && err > 0) {
                att = 100;
                break;
            }
            if (err >= -2 && err <= 2)
                servo += err;
            else
                servo += err - (err >> 2);
            err_last = err;
        }
        int8_t result = att - offset;

        if (result >= -24)
            output[i] = result;
        else
            output[i] = -24;
    }
    g_phyFuns->callback156(1);
}

void rfcal_txcap_loop(uint8_t print, uint8_t *caps)
{
    for (int reg = 0; reg < 2; reg++) {
        int8_t cap = reg ? 13 : 7;
        int8_t step = reg ? 2 : 1;
        int16_t best = 0;

        *caps = cap;
        do {
            int32_t result[3];
            int16_t power;

            if (reg != 1)
                g_phyFuns->i2c_write_reg_mask(107, 1, 2, 3, 0, cap);
            else
                g_phyFuns->i2c_write_reg_mask(107, 1, 2, 7, 4, cap);
            dc_iq_est_high(1, 2048, result);
            power = result[2];
            if (print)
                phy_printf("%d, %d; ", cap, power);
            if (power > best) {
                *caps = cap;
                best = power;
            }
            cap -= step;
        } while (cap >= 0);

        if (print)
            phy_printf("reg_i=%d, indata=%d\n", reg, *caps);
        if (reg != 1)
            g_phyFuns->i2c_write_reg_mask(107, 1, 2, 3, 0, *caps);
        else
            g_phyFuns->i2c_write_reg_mask(107, 1, 2, 7, 4, *caps);
        caps++;
    }
}

void tx_cap_init_loop(void)
{
    uint8_t channels[4] = { 1, 6, 11, 14 };
    int16_t dco[4] = { 256, 256, 256, 256 };
    uint8_t print = (phy_param.half16 >> 7) & 1;

    for (int i = 0; i < 3; i++) {
        int32_t result[3];
        int8_t attenuation = 60;

        set_channel_rfpll_freq(channels[i], phy_param.byte81, 0);
        WIFI_PHY_REG_0910 |= 0x4000;
        WIFI_PHY_REG_0910 |= 0x8000;
        pbus_debugmode();
        g_phyFuns->pbus_xpd_rx_on(0);
        g_phyFuns->callback12(1);
        g_phyFuns->set_loopback_gain(0, 67, 32);
        pbus_rx_dco_cal(2048, dco, 10, 0, 0);
        g_phyFuns->i2c_write_reg_mask(107, 1, 2, 3, 0, 1);
        g_phyFuns->i2c_write_reg_mask(107, 1, 2, 7, 4, 5);

        for (int pass = 0; pass < 2; pass++) {
            g_phyFuns->callback152(1, 128, attenuation, 0, 0, 0);
            dc_iq_est(1, 2048, result);
            if (result[2] > 46)
                attenuation += 24;
            else if (result[2] > 31)
                break;
            else
                attenuation -= 24;
        }

        rfcal_txcap_loop(print, &phy_param.data220[i * 2]);
        g_phyFuns->callback156(1);
        g_phyFuns->callback12(0);
        g_phyFuns->callback136();
        pbus_workmode();
        WIFI_PHY_REG_0910 &= ~0x4000;
        WIFI_PHY_REG_0910 &= ~0x8000;
    }
}

void tx_pwctrl_init_cal_new(uint8_t bt, int8_t *attenuation, int8_t *power, int8_t *calibration)
{
    uint8_t base = 56 - phy_param.byte43;
    int8_t high = bt ? 40 : 34;
    int8_t low = bt ? 20 : 18;
    uint8_t gain = bt ? phy_param.byte3 : 128;
    int8_t offset = bt ? 18 : 40;
    uint8_t print = phy_param.half16 & 1;

    if (bt)
        g_phyFuns->callback100(phy_param.data220, 6);

    phy_param.byte417 = 1;
    for (int i = 0; i < 3; i++) {
        uint8_t channel = 0;

        switch (i) {
        case 0:
            channel = 1;
            break;
        case 1:
            channel = 6;
            break;
        case 2:
            channel = 11;
            break;
        }
        set_channel_rfpll_freq(channel, phy_param.byte81, 0);
        if (!bt)
            g_phyFuns->callback100(phy_param.data220, channel);
        rfcal_pwrctrl_new(gain, &base, 1, offset, &calibration[i], phy_param.half14, phy_param.byte24, print);
        attenuation[i] = calibration[i];
        phy_param.byte24 = calibration[i] + offset;
    }

    if (attenuation[0] < 12 || attenuation[0] > high) {
        int8_t excess = attenuation[0] - low;
        int8_t delta = get_data_sat(excess, 40, -40);

        *power = base + delta;
        attenuation[0] -= delta;
        attenuation[1] -= delta;
        attenuation[2] -= delta;
    } else {
        *power = base;
    }
    phy_param.byte417 = 0;
}

void tx_pwctrl_init_new(uint8_t arg0)
{
    if (phy_param.word164 & 0x100000)
        return;
    g_phyFuns->callback148();
    set_channel_rfpll_freq(1, phy_param.byte81, 0);
    g_phyFuns->callback100(&phy_param.data220[0], 1);
    pwdet_ref_code(80);
    tx_pwctrl_init_cal_new(0, &phy_param.data241[0], &phy_param.byte247, &phy_param.data244[0]);
    txcal_work_mode();
    phy_param.word164 |= 0x100000;
    phy_param.half284 = 11;
}

void bt_tx_pwctrl_init_new(void)
{
    uint8_t gain;
    uint8_t saved_gain;
    uint8_t saved_bias;
    uint8_t index;

    if (phy_param.word164 & 0x8000)
        return;

    gain = phy_param.byte19;
    saved_gain = g_phyFuns->i2c_read_reg(103, 1, 28);
    saved_bias = g_phyFuns->callback92(103, 1, 30, 5, 0);
    g_phyFuns->callback88(103, 1, 28, 2);
    g_phyFuns->callback88(103, 1, 29, 2);
    g_phyFuns->i2c_write_reg_mask(103, 1, 30, 5, 0, 2);
    g_phyFuns->i2c_write_reg_mask(103, 1, 31, 5, 0, 2);
    g_phyFuns->callback148();
    g_phyFuns->callback116(5, 1, gain + 448);
    g_phyFuns->callback116(1, 2, 0);
    void (*write)(uint8_t, uint8_t, uint16_t) = g_phyFuns->callback116;
    uint16_t value = g_phyFuns->callback120(1, 1);
    write(1, 1, value | 2);
    g_phyFuns->callback116(4, 2, phy_param.byte20 << 3);
    index = bt_bb_to_index(0);
    pbus_set_dco(&phy_param.data260[index * 4]);
    tx_pwctrl_init_cal_new(1, phy_param.data251, &phy_param.byte254, phy_param.data248);
    phy_param.half256 = 0;
    g_phyFuns->callback88(103, 1, 28, saved_gain);
    g_phyFuns->callback88(103, 1, 29, saved_gain);
    g_phyFuns->i2c_write_reg_mask(103, 1, 30, 5, 0, saved_bias);
    g_phyFuns->i2c_write_reg_mask(103, 1, 31, 5, 0, saved_bias);
    txcal_work_mode();
    phy_param.word164 |= 0x8000;
}
