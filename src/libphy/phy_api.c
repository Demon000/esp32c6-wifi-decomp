#include "phy_api.h"
#include "wifi_phy_reg.h"

void set_chanfreq(uint32_t frequency, uint32_t bandwidth);
void phy_wakeup_init_(void);
void phy_close_rf_(void);
void tx_pwctrl_background_(void);
uint32_t phy_dig_reg_backup_new(uint32_t backup, uint32_t *registers);
void set_rx_sense_rom(int8_t threshold);
void wifi_rifs_mode_en(bool enable);
void esp_tx_state_out_rom(uint8_t state);
void phy_chan_filt_set_rom(uint8_t filter);
void set_cca_rom(uint8_t arg0);
void rx_gain_force_rom(uint8_t gain);
bool phy_wait_freq_set_busy(void);
void phy_chan_dump_cfg_rom(uint32_t arg0, uint32_t arg1, uint32_t arg2,
                           uint32_t arg3, uint32_t arg4);

void RFChannelSel(uint16_t channel, int8_t bandwidth)
{
    chip_v7_set_chan(channel, bandwidth);
}

int phy_change_channel(uint32_t frequency, uint32_t arg1, uint32_t arg2, uint32_t bandwidth)
{
    set_chanfreq(frequency, bandwidth);
    return 0;
}

void phy_rx_rifs_en(bool enable)
{
    wifi_rifs_mode_en(enable);
}

void phy_current_level_set(uint8_t level)
{
    phy_param.current_level = level;
}

void phy_bbpll_en_usb(void)
{
}

void phy_bt_power_track(uint8_t value)
{
    phy_param.byte11 = value;
}

void phy_xpd_tsens(void)
{
    if (!phy_param.byte413)
        phy_set_tsens_power(0);

    phy_param.byte413 = 1;
}

void bb_wdt_rst_enable(uint32_t enable)
{
    WIFI_PHY_WDT_CTRL_REG = (WIFI_PHY_WDT_CTRL_REG & ~WIFI_PHY_WDT_RESET_EN_M) |
                           (enable << WIFI_PHY_WDT_RESET_EN_S);
}

void bb_wdt_int_enable(uint32_t enable)
{
    WIFI_PHY_WDT_CTRL_REG = (WIFI_PHY_WDT_CTRL_REG & ~WIFI_PHY_WDT_INT_EN_M) |
                           ((enable << WIFI_PHY_WDT_INT_EN_S) & WIFI_PHY_WDT_INT_EN_M);
}

void bb_wdt_timeout_clear(void)
{
    WIFI_PHY_WDT_CTRL_REG |= WIFI_PHY_WDT_TIMEOUT_CLEAR_M;
}

uint32_t bb_wdt_get_status(void)
{
    return WIFI_PHY_WDT_STATUS_REG;
}

uint32_t phy_get_rf_cal_version(void)
{
    return 345;
}

void noise_check_loop(void)
{
}

void phy_wakeup_init(void)
{
    phy_wakeup_init_();
}

void phy_close_rf(void)
{
    phy_close_rf_();
}

void tx_pwctrl_background(void)
{
    tx_pwctrl_background_();
}

void esp_tx_state_out(uint8_t state)
{
    esp_tx_state_out_rom(state);
}

void ant_dft_cfg(bool ant1)
{
    ant_dft_cfg_rom(ant1);
}

void ant_wifitx_cfg(uint8_t ant0, uint8_t ant1)
{
    ant_wifitx_cfg_rom(ant0, ant1);
}

void ant_wifirx_cfg(bool enable_auto, uint8_t ant0, uint8_t ant1)
{
    ant_wifirx_cfg_rom(enable_auto, ant0, ant1);
}

void ant_bttx_cfg(uint8_t antenna)
{
    ant_bttx_cfg_rom(antenna);
}

void ant_btrx_cfg(bool enable_auto, uint8_t ant0, uint8_t ant1)
{
    ant_btrx_cfg_rom(enable_auto, ant0, ant1);
}

void ant_tx_cfg(uint8_t antenna)
{
    ant_wifitx_cfg_rom(antenna, antenna);
    ant_bttx_cfg_rom(antenna);
}

void ant_rx_cfg(bool enable_auto, uint8_t ant0, uint8_t ant1)
{
    ant_wifirx_cfg_rom(enable_auto, ant0, ant1);
    ant_btrx_cfg_rom(enable_auto, ant0, ant1);
}

void phy_chan_dump_cfg(uint32_t arg0)
{
    phy_chan_dump_cfg_rom(1, arg0, 1, 1, 1);
}

uint32_t phy_dig_reg_backup(uint32_t backup, uint32_t *registers)
{
    return phy_dig_reg_backup_new(backup, registers);
}

void phy_chan_filt_set(uint8_t filter)
{
    phy_chan_filt_set_rom(filter);
}

void set_cca(uint8_t arg0)
{
    set_cca_rom(arg0);
}

void set_rx_sense(int8_t threshold)
{
    set_rx_sense_rom(threshold);
}

void rx_gain_force(uint8_t gain)
{
    rx_gain_force_rom(gain);
}

__attribute__((weak)) void phy_i2c_enter_critical(void)
{
}

__attribute__((weak)) void phy_i2c_exit_critical(void)
{
}

void phy_ble_set_chan_base(uint8_t base)
{
    phy_param.ble_chan_base = base;
}

void phy_init_param_set(uint32_t flags)
{
    phy_param.byte414 = flags & 1;
}

uint32_t phy_get_rfdata_num(void)
{
    return 440;
}

void phy_set_23dbm_en(uint8_t value)
{
    phy_param.byte78 = value;
}

void phy_set_23dbm(uint8_t *power)
{
    if (phy_param.byte78) {
        power[2] = 92;
        power[3] = 92;
        phy_param.byte6 = 92;
    }
}

void phy_track_temp_debug(uint8_t arg0, uint8_t arg1)
{
    phy_param.byte421 = arg0;
    phy_param.byte422 = arg1;
}

void phy_set_step_01k(uint8_t value)
{
    phy_param.byte423 = value;
}

bool phy_wait_freq_hw_hop_done(void)
{
    return phy_wait_freq_set_busy();
}
