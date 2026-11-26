#include <stdbool.h>
#include <stdint.h>

#include "pm_types.h"
#include "pp_api.h"
#include "wifi_mac_reg.h"
#include "wifi_pwr_reg.h"

uint64_t s_tbttstart;

void hal_enable_sta_tsf(void)
{
    WIFI_PWR_TSF_CONF0_REG(0) |= WIFI_PWR_TSF_EN_M | WIFI_PWR_TSF_BIT27_M;
    WIFI_REG_SET_FIELD(WIFI_PWR_TSF_CONF0_REG(0), WIFI_PWR_TSF_BITS19, 1);
}

void hal_disable_sta_tsf(void)
{
    WIFI_PWR_TSF_CONF0_REG(0) &= ~(WIFI_PWR_TSF_EN_M | WIFI_PWR_TSF_BIT27_M);
    WIFI_PWR_TSF_CONF0_REG(0) &= ~WIFI_PWR_TSF_BITS19_M;
}

IRAM_SECTION(2) void hal_wdev_timer_set_target(uint32_t timer, uint32_t target)
{
    if (timer == 0)
        WIFI_MAC_WDEV_TIMER_TARGET_REG(0) = target;
    else if (timer == 1)
        WIFI_MAC_WDEV_TIMER_TARGET_REG(1) = target;
}

IRAM_SECTION(3) uint32_t hal_wdev_timer_get_target(uint32_t timer)
{
    if (timer == 0)
        return WIFI_MAC_WDEV_TIMER_TARGET_REG(0);
    if (timer == 1)
        return WIFI_MAC_WDEV_TIMER_TARGET_REG(1);

    return 0;
}

IRAM_SECTION(4) void hal_wdev_timer_target_enable(uint32_t timer, bool enable)
{
    if (timer == 0) {
        if (enable)
            WIFI_MAC_WDEV_TIMER_CONF_REG(0) |= WIFI_MAC_WDEV_TIMER_EN_M;
        else
            WIFI_MAC_WDEV_TIMER_CONF_REG(0) &= ~WIFI_MAC_WDEV_TIMER_EN_M;
    } else if (timer == 1) {
        if (enable)
            WIFI_MAC_WDEV_TIMER_CONF_REG(1) |= WIFI_MAC_WDEV_TIMER_EN_M;
        else
            WIFI_MAC_WDEV_TIMER_CONF_REG(1) &= ~WIFI_MAC_WDEV_TIMER_EN_M;
    }
}

void hal_disable_softap_tsf(void)
{
    WIFI_PWR_TSF_CONF0_REG(1) &= ~(WIFI_PWR_TSF_EN_M | WIFI_PWR_TSF_BIT30_M);
}

IRAM_SECTION(5) uint32_t hal_pwr_interrupt_get_event(void)
{
    return WIFI_PWR_INT_ST_REG;
}

IRAM_SECTION(6) void hal_pwr_interrupt_clr_event(uint32_t events)
{
    WIFI_PWR_INT_CLR_REG = events;
}

void hal_timer_update_by_rtc(bool enable, uint32_t cycle_time)
{
    if (enable) {
        WIFI_PWR_REG_030 |= WIFI_PWR_LPCLK_SYNC_EN_M;
        WIFI_REG_SET_FIELD(WIFI_PWR_REG_070, WIFI_PWR_LPCLK_CYCLE_TIME, cycle_time);
    } else {
        WIFI_PWR_REG_030 &= ~WIFI_PWR_LPCLK_SYNC_EN_M;
    }
}

WIFI_SLP_IRAM_SECTION(7) void hal_get_sta_tsf(uint32_t *lo, uint32_t *hi)
{
    WIFI_PWR_TSF_CTRL_REG |= WIFI_PWR_TSF_READ_M(0);
    if (lo)
        *lo = WIFI_PWR_TSF_LO_REG;
    if (hi)
        *hi = WIFI_PWR_TSF_HI_REG;
    WIFI_PWR_TSF_CTRL_REG &= ~WIFI_PWR_TSF_READ_M(0);
}

void hal_set_sta_tsf(uint32_t lo, uint32_t hi)
{
    WIFI_PWR_TSF_LOAD_LO_REG = lo;
    WIFI_PWR_TSF_LOAD_HI_REG = hi;
    WIFI_PWR_TSF_CTRL_REG |= WIFI_PWR_TSF_LOAD_M(0);
}

IRAM_SECTION(8) void hal_tsf_timer_set_target(uint32_t timer, uint32_t lo, uint32_t hi)
{
    if (timer >= WIFI_PWR_TSF_NUM)
        return;

    WIFI_PWR_TIMER_TARGET_REG(timer) = lo;
    WIFI_REG_SET_FIELD(WIFI_PWR_TIMER_CONF_REG(timer), WIFI_PWR_TIMER_TARGET_HI, hi);
}

void hal_tsf_timer_get_target(uint32_t timer, uint32_t *lo, uint32_t *hi)
{
    if (timer >= WIFI_PWR_TSF_NUM)
        return;

    *lo = WIFI_PWR_TIMER_TARGET_REG(timer);
    *hi = WIFI_REG_GET_FIELD(WIFI_PWR_TIMER_CONF_REG(timer), WIFI_PWR_TIMER_TARGET_HI);
}

void hal_enable_tsf_timer_wakeup(uint32_t timer)
{
    WIFI_PWR_TIMER_CONF_REG(timer) |= WIFI_PWR_TIMER_SOC_WAKEUP_EN_M;
}

void hal_disable_tsf_timer_wakeup(uint32_t timer)
{
    WIFI_PWR_TIMER_CONF_REG(timer) &= ~WIFI_PWR_TIMER_SOC_WAKEUP_EN_M;
}

IRAM_SECTION(9) void hal_enable_tsf_timer(uint32_t timer)
{
    if (timer >= WIFI_PWR_TSF_NUM)
        return;

    WIFI_PWR_INT_CLR_REG |= WIFI_PWR_TIMER_INT_M(timer);
    WIFI_PWR_INT_ENA_REG |= WIFI_PWR_TIMER_INT_M(timer);
    WIFI_PWR_TIMER_CONF_REG(timer) |= WIFI_PWR_TIMER_EN_M;
}

void hal_disable_tsf_timer(uint32_t timer)
{
    if (timer >= WIFI_PWR_TSF_NUM)
        return;

    WIFI_PWR_TIMER_CONF_REG(timer) &= ~WIFI_PWR_TIMER_EN_M;
    WIFI_PWR_INT_ENA_REG &= ~WIFI_PWR_TIMER_INT_M(timer);
}

void hal_enable_sta_tbtt(void)
{
    WIFI_PWR_INT_CLR_REG |= WIFI_PWR_TBTT_INT_M(0);
    WIFI_PWR_INT_ENA_REG |= WIFI_PWR_TBTT_INT_M(0);
    WIFI_PWR_TSF_CONF0_REG(0) |= WIFI_PWR_TBTT_EN_M;
}

void hal_disable_sta_tbtt(void)
{
    WIFI_PWR_TSF_CONF0_REG(0) &= ~WIFI_PWR_TBTT_EN_M;
    WIFI_PWR_INT_ENA_REG &= ~WIFI_PWR_TBTT_INT_M(0);
}

void hal_set_sta_tbtt(uint32_t start_lo, uint32_t start_hi, uint32_t interval, uint32_t ahead_time,
                      uint32_t wake_ahead_time)
{
    WIFI_REG_SET_FIELD(WIFI_PWR_TSF_CONF1_REG(0), WIFI_PWR_TBTT_INTERVAL, interval >> WIFI_PWR_TBTT_INTERVAL_UNIT_S);
    s_tbttstart = (uint64_t)start_hi << 32 | start_lo;
    WIFI_REG_SET_FIELD(WIFI_PWR_TBTT_START_REG, WIFI_PWR_TBTT_START, start_lo);
    WIFI_PWR_TSF_CTRL_REG |= WIFI_PWR_TBTT_START_LOAD_M(0);
    WIFI_REG_SET_FIELD(WIFI_PWR_TSF_CONF1_REG(0), WIFI_PWR_TBTT_EARLY_TIME, ahead_time);
    WIFI_REG_SET_FIELD(WIFI_PWR_REG_038, WIFI_PWR_MODEM_WAKEUP_EARLY_TIME, wake_ahead_time);
}

void hal_set_sta_tbtt_interval(uint32_t interval)
{
    WIFI_REG_SET_FIELD(WIFI_PWR_TSF_CONF1_REG(0), WIFI_PWR_TBTT_INTERVAL, interval >> WIFI_PWR_TBTT_INTERVAL_UNIT_S);
}

void hal_set_sta_tbtt_ahead_time(uint32_t ahead_time)
{
    WIFI_REG_SET_FIELD(WIFI_PWR_TSF_CONF1_REG(0), WIFI_PWR_TBTT_EARLY_TIME, ahead_time);
}

WIFI_SLP_IRAM_SECTION(10) void hal_set_sta_light_sleep_wake_ahead_time(uint32_t wake_ahead_time)
{
    WIFI_REG_SET_FIELD(WIFI_PWR_REG_038, WIFI_PWR_MODEM_WAKEUP_EARLY_TIME, wake_ahead_time);
}

void hal_get_sta_next_tbtt(void)
{
}

WIFI_SLP_IRAM_SECTION(11) uint64_t hal_get_time_to_sta_next_tbtt(void)
{
    uint16_t interval = WIFI_REG_GET_FIELD(WIFI_PWR_TSF_CONF1_REG(0), WIFI_PWR_TBTT_INTERVAL);
    uint32_t tbtt = g_pm.word280;
    uint32_t lo, hi;

    hal_get_sta_tsf(&lo, &hi);

    return (tbtt - lo + interval * 1024) & WIFI_PWR_TBTT_START_M;
}

WIFI_SLP_IRAM_SECTION(12) bool hal_is_sta_tsf_active(void)
{
    return WIFI_REG_GET_FIELD(WIFI_PWR_REG_00C, WIFI_PWR_STA_TSF_ACTIVE);
}

void hal_set_sta_tsf_wakeup(bool enable)
{
    if (enable)
        WIFI_PWR_TSF_CONF0_REG(0) |= WIFI_PWR_TBTT_SOC_WAKEUP_EN_M;
    else
        WIFI_PWR_TSF_CONF0_REG(0) &= ~WIFI_PWR_TBTT_SOC_WAKEUP_EN_M;
}

void hal_tsf_clear_soc_wakeup_request(void)
{
    WIFI_PWR_REG_034 |= WIFI_PWR_SOC_WAKEUP_REQUEST_CLR_M;
}

WIFI_SLP_IRAM_SECTION(13) int tsf_hal_set_tsf_enable(uint32_t tsf)
{
    if (tsf >= WIFI_PWR_TSF_NUM)
        return -1;

    switch (tsf) {
    case 0:
        WIFI_PWR_TSF_CONF0_REG(0) |= WIFI_PWR_TSF_EN_M | WIFI_PWR_TSF_BIT27_M;
        break;
    case 1:
        WIFI_PWR_TSF_CONF0_REG(1) |= WIFI_PWR_TSF_EN_M | WIFI_PWR_TSF_BIT27_M;
        break;
    case 2:
        WIFI_PWR_TSF_CONF0_REG(2) |= WIFI_PWR_TSF_EN_M | WIFI_PWR_TSF_BIT27_M;
        break;
    case 3:
        WIFI_PWR_TSF_CONF0_REG(3) |= WIFI_PWR_TSF_EN_M | WIFI_PWR_TSF_BIT27_M;
        break;
    }

    return 0;
}

WIFI_SLP_IRAM_SECTION(14) int tsf_hal_set_tsf_disable(uint32_t tsf)
{
    if (tsf >= WIFI_PWR_TSF_NUM)
        return -1;

    switch (tsf) {
    case 0:
        WIFI_PWR_TSF_CONF0_REG(0) &= ~(WIFI_PWR_TSF_EN_M | WIFI_PWR_TSF_BIT27_M);
        break;
    case 1:
        WIFI_PWR_TSF_CONF0_REG(1) &= ~(WIFI_PWR_TSF_EN_M | WIFI_PWR_TSF_BIT27_M);
        break;
    case 2:
        WIFI_PWR_TSF_CONF0_REG(2) &= ~(WIFI_PWR_TSF_EN_M | WIFI_PWR_TSF_BIT27_M);
        break;
    case 3:
        WIFI_PWR_TSF_CONF0_REG(3) &= ~(WIFI_PWR_TSF_EN_M | WIFI_PWR_TSF_BIT27_M);
        break;
    }

    return 0;
}

WIFI_SLP_IRAM_SECTION(15) bool tsf_hal_is_tsf_enabled(uint32_t tsf)
{
    if (tsf >= WIFI_PWR_TSF_NUM)
        return false;

    switch (tsf) {
    case 0:
        return WIFI_PWR_TSF_CONF0_REG(0) >> 31;
    case 1:
        return WIFI_PWR_TSF_CONF0_REG(1) >> 31;
    case 2:
        return WIFI_PWR_TSF_CONF0_REG(2) >> 31;
    case 3:
        return WIFI_PWR_TSF_CONF0_REG(3) >> 31;
    }

    return false;
}

WIFI_SLP_IRAM_SECTION(16) void tsf_hal_set_modem_wakeup_early_time(uint32_t early_time)
{
    WIFI_REG_SET_FIELD(WIFI_PWR_REG_038, WIFI_PWR_MODEM_WAKEUP_EARLY_TIME, early_time);
}

void tsf_hal_set_tbtt_rf_ctrl_wait_cycles(uint32_t cycles)
{
    WIFI_REG_SET_FIELD(WIFI_PWR_REG_040, WIFI_PWR_TBTT_RF_CTRL_WAIT_CYCLES, cycles);
}

void tsf_hal_set_timer_rf_ctrl_wait_cycles(uint32_t cycles)
{
    WIFI_REG_SET_FIELD(WIFI_PWR_REG_040, WIFI_PWR_TIMER_RF_CTRL_WAIT_CYCLES, cycles);
}

void tsf_hal_clear_mac_modem_rf_power_state(void)
{
    WIFI_PWR_REG_044 |= WIFI_PWR_MAC_MODEM_RF_POWER_STATE_CLR_M;
}

uint32_t tsf_hal_get_mac_modem_rf_power_state(void)
{
    return WIFI_REG_GET_FIELD(WIFI_PWR_REG_044, WIFI_PWR_MAC_MODEM_RF_POWER_STATE);
}

void tsf_hal_clear_soc_wakeup_request(void)
{
    hal_tsf_clear_soc_wakeup_request();
}

void tsf_hal_map_tbtt_target_to_rx_frame(void)
{
    WIFI_PWR_REG_030 |= WIFI_PWR_TBTT_TARGET_TO_RX_FRAME_M;
}

void tsf_hal_unmap_tbtt_target_to_rx_frame(void)
{
    WIFI_PWR_REG_030 &= ~WIFI_PWR_TBTT_TARGET_TO_RX_FRAME_M;
}

void tsf_hal_set_tsf_time_deviation(uint32_t deviation)
{
    WIFI_REG_SET_FIELD(WIFI_PWR_REG_028, WIFI_PWR_TSF_TIME_DEVIATION, deviation);
}

void tsf_hal_set_tsf_time_deviation_sync_enable(void)
{
    WIFI_PWR_REG_028 |= WIFI_PWR_TSF_TIME_DEVIATION_SYNC_EN_M;
}

void tsf_hal_set_tsf_time_deviation_sync_disable(void)
{
    WIFI_PWR_REG_028 &= ~WIFI_PWR_TSF_TIME_DEVIATION_SYNC_EN_M;
}

void tsf_hal_set_rx_beacon_success_tsf_time_deviation_sync_enable(void)
{
    WIFI_PWR_REG_028 |= WIFI_PWR_RX_BEACON_SUCCESS_TSF_TIME_DEVIATION_SYNC_EN_M;
}

void tsf_hal_set_rx_beacon_success_tsf_time_deviation_sync_disable(void)
{
    WIFI_PWR_REG_028 &= ~WIFI_PWR_RX_BEACON_SUCCESS_TSF_TIME_DEVIATION_SYNC_EN_M;
}

void tsf_hal_set_rx_beacon_fail_tsf_time_deviation_sync_enable(void)
{
    WIFI_PWR_REG_028 |= WIFI_PWR_RX_BEACON_FAIL_TSF_TIME_DEVIATION_SYNC_EN_M;
}

void tsf_hal_set_rx_beacon_fail_tsf_time_deviation_sync_disable(void)
{
    WIFI_PWR_REG_028 &= ~WIFI_PWR_RX_BEACON_FAIL_TSF_TIME_DEVIATION_SYNC_EN_M;
}

void tsf_hal_set_rx_beacon_abort_tsf_time_deviation_sync_enable(void)
{
    WIFI_PWR_REG_028 |= WIFI_PWR_RX_BEACON_ABORT_TSF_TIME_DEVIATION_SYNC_EN_M;
}

void tsf_hal_set_rx_beacon_abort_tsf_time_deviation_sync_disable(void)
{
    WIFI_PWR_REG_028 &= ~WIFI_PWR_RX_BEACON_ABORT_TSF_TIME_DEVIATION_SYNC_EN_M;
}

WIFI_SLP_IRAM_SECTION(17) int tsf_hal_get_counter_value(uint32_t tsf, uint32_t *lo, uint32_t *hi)
{
    if (tsf >= WIFI_PWR_TSF_NUM)
        return -1;

    WIFI_PWR_TSF_CTRL_REG |= WIFI_PWR_TSF_READ_M(tsf);
    if (lo)
        *lo = WIFI_PWR_TSF_LO_REG;
    if (hi)
        *hi = WIFI_PWR_TSF_HI_REG;
    WIFI_PWR_TSF_CTRL_REG &= ~WIFI_PWR_TSF_READ_M(tsf);

    return 0;
}

WIFI_SLP_IRAM_SECTION(18) int tsf_hal_set_counter_value(uint32_t tsf, uint32_t lo, uint32_t hi)
{
    if (tsf >= WIFI_PWR_TSF_NUM)
        return -1;

    WIFI_PWR_TSF_LOAD_LO_REG = lo;
    WIFI_PWR_TSF_LOAD_HI_REG = hi;
    WIFI_PWR_TSF_CTRL_REG |= WIFI_PWR_TSF_LOAD_M(tsf);

    return 0;
}

WIFI_SLP_IRAM_SECTION(19) uint64_t tsf_hal_get_time(uint32_t tsf)
{
    union {
        uint64_t time;
        uint32_t word[2];
    } counter = {0};

    tsf_hal_get_counter_value(tsf, &counter.word[0], &counter.word[1]);

    return counter.time;
}

WIFI_SLP_IRAM_SECTION(20) int tsf_hal_set_time(uint32_t tsf, uint64_t time)
{
    return tsf_hal_set_counter_value(tsf, time, time >> 32);
}

WIFI_SLP_IRAM_SECTION(21) int tsf_hal_set_tbtt_enable(uint32_t tsf)
{
    if (tsf >= WIFI_PWR_TSF_NUM)
        return -1;

    switch (tsf) {
    case 0:
        WIFI_PWR_TSF_CONF0_REG(0) |= WIFI_PWR_TBTT_EN_M;
        break;
    case 1:
        WIFI_PWR_TSF_CONF0_REG(1) |= WIFI_PWR_TBTT_EN_M;
        break;
    case 2:
        WIFI_PWR_TSF_CONF0_REG(2) |= WIFI_PWR_TBTT_EN_M;
        break;
    case 3:
        WIFI_PWR_TSF_CONF0_REG(3) |= WIFI_PWR_TBTT_EN_M;
        break;
    }

    return 0;
}

WIFI_SLP_IRAM_SECTION(22) int tsf_hal_set_tbtt_disable(uint32_t tsf)
{
    if (tsf >= WIFI_PWR_TSF_NUM)
        return -1;

    switch (tsf) {
    case 0:
        WIFI_PWR_TSF_CONF0_REG(0) &= ~WIFI_PWR_TBTT_EN_M;
        break;
    case 1:
        WIFI_PWR_TSF_CONF0_REG(1) &= ~WIFI_PWR_TBTT_EN_M;
        break;
    case 2:
        WIFI_PWR_TSF_CONF0_REG(2) &= ~WIFI_PWR_TBTT_EN_M;
        break;
    case 3:
        WIFI_PWR_TSF_CONF0_REG(3) &= ~WIFI_PWR_TBTT_EN_M;
        break;
    }

    return 0;
}

WIFI_SLP_IRAM_SECTION(23) int tsf_hal_set_tbtt_intr_enable(uint32_t tsf)
{
    if (tsf >= WIFI_PWR_TSF_NUM)
        return -1;

    WIFI_PWR_INT_CLR_REG |= WIFI_PWR_TBTT_INT_M(tsf);
    WIFI_PWR_INT_ENA_REG |= WIFI_PWR_TBTT_INT_M(tsf);

    return 0;
}

WIFI_SLP_IRAM_SECTION(24) int tsf_hal_set_tbtt_intr_disable(uint32_t tsf)
{
    if (tsf >= WIFI_PWR_TSF_NUM)
        return -1;

    WIFI_PWR_INT_CLR_REG &= ~WIFI_PWR_TBTT_INT_M(tsf);
    WIFI_PWR_INT_ENA_REG &= ~WIFI_PWR_TBTT_INT_M(tsf);

    return 0;
}

WIFI_SLP_IRAM_SECTION(25) int tsf_hal_set_tbtt_soc_wakeup_enable(uint32_t tsf)
{
    if (tsf >= WIFI_PWR_TSF_NUM)
        return -1;

    switch (tsf) {
    case 0:
        WIFI_PWR_TSF_CONF0_REG(0) |= WIFI_PWR_TBTT_SOC_WAKEUP_EN_M;
        break;
    case 1:
        WIFI_PWR_TSF_CONF0_REG(1) |= WIFI_PWR_TBTT_SOC_WAKEUP_EN_M;
        break;
    case 2:
        WIFI_PWR_TSF_CONF0_REG(2) |= WIFI_PWR_TBTT_SOC_WAKEUP_EN_M;
        break;
    case 3:
        WIFI_PWR_TSF_CONF0_REG(3) |= WIFI_PWR_TBTT_SOC_WAKEUP_EN_M;
        break;
    }

    return 0;
}

WIFI_SLP_IRAM_SECTION(26) int tsf_hal_set_tbtt_soc_wakeup_disable(uint32_t tsf)
{
    if (tsf >= WIFI_PWR_TSF_NUM)
        return -1;

    switch (tsf) {
    case 0:
        WIFI_PWR_TSF_CONF0_REG(0) &= ~WIFI_PWR_TBTT_SOC_WAKEUP_EN_M;
        break;
    case 1:
        WIFI_PWR_TSF_CONF0_REG(1) &= ~WIFI_PWR_TBTT_SOC_WAKEUP_EN_M;
        break;
    case 2:
        WIFI_PWR_TSF_CONF0_REG(2) &= ~WIFI_PWR_TBTT_SOC_WAKEUP_EN_M;
        break;
    case 3:
        WIFI_PWR_TSF_CONF0_REG(3) &= ~WIFI_PWR_TBTT_SOC_WAKEUP_EN_M;
        break;
    }

    return 0;
}

WIFI_SLP_IRAM_SECTION(27) int tsf_hal_set_tbtt_modem_wakeup_enable(uint32_t tsf)
{
    if (tsf >= WIFI_PWR_TSF_NUM)
        return -1;

    switch (tsf) {
    case 0:
        WIFI_PWR_TSF_CONF0_REG(0) |= WIFI_PWR_TBTT_MODEM_WAKEUP_EN_M;
        break;
    case 1:
        WIFI_PWR_TSF_CONF0_REG(1) |= WIFI_PWR_TBTT_MODEM_WAKEUP_EN_M;
        break;
    case 2:
        WIFI_PWR_TSF_CONF0_REG(2) |= WIFI_PWR_TBTT_MODEM_WAKEUP_EN_M;
        break;
    case 3:
        WIFI_PWR_TSF_CONF0_REG(3) |= WIFI_PWR_TBTT_MODEM_WAKEUP_EN_M;
        break;
    }

    return 0;
}

WIFI_SLP_IRAM_SECTION(28) int tsf_hal_set_tbtt_modem_wakeup_disable(uint32_t tsf)
{
    if (tsf >= WIFI_PWR_TSF_NUM)
        return -1;

    switch (tsf) {
    case 0:
        WIFI_PWR_TSF_CONF0_REG(0) &= ~WIFI_PWR_TBTT_MODEM_WAKEUP_EN_M;
        break;
    case 1:
        WIFI_PWR_TSF_CONF0_REG(1) &= ~WIFI_PWR_TBTT_MODEM_WAKEUP_EN_M;
        break;
    case 2:
        WIFI_PWR_TSF_CONF0_REG(2) &= ~WIFI_PWR_TBTT_MODEM_WAKEUP_EN_M;
        break;
    case 3:
        WIFI_PWR_TSF_CONF0_REG(3) &= ~WIFI_PWR_TBTT_MODEM_WAKEUP_EN_M;
        break;
    }

    return 0;
}

WIFI_SLP_IRAM_SECTION(29) int tsf_hal_set_tbtt_rf_ctrl_enable(uint32_t tsf)
{
    if (tsf >= WIFI_PWR_TSF_NUM)
        return -1;

    switch (tsf) {
    case 0:
        WIFI_PWR_TSF_CONF0_REG(0) |= WIFI_PWR_TBTT_RF_CTRL_EN_M;
        break;
    case 1:
        WIFI_PWR_TSF_CONF0_REG(1) |= WIFI_PWR_TBTT_RF_CTRL_EN_M;
        break;
    case 2:
        WIFI_PWR_TSF_CONF0_REG(2) |= WIFI_PWR_TBTT_RF_CTRL_EN_M;
        break;
    case 3:
        WIFI_PWR_TSF_CONF0_REG(3) |= WIFI_PWR_TBTT_RF_CTRL_EN_M;
        break;
    }

    return 0;
}

int tsf_hal_set_tbtt_rf_ctrl_disable(uint32_t tsf)
{
    if (tsf >= WIFI_PWR_TSF_NUM)
        return -1;

    switch (tsf) {
    case 0:
        WIFI_PWR_TSF_CONF0_REG(0) &= ~WIFI_PWR_TBTT_RF_CTRL_EN_M;
        break;
    case 1:
        WIFI_PWR_TSF_CONF0_REG(1) &= ~WIFI_PWR_TBTT_RF_CTRL_EN_M;
        break;
    case 2:
        WIFI_PWR_TSF_CONF0_REG(2) &= ~WIFI_PWR_TBTT_RF_CTRL_EN_M;
        break;
    case 3:
        WIFI_PWR_TSF_CONF0_REG(3) &= ~WIFI_PWR_TBTT_RF_CTRL_EN_M;
        break;
    }

    return 0;
}

WIFI_SLP_IRAM_SECTION(30) int tsf_hal_set_tbtt_start_time(uint32_t tsf, uint64_t start)
{
    if (tsf >= WIFI_PWR_TSF_NUM)
        return -1;

    s_tbttstart = start;
    WIFI_REG_SET_FIELD(WIFI_PWR_TBTT_START_REG, WIFI_PWR_TBTT_START, start);
    WIFI_PWR_TSF_CTRL_REG |= WIFI_PWR_TBTT_START_LOAD_M(tsf);

    return 0;
}

WIFI_SLP_IRAM_SECTION(31) int tsf_hal_set_tbtt_early_time(uint32_t tsf, uint32_t early_time)
{
    if (tsf >= WIFI_PWR_TSF_NUM)
        return -1;

    switch (tsf) {
    case 0:
        WIFI_REG_SET_FIELD(WIFI_PWR_TSF_CONF1_REG(0), WIFI_PWR_TBTT_EARLY_TIME, early_time);
        break;
    case 1:
        WIFI_REG_SET_FIELD(WIFI_PWR_TSF_CONF1_REG(1), WIFI_PWR_TBTT_EARLY_TIME, early_time);
        break;
    case 2:
        WIFI_REG_SET_FIELD(WIFI_PWR_TSF_CONF1_REG(2), WIFI_PWR_TBTT_EARLY_TIME, early_time);
        break;
    case 3:
        WIFI_REG_SET_FIELD(WIFI_PWR_TSF_CONF1_REG(3), WIFI_PWR_TBTT_EARLY_TIME, early_time);
        break;
    }

    return 0;
}

WIFI_SLP_IRAM_SECTION(32) int tsf_hal_set_tbtt_interval(uint32_t tsf, uint32_t interval)
{
    if (tsf >= WIFI_PWR_TSF_NUM)
        return -1;

    switch (tsf) {
    case 0:
        WIFI_REG_SET_FIELD(WIFI_PWR_TSF_CONF1_REG(0), WIFI_PWR_TBTT_INTERVAL,
                           interval >> WIFI_PWR_TBTT_INTERVAL_UNIT_S);
        break;
    case 1:
        WIFI_REG_SET_FIELD(WIFI_PWR_TSF_CONF1_REG(1), WIFI_PWR_TBTT_INTERVAL,
                           interval >> WIFI_PWR_TBTT_INTERVAL_UNIT_S);
        break;
    case 2:
        WIFI_REG_SET_FIELD(WIFI_PWR_TSF_CONF1_REG(2), WIFI_PWR_TBTT_INTERVAL,
                           interval >> WIFI_PWR_TBTT_INTERVAL_UNIT_S);
        break;
    case 3:
        WIFI_REG_SET_FIELD(WIFI_PWR_TSF_CONF1_REG(3), WIFI_PWR_TBTT_INTERVAL,
                           interval >> WIFI_PWR_TBTT_INTERVAL_UNIT_S);
        break;
    }

    return 0;
}

WIFI_SLP_IRAM_SECTION(33) int tsf_hal_get_tbtt_interval(uint32_t tsf, uint32_t *interval)
{
    if (tsf >= WIFI_PWR_TSF_NUM)
        return -1;
    if (!interval)
        return 0;

    switch (tsf) {
    case 0:
        *interval = WIFI_REG_GET_FIELD(WIFI_PWR_TSF_CONF1_REG(0), WIFI_PWR_TBTT_INTERVAL)
                    << WIFI_PWR_TBTT_INTERVAL_UNIT_S;
        break;
    case 1:
        *interval = WIFI_REG_GET_FIELD(WIFI_PWR_TSF_CONF1_REG(1), WIFI_PWR_TBTT_INTERVAL)
                    << WIFI_PWR_TBTT_INTERVAL_UNIT_S;
        break;
    case 2:
        *interval = WIFI_REG_GET_FIELD(WIFI_PWR_TSF_CONF1_REG(2), WIFI_PWR_TBTT_INTERVAL)
                    << WIFI_PWR_TBTT_INTERVAL_UNIT_S;
        break;
    case 3:
        *interval = WIFI_REG_GET_FIELD(WIFI_PWR_TSF_CONF1_REG(3), WIFI_PWR_TBTT_INTERVAL)
                    << WIFI_PWR_TBTT_INTERVAL_UNIT_S;
        break;
    }

    return 0;
}

WIFI_SLP_IRAM_SECTION(34) int tsf_hal_set_timer_enable(uint32_t tsf)
{
    if (tsf >= WIFI_PWR_TSF_NUM)
        return -1;

    switch (tsf) {
    case 0:
        WIFI_PWR_TIMER_CONF_REG(0) |= WIFI_PWR_TIMER_EN_M;
        break;
    case 1:
        WIFI_PWR_TIMER_CONF_REG(1) |= WIFI_PWR_TIMER_EN_M;
        break;
    case 2:
        WIFI_PWR_TIMER_CONF_REG(2) |= WIFI_PWR_TIMER_EN_M;
        break;
    case 3:
        WIFI_PWR_TIMER_CONF_REG(3) |= WIFI_PWR_TIMER_EN_M;
        break;
    }

    return 0;
}

WIFI_SLP_IRAM_SECTION(35) int tsf_hal_set_timer_disable(uint32_t tsf)
{
    if (tsf >= WIFI_PWR_TSF_NUM)
        return -1;

    switch (tsf) {
    case 0:
        WIFI_PWR_TIMER_CONF_REG(0) &= ~WIFI_PWR_TIMER_EN_M;
        break;
    case 1:
        WIFI_PWR_TIMER_CONF_REG(1) &= ~WIFI_PWR_TIMER_EN_M;
        break;
    case 2:
        WIFI_PWR_TIMER_CONF_REG(2) &= ~WIFI_PWR_TIMER_EN_M;
        break;
    case 3:
        WIFI_PWR_TIMER_CONF_REG(3) &= ~WIFI_PWR_TIMER_EN_M;
        break;
    }

    return 0;
}

WIFI_SLP_IRAM_SECTION(36) int tsf_hal_set_timer_target(uint32_t tsf, uint32_t target)
{
    if (tsf >= WIFI_PWR_TSF_NUM)
        return -1;

    switch (tsf) {
    case 0:
        WIFI_PWR_TIMER_TARGET_REG(0) = target;
        break;
    case 1:
        WIFI_PWR_TIMER_TARGET_REG(1) = target;
        break;
    case 2:
        WIFI_PWR_TIMER_TARGET_REG(2) = target;
        break;
    case 3:
        WIFI_PWR_TIMER_TARGET_REG(3) = target;
        break;
    }

    return 0;
}

WIFI_SLP_IRAM_SECTION(37) int tsf_hal_get_timer_target(uint32_t tsf, uint32_t *lo, uint32_t *hi)
{
    if (tsf >= WIFI_PWR_TSF_NUM)
        return -1;

    switch (tsf) {
    case 0:
        if (lo)
            *lo = WIFI_PWR_TIMER_TARGET_REG(0);
        break;
    case 1:
        if (lo)
            *lo = WIFI_PWR_TIMER_TARGET_REG(1);
        break;
    case 2:
        if (lo)
            *lo = WIFI_PWR_TIMER_TARGET_REG(2);
        break;
    case 3:
        if (lo)
            *lo = WIFI_PWR_TIMER_TARGET_REG(3);
        break;
    }

    if (hi)
        *hi = 0;

    return 0;
}

WIFI_SLP_IRAM_SECTION(38) int tsf_hal_set_timer_intr_enable(uint32_t tsf)
{
    if (tsf >= WIFI_PWR_TSF_NUM)
        return -1;

    WIFI_PWR_INT_CLR_REG |= WIFI_PWR_TIMER_INT_M(tsf);
    WIFI_PWR_INT_ENA_REG |= WIFI_PWR_TIMER_INT_M(tsf);

    return 0;
}

WIFI_SLP_IRAM_SECTION(39) int tsf_hal_set_timer_intr_disable(uint32_t tsf)
{
    if (tsf >= WIFI_PWR_TSF_NUM)
        return -1;

    WIFI_PWR_INT_CLR_REG &= ~WIFI_PWR_TIMER_INT_M(tsf);
    WIFI_PWR_INT_ENA_REG &= ~WIFI_PWR_TIMER_INT_M(tsf);

    return 0;
}

WIFI_SLP_IRAM_SECTION(40) int tsf_hal_set_timer_soc_wakeup_enable(uint32_t tsf)
{
    if (tsf >= WIFI_PWR_TSF_NUM)
        return -1;

    switch (tsf) {
    case 0:
        WIFI_PWR_TIMER_CONF_REG(0) |= WIFI_PWR_TIMER_SOC_WAKEUP_EN_M;
        break;
    case 1:
        WIFI_PWR_TIMER_CONF_REG(1) |= WIFI_PWR_TIMER_SOC_WAKEUP_EN_M;
        break;
    case 2:
        WIFI_PWR_TIMER_CONF_REG(2) |= WIFI_PWR_TIMER_SOC_WAKEUP_EN_M;
        break;
    case 3:
        WIFI_PWR_TIMER_CONF_REG(3) |= WIFI_PWR_TIMER_SOC_WAKEUP_EN_M;
        break;
    }

    return 0;
}

WIFI_SLP_IRAM_SECTION(41) int tsf_hal_set_timer_soc_wakeup_disable(uint32_t tsf)
{
    if (tsf >= WIFI_PWR_TSF_NUM)
        return -1;

    switch (tsf) {
    case 0:
        WIFI_PWR_TIMER_CONF_REG(0) &= ~WIFI_PWR_TIMER_SOC_WAKEUP_EN_M;
        break;
    case 1:
        WIFI_PWR_TIMER_CONF_REG(1) &= ~WIFI_PWR_TIMER_SOC_WAKEUP_EN_M;
        break;
    case 2:
        WIFI_PWR_TIMER_CONF_REG(2) &= ~WIFI_PWR_TIMER_SOC_WAKEUP_EN_M;
        break;
    case 3:
        WIFI_PWR_TIMER_CONF_REG(3) &= ~WIFI_PWR_TIMER_SOC_WAKEUP_EN_M;
        break;
    }

    return 0;
}

int tsf_hal_set_timer_modem_wakeup_enable(uint32_t tsf)
{
    if (tsf >= WIFI_PWR_TSF_NUM)
        return -1;

    switch (tsf) {
    case 0:
        WIFI_PWR_TIMER_CONF_REG(0) |= WIFI_PWR_TIMER_MODEM_WAKEUP_EN_M;
        break;
    case 1:
        WIFI_PWR_TIMER_CONF_REG(1) |= WIFI_PWR_TIMER_MODEM_WAKEUP_EN_M;
        break;
    case 2:
        WIFI_PWR_TIMER_CONF_REG(2) |= WIFI_PWR_TIMER_MODEM_WAKEUP_EN_M;
        break;
    case 3:
        WIFI_PWR_TIMER_CONF_REG(3) |= WIFI_PWR_TIMER_MODEM_WAKEUP_EN_M;
        break;
    }

    return 0;
}

int tsf_hal_set_timer_modem_wakeup_disable(uint32_t tsf)
{
    if (tsf >= WIFI_PWR_TSF_NUM)
        return -1;

    switch (tsf) {
    case 0:
        WIFI_PWR_TIMER_CONF_REG(0) &= ~WIFI_PWR_TIMER_MODEM_WAKEUP_EN_M;
        break;
    case 1:
        WIFI_PWR_TIMER_CONF_REG(1) &= ~WIFI_PWR_TIMER_MODEM_WAKEUP_EN_M;
        break;
    case 2:
        WIFI_PWR_TIMER_CONF_REG(2) &= ~WIFI_PWR_TIMER_MODEM_WAKEUP_EN_M;
        break;
    case 3:
        WIFI_PWR_TIMER_CONF_REG(3) &= ~WIFI_PWR_TIMER_MODEM_WAKEUP_EN_M;
        break;
    }

    return 0;
}

int tsf_hal_set_timer_rf_ctrl_enable(uint32_t tsf)
{
    if (tsf >= WIFI_PWR_TSF_NUM)
        return -1;

    switch (tsf) {
    case 0:
        WIFI_PWR_TIMER_CONF_REG(0) |= WIFI_PWR_TIMER_RF_CTRL_EN_M;
        break;
    case 1:
        WIFI_PWR_TIMER_CONF_REG(1) |= WIFI_PWR_TIMER_RF_CTRL_EN_M;
        break;
    case 2:
        WIFI_PWR_TIMER_CONF_REG(2) |= WIFI_PWR_TIMER_RF_CTRL_EN_M;
        break;
    case 3:
        WIFI_PWR_TIMER_CONF_REG(3) |= WIFI_PWR_TIMER_RF_CTRL_EN_M;
        break;
    }

    return 0;
}

int tsf_hal_set_timer_rf_ctrl_disable(uint32_t tsf)
{
    if (tsf >= WIFI_PWR_TSF_NUM)
        return -1;

    switch (tsf) {
    case 0:
        WIFI_PWR_TIMER_CONF_REG(0) &= ~WIFI_PWR_TIMER_RF_CTRL_EN_M;
        break;
    case 1:
        WIFI_PWR_TIMER_CONF_REG(1) &= ~WIFI_PWR_TIMER_RF_CTRL_EN_M;
        break;
    case 2:
        WIFI_PWR_TIMER_CONF_REG(2) &= ~WIFI_PWR_TIMER_RF_CTRL_EN_M;
        break;
    case 3:
        WIFI_PWR_TIMER_CONF_REG(3) &= ~WIFI_PWR_TIMER_RF_CTRL_EN_M;
        break;
    }

    return 0;
}

void tsf_hal_set_rx_control_timestamp_use_tsf_enable(void)
{
}

void tsf_hal_set_rx_control_timestamp_use_tsf_disable(void)
{
}

void tsf_hal_select_rx_start_default_tsf(void)
{
}

void tsf_hal_set_modem_close_rf_delay_cycles(uint32_t cycles)
{
    WIFI_REG_SET_FIELD(WIFI_PWR_REG_044, WIFI_PWR_MODEM_CLOSE_RF_DELAY_CYCLES, cycles);
}

uint64_t hal_tsf_get_tbttstart(void)
{
    return s_tbttstart;
}
