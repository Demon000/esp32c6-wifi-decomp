#include <string.h>
#include "phy_types.h"
#include "wifi_phy_reg.h"

void chip_v7_set_chan_ana(uint8_t channel);
void set_rx_gain_cal_iq_new(uint8_t bt, uint16_t gain, uint16_t *output, uint8_t print);
void mac_enable_bb(void);
void pbus_debugmode(void);
void pbus_workmode(void);
void phy_reg_init(void);
void enable_agc(void);
void force_txrx_off(uint8_t enable);
int abs_temp(int value);
int phy_printf(const char *format, ...);
void set_rx_gain_table(uint16_t frequency, uint8_t print);
void chip_v7_set_chan(uint16_t channel, int8_t bandwidth);
void write_gain_mem_new(uint32_t data0, uint32_t data1, uint32_t data2, uint8_t index);
void set_rxclk_en(uint32_t enable);
void set_txclk_en(uint32_t enable);
uint8_t rfrx_gain_index_new(uint8_t bt, uint16_t gain);
void set_rx_gain_cal_dc_new(uint8_t mode, uint8_t bt, int16_t *dc, int16_t *reference, int16_t *channel_dc);
void wr_rx_gain_mem(uint8_t bt, uint8_t count, const uint32_t *table,
                    const int16_t *dc, const int16_t *reference, const int16_t *channel_dc,
                    uint16_t channel, uint8_t update);
void bt_gain_offset(uint8_t offset);
void iq_corr_enable(void);

uint8_t gen_rx_gain_table_new(uint32_t *table, uint8_t max_gain, const uint16_t *rf_gains, const int8_t *steps,
                              const int8_t *levels, uint8_t count, uint8_t print)
{
    uint8_t level = levels[0];
    uint16_t bb_gains[7] = { 0, 0x20, 0x30, 0x38, 0x3c, 0x3e, 0x3f };
    uint8_t j = 0;
    int levels_per_bb = 6;

    for (int8_t i = 0; i < 85; i++) {
        if (level == steps[j] + levels[j] && j < count - 1) {
            do {
                j++;
            } while (!steps[j] && j < count - 1);
            level = levels[j];
        }

        uint16_t rf = rf_gains[j];
        uint16_t bb = bb_gains[level / levels_per_bb] << 4;
        int fine = level % levels_per_bb;
        uint32_t value = (rf << 12) + bb + fine;

        table[i] = value;
        if (print)
            phy_printf("index: %d value: 0x%x 0x%x 0x%x %d %d %d %d\n", i, value, rf, bb, fine, count, j, steps[j]);
        if (level > max_gain) {
            if (print)
                phy_printf("max_gain: %d\n", i);
            return i;
        }
        level++;
    }

    return 85;
}

uint32_t get_rxbb_dc(const uint16_t (*values)[4], uint8_t index, int32_t fraction)
{
    if (index > 2)
        index = 2;

    const uint16_t *entry = values[index];
    int16_t delta0 = entry[2] - entry[0];
    int16_t delta1 = entry[3] - entry[1];
    uint16_t low = entry[0] + (delta0 * fraction + 2) / 4;
    uint16_t high = entry[1] + (delta1 * fraction + 2) / 4;

    return (high << 16) | low;
}

uint16_t phy_get_interp_data(const uint16_t *values, const uint16_t *positions, uint16_t position)
{
    if (position <= positions[0])
        return values[0];
    if (position >= positions[1])
        return values[1];
    return values[0] + (values[1] - values[0]) * (position - positions[0]) /
           (positions[1] - positions[0]);
}

void rxiq_cal_init(uint8_t mode, uint8_t arg1, uint8_t keep)
{
    if (!(phy_param.word164 & 0x400)) {
        chip_v7_set_chan_ana(6);
        g_phyFuns->callback100(phy_param.data220, 6);
        WIFI_PHY_REG_0910 |= 0x4000;
        WIFI_PHY_REG_0910 |= 0x8000;
        pbus_debugmode();
        g_phyFuns->pbus_xpd_rx_on(0);
        g_phyFuns->callback12(1);
        if (mode) {
            void (*write)(uint8_t, uint8_t, uint16_t) = g_phyFuns->callback116;
            uint16_t value = g_phyFuns->callback120(1, 1);

            write(1, 1, value | 2);
        }
        WIFI_PHY_REG_0450 |= 0x20000000;
        WIFI_PHY_REG_0450 |= 0x2000;
        WIFI_PHY_REG_0450 &= ~0x40000000u;
        WIFI_PHY_REG_0450 &= ~0x4000u;
        set_rx_gain_cal_iq_new(0, 128, phy_param.data212, 0);
        uint16_t *value = phy_param.data212;

        do {
            *value = ((*value >> 1) & 0x1f80) | (*value & 0x7f);
            value++;
        } while (value != phy_param.data212 + 4);
        if (!keep) {
            WIFI_PHY_REG_0450 |= 0x40000000;
            WIFI_PHY_REG_0450 |= 0x4000;
            WIFI_PHY_REG_0450 &= ~0x20000000u;
            WIFI_PHY_REG_0910 &= ~0x8000u;
            g_phyFuns->callback12(0);
            g_phyFuns->callback136();
            pbus_workmode();
        }
        phy_param.word164 |= 0x400;
    }
}

void phy_rx_table_init(void)
{
    phy_param.byte288 = 79;
    phy_param.byte289 = 79;
    for (uint32_t i = 0; i < 79; i++)
        write_gain_mem_new(0x40200000, 0x10080, 0, i);
    phy_reg_init();
    enable_agc();
}

void wr_rx_gain_mem(uint8_t bt, uint8_t count, const uint32_t *table,
                    const int16_t *dc, const int16_t *reference, const int16_t *channel_dc,
                    uint16_t channel, uint8_t update)
{
    uint8_t base = bt ? 80 : 0;
    uint16_t bb_gains[7] = { 0, 0x20, 0x30, 0x38, 0x3c, 0x3e, 0x3f };
    uint8_t steps[15] = { 11, 10, 6, 6, 6, 6, 8 };
    int8_t levels[15] = { 3, 8, 8, 8, 8, 8, 8, 8 };
    uint8_t rf_gains[8] = { 0x40, 0x41, 0x43, 0x6b, 0x77, 0x79, 0x7b, 0x7f };
    uint16_t start = 0;
    uint16_t level;
    uint16_t j;
    uint8_t pair;

    pbus_debugmode();
    g_phyFuns->pbus_xpd_rx_on(0);
    set_rxclk_en(1);
    set_txclk_en(1);

    for (int k = 0; k < 7; k++)
        start += steps[k];
    if (!update)
        start = 0;
    j = update ? 7 : 0;
    level = levels[j];
    pair = (channel - 1) & 0xfe;

    for (uint8_t i = start; i < count; i++) {
        uint32_t value;
        uint8_t index;
        uint16_t dc_i;
        uint16_t dc_q;
        uint16_t correction;
        uint16_t reference_i;
        uint16_t reference_q;
        uint8_t lna;
        uint8_t vga;
        uint8_t rf;
        int word2;

        if (update) {
            if (level >= steps[j] + levels[j] && j != 7) {
                j++;
                level = levels[j];
            }
            uint16_t bb = bb_gains[level / 6] * 16 + level % 6;

            value = bb | (rf_gains[j] << 12);
            level++;
        } else {
            value = table[i];
        }

        index = rfrx_gain_index_new(bt, value >> 12);
        if (update) {
            dc_i = channel_dc[pair];
            dc_q = channel_dc[pair + 1];
        } else {
            dc_i = dc[(index & 0x7f) << 1];
            dc_q = dc[((index & 0x7f) << 1) + 1];
        }
        if (bt) {
            reference_i = 256;
            reference_q = 256;
            correction = 0;
        } else {
            reference_i = reference[0];
            reference_q = reference[1];
            correction = phy_param.data212[0];
        }

        lna = value & 7;
        vga = (value >> 4) & 0x7f;
        rf = (value >> 12) & 7;
        word2 = ((value >> 10) & 0xe0) | (rf << 2);
        struct {
            uint8_t low : 3;
            uint8_t : 3;
            uint8_t high : 2;
        } config;
        _Static_assert(sizeof(config) == sizeof(phy_param.byte2), "PHY gain configuration byte");
        memcpy(&config, &phy_param.byte2, sizeof(config));

        write_gain_mem_new(((uint32_t)reference_i << 31) | ((uint32_t)reference_q << 13) |
                           ((uint32_t)dc_q << 22) | (correction & 0x1fff),
                           (reference_i >> 1) | ((uint32_t)config.low << 29) | (lna << 17) |
                           (vga << 20) | (dc_i << 8),
                           word2 | config.high,
                           base + i);
    }

    set_rxclk_en(0);
    set_txclk_en(0);
    g_phyFuns->pbus_xpd_rx_on(0);
    pbus_workmode();
}

void set_rx_gain_table(uint16_t frequency, uint8_t print)
{
    uint16_t wifi_rf_gains[8] = { 0x40, 0x41, 0x43, 0x6b, 0x77, 0x79, 0x7b, 0x7f };
    uint16_t bt_rf_gains[7] = { 0x41, 0x43, 0x6b, 0x77, 0x79, 0x7b, 0x7f };
    int8_t wifi_steps[15] = { 11, 10, 6, 6, 6, 6, 8 };
    int8_t bt_steps[15] = { 11, 14, 6, 5, 6, 8 };
    int8_t wifi_levels[15] = { 3, 8, 8, 8, 8, 8, 8, 8 };
    int8_t bt_levels[15] = { 0, 0, 8, 8, 8, 8, 8 };
    uint32_t table[85];
    uint8_t max_index;

    if (!(phy_param.word164 & 0x200)) {
        uint16_t flags = phy_param.half16;
        uint8_t debug;

        if (!(phy_param.word164 & 0x80)) {
            set_rx_gain_cal_dc_new(0, 1, phy_param.data306, phy_param.data306, phy_param.data306);
            set_rx_gain_cal_dc_new(0, 0, phy_param.data334, phy_param.data366, phy_param.data370);
            set_rx_gain_cal_dc_new(1, 0, phy_param.data334, phy_param.data366, phy_param.data370);
            phy_param.word164 |= 0x80;
        }

        debug = (flags >> 8) & 1;

        max_index = gen_rx_gain_table_new(table, 33, wifi_rf_gains, wifi_steps, wifi_levels, 8, debug);
        if (max_index < 80)
            phy_param.byte289 = max_index;
        else
            phy_param.byte289 = 79;
        wr_rx_gain_mem(0, phy_param.byte289 + 1, table, phy_param.data334, phy_param.data366, phy_param.data370,
                       14, 0);
        max_index = gen_rx_gain_table_new(table, 28, bt_rf_gains, bt_steps, bt_levels, 7, debug);
        if (max_index < 80)
            phy_param.byte288 = max_index;
        else
            phy_param.byte288 = 79;
        wr_rx_gain_mem(1, phy_param.byte288 + 1, table, phy_param.data306, phy_param.data366, phy_param.data306,
                       14, 0);
        phy_param.word164 |= 0x200;
        phy_param.half408 = phy_param.half0;
    }

    WIFI_PHY_RX_GAIN_CTRL_REG = (WIFI_PHY_RX_GAIN_CTRL_REG & 0xffff80ff) | ((phy_param.byte289 << 8) & 0x7f00);
    max_index = phy_param.byte289 > 76 ? 76 : phy_param.byte289;
    WIFI_PHY_REG_713C = (WIFI_PHY_REG_713C & 0xfe03ffff) | (max_index << 18);
    bt_gain_offset(80);
    iq_corr_enable();
}

void rx_table_track(uint8_t print)
{
    if (abs_temp(phy_param.half408 - phy_param.half0) < 41)
        return;
    force_txrx_off(1);
    uint16_t channel = phy_param.half284;
    int8_t bandwidth = phy_param.byte287;

    if (print)
        phy_printf("rx:%d,%d\n", phy_param.half408, phy_param.half0);
    WIFI_PHY_WIFI_ENABLE_REG &= ~2u;
    phy_param.word164 &= ~0x200u;
    set_rx_gain_table(2437, 0);
    mac_enable_bb();
    phy_param.half408 = phy_param.half0;
    chip_v7_set_chan(channel & 0xff, bandwidth);
    force_txrx_off(0);
}
