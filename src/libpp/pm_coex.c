#include <stdbool.h>
#include <stdint.h>

#include "pm_types.h"
#include "pp_api.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"
#include "wifi_osi.h"
#include "wifi_pwr_reg.h"

#define PM_LOG_SUBMODULE WIFI_LOG_SUBMODULE(12)

#define PM_COEX_ASSERT(n, cond, line)                                                        \
    do {                                                                                     \
        if (!(cond)) {                                                                       \
            WIFI_LOGE(n, WIFI_LOG_MODULE_6, PM_LOG_SUBMODULE, "%s %d", "pm_coex.c", line);  \
            while (1)                                                                        \
                ;                                                                            \
        }                                                                                    \
    } while (0)

/* The share of a phase of the coexistence scheme in percent, from the
 * first byte of struct coex_schm_phase of libcoexist. */
struct pm_coex_schm_phase {
    uint8_t percent;
};

#define PM_COEX_SLICE_MARGIN 1000
#define PM_COEX_SLICE_THRESHOLD 5000

void pm_update_at_next_beacon(void);
void pm_coex_pwr_update(void);
void hal_set_rx_beacon_pti(uint32_t pti, uint32_t timer_pti);
uint8_t pm_coex_schm_overall_period_get(void);

IRAM_SECTION(2) uint32_t pm_get_null_max_tx_time(bool sleep, uint32_t start)
{
    uint32_t time = g_pm.beacon_interval;
    uint32_t period, slice, now, sleep_time, beacon_interval;

    if (!g_osi_funcs_p->_coex_status_get() || (g_pm.word12 & 0xffff0000) != 0x01010000)
        return time;

    if (sleep) {
        if (g_pm.byte1131)
            return 5000;
        return g_pm.non_wifi_slice_time;
    }

    time = WIFI_PWR_NOW_REG - start;
    period = pm_coex_schm_overall_period_get();
    beacon_interval = g_pm.beacon_interval;
    slice = g_pm.non_wifi_slice_time;
    now = g_osi_funcs_p->_esp_timer_get_time();
    sleep_time = g_pm.wifi_slice_sleep_time;
    if (now < sleep_time && time < period * beacon_interval - slice)
        time += sleep_time - now;

    return time;
}

WIFI_SLP_RX_IRAM_SECTION(5) void pm_coex_pwr_update(void)
{
    if (g_pm.sleep_type && g_pm.byte14)
        g_pm.coex_pwr = g_pm_cfg.coex_pwr_enable;
    else
        g_pm.coex_pwr = false;

    if (g_pm.coex_pwr) {
        if (g_pm.sleep_type == WIFI_PS_MAX_MODEM)
            g_osi_funcs_p->_coex_schm_flexible_period_set(g_pm.listen_interval);
        else if (g_pm.sleep_type == WIFI_PS_MIN_MODEM)
            g_osi_funcs_p->_coex_schm_flexible_period_set(g_pm.dtim_period);
    } else {
        g_osi_funcs_p->_coex_schm_flexible_period_set(1);
    }

    g_pm.coex_period = pm_coex_schm_overall_period_get();
    if (g_pm.byte14 && g_osi_funcs_p->_coex_status_get())
        pm_update_at_next_beacon();
}

bool pm_coex_reconnect_policy(void)
{
    return !g_pm.byte1069;
}

void pm_coex_set_reconnect_policy(void)
{
    if (!g_osi_funcs_p->_coex_status_get())
        return;

    g_pm.byte1069 = false;
    WIFI_LOGI(3, WIFI_LOG_MODULE_6, PM_LOG_SUBMODULE, "Coexist: Wi-Fi connect fail, apply reconnect coex policy\n");
}

WIFI_SLP_RX_IRAM_SECTION(4) uint8_t pm_coex_schm_overall_period_get(void)
{
    uint8_t period = g_osi_funcs_p->_coex_schm_curr_period_get();
    uint8_t flexible_period = g_osi_funcs_p->_coex_schm_flexible_period_get();

    return period < flexible_period ? flexible_period : period;
}

void pm_coex_pwr_configure(bool enable)
{
    g_pm_cfg.coex_pwr_enable = enable;
    pm_coex_pwr_update();
}

void pm_coex_recalculate_wifi_time_slice(uint64_t now, bool force)
{
    uint32_t period;
    uint64_t offset;
    struct pm_coex_schm_phase *phase;
    uint64_t wifi_time;
    uint64_t start;
    uint8_t curr_period;
    uint32_t interval;

    if (!g_osi_funcs_p->_coex_status_get())
        return;
    if (!force && now < g_pm.wifi_slice_end + g_pm.non_wifi_slice_time)
        return;

    period = pm_coex_schm_overall_period_get() * g_osi_funcs_p->_coex_schm_interval_get();
    offset = (WIFI_PWR_NOW_REG - g_pm.last_tbtt_time) % (period * 100);

    phase = g_osi_funcs_p->_coex_schm_get_phase_by_idx(0);
    PM_COEX_ASSERT(6, phase, 89);

    curr_period = g_osi_funcs_p->_coex_schm_curr_period_get();
    interval = g_osi_funcs_p->_coex_schm_interval_get();
    wifi_time = phase->percent * interval * curr_period;
    start = now - offset;
    g_pm.wifi_slice_end = start + wifi_time;
    g_pm.wifi_slice_sleep_time = g_pm.wifi_slice_end - (g_pm.byte14 ? g_pm.sleep_delay_time : PM_COEX_SLICE_MARGIN);

    period = pm_coex_schm_overall_period_get() * g_osi_funcs_p->_coex_schm_interval_get();
    g_pm.non_wifi_slice_time = period * 100 - wifi_time;

    g_osi_funcs_p->_timer_disarm(&g_pm.wifi_slice_timer);
    if (now < g_pm.wifi_slice_sleep_time) {
        g_pm.in_wifi_slice = true;
        g_osi_funcs_p->_timer_arm_us(&g_pm.wifi_slice_timer, g_pm.wifi_slice_sleep_time - now, false);
    } else {
        g_pm.in_wifi_slice = false;
    }
}

void pm_coex_update_wifi_time_slice_state(uint64_t now, bool force)
{
    pm_coex_recalculate_wifi_time_slice(now, force);

    if (g_osi_funcs_p->_coex_status_get()) {
        if (now >= g_pm.wifi_slice_sleep_time || g_pm.wifi_slice_sleep_time - now < PM_COEX_SLICE_THRESHOLD)
            goto release;
        if (g_pm.byte1131) {
            if ((uint32_t)now >= g_pm.time1152 || g_pm.time1152 - (uint32_t)now < PM_COEX_SLICE_THRESHOLD)
                goto release;
        }
    }

    g_osi_funcs_p->_coex_wifi_request(1, 0, g_pm.wifi_slice_end - now);
    return;

release:
    g_osi_funcs_p->_coex_wifi_release(1);
}

void pm_coex_customized_wifi_time_slice(uint64_t start, uint64_t duration)
{
    g_pm.in_wifi_slice = true;
    g_pm.wifi_slice_end = start + duration;
    g_pm.wifi_slice_sleep_time = g_pm.wifi_slice_end - (g_pm.byte14 ? g_pm.sleep_delay_time : PM_COEX_SLICE_MARGIN);

    g_osi_funcs_p->_timer_disarm(&g_pm.wifi_slice_timer);
    g_osi_funcs_p->_timer_arm_us(&g_pm.wifi_slice_timer, g_pm.wifi_slice_sleep_time - start, false);
    g_osi_funcs_p->_coex_wifi_request(1, 0, duration);
}

uint8_t pm_coex_update_rx_beacon_pti(bool enable)
{
    uint8_t pti = 0;

    if (enable) {
        if (!g_pm.byte1131 || !g_pm.tbtt_period || !g_pm.tbtt_count)
            g_osi_funcs_p->_coex_pti_get(0, &pti);
        else
            g_osi_funcs_p->_coex_pti_get(1, &pti);
    }

    hal_set_rx_beacon_pti(pti, pti);

    return pti;
}
