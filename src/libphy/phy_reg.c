#include "phy_api.h"
#include "wifi_phy_reg.h"

PHY_IRAM void set_rx_comp_new(void)
{
    WIFI_PHY_RX_GAIN_CTRL_REG = (WIFI_PHY_RX_GAIN_CTRL_REG & ~0xff) | 0xe9;
    WIFI_PHY_RX_COMP_REG = (WIFI_PHY_RX_COMP_REG & ~WIFI_PHY_RX_GAIN_M) | 0xe9000000;
}

PHY_IRAM void btbb_wifi_bb_cfg2(void)
{
    WIFI_PHY_BTBB_CTRL_REG |= 0x000f000b;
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
