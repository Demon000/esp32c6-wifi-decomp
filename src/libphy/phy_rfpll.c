#include "rom/ets_sys.h"
#include "phy_api.h"

void set_chan_reg(uint8_t value);
void wr_rx_gain_mem(uint8_t bt, uint8_t count, const uint32_t *table,
                    const int16_t *dc, const int16_t *iq, const int16_t *channel_dc,
                    uint16_t channel, uint8_t update);
void phy_rfpll_set_freq_offset(uint16_t frequency, uint8_t xtal, int16_t offset, uint8_t *sdm);
void phy_dis_hw_set_freq_1(void);
void phy_en_hw_set_freq(void);
void write_rfpll_sdm(const uint8_t *sdm);
void restart_cal(void);
void wait_rfpll_cal_end(void);
void disable_agc(void);
void force_txrx_off(uint8_t enable);
void phy_bbpll_cal(uint8_t enable);
uint16_t chan_to_freq(uint16_t channel);
void set_freq_i2c(uint16_t frequency);
int set_channel_rfpll_freq(uint16_t frequency, uint8_t xtal, int16_t offset);
void phy_freq_correct(uint8_t enable, int16_t offset);
void phy_i2c_master_mem_txcap(void);
void chan14_mic_cfg(uint8_t enable);
void phy_11p_set(uint32_t enable, uint32_t arg1);
void set_rx_comp_new(void);

void ram_rfpll_set_freq(uint16_t frequency, uint8_t xtal, int32_t offset, uint8_t *output)
{
    int32_t step = phy_param.byte423 ? 10 : 1;
    int64_t adjusted = (int64_t)offset * 1048576 / 1000 / step + (frequency * 1048576u);
    int32_t divisor;

    if (xtal == 1)
        divisor = 26;
    else if (xtal == 2)
        divisor = 32;
    else
        divisor = 40;
    uint32_t data = adjusted / (divisor * 3) - 0x1000000;

    output[4] = (data >> 27) & 1;
    output[3] = data >> 19;
    output[2] = data >> 11;
    output[1] = data >> 3;
    output[0] = data & 7;
}

void phy_rfpll_set_freq_offset(uint16_t frequency, uint8_t xtal, int16_t offset, uint8_t *sdm)
{
    uint32_t scaled = (uint32_t)frequency << 20;
    uint8_t crystal = xtal == 1 ? 26 : xtal == 2 ? 32 : 40;
    uint32_t value = scaled / (crystal * 3) + offset * 9 - 0x1000000;

    sdm[4] = (value >> 27) & 1;
    sdm[3] = value >> 19;
    sdm[2] = value >> 11;
    sdm[1] = value >> 3;
    sdm[0] = value & 7;
}

void phy_force_freq_set(uint8_t enable, uint16_t frequency, int32_t offset)
{
    uint8_t sdm[5];

    if (enable) {
        phy_param.byte10 = 0;
        phy_dis_hw_set_freq_1();
        g_phyFuns->i2c_write_reg_mask(98, 1, 11, 6, 6, 0);
        phy_rfpll_set_freq_offset(frequency, phy_param.byte81, offset, sdm);
        write_rfpll_sdm(sdm);
        restart_cal();
        wait_rfpll_cal_end();
    } else {
        phy_en_hw_set_freq();
        phy_param.byte10 = 1;
    }
}

int16_t rfpll_cap_correct_new(bool print)
{
    uint8_t status = (g_phyFuns->i2c_read_reg(98, 1, 12) >> 2) & 3;
    int16_t correction;
    int16_t before = 0;
    int16_t after = 0;

    if (status == 1)
        correction = 2;
    else if (status == 2)
        correction = -2;
    else
        correction = 0;
    if (correction) {
        before = read_pll_cap();
        after = before + correction;
        write_pll_cap(after);
        pll_cap_mem_update_new(correction);
    }
    if (print)
        phy_printf("%d,%d,%d\n", correction, before, after);
    return correction;
}

int16_t phy_rfpll_cap_init_cal_new(void)
{
    uint16_t cap_init = read_pll_cap();
    uint16_t cap;
    uint16_t sum = 0;
    uint8_t up;
    uint8_t count = 0;

    g_phyFuns->i2c_write_reg_mask(98, 1, 11, 6, 6, 1);

    for (up = 0; up < 2; up++) {
        int edges = 0;

        for (int i = 0; i < 10; i++) {
            uint8_t state;

            cap = cap_init - i;
            if (up)
                cap = cap_init + 1 + i;
            write_pll_cap(cap);
            ets_delay_us(5);
            state = (g_phyFuns->i2c_read_reg(98, 1, 12) >> 2) & 3;
            if (state == 0) {
                sum += cap;
                count++;
                continue;
            }
            if (state == 1 && up == 0)
                edges++;
            if (state == 2 && up == 1)
                edges++;

            if (edges >= 2)
                break;
        }
    }

    cap = count ? sum / count : cap_init;
    write_pll_cap(cap);

    return cap - cap_init;
}

int16_t phy_rfpll_cap_correct_new(uint8_t print)
{
    int16_t correction = phy_rfpll_cap_init_cal_new();

    if (correction)
        pll_cap_mem_update_new(correction);
    if (print)
        phy_printf("%d\n", correction);
    return correction;
}

void phy_set_freq(uint16_t frequency, int16_t offset)
{
    phy_param.half32 = offset;
    set_rf_freq_offset(phy_param.byte81, frequency, offset);
}

void chip_v7_set_chan_misc(uint16_t channel)
{
    uint32_t table[2];

    set_chan_reg(1);
    wifi_set_tx_gain(channel, 0);
    wr_rx_gain_mem(0, phy_param.byte289 + 1, table, phy_param.data334,
                   phy_param.data366, phy_param.data370, channel, 1);
}

void chip_v7_set_chan(uint16_t channel, int8_t bandwidth)
{
    uint32_t saved = g_phyFuns->callback0();
    int16_t offset = phy_param.half32;

    if (channel > 2000)
        channel = mhz2ieee(channel);
    phy_param.byte287 = bandwidth;
    phy_param.byte286 = bandwidth != 0;
    phy_param.half284 = channel;
    disable_agc();
    force_txrx_off(1);
    phy_bbpll_cal(1);
    uint16_t frequency = chan_to_freq(channel);

    set_freq_i2c(frequency);
    set_channel_rfpll_freq(frequency, phy_param.byte81, offset);
    chip_v7_set_chan_misc(channel);
    phy_i2c_master_mem_txcap();
    if (phy_param.byte38) {
        if (channel == 14)
            chan14_mic_cfg(1);
        else
            chan14_mic_cfg(0);
    }
    if (phy_param.byte40)
        phy_11p_set(phy_param.byte40, phy_param.byte41);
    set_rx_comp_new();
    phy_bbpll_cal(0);
    force_txrx_off(0);
    enable_agc();
    g_phyFuns->callback4(saved);
}

void chip_v7_set_chan_offset(int16_t offset)
{
    uint32_t state = g_phyFuns->callback0();

    phy_param.half32 = (offset + 2) & ~3;
    if (phy_param.byte161)
        phy_param.half32 += phy_param.byte162 * 8;

    phy_freq_correct(1, phy_param.half32);
    disable_agc();
    set_channel_rfpll_freq(phy_param.half284, phy_param.byte81, phy_param.half32);
    enable_agc();
    g_phyFuns->callback4(state);
}

int set_chanfreq(uint16_t frequency, int8_t bandwidth)
{
    chip_v7_set_chan(mhz2ieee(frequency), bandwidth);
    return 0;
}

void rfpll_chgp_cal(void)
{
    uint8_t code;

    g_phyFuns->i2c_write_reg_mask(98, 1, 15, 6, 6, 0);
    g_phyFuns->i2c_write_reg_mask(98, 1, 15, 5, 5, 0);
    g_phyFuns->i2c_write_reg_mask(98, 1, 15, 5, 5, 1);

    for (uint8_t i = 0; i < 100; i++) {
        ets_delay_us(20);
        if (g_phyFuns->callback92(98, 1, 14, 7, 7))
            break;
        if (i == 99)
            phy_printf("error: chgp_cal no done!!!\n");
    }

    code = g_phyFuns->callback92(98, 1, 14, 4, 0) * 7 / 6 + 9;
    g_phyFuns->i2c_write_reg_mask(98, 1, 15, 6, 6, 1);
    if (code > 31)
        code = 31;
    g_phyFuns->i2c_write_reg_mask(98, 1, 15, 4, 0, code);
    phy_param.byte406 = g_phyFuns->i2c_read_reg(98, 1, 15);
}
