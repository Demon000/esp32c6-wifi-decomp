#include "rom/ets_sys.h"

#include "phy_types.h"
#include "wifi_phy_reg.h"

void btbb_wifi_bb_cfg2(void);
void wait_i2c_sdm_stable(void);
void phy_dis_hw_set_freq_1(void);
void phy_en_hw_set_freq(void);
void phy_force_pwr_index(bool enable, uint32_t index);
void phy_bbpll_cal(uint32_t enable);
uint32_t get_data_sat(int16_t value, uint8_t reference, uint8_t arg2);
void wifi_get_tx_tab(uint32_t rate, uint8_t *arg1, uint8_t *arg2, uint8_t *arg3, uint32_t arg4);
void bt_get_tx_tab(uint8_t *arg0, uint8_t *arg1, uint8_t *arg2, uint32_t arg3);

PHY_IRAM void tx_paon_set_new(void)
{
    WIFI_PHY_REG_7C00 = (WIFI_PHY_REG_7C00 & ~0x1ff800) | 0xa000;
    WIFI_PHY_REG_08F8 = (WIFI_PHY_REG_08F8 & ~0xff00) | 0x5000;
    WIFI_PHY_REG_7C6C = 0x140c81e;
    WIFI_PHY_REG_7C30 = (WIFI_PHY_REG_7C30 & ~0x3ff) | 30;
    WIFI_PHY_REG_08FC = (WIFI_PHY_REG_08FC & 0xffff) | 0xa0e0000;
    WIFI_PHY_REG_08FC = (WIFI_PHY_REG_08FC & ~0xff00) | 0xc800;
}

PHY_IRAM void set_rx_comp_new(void)
{
    WIFI_PHY_RX_GAIN_CTRL_REG = (WIFI_PHY_RX_GAIN_CTRL_REG & ~0xff) | 0xe9;
    WIFI_PHY_RX_COMP_REG = (WIFI_PHY_RX_COMP_REG & ~WIFI_PHY_RX_GAIN_M) | 0xe9000000;
}

PHY_IRAM void agc_reg_init_new(uint32_t arg0, int32_t arg1)
{
    WIFI_PHY_REG_713C = (WIFI_PHY_REG_713C & ~0x1fc0000) |
                             (((arg0 - 1) << 18) & 0x1fc0000);
    WIFI_PHY_REG_7094 = (WIFI_PHY_REG_7094 & ~0x1fc) | (((arg0 - 1) << 2) & 0x1fc);
    WIFI_PHY_RX_GAIN_CTRL_REG = (WIFI_PHY_RX_GAIN_CTRL_REG & ~0x7f00) | ((arg0 << 8) & 0x7f00);
    WIFI_PHY_REG_0958 = (WIFI_PHY_REG_0958 & ~0xff0) | (arg0 << 4);
    WIFI_PHY_REG_0958 = (WIFI_PHY_REG_0958 & ~0xff000) |
                             (((uint32_t)(arg1 + 80) << 12) & 0xff000);
    WIFI_PHY_RX_GAIN_CTRL_REG = (WIFI_PHY_RX_GAIN_CTRL_REG & ~0xff000000) | 0x32000000;
    WIFI_PHY_RX_GAIN_CTRL_REG |= 0x800000;
    WIFI_PHY_RX_GAIN_CTRL_REG &= ~0x800000;
    WIFI_PHY_REG_7128 = (WIFI_PHY_REG_7128 & ~0xff000000) | 0xd2000000;
    WIFI_PHY_RX_SAT_RESET_REG = 0x404;
}

PHY_IRAM void btbb_wifi_bb_cfg2(void)
{
    WIFI_PHY_BTBB_CTRL_REG |= 0x000f000b;
}

PHY_IRAM void bb_reg_init_new(void)
{
    WIFI_PHY_REG_7400 |= 0x6000;
    WIFI_PHY_REG_7848 = (WIFI_PHY_REG_7848 & 0xff000000) | 0x433af;
    WIFI_PHY_REG_7848 = (WIFI_PHY_REG_7848 & ~0x1f000000) | 0x17000000;
    WIFI_PHY_REG_7808 = (WIFI_PHY_REG_7808 & ~0x3f80) | 0x3000;
    WIFI_PHY_REG_78DC = (WIFI_PHY_REG_78DC & ~0x3f80) | 0x100;
    WIFI_PHY_REG_78E4 &= ~0x400000;
    WIFI_PHY_REG_7C30 &= ~0xff000;
    WIFI_PHY_REG_790C &= ~0x800;
    WIFI_PHY_REG_7CA8 |= 0x100000;
    WIFI_PHY_REG_7980 &= ~0x2000000;
    WIFI_PHY_REG_7890 &= ~0x2000000;
    WIFI_PHY_REG_7890 |= 0x1000000;
    WIFI_PHY_REG_7A28 &= ~0x400000;
    WIFI_PHY_REG_7424 = (WIFI_PHY_REG_7424 & ~0x1fe00000) | 0x1000000;
    WIFI_PHY_BTBB_CTRL_REG |= 0xf000f;
    WIFI_PHY_REG_7C00 |= 0x200;
    WIFI_PHY_WIFI_ENABLE_REG |= 0x800;
    WIFI_PHY_REG_7438 &= ~0xc0;
    WIFI_PHY_REG_7438 &= ~0x100;
    btbb_wifi_bb_cfg2();
}

PHY_IRAM void open_i2c_xpd_new(uint32_t reset)
{
    if (reset) {
        WIFI_PHY_REG_B0154 &= ~0xf0000000;
        WIFI_PHY_REG_B00CC &= ~0x10000000;
        ets_delay_us(100);
    }
    WIFI_PHY_REG_B0154 |= 0xf0000000;
    WIFI_PHY_REG_B00CC |= 0x10000000;
    if (!(WIFI_PHY_REG_B0154 & 0x08000000)) {
        WIFI_PHY_REG_B0154 |= 0x08000000;
        WIFI_PHY_REG_B0154 &= ~0x04000000;
        WIFI_PHY_REG_B0154 |= 0x04000000;
    }
    if (!(WIFI_PHY_REG_B0154 & 0x04000000))
        WIFI_PHY_REG_B0154 |= 0x04000000;
    wait_i2c_sdm_stable();
}

PHY_IRAM void force_txrx_off(uint32_t enable)
{
    if (enable) {
        WIFI_PHY_REG_0910 = (WIFI_PHY_REG_0910 & ~0xf00) | 0x800;
        ets_delay_us(1);
        WIFI_PHY_REG_0910 = (WIFI_PHY_REG_0910 & ~0xf00) | 0xa00;
    } else {
        WIFI_PHY_REG_0910 = (WIFI_PHY_REG_0910 & ~0xf00) | 0x200;
        ets_delay_us(1);
        WIFI_PHY_REG_0910 &= ~0xf00;
    }
    ets_delay_us(1);
}

PHY_IRAM void noise_floor_auto_set_new(void)
{
    WIFI_PHY_NOISE_FLOOR_CTRL_REG |= 0x00800000;
    WIFI_PHY_NOISE_FLOOR_CTRL_REG |= 0x10000000;
}

PHY_IRAM void bt_filter_reg_new(void)
{
    WIFI_PHY_BT_FILTER_CTRL_REG |= 0x02000000;
    WIFI_PHY_BT_FILTER_CTRL_REG &= ~0x00400000;
    WIFI_PHY_BT_FILTER_CTRL_REG &= ~0x01800000;
}

PHY_IRAM void phy_wifi_enable_set(uint32_t enable)
{
    if (enable)
        WIFI_PHY_WIFI_ENABLE_REG |= WIFI_PHY_WIFI_ENABLE_M;
    else
        WIFI_PHY_WIFI_ENABLE_REG &= ~WIFI_PHY_WIFI_ENABLE_M;
}

PHY_IRAM void rx_11b_opt(uint8_t enable)
{
    if (enable) {
        WIFI_PHY_REG_7044 |= 0x3f0000;
        WIFI_PHY_REG_7044 = (WIFI_PHY_REG_7044 & ~0x3f00) | 0x2100;
        WIFI_PHY_REG_7124 = (WIFI_PHY_REG_7124 & ~0xfc00) | 0x8400;
        WIFI_PHY_REG_7124 = (WIFI_PHY_REG_7124 & ~0xf) | 3;
        WIFI_PHY_REG_8004 = (WIFI_PHY_REG_8004 & ~0xf000) | 0x9000;
        WIFI_PHY_REG_7104 = (WIFI_PHY_REG_7104 & ~0x1ff) | 0x1c8;
    } else {
        WIFI_PHY_REG_7044 = (WIFI_PHY_REG_7044 & ~0x3f0000) | 0x3e0000;
        WIFI_PHY_REG_7044 = (WIFI_PHY_REG_7044 & ~0x3f00) | 0x1800;
        WIFI_PHY_REG_7124 = (WIFI_PHY_REG_7124 & ~0xfc00) | 0x6000;
        WIFI_PHY_REG_7124 = (WIFI_PHY_REG_7124 & ~0xf) | 4;
        WIFI_PHY_REG_8004 = (WIFI_PHY_REG_8004 & ~0xf000) | 0x6000;
        WIFI_PHY_REG_7104 = (WIFI_PHY_REG_7104 & ~0x1ff) | 0x1c8;
    }
}

void phy_disable_cca_new(void)
{
    WIFI_MAC_TX_CCA_REG = (WIFI_MAC_TX_CCA_REG & ~WIFI_MAC_TX_CCA_M) | 0x80000000;
    WIFI_MAC_TX_CCA_REG = (WIFI_MAC_TX_CCA_REG & ~0x30000000) | 0x20000000;
}

void phy_enable_cca_new(void)
{
    WIFI_MAC_TX_CCA_REG &= ~WIFI_MAC_TX_CCA_M;
    WIFI_MAC_TX_CCA_REG &= ~0x30000000;
}

void write_gain_mem_new(uint32_t data0, uint32_t data1, uint32_t data2, uint32_t index)
{
    WIFI_PHY_GAIN_MEM_DATA_REG(0) = data0;
    WIFI_PHY_GAIN_MEM_DATA_REG(1) = data1;
    WIFI_PHY_GAIN_MEM_DATA_REG(2) = data2;
    WIFI_PHY_GAIN_MEM_CTRL_REG = (WIFI_PHY_GAIN_MEM_CTRL_REG & 0xfff00000) | ((index << 11) + 0x80000);
}

void mac_tx_chan_offset_new(uint8_t offset)
{
    if (offset == 2)
        WIFI_MAC_REG_0400 = (WIFI_MAC_REG_0400 & ~3) | 2;
    else if (offset == 3)
        WIFI_MAC_REG_0400 = (WIFI_MAC_REG_0400 & ~3) | 1;
    else
        WIFI_MAC_REG_0400 &= ~3;
}

void ram_start_tx_tone_step(uint32_t enable0, int32_t step0, int32_t phase0,
                            uint32_t enable1, int32_t step1, int32_t phase1)
{
    uint8_t encoded0 = -phase0;
    uint8_t encoded1 = -phase1;

    if (enable0 | enable1)
        WIFI_PHY_TX_TONE_CTRL_REG &= ~3;
    else
        WIFI_PHY_TX_TONE_CTRL_REG |= 3;
    WIFI_PHY_TX_TONE_STEP_REG = (WIFI_PHY_TX_TONE_STEP_REG & ~3) | (step0 & 3);
    WIFI_PHY_TX_TONE_STEP_REG = (WIFI_PHY_TX_TONE_STEP_REG & ~12) | ((step1 << 2) & 12);
    WIFI_PHY_TX_TONE0_REG = (WIFI_PHY_TX_TONE0_REG & 0xf0000000) |
                            (((enable0 << 18) | (step0 >> 2) | (encoded0 << 10)) & 0x0fffffff);
    WIFI_PHY_TX_TONE1_REG = (WIFI_PHY_TX_TONE1_REG & 0xf0000000) |
                            (((enable1 << 18) | (step1 >> 2) | (encoded1 << 10)) & 0x0fffffff);
}

void ram_stop_tx_tone(void)
{
    WIFI_PHY_TX_TONE0_REG &= ~0x00040000;
    WIFI_PHY_TX_TONE1_REG &= ~0x00040000;
    WIFI_PHY_TX_TONE_CTRL_REG |= 3;
}

void phy_fft_scale_force(uint32_t force, uint32_t scale)
{
    WIFI_PHY_FFT_CTRL_REG = (WIFI_PHY_FFT_CTRL_REG & ~WIFI_PHY_FFT_SCALE_M) | (scale << WIFI_PHY_FFT_SCALE_S);
    WIFI_PHY_FFT_CTRL_REG &= ~WIFI_PHY_FFT_FORCE_M;
    WIFI_PHY_FFT_CTRL_REG = (WIFI_PHY_FFT_CTRL_REG & ~WIFI_PHY_FFT_FORCE_M) |
                           ((force << WIFI_PHY_FFT_FORCE_S) & WIFI_PHY_FFT_FORCE_M);
}

void phy_force_rx_gain(uint32_t force, uint32_t gain)
{
    WIFI_PHY_RX_GAIN_CTRL_REG = (WIFI_PHY_RX_GAIN_CTRL_REG & ~WIFI_PHY_RX_GAIN_M) | (gain << WIFI_PHY_RX_GAIN_S);
    WIFI_PHY_RX_GAIN_CTRL_REG = (WIFI_PHY_RX_GAIN_CTRL_REG & ~WIFI_PHY_RX_GAIN_FORCE_M) |
                              ((force << WIFI_PHY_RX_GAIN_FORCE_S) & WIFI_PHY_RX_GAIN_FORCE_M);
}

void force_txon(uint32_t enable)
{
    WIFI_PHY_REG_70DC &= ~0x10000;
    if (enable) {
        WIFI_PHY_REG_0910 = (WIFI_PHY_REG_0910 & ~0x300) | 0x200;
        ets_delay_us(1);
        WIFI_PHY_REG_0910 |= 0xc00;
    } else {
        if (((WIFI_PHY_REG_0910 >> 10) & 3) == 3) {
            WIFI_PHY_REG_0910 = (WIFI_PHY_REG_0910 & ~0xc00) | 0x800;
            ets_delay_us(1);
        }
        WIFI_PHY_REG_0910 &= ~0xc00;
        ets_delay_us(1);
        WIFI_PHY_REG_0910 &= ~0x300;
    }
    ets_delay_us(1);
}

void force_txon_mode(uint32_t enable, uint32_t arg1, uint32_t index)
{
    if (arg1)
        index = (uint8_t)(index + 32);
    uint32_t saved = WIFI_PHY_FREQ_MEM_CTRL_REG;

    if (arg1) {
        phy_dis_hw_set_freq_1();
        WIFI_PHY_REG_F4B4 = (WIFI_PHY_REG_F4B4 & ~1) | (arg1 & enable & 1);
        WIFI_PHY_REG_0910 = (WIFI_PHY_REG_0910 & ~0x3000) | (enable ? 0x3000 : 0);
        ets_delay_us(1);
        WIFI_PHY_REG_28A0 = (WIFI_PHY_REG_28A0 & ~0xc0000000) | (enable ? 0xc0000000 : 0);
        ets_delay_us(100);
        if (!(saved & 0x04000000))
            phy_en_hw_set_freq();
    }
    phy_force_pwr_index(enable != 0, index);
    force_txon(0);
    force_txon(enable);
    phy_param.byte410 = enable;
}

void phy_tx_tone(uint32_t enable, uint32_t bt, int16_t value)
{
    uint8_t gains[32];
    uint8_t table0[64];
    uint8_t table1[64];

    if (enable) {
        uint8_t index;
        int8_t phase;

        if (bt) {
            index = get_data_sat(value, 15, 0);
            bt_get_tx_tab(table0, table1, gains, 0);
            phase = 18 - gains[index];
        } else {
            index = get_data_sat(value, 31, 0);
            wifi_get_tx_tab(6, gains, table0, table1, 0);
            phase = 40 - gains[index];
        }

        force_txon_mode(enable, bt, index);
        g_phyFuns->callback152(enable, 0, phase, 0, 0, 0);
    } else {
        g_phyFuns->callback152(0, 0, 0, 0, 0, 0);
        force_txon_mode(0, 1, 10);
    }
}

void phy_bbpll_recal(void)
{
    phy_bbpll_cal(1);
    (void)WIFI_PHY_REG_F818;
    phy_bbpll_cal(0);
}

void rfrx_sat_rst(uint32_t reset)
{
    WIFI_PHY_RX_SAT_RESET_REG = 0x404;
    if (reset) {
        WIFI_PHY_RX_SAT_CTRL_REG |= 0xd1080000;
        WIFI_PHY_RX_SAT_CTRL_REG = (WIFI_PHY_RX_SAT_CTRL_REG & 0xfff80000) | 0x800;
    } else {
        WIFI_PHY_RX_SAT_CTRL_REG &= ~0xd1080000;
        WIFI_PHY_RX_SAT_CTRL_REG = (WIFI_PHY_RX_SAT_CTRL_REG & 0xfff80000) | 0x400;
    }
}
