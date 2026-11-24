#include <stdint.h>

#include "wifi_pwr_reg.h"
#include "pm_types.h"

void pwr_hal_set_lpclk_sync_enable(void)
{
    WIFI_PWR_REG_030 |= WIFI_PWR_LPCLK_SYNC_EN_M;
}

void pwr_hal_set_lpclk_sync_disable(void)
{
    WIFI_PWR_REG_030 &= ~WIFI_PWR_LPCLK_SYNC_EN_M;
}

void pwr_hal_set_modem_state_interface(uint32_t value)
{
    WIFI_REG_SET_FIELD(WIFI_PWR_REG_030, WIFI_PWR_MODEM_STATE_INTERFACE, value);
}

void pwr_hal_set_modem_state_rxend_exit_code(uint32_t value)
{
    WIFI_REG_SET_FIELD(WIFI_PWR_REG_030, WIFI_PWR_MODEM_STATE_RXEND_EXIT_CODE, value);
}

void pwr_hal_set_lpclk_cycle_time(uint32_t value)
{
    WIFI_REG_SET_FIELD(WIFI_PWR_REG_070, WIFI_PWR_LPCLK_CYCLE_TIME, value);
}

IRAM_SECTION(2) uint32_t pwr_hal_get_intr_status(void)
{
    return WIFI_PWR_INT_ST_REG;
}

IRAM_SECTION(3) void pwr_hal_clear_intr_status(uint32_t value)
{
    WIFI_PWR_INT_CLR_REG = value;
}

IRAM_SECTION(4) uint32_t pwr_hal_get_intr_raw_signal(void)
{
    return WIFI_PWR_INT_RAW_REG;
}

void pwr_hal_set_mac_modem_beacon_miss_timeout(uint32_t value)
{
    WIFI_REG_SET_FIELD(WIFI_PWR_REG_04C, WIFI_PWR_MAC_MODEM_BEACON_MISS_TIMEOUT, value);
}

void pwr_hal_set_mac_modem_beacon_miss_limit(uint32_t value)
{
    WIFI_REG_SET_FIELD(WIFI_PWR_REG_038, WIFI_PWR_MAC_MODEM_BEACON_MISS_LIMIT, value);
}

void pwr_hal_set_mac_modem_beacon_miss_intr_enable(void)
{
    WIFI_PWR_INT_CLR_REG |= WIFI_PWR_MAC_MODEM_BEACON_MISS_INT_M;
    WIFI_PWR_INT_ENA_REG |= WIFI_PWR_MAC_MODEM_BEACON_MISS_INT_M;
}

void pwr_hal_set_mac_modem_beacon_miss_intr_disable(void)
{
    WIFI_PWR_INT_ENA_REG &= ~WIFI_PWR_MAC_MODEM_BEACON_MISS_INT_M;
}

void pwr_hal_set_mac_modem_beacon_miss_limit_exceeded_wakeup_enable(void)
{
    WIFI_PWR_REG_038 |= WIFI_PWR_MAC_MODEM_BEACON_MISS_LIMIT_EXCEEDED_WAKEUP_EN_M;
}

void pwr_hal_set_mac_modem_beacon_miss_limit_exceeded_wakeup_disable(void)
{
    WIFI_PWR_REG_038 &= ~WIFI_PWR_MAC_MODEM_BEACON_MISS_LIMIT_EXCEEDED_WAKEUP_EN_M;
}

uint32_t pwr_hal_get_mac_modem_beacon_miss_limit_exceeded_status(void)
{
    return WIFI_REG_GET_FIELD(WIFI_PWR_REG_034, WIFI_PWR_MAC_MODEM_BEACON_MISS_LIMIT_EXCEEDED_STATUS);
}

void pwr_hal_clear_mac_modem_beacon_miss_intr_filter(void)
{
    WIFI_PWR_REG_034 |= WIFI_PWR_MAC_MODEM_BEACON_MISS_INTR_FILTER_CLR_M;
}

void pwr_hal_set_mac_modem_state_sleep_limit(uint32_t value)
{
    WIFI_REG_SET_FIELD(WIFI_PWR_REG_038, WIFI_PWR_MAC_MODEM_STATE_SLEEP_LIMIT, value);
}

void pwr_hal_set_mac_modem_state_sleep_limit_exceeded_wakeup_enable(void)
{
    WIFI_PWR_REG_038 |= WIFI_PWR_MAC_MODEM_STATE_SLEEP_LIMIT_EXCEEDED_WAKEUP_EN_M;
}

void pwr_hal_set_mac_modem_state_sleep_limit_exceeded_wakeup_disable(void)
{
    WIFI_PWR_REG_038 &= ~WIFI_PWR_MAC_MODEM_STATE_SLEEP_LIMIT_EXCEEDED_WAKEUP_EN_M;
}

uint32_t pwr_hal_get_mac_modem_state_sleep_limit_exceeded_status(void)
{
    return WIFI_REG_GET_FIELD(WIFI_PWR_REG_034, WIFI_PWR_MAC_MODEM_STATE_SLEEP_LIMIT_EXCEEDED_STATUS);
}

void pwr_hal_clear_mac_modem_rx_beacon_info(void)
{
    WIFI_PWR_REG_034 |= WIFI_PWR_MAC_MODEM_RX_BEACON_INFO_CLR_M;
}

void pwr_hal_clear_mac_modem_rx_beacon_miss_counter(void)
{
    WIFI_PWR_REG_034 |= WIFI_PWR_MAC_MODEM_RX_BEACON_MISS_COUNTER_CLR_M;
}

void pwr_hal_clear_mac_modem_rx_beacon_sleep_counter(void)
{
    WIFI_PWR_REG_034 |= WIFI_PWR_MAC_MODEM_RX_BEACON_SLEEP_COUNTER_CLR_M;
}

void pwr_hal_set_beacon_filter_force_dump_limit(uint32_t value)
{
    WIFI_REG_SET_FIELD(WIFI_PWR_REG_034, WIFI_PWR_BEACON_FILTER_FORCE_DUMP_LIMIT, value);
}

void pwr_hal_set_beacon_filter_force_dump_enable(void)
{
    WIFI_PWR_REG_034 |= WIFI_PWR_BEACON_FILTER_FORCE_DUMP_EN_M;
}

void pwr_hal_set_beacon_filter_force_dump_disable(void)
{
    WIFI_PWR_REG_034 &= ~WIFI_PWR_BEACON_FILTER_FORCE_DUMP_EN_M;
}

void pwr_hal_set_beacon_filter_force_sync_limit(uint32_t value)
{
    WIFI_REG_SET_FIELD(WIFI_PWR_REG_034, WIFI_PWR_BEACON_FILTER_FORCE_SYNC_LIMIT, value);
}

void pwr_hal_set_beacon_filter_force_sync_enable(void)
{
    WIFI_PWR_REG_034 |= WIFI_PWR_BEACON_FILTER_FORCE_SYNC_EN_M;
}

void pwr_hal_set_beacon_filter_force_sync_disable(void)
{
    WIFI_PWR_REG_034 &= ~WIFI_PWR_BEACON_FILTER_FORCE_SYNC_EN_M;
}

void pwr_hal_set_beacon_filter_enable(void)
{
    WIFI_MAC_REG_02D0 |= WIFI_MAC_BEACON_FILTER_EN_M;
}

void pwr_hal_set_beacon_filter_disable(void)
{
    WIFI_MAC_REG_02D0 &= ~WIFI_MAC_BEACON_FILTER_EN_M;
}

WIFI_EXTRA_IRAM_SECTION(5) void pwr_hal_set_beacon_filter_broadcast_wakeup_enable(void)
{
    WIFI_MAC_REG_02D0 |= WIFI_MAC_BEACON_FILTER_BROADCAST_WAKEUP_EN_M;

    if (g_pm.byte448) {
        WIFI_REG_SET_FIELD(WIFI_MAC_BSSID_HI_REG(2), WIFI_MAC_BSSID_BEACON_FILTER, g_pm.byte448);
        WIFI_MAC_REG_02D0 &= ~WIFI_MAC_BEACON_FILTER_BROADCAST_WAKEUP_EN_M;
    }
}

WIFI_EXTRA_IRAM_SECTION(6) void pwr_hal_set_beacon_filter_broadcast_wakeup_disable(void)
{
    WIFI_MAC_REG_02D0 &= ~WIFI_MAC_BEACON_FILTER_BROADCAST_WAKEUP_EN_M;

    if (g_pm.byte448)
        WIFI_MAC_BSSID_HI_REG(2) &= ~WIFI_MAC_BSSID_BEACON_FILTER_M;
}

void pwr_hal_set_beacon_filter_unicast_wakeup_enable(void)
{
    WIFI_MAC_REG_02D0 |= WIFI_MAC_BEACON_FILTER_UNICAST_WAKEUP_EN_M;
}

void pwr_hal_set_beacon_filter_unicast_wakeup_disable(void)
{
    WIFI_MAC_REG_02D0 &= ~WIFI_MAC_BEACON_FILTER_UNICAST_WAKEUP_EN_M;
}

void pwr_hal_set_beacon_filter_abort_enable(void)
{
    WIFI_MAC_REG_02D0 |= WIFI_MAC_BEACON_FILTER_ABORT_EN_M;
}

void pwr_hal_set_beacon_filter_abort_disable(void)
{
    WIFI_MAC_REG_02D0 &= ~WIFI_MAC_BEACON_FILTER_ABORT_EN_M;
}

void pwr_hal_set_beacon_filter_abort_length(uint32_t value)
{
    WIFI_REG_SET_FIELD(WIFI_MAC_REG_02D0, WIFI_MAC_BEACON_FILTER_ABORT_LENGTH, value);
}

void pwr_hal_set_beacon_filter_frame_crc_state(uint32_t value)
{
    WIFI_REG_SET_FIELD(WIFI_MAC_REG_02D4, WIFI_MAC_BEACON_FILTER_FRAME_CRC_STATE, value);
}

void pwr_hal_set_beacon_filter_soc_wakeup_and_intr_enable(void)
{
    WIFI_PWR_INT_CLR_REG |= WIFI_PWR_BEACON_FILTER_SOC_WAKEUP_INT_M;
    WIFI_PWR_INT_ENA_REG |= WIFI_PWR_BEACON_FILTER_SOC_WAKEUP_INT_M;
}

void pwr_hal_set_beacon_filter_soc_wakeup_and_intr_disable(void)
{
    WIFI_PWR_INT_ENA_REG &= ~WIFI_PWR_BEACON_FILTER_SOC_WAKEUP_INT_M;
}

uint32_t pwr_hal_get_mac_modem_rx_beacon_valid_state(void)
{
    return WIFI_REG_GET_FIELD(WIFI_PWR_REG_048, WIFI_PWR_MAC_MODEM_RX_BEACON_VALID_STATE);
}

uint32_t pwr_hal_get_mac_modem_rx_beacon_location_state(void)
{
    return WIFI_REG_GET_FIELD(WIFI_PWR_REG_048, WIFI_PWR_MAC_MODEM_RX_BEACON_LOCATION_STATE);
}

void pwr_hal_set_mac_modem_state_wakeup_protect_enable(void)
{
    WIFI_PWR_REG_03C |= WIFI_PWR_MAC_MODEM_STATE_WAKEUP_PROTECT_EN_M;
}

void pwr_hal_set_mac_modem_state_wakeup_protect_disable(void)
{
    WIFI_PWR_REG_03C &= ~WIFI_PWR_MAC_MODEM_STATE_WAKEUP_PROTECT_EN_M;
}

void pwr_hal_set_mac_modem_state_wakeup_protect_early_time(uint32_t value)
{
    WIFI_REG_SET_FIELD(WIFI_PWR_REG_03C, WIFI_PWR_MAC_MODEM_STATE_WAKEUP_PROTECT_EARLY_TIME, value);
}

void pwr_hal_clear_mac_modem_state_wakeup_protect_signal(void)
{
    WIFI_PWR_REG_03C |= WIFI_PWR_MAC_MODEM_STATE_WAKEUP_PROTECT_SIGNAL_CLR_M;
}

void pwr_hal_set_mac_modem_tbtt_auto_period_enable(void)
{
    WIFI_PWR_REG_03C |= WIFI_PWR_MAC_MODEM_TBTT_AUTO_PERIOD_EN_M;
}

void pwr_hal_set_mac_modem_tbtt_auto_period_disable(void)
{
    WIFI_PWR_REG_03C &= ~WIFI_PWR_MAC_MODEM_TBTT_AUTO_PERIOD_EN_M;
}

void pwr_hal_set_mac_modem_tbtt_auto_period_interval(uint32_t value)
{
    WIFI_REG_SET_FIELD(WIFI_PWR_REG_03C, WIFI_PWR_MAC_MODEM_TBTT_AUTO_PERIOD_INTERVAL, value);
}

void pwr_hal_set_mac_beacon_memory_tag_enable(void)
{

}

void pwr_hal_set_mac_beacon_memory_tag_disable(void)
{

}

void pwr_hal_set_mac_beacon_memory_tag_start_offset(void)
{

}

void pwr_hal_reset_mac_beacon_memory_tag_start_offset(void)
{

}

uint32_t pwr_hal_get_tbtt_target(void)
{
    return 0;
}
