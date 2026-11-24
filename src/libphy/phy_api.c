#include "phy_api.h"
#include "wifi_phy_reg.h"

void phy_current_level_set(uint8_t level)
{
    phy_param.current_level = level;
}

void phy_bt_power_track(uint8_t value)
{
    phy_param.byte11 = value;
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
