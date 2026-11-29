#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "esp_wifi.h"
#include "esp_mesh_decls.h"
#include "esp_mesh_quick.h"
#include "ieee80211.h"
#include "net80211_types.h"
#include "pm_beacon_offset.h"
#include "pm_types.h"
#include "pp_api.h"
#include "pp_types.h"
#include "wdev_types.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"
#include "wifi_osi.h"
#include "wifi_phy_rate.h"
#include "wifi_pwr_reg.h"

#define PM_LOG_SUBMODULE WIFI_LOG_SUBMODULE(12)

/* The transmit blocks of the pm in WIFI_MAC_TX_BLOCKS_REG. */
#define PM_TX_BLOCKS_M 0x000e0000

enum pm_state {
    PM_STATE_WAKED,
    PM_STATE_DREAM,
    PM_STATE_SLEEP,
    PM_STATE_TWT_SLEEP,
};

enum pm_timer_event {
    PM_TIMER_DREAM = 2,
    PM_TIMER_ACTIVE = 3,
    PM_TIMER_COEX_SLICE_WIFI = 4,
    PM_TIMER_SLEEP_DELAY = 5,
    PM_TIMER_DISCONNECTED_SLEEP_DELAY = 6,
    PM_TIMER_CONNECTIONLESS_WAKE_INTERVAL = 7,
    PM_TIMER_CONNECTIONLESS_WAKE_WINDOW = 8,
    PM_TIMER_BEACON_MONITOR = 9,
    PM_TIMER_BEACON_MONITOR_TBTT = 10,
    PM_TIMER_KEEP_ALIVE = 11,
    PM_TIMER_COEX_RESTART = 14,
};

enum pm_modem_state {
    PM_MODEM_STATE_SOC,
    PM_MODEM_STATE_MODEM,
    PM_MODEM_STATE_DISABLED,
    PM_MODEM_STATE_SAMPLING = 4,
};

enum pm_disconnected_state {
    PM_DISCONNECTED_WAKE = 2,
    PM_DISCONNECTED_SLEEP = 3,
};

#define PM_ASSERT(n, cond, line)                                                             \
    do {                                                                                     \
        if (!(cond)) {                                                                       \
            WIFI_LOGE(n, WIFI_LOG_MODULE_6, PM_LOG_SUBMODULE, "%s %d", "pm.c", line);       \
            while (1)                                                                        \
                ;                                                                            \
        }                                                                                    \
    } while (0)

/* The TSF timer events of the TWT timers. */
#define PM_TWT_TIMER_EVENTS 0x180000f0

/* Offsets in the TIM element, from its element ID. */
#define IEEE80211_TIM_DTIM_COUNT 2
#define IEEE80211_TIM_DTIM_PERIOD 3

typedef void (*pm_offchan_ready_cb_t)(void *ctx, uint8_t status);

/* A phase of the coexistence scheme, as _coex_schm_curr_phase_get() returns
 * it: its share of the period in percent and the Wi-Fi slice flags. */
struct pm_coex_schm_phase {
    uint8_t percent;
    uint8_t wifi_slice_sleep : 1;
    uint8_t wifi_slice_start : 1;
    uint8_t wifi_slice_end : 1;
};

struct pm_connectionless_window {
    uint16_t *window;
    struct pm_connectionless_window *next;
};

extern struct pm_cnt g_pm_cnt;
extern bool g_mesh_is_started;
extern volatile bool g_mesh_is_root;
extern uint32_t g_mesh_init_ps_type;

void pp_timer_process(uint32_t event, void *arg);
void wdev_mac_sleep_init(void);
void wdev_mac_sleep_deinit(void);
void noise_check_loop(int arg0, int arg1);
int read_hw_noisefloor(void);
bool pm_is_twt_send_null(void);
struct trc *ic_get_trc(uint32_t index);
void rcGetSched(struct trc *trc, struct esf_tx_info *txinfo);
void wdev_mac_wakeup(void);
void wdev_mac_sleep(void);
uint64_t hal_tsf_get_tbttstart(void);
int tsf_hal_get_tbtt_interval(uint32_t tsf, uint32_t *interval);
void hal_get_sta_tsf(uint32_t *lo, uint32_t *hi);
uint32_t sta_get_beacon_timeout(void);
void pwr_hal_set_mac_modem_tbtt_auto_period_enable(void);
void pwr_hal_set_mac_modem_tbtt_auto_period_disable(void);
void pwr_hal_set_mac_modem_tbtt_auto_period_interval(uint32_t value);
void wifi_rf_phy_enable(int arg);
void pm_dream(void);
void pm_mac_try_enable_modem_state(struct pm *pm);
void pm_disconnected_sleep(void);
void hal_disable_sta_beacon_filter(void);
void hal_set_sta_tbtt_interval(uint32_t interval);
void hal_timer_update_by_rtc(bool enable, uint32_t cycle_time);
uint8_t pm_coex_update_rx_beacon_pti(bool enable);
uint8_t pm_coex_schm_overall_period_get(void);
void pm_coex_recalculate_wifi_time_slice(uint64_t now, bool force);
void hal_set_sta_beacon_filter(uint32_t value);
void hal_enable_sta_beacon_filter(void);
int ppCheckTxIdle(int arg);
void pm_go_to_sleep(void);
void tsf_hal_clear_mac_modem_rf_power_state(void);
uint32_t tsf_hal_get_mac_modem_rf_power_state(void);
void pm_coex_go_to_sleep(bool slice_end);
void ieee80211_twt_teardown_all(void);
void pm_coex_pwr_update(void);
void ppProcessWaitingQueue(void);
int wifi_event_post(int32_t event_id, void *event_data, size_t event_data_size);
int ppCheckTxConnTrafficIdle(int arg);
int pm_go_to_wake(int arg0, int arg1);
void pm_on_channel(void);
void pm_tx_null_data_done_process(uint8_t sleep, uint8_t status, uint32_t encrypted);
void pm_on_coex_schm_status_config(int arg);
void pm_update_by_connectionless_status(void);
void pm_rx_data_process(bool multicast, bool more_data);
bool pm_tx_data_process(uint32_t ifidx, int data);
void pm_tx_data_done_process(int acked, int multicast, int data);
void hal_tsf_clear_soc_wakeup_request(void);
void pwr_hal_clear_mac_modem_state_wakeup_protect_signal(void);
void pm_tbtt_process(int *twt_index);
void pm_twt_on_tsf_timer(uint32_t events);
int tsf_hal_set_tbtt_intr_disable(uint32_t tsf);
int tsf_hal_set_tbtt_intr_enable(uint32_t tsf);
int tsf_hal_set_tbtt_modem_wakeup_disable(uint32_t tsf);
int tsf_hal_set_tbtt_modem_wakeup_enable(uint32_t tsf);
int tsf_hal_set_tbtt_rf_ctrl_disable(uint32_t tsf);
int tsf_hal_set_tbtt_rf_ctrl_enable(uint32_t tsf);
int tsf_hal_set_tbtt_soc_wakeup_disable(uint32_t tsf);
int tsf_hal_set_tbtt_soc_wakeup_enable(uint32_t tsf);
void tsf_hal_set_tbtt_rf_ctrl_wait_cycles(uint32_t cycles);
void tsf_hal_set_tsf_time_deviation(uint32_t deviation);
void tsf_hal_set_rx_beacon_abort_tsf_time_deviation_sync_enable(void);
void tsf_hal_set_tsf_time_deviation_sync_enable(void);
void tsf_hal_set_modem_close_rf_delay_cycles(uint32_t cycles);
void pwr_hal_set_beacon_filter_abort_enable(void);
void pwr_hal_set_beacon_filter_abort_length(uint32_t value);
void pwr_hal_set_beacon_filter_broadcast_wakeup_disable(void);
void pwr_hal_set_beacon_filter_broadcast_wakeup_enable(void);
void pwr_hal_set_beacon_filter_enable(void);
void pwr_hal_set_beacon_filter_force_dump_enable(void);
void pwr_hal_set_beacon_filter_force_dump_limit(uint32_t value);
void pwr_hal_set_beacon_filter_force_sync_enable(void);
void pwr_hal_set_beacon_filter_force_sync_limit(uint32_t value);
void pwr_hal_set_beacon_filter_frame_crc_state(uint32_t value);
void pwr_hal_set_beacon_filter_unicast_wakeup_enable(void);
void pwr_hal_set_mac_modem_beacon_miss_intr_disable(void);
void pwr_hal_set_mac_modem_beacon_miss_intr_enable(void);
void pwr_hal_set_mac_modem_beacon_miss_limit_exceeded_wakeup_disable(void);
void pwr_hal_set_mac_modem_beacon_miss_limit_exceeded_wakeup_enable(void);
void pwr_hal_set_mac_modem_beacon_miss_limit(uint32_t value);
void pwr_hal_set_mac_modem_beacon_miss_timeout(uint32_t value);
void pwr_hal_set_mac_modem_state_sleep_limit_exceeded_wakeup_disable(void);
void pwr_hal_set_mac_modem_state_sleep_limit_exceeded_wakeup_enable(void);
void pwr_hal_set_mac_modem_state_sleep_limit(uint32_t value);
void pwr_hal_set_mac_modem_state_wakeup_protect_disable(void);
void pwr_hal_set_mac_modem_state_wakeup_protect_early_time(uint32_t value);
void pwr_hal_set_mac_modem_state_wakeup_protect_enable(void);
void pm_clear_wakeup_signal(void);
void pm_coex_separate_connectionless_window(void);
void pm_coex_schm_process_restart(void);
void pm_beacon_add_loss_counter(void);
void hal_disable_sta_tbtt(void);
void ieee80211_hostapd_beacon_txcb(struct esf_buf *eb);
void pm_coex_tbtt_process(uint64_t tbtt);
void pm_beacon_monitor_tbtt_start(struct pm *pm);
uint32_t pwr_hal_get_mac_modem_beacon_miss_limit_exceeded_status(void);
void pwr_hal_clear_mac_modem_rx_beacon_miss_counter(void);
void pwr_hal_clear_mac_modem_beacon_miss_intr_filter(void);
uint32_t pwr_hal_get_mac_modem_state_sleep_limit_exceeded_status(void);
void pwr_hal_clear_mac_modem_rx_beacon_sleep_counter(void);
void bss_color_check_collision_status(uint64_t elapsed_us);
void hal_enable_sta_tbtt(void);
void hal_set_sta_tbtt(uint32_t start_lo, uint32_t start_hi, uint32_t interval, uint32_t ahead_time,
                      uint32_t wake_ahead_time);
uint32_t pm_handle_tbtt_interval(uint32_t n, const struct ieee80211_tim_ie *tim);
void pm_update_next_tbtt(uint32_t arg, uint64_t *tsf, const struct ieee80211_tim_ie *tim);
uint8_t pm_parse_beacon(uint8_t *frm, uint8_t *efrm, struct ieee80211_tim_ie **tim, uint64_t **timestamp);
void pm_rx_beacon_process(const struct ieee80211_tim_ie *tim, const uint64_t *timestamp, bool arg2);
void dbg_lmac_ps_statis_reset(void);
void hal_set_rx_beacon_time(uint32_t timeout, uint32_t time);
void wDev_BeaconMemory_Init(void);
uint16_t wifi_nvs_get_sta_listen_interval(void);

struct pm g_pm;
static pm_tx_null_cb_t g_pm_tx_null_func;
static pm_offchan_ready_cb_t g_offchan_ready_cb;
static void *g_offchan_ready_ctx;

struct pm_cfg g_pm_cfg = {
    .beacon_filter_enable = true,
    .word4 = 1000000,
    .word8 = 3000,
    .word12 = 3500,
    .light_sleep_wake_ahead_time = 1500,
    .word20 = 25000,
    .word24 = 10000,
    .keep_alive_time = 10000000,
    .sleep_min_active_time = 50000,
    .word36 = 5000,
    .word44 = 480,
    .beacon_abort = 1,
    .broadcast_wakeup = 1,
    .tsf_time_sync_deviation = 5,
    .rf_ctrl_wait_cycle = 20,
    .modem_state_consecutive = 10,
    .word60 = 500000,
    .beacon_monitor_enable = true,
    .beacon_loss_timeout = 25,
    .beacon_loss_threshold = 3,
    .wait_broadcast_data_time = 15000,
    .bss_max_idle_period = 30,
    .word80 = 200,
    .beacon_drop = WIFI_BEACON_DROP_AUTO,
};

static void hal_pm_unblock_txq(void)
{
    WIFI_MAC_TX_BLOCKS_REG &= ~PM_TX_BLOCKS_M;
}

static void pm_incr_coex_active_cnt(void)
{
    if (++g_pm.coex_active_cnt == 0)
        g_pm.coex_active_cnt = 1;
}

static void pm_disable_active_timer(void)
{
    g_osi_funcs_p->_timer_disarm(&g_pm.active_timer);
}

static void pm_illegal_beacon_logger(void)
{
    WIFI_LOGI(9, WIFI_LOG_MODULE_6, PM_LOG_SUBMODULE, "The router/mobile-hotspot does not follow Wi-Fi protocol.");
    WIFI_LOGI(10, WIFI_LOG_MODULE_6, PM_LOG_SUBMODULE,
              "Please report this bug to the manufaturer of the router/mobile-hotspot.");
    WIFI_LOGI(11, WIFI_LOG_MODULE_6, PM_LOG_SUBMODULE, "And use another outer/mobile-hotspot instead.");
}

static void pm_set_state(uint8_t state)
{
    if (g_pm.state != state) {
        wifi_gpio_debug(5 - g_pm.state, 1);
        wifi_gpio_debug(5 - state, 0);
    }

    g_pm.state = state;
}

static void pm_beacon_monitor_tbtt_timeout(void *arg)
{
    pp_timer_process(PM_TIMER_BEACON_MONITOR_TBTT, arg);
}

static void pm_coex_restart_timeout(void *arg)
{
    pp_timer_process(PM_TIMER_COEX_RESTART, NULL);
}

static void pm_keep_alive_timeout(void *arg)
{
    pp_timer_process(PM_TIMER_KEEP_ALIVE, NULL);
}

static void pm_beacon_monitor_timeout(void *arg)
{
    pp_timer_process(PM_TIMER_BEACON_MONITOR, arg);
}

static void pm_connectionless_wake_window_timeout(void *arg)
{
    pp_timer_process(PM_TIMER_CONNECTIONLESS_WAKE_WINDOW, NULL);
}

static void pm_connectionless_wake_interval_timeout(void *arg)
{
    pp_timer_process(PM_TIMER_CONNECTIONLESS_WAKE_INTERVAL, NULL);
}

static void pm_disconnected_sleep_delay_timeout(void *arg)
{
    pp_timer_process(PM_TIMER_DISCONNECTED_SLEEP_DELAY, NULL);
}

static void pm_coex_slice_wifi_timeout(void *arg)
{
    pp_timer_process(PM_TIMER_COEX_SLICE_WIFI, NULL);
}

static void pm_sleep_delay_timeout(void *arg)
{
    pp_timer_process(PM_TIMER_SLEEP_DELAY, NULL);
}

static void pm_active_timeout(void *arg)
{
    pp_timer_process(PM_TIMER_ACTIVE, NULL);
}

static void pm_dream_timeout(void *arg)
{
    pp_timer_process(PM_TIMER_DREAM, NULL);
}

__attribute__((weak)) void wifi_pm_sleep_lock_acquire(void)
{
}

__attribute__((weak)) void wifi_pm_sleep_lock_release(void)
{
}

WIFI_SLP_RX_IRAM_SECTION(2) bool pm_is_waked(void)
{
    return g_pm.state == PM_STATE_WAKED;
}

bool pm_is_dream(void)
{
    return g_pm.state == PM_STATE_DREAM;
}

bool pm_is_sleeping(void)
{
    return g_pm.state == PM_STATE_SLEEP || g_pm.disconnected_state == PM_DISCONNECTED_SLEEP;
}

bool pm_is_twt_sleeping(void)
{
    return g_pm.state == PM_STATE_TWT_SLEEP;
}

void pm_twt_set_state(uint8_t state)
{
    g_pm.state = state;
}

bool pm_is_open(void)
{
    return g_pm.byte14;
}

WIFI_SLP_RX_IRAM_SECTION(3) bool pm_sleep_for(const uint8_t *addr)
{
    if (g_mesh_is_started && !g_mesh_is_root && g_mesh_init_ps_type)
        return memcmp(addr, g_pm.bssid, 6) == 0;

    return g_pm.byte14 && (memcmp(addr, g_pm.bssid, 6) == 0 || memcmp(addr, g_pm.addr441, 6) == 0);
}

bool pm_allow_tx(uint8_t ifidx)
{
    if (g_mesh_is_started && !g_mesh_is_root && g_mesh_init_ps_type)
        return !g_pm.state || (g_mesh_is_root && g_pm.byte2 != ifidx);

    return !g_pm.state || g_pm.byte2 != ifidx;
}

bool pm_allow_to_enable_bcn_filter(void)
{
    int ret = 0;

    if (g_pm_cfg.beacon_filter_enable && g_pm.on_channel && !g_pm.update_at_next_beacon && !g_pm.sending_probe) {
        if (g_pm.modem_state_force && g_pm.modem_state == PM_MODEM_STATE_MODEM)
            ret = 1;
        else
            ret = WIFI_PWR_NOW_REG - g_pm.beacon_filter_time <= g_pm_cfg.word4;
    }

    return ret;
}

WIFI_SLP_IRAM_SECTION(4) int pm_get_connectionless_status(void)
{
    uint16_t **window = g_pm.connectionless_wake_window;

    if (!window || !*window)
        return 0;

    if (!g_pm.connectionless_wake_interval)
        return -2;

    if (g_pm.connectionless_wake_interval - **window > 5)
        return **window;

    return -1;
}

__attribute__((weak)) IRAM_SECTION(7) void pm_parse_beacon_trace(void)
{
}

void pm_mac_sleep_init(void)
{
    wdev_mac_sleep_init();
}

void pm_mac_sleep_deinit(void)
{
    wdev_mac_sleep_deinit();
}

void pm_enable_keep_alive_timer(void)
{
    uint32_t time;

    if (g_pm_cfg.bss_max_idle_enable) {
        time = (g_pm_cfg.bss_max_idle_period << 10) * 1000 - g_pm_cfg.word60;
    } else {
        time = g_pm_cfg.keep_alive_time;
        if (!time)
            return;
        if (g_mesh_is_started && !g_mesh_is_root)
            time = 3000000;
    }

    if (pm_is_twt_start() && g_pm_cfg.twt_enable_keep_alive && g_pm_cfg.keep_alive_time < time)
        time = g_pm_cfg.keep_alive_time;

    g_osi_funcs_p->_timer_disarm(&g_pm.keep_alive_timer);
    g_osi_funcs_p->_timer_arm_us(&g_pm.keep_alive_timer, time, false);
}

void pm_disable_keep_alive_timer(void)
{
    g_osi_funcs_p->_timer_disarm(&g_pm.keep_alive_timer);
}

bool pm_is_sending_keep_alive(void)
{
    return g_pm.sending_keep_alive;
}

void pm_set_bss_max_idle(uint32_t period)
{
    if (period) {
        g_pm_cfg.bss_max_idle_enable = true;
        g_pm_cfg.bss_max_idle_period = period;
        if (period < 4)
            g_pm_cfg.word60 = 500000;
        else
            g_pm_cfg.word60 = 2000000;
    } else {
        g_pm_cfg.bss_max_idle_enable = false;
    }
}

void pm_noise_check_disable(void)
{
    g_pm.noise_check_enable = false;
}

void pm_noise_check_enable(void)
{
    g_pm.noise_check_enable = true;
}

WIFI_RX_IRAM_SECTION(17) void pm_enable_active_timer(void)
{
    g_osi_funcs_p->_timer_disarm(&g_pm.active_timer);

    if (!g_pm.sleep_type)
        return;
    if (g_mesh_is_started && !g_mesh_is_root && g_mesh_init_ps_type)
        return;

    g_osi_funcs_p->_timer_arm_us(&g_pm.active_timer, g_pm.active_time, false);
}

WIFI_SLP_IRAM_SECTION(18) void pm_disable_dream_timer(void)
{
    g_osi_funcs_p->_timer_disarm(&g_pm.dream_timer);
}

WIFI_SLP_IRAM_SECTION(19) void pm_enable_dream_timer(void)
{
    g_osi_funcs_p->_timer_disarm(&g_pm.dream_timer);
    g_osi_funcs_p->_timer_arm_us(&g_pm.dream_timer, g_pm.dream_time, false);
}

WIFI_SLP_RX_IRAM_SECTION(20) void pm_disable_sleep_delay_timer(void)
{
    g_pm.sleep_delay_timer_armed = false;
    g_osi_funcs_p->_timer_disarm(&g_pm.sleep_delay_timer);
}

void pm_enable_sleep_delay_timer(void)
{
    if (pm_is_twt_start())
        return;

    g_osi_funcs_p->_timer_disarm(&g_pm.sleep_delay_timer);
    g_osi_funcs_p->_timer_arm_us(&g_pm.sleep_delay_timer, g_pm.sleep_delay_time, false);
    g_pm.sleep_delay_timer_armed = true;
}

void pm_disable_disconnected_sleep_delay_timer(void)
{
    g_pm.sleep_delay_timer_armed = false;
    g_osi_funcs_p->_timer_disarm(&g_pm.disconnected_sleep_delay_timer);
}

void pm_enable_disconnected_sleep_delay_timer(void)
{
    if (g_pm.disconnected_state != PM_DISCONNECTED_WAKE || g_mesh_is_started)
        return;

    g_osi_funcs_p->_timer_disarm(&g_pm.disconnected_sleep_delay_timer);
    g_osi_funcs_p->_timer_arm_us(&g_pm.disconnected_sleep_delay_timer, 1000, false);
    g_pm.sleep_delay_timer_armed = true;
}

int pm_noise_check(void)
{
    int interval;
    int ret = -2;

    if (g_pm.noise_check_enable) {
        if (g_pm.sleep_type == WIFI_PS_NONE)
            interval = g_pm.beacon_interval;
        else if (g_pm.sleep_type == WIFI_PS_MIN_MODEM)
            interval = g_pm.dtim_period * g_pm.beacon_interval;
        else if (g_pm.sleep_type == WIFI_PS_MAX_MODEM)
            interval = g_pm.listen_interval * g_pm.beacon_interval;
        else
            interval = g_pm.beacon_interval;

        ret = g_pm.noise_check_count % ((interval + 0x40000) / interval);
        if (!ret) {
            noise_check_loop(1, 1);
            wDevCtrl.noise_floor = (read_hw_noisefloor() + 2) >> 2;
        } else {
            ret = 0;
        }
    }

    return ret;
}

void pm_pend_noise_check(void)
{
}

void pm_noise_check_process(void)
{
}

int pm_register_pm_tx_null_cb(pm_tx_null_cb_t cb)
{
    g_pm_tx_null_func = cb;

    return 1;
}

void pm_send_nullfunc(bool sleep)
{
    bool sending_sleep_null = g_pm.sending_sleep_null;
    bool sending_wake_null = g_pm.sending_wake_null;
    bool mcs = false;

    if (sleep) {
        g_pm.sending_sleep_null = true;
        g_pm.sending_wake_null = false;
    } else {
        g_pm.sending_wake_null = true;
        g_pm.sending_sleep_null = false;
    }

    if (!pm_is_twt_send_null()) {
        g_pm.sending_wake_null = false;
        g_pm.sending_sleep_null = false;
        return;
    }

    wifi_gpio_debug(6, sleep + 2);

    if (g_pm.byte14 && g_pm.byte449 && !g_pm.byte692) {
        struct trc *trc = ic_get_trc(0);
        struct esf_tx_info txinfo = { .flags = 8 };

        rcGetSched(trc, &txinfo);
        mcs = txinfo.rate >= WIFI_PHY_RATE_MCS0_LGI && txinfo.rate <= WIFI_PHY_RATE_MCS9_SGI;
    }

    if (!g_pm_tx_null_func(sleep, mcs, 0)) {
        g_pm.sending_sleep_null = sending_sleep_null;
        g_pm.sending_wake_null = sending_wake_null;
    }
}

void pm_mac_wakeup(void)
{
    wdev_mac_wakeup();
}

void pm_mac_sleep(void)
{
    wdev_mac_sleep();
}

WIFI_SLP_RX_IRAM_SECTION(22) void pm_get_tbtt_count(uint32_t *count, uint32_t *period)
{
    uint64_t tbttstart = hal_tsf_get_tbttstart();
    uint32_t interval = 0;
    uint64_t tsf, next;
    uint32_t beacon_interval;
    uint32_t n, p;

    tsf_hal_get_tbtt_interval(0, &interval);
    hal_get_sta_tsf((uint32_t *)&tsf, (uint32_t *)&tsf + 1);

    beacon_interval = g_pm.beacon_interval;
    tsf += g_pm.word44;
    next = g_pm.beacon_offset + tsf - tsf % beacon_interval;
    n = (next - tbttstart) / beacon_interval;

    p = 1;
    if (interval >= beacon_interval)
        p = interval / beacon_interval;

    *count = n % p;
    *period = p;
}

WIFI_SLP_RX_IRAM_SECTION(23) void pm_save_tbtt_info(struct pm *pm)
{
    uint32_t count, period;

    pm_get_tbtt_count(&count, &period);
    pm->tbtt_count = count;
    pm->tbtt_period = period;
}

WIFI_SLP_RX_IRAM_SECTION(24) bool pm_beacon_miss_exceeded_wakeup_disabled(void)
{
    int ret;

    if (g_pm_cfg.beacon_drop == WIFI_BEACON_DROP_FORCED)
        ret = 1;
    else if (g_pm_cfg.beacon_drop == WIFI_BEACON_DROP_AUTO)
        ret = g_pm.byte1128;
    else
        ret = 0;

    return ret;
}

WIFI_SLP_RX_IRAM_SECTION(25) bool pm_beacon_monitor_tbtt_allowed(struct pm *pm)
{
    bool allowed = true;
    bool twt;
    int ret;

    if (pm_beacon_miss_exceeded_wakeup_disabled())
        allowed = pm->tbtt_count < pm->beacon_miss_limit - 1;

    twt = pm_is_twt_start();

    if (!g_pm_cfg.beacon_monitor_enable || pm->tbtt_quick_wake || !pm->byte14 || pm->tbtt_count == pm->tbtt_period - 1 ||
        (ptr_beacon_offset_funcs->is_sampling && ptr_beacon_offset_funcs->is_sampling()) || !allowed)
        ret = 0;
    else
        ret = !twt;

    return ret;
}

static WIFI_SLP_RX_IRAM_SECTION(53) bool pm_mac_modem_tsf_tbtt_auto_period_enable_update(struct pm *pm)
{
    bool enable = pm->tbtt_auto_period_enable;
    uint32_t n;
    uint16_t period;

    if (pm->sleep_type == 1)
        n = pm->dtim_period;
    else if (pm->sleep_type == 2)
        n = pm->listen_interval;
    else
        n = 1;

    if (n == 1) {
        pm->tbtt_auto_period_enable = false;
        period = 20;
    } else if (n == 2) {
        pm->tbtt_auto_period_enable = false;
        period = 10;
    } else {
        int max;

        pm->tbtt_auto_period_enable = true;
        max = sta_get_beacon_timeout() * 500000 / (n * pm->beacon_interval) - 1;
        if (g_pm_cfg.modem_state_consecutive < max)
            max = g_pm_cfg.modem_state_consecutive;
        period = max;
    }

    pm->sleep_limit = period;
    if (!pm_beacon_monitor_tbtt_allowed(pm))
        pm->tbtt_auto_period_enable = false;

    return enable ^ pm->tbtt_auto_period_enable;
}

WIFI_SLP_RX_IRAM_SECTION(26) void pm_beacon_monitor_tbtt_start(struct pm *pm)
{
    static int64_t beacon_monitor_tbtt_time;
    struct pm_beacon_monitor *monitor = &pm->beacon_monitor;
    uint32_t early;
    uint32_t interval;
    uint64_t now;
    uint64_t tbtt;
    uint64_t delay;

    early = 0;
    if (!ptr_beacon_offset_funcs->is_enabled || !ptr_beacon_offset_funcs->is_enabled())
        early = (monitor->delta_intr_early << 5) * monitor->loss_count;
    early += pm->word44;

    now = tsf_hal_get_time(0);
    tbtt = now + pm->word44;
    interval = pm->beacon_interval;
    if (monitor->loss_count == monitor->loss_threshold - 1)
        beacon_monitor_tbtt_time = tbtt - tbtt % interval;
    else if (monitor->loss_count > 0)
        beacon_monitor_tbtt_time += interval;
    else
        beacon_monitor_tbtt_time = tbtt + g_pm.beacon_offset - tbtt % interval;

    delay = beacon_monitor_tbtt_time + interval - early - now;
    g_osi_funcs_p->_timer_arm_us(monitor->tbtt_timer, delay, false);
}

WIFI_SLP_RX_IRAM_SECTION(27) void pm_beacon_monitor_tbtt_stop(struct pm *pm)
{
    g_osi_funcs_p->_timer_disarm(pm->beacon_monitor.tbtt_timer);
}

WIFI_SLP_RX_IRAM_SECTION(28) bool pm_enable_beacon_monitor_timer(struct pm *pm)
{
    uint8_t count = pm->tbtt_count;
    uint8_t period = pm->tbtt_period;
    bool ret;

    if (pm_mac_modem_tsf_tbtt_auto_period_enable_update(pm)) {
        if (pm->tbtt_auto_period_enable) {
            pwr_hal_set_mac_modem_tbtt_auto_period_enable();
            pwr_hal_set_mac_modem_tbtt_auto_period_interval(pm->tbtt_auto_period_interval);
        } else {
            pwr_hal_set_mac_modem_tbtt_auto_period_disable();
        }
    }

    ret = pm->tbtt_auto_period_enable;
    if (ret)
        ret = count < pm->beacon_miss_limit;
    if (period - 1 == count)
        ret = true;

    return ret;
}

WIFI_SLP_RX_IRAM_SECTION(29) void pm_disable_beacon_monitor_timer(void)
{
}

void pm_beacon_monitor_init(void)
{
    static ETSTimer beacon_monitor_data;

    g_pm.beacon_monitor.enable = g_pm_cfg.beacon_monitor_enable;
    if (g_pm_cfg.beacon_monitor_enable) {
        g_pm.beacon_monitor.loss_timeout = g_pm_cfg.beacon_loss_timeout;
        g_pm.beacon_monitor.byte25 = 0;
        g_pm.beacon_monitor.loss_threshold = g_pm_cfg.beacon_loss_threshold;
        g_pm.beacon_monitor.delta_intr_early = g_pm_cfg.beacon_delta_intr_early;
        g_pm.beacon_monitor.delta_loss_timeout = g_pm_cfg.beacon_delta_loss_timeout;
    }

    g_pm.beacon_monitor.tbtt_timer = &beacon_monitor_data;
    g_osi_funcs_p->_timer_setfn(&beacon_monitor_data, pm_beacon_monitor_tbtt_timeout, &g_pm);
}

WIFI_SLP_RX_IRAM_SECTION(30) void pm_dream(void)
{
    if (g_pm.state == PM_STATE_SLEEP) {
        uint64_t elapsed;

        wifi_rf_phy_enable(0);
        if (g_mesh_is_started && !g_mesh_is_root && g_mesh_init_ps_type) {
            wifi_mode_t mode = WIFI_MODE_NULL;

            if (!esp_wifi_get_mode(&mode) && mode == WIFI_MODE_APSTA)
                wifi_rf_phy_enable(1);
        }
        g_pm.time136 = g_osi_funcs_p->_esp_timer_get_time();
        g_pm_cnt.wake++;
        elapsed = g_pm.time136 - g_pm.sleep_start_time;
        g_pm_cnt.sleept += elapsed;
        g_pm_cnt.totalt += elapsed;
        g_pm.time152 += elapsed;
    }

    if (g_pm.coex_pwr && g_osi_funcs_p->_coex_status_get()) {
        uint64_t now = g_osi_funcs_p->_esp_timer_get_time();

        if (now < g_pm.wifi_slice_sleep_time) {
            g_osi_funcs_p->_timer_disarm(&g_pm.wifi_slice_timer);
            g_osi_funcs_p->_timer_arm_us(&g_pm.wifi_slice_timer, g_pm.wifi_slice_sleep_time - now, false);
        } else {
            g_pm.in_wifi_slice = false;
        }
    }

    pm_set_state(PM_STATE_DREAM);
}

void pm_disconnected_wake(void)
{
    if (g_pm.disconnected_state != PM_DISCONNECTED_SLEEP || g_mesh_is_started)
        return;

    wifi_rf_phy_enable(0);
    g_pm.disconnected_state = PM_DISCONNECTED_WAKE;
    pm_set_state(PM_STATE_WAKED);
    wifi_gpio_debug(3, 1);
    wifi_gpio_debug(4, 1);
    wifi_gpio_debug(5, 0);
}

WIFI_SLP_RX_IRAM_SECTION(31) void pm_sleep(void)
{
    bool ready;
    uint64_t elapsed;

    if (g_mesh_is_started && !g_mesh_is_root && g_mesh_init_ps_type)
        ready = g_pm.byte17 && !g_pm.byte20 && !g_pm.sending_wake_null && !g_pm.sending_sleep_null &&
                g_pm.on_channel && !g_pm.wake_cnt &&
                (!ppCheckTxQIdle(1) || (g_osi_funcs_p->_coex_status_get() && !g_pm.in_wifi_slice));
    else if (pm_is_twt_start())
        ready = g_pm.byte17 && !g_pm.byte19 && !g_pm.byte20 && !g_pm.sending_wake_null &&
                !g_pm.sending_sleep_null && g_pm.on_channel && !g_pm.sending_probe && !g_pm.wake_cnt &&
                (!ppCheckTxQIdle(1) || (g_osi_funcs_p->_coex_status_get() && !g_pm.in_wifi_slice));
    else
        ready = g_pm.byte17 && !g_pm.byte19 && !g_pm.byte20 && !g_pm.sending_wake_null &&
                !g_pm.sending_sleep_null && g_pm.on_channel && !g_pm.sending_probe && !g_pm.wake_cnt &&
                (!ppCheckTxIdle(1) ||
                 (g_osi_funcs_p->_coex_status_get() &&
                  (!g_pm.in_wifi_slice ||
                   (g_pm.byte1131 && g_osi_funcs_p->_esp_timer_get_time() >= g_pm.time1152))));

    if (!ready)
        return;

    g_pm.sleep_start_time = g_osi_funcs_p->_esp_timer_get_time();
    g_osi_funcs_p->_coex_wifi_release(1);
    g_osi_funcs_p->_coex_wifi_release(2);
    g_osi_funcs_p->_coex_wifi_release(38);
    g_osi_funcs_p->_coex_wifi_release(0);
    hal_clear_rx_beacon_pti();
    if (g_pm.coex_pwr && g_osi_funcs_p->_coex_status_get())
        g_osi_funcs_p->_timer_disarm(&g_pm.wifi_slice_timer);

    wifi_rf_phy_disable(0);
    pwr_hal_clear_mac_modem_beacon_miss_intr_filter();
    if (g_mesh_is_started && !g_mesh_is_root && g_mesh_init_ps_type) {
        wifi_mode_t mode = WIFI_MODE_NULL;

        if (!esp_wifi_get_mode(&mode) && mode == WIFI_MODE_APSTA)
            wifi_rf_phy_disable(1);
    }

    g_pm_cnt.sleep++;
    elapsed = g_pm.sleep_start_time - g_pm.time136;
    g_pm_cnt.waket += elapsed;
    g_pm_cnt.totalt += elapsed;
    pm_set_state(PM_STATE_SLEEP);
}

void pm_disconnected_sleep(void)
{
    if ((!ppCheckTxIdle(1) || (g_osi_funcs_p->_coex_status_get() && !g_pm.in_wifi_slice)) &&
        !g_pm.wake_cnt && !g_mesh_is_started) {
        g_osi_funcs_p->_coex_wifi_release(1);
        g_osi_funcs_p->_coex_wifi_release(38);
        wifi_rf_phy_disable(0);
        g_pm.disconnected_state = PM_DISCONNECTED_SLEEP;
        wifi_gpio_debug(3, 0);
        wifi_gpio_debug(4, 1);
        wifi_gpio_debug(5, 1);
    }
}

bool is_off_channel(void)
{
    return !g_pm.on_channel;
}

void pm_enable_send_wake_null_on_channel(void)
{
    g_pm.send_wake_null_on_channel = true;
}

bool pm_offchan_is_waiting(void)
{
    return g_offchan_ready_cb != NULL;
}

bool pm_is_force_return_home_chan(void)
{
    return g_pm.force_return_home_chan;
}

void pm_offchan_execute_ready_cb(int status)
{
    pm_offchan_ready_cb_t cb;
    void *ctx;

    if (!g_offchan_ready_cb)
        return;

    WIFI_LOGD(33, WIFI_LOG_MODULE_6, PM_LOG_SUBMODULE, "Executing offchan operation %p", g_offchan_ready_cb);

    cb = g_offchan_ready_cb;
    g_offchan_ready_cb = NULL;
    ctx = g_offchan_ready_ctx;
    g_offchan_ready_ctx = NULL;
    cb(ctx, status);
}

void pm_wake_up(void)
{
    if (g_pm.byte14) {
        pm_disable_sleep_delay_timer();
        if (g_pm.state == PM_STATE_SLEEP)
            pm_dream();
    } else {
        pm_disable_disconnected_sleep_delay_timer();
        pm_disconnected_wake();
    }

    g_pm.wake_cnt++;
}

void pm_send_probe_start(void)
{
    if (g_pm.disconnected_state <= 1 && !g_pm.byte14)
        return;
    if (g_pm.sending_probe)
        return;

    pm_disable_active_timer();
    pm_wake_up();
    if (g_pm_cfg.beacon_filter_enable)
        hal_disable_sta_beacon_filter();
    g_pm.sending_probe = true;
}

void pm_off_channel(void)
{
    uint8_t state;

    if ((g_pm.disconnected_state <= 1 && !g_pm.byte14) || !g_pm.on_channel) {
        g_pm.on_channel = false;
        return;
    }

    pm_disable_active_timer();
    if (!g_pm.byte14) {
        pm_wake_up();
        g_pm.on_channel = false;
        return;
    }

    state = g_pm.state;
    g_pm.byte1130 = 1;
    if (state == PM_STATE_WAKED) {
        if (g_osi_funcs_p->_coex_status_get())
            g_pm.byte27 = 1;
        g_pm.send_wake_null_on_channel = true;
        pm_dream();
        WIFI_MAC_TX_BLOCKS_REG |= PM_TX_BLOCKS_M;
        if (!g_pm.sending_sleep_null) {
            g_pm.byte692 = 1;
            pm_send_nullfunc(true);
        }
    } else if (state == PM_STATE_DREAM) {
        if (g_pm.sending_wake_null) {
            if (g_osi_funcs_p->_coex_status_get())
                g_pm.byte27 = 1;
            g_pm.send_wake_null_on_channel = true;
            if (!g_pm.sending_sleep_null)
                pm_send_nullfunc(true);
        }
    } else {
        pm_dream();
    }

    if (g_pm_cfg.beacon_filter_enable)
        hal_disable_sta_beacon_filter();
    pm_coex_update_rx_beacon_pti(false);
    pm_wake_up();
    g_pm.on_channel = false;
    g_pm.byte1130 = 0;
}

void pm_wake_done(void)
{
    if (g_pm.wake_cnt)
        g_pm.wake_cnt--;

    if (g_pm.byte14) {
        if (!g_pm.wake_cnt && (g_pm.state == PM_STATE_DREAM || g_pm.state == PM_STATE_TWT_SLEEP) &&
            !g_pm.sleep_delay_timer_armed)
            pm_sleep();
    } else {
        if (!g_pm.wake_cnt && g_pm.disconnected_state == PM_DISCONNECTED_WAKE && !g_pm.sleep_delay_timer_armed)
            pm_disconnected_sleep();
    }
}

WIFI_SLP_RX_IRAM_SECTION(34) bool pm_check_state(void)
{
    bool ret = false;

    if (g_pm.sleep_type || g_osi_funcs_p->_coex_status_get() || !g_pm.on_channel)
        ret = g_pm.byte14;

    if (!ret && g_pm.state) {
        pm_dream();
        pm_set_state(PM_STATE_WAKED);
    }

    return ret;
}

void pm_go_to_sleep(void)
{
    if (!pm_check_state() || g_pm.state == PM_STATE_SLEEP)
        return;

    pm_set_state(PM_STATE_DREAM);

    if (g_mesh_is_started && !g_mesh_is_root && g_mesh_init_ps_type) {
        esp_mesh_quick_funcs.fn136(1, &g_pm.sending_sleep_null, &g_pm.sending_wake_null);
        return;
    }

    if (!g_pm.sending_sleep_null)
        pm_send_nullfunc(true);
}

WIFI_SLP_IRAM_SECTION(35) bool pm_local_tsf_process(uint64_t *tsf)
{
    bool ret;

    hal_get_sta_tsf((uint32_t *)tsf, (uint32_t *)tsf + 1);
    ret = *tsf <= g_pm.time104;
    if (ret)
        g_pm.update_at_next_beacon = true;
    g_pm.time104 = *tsf;

    return ret;
}

void pm_update_tsf_tick_interval(void)
{
    if (g_pm.slowclk_cal != g_osi_funcs_p->_slowclk_cal_get()) {
        g_pm.slowclk_cal = g_osi_funcs_p->_slowclk_cal_get();
        hal_timer_update_by_rtc(true, g_pm.slowclk_cal);
    }
}

bool pm_mesh_set_next_tbtt(void)
{
    uint32_t arg;

    if (!g_mesh_is_started)
        return false;
    if (g_mesh_is_root || !g_mesh_init_ps_type)
        return false;

    arg = 0;
    esp_mesh_quick_funcs.fn120(g_pm.beacon_interval, g_pm.dtim_period, &arg);

    return true;
}

void pm_update_at_next_beacon(void)
{
    g_pm.update_at_next_beacon = true;
    if (g_pm_cfg.beacon_filter_enable)
        hal_disable_sta_beacon_filter();
}

void pm_set_next_tbtt(void)
{
    int period;

    if (!g_osi_funcs_p->_coex_status_get() || !g_pm.on_channel)
        return;
    if (g_pm.coex_period == pm_coex_schm_overall_period_get())
        return;

    period = pm_coex_schm_overall_period_get();
    g_pm.coex_period = period;
    hal_set_sta_tbtt_interval(period * g_pm.beacon_interval);
    pm_update_at_next_beacon();
}

WIFI_SLP_IRAM_SECTION(36) uint32_t pm_handle_tbtt_interval(uint32_t n, const struct ieee80211_tim_ie *tim)
{
    uint8_t dtim_period;

    if (tim) {
        dtim_period = g_pm.dtim_period;
        PM_ASSERT(37, (!tim->period && dtim_period == 1) ||
                          tim->period == dtim_period, 2103);
        if (n % dtim_period && dtim_period % n)
            goto skip;
        if (!(tim->count % n))
            goto skip;
    }

    pm_update_at_next_beacon();
    if (tim)
        return tim->count % n * g_pm.beacon_interval;

    return g_pm.beacon_interval;

skip:
    return n * g_pm.beacon_interval;
}

WIFI_SLP_IRAM_SECTION(38) void pm_update_next_tbtt(uint32_t arg, uint64_t *tsf, const struct ieee80211_tim_ie *tim)
{
    uint64_t now;
    uint64_t start;
    uint64_t tsf_value;
    uint32_t beacon_offset;
    uint32_t offset;
    uint32_t interval;

    if (!g_pm.update_at_next_beacon)
        return;

    g_pm.update_at_next_beacon = false;
    if (!g_osi_funcs_p->_coex_status_get())
        g_pm.word44 = g_pm_cfg.word8;
    else
        g_pm.word44 = g_pm_cfg.word12;
    g_pm.word48 = g_pm_cfg.light_sleep_wake_ahead_time;
    offset = *tsf % g_pm.beacon_interval;

    if (g_pm_cfg.beacon_monitor_enable && !g_pm.tbtt_quick_wake && g_pm.byte14 && ptr_beacon_offset_funcs->sample)
        ptr_beacon_offset_funcs->sample(offset);

    tsf_value = *tsf;
    beacon_offset = g_pm.beacon_offset;
    if (ptr_beacon_offset_funcs->is_sampling && ptr_beacon_offset_funcs->is_sampling())
        g_pm.update_at_next_beacon = true;

    if (g_osi_funcs_p->_coex_status_get()) {
        if (g_pm.on_channel) {
            interval = pm_handle_tbtt_interval(pm_coex_schm_overall_period_get(), tim);
        } else {
            interval = g_pm.beacon_interval;
            pm_update_at_next_beacon();
        }
    } else if (g_pm.sleep_type == WIFI_PS_MIN_MODEM) {
        interval = pm_handle_tbtt_interval(g_pm.dtim_period, tim);
    } else if (g_pm.sleep_type == WIFI_PS_MAX_MODEM) {
        interval = pm_handle_tbtt_interval(g_pm.listen_interval, tim);
    } else {
        interval = g_pm.beacon_interval;
    }

    if (pm_is_twt_start())
        return;

    start = beacon_offset + tsf_value - offset;

    hal_disable_sta_tbtt();
    hal_enable_sta_tbtt();
    hal_get_sta_tsf((uint32_t *)&now, (uint32_t *)&now + 1);
    now += g_pm.word44;
    g_pm.time280 = g_pm.beacon_offset + now - now % g_pm.beacon_interval;
    hal_set_sta_tbtt(start, start >> 32, interval, g_pm.word44, g_pm.word48 + g_pm.word44);
    hal_tsf_clear_soc_wakeup_request();
    WIFI_PWR_REG_010 |= WIFI_PWR_REG_010_BIT0_M;
}

void pm_set_beacon_filter(bool check)
{
    if (check) {
        if (g_pm.modem_state_force && g_pm.modem_state == PM_MODEM_STATE_MODEM)
            return;
        if (WIFI_PWR_NOW_REG - g_pm.beacon_filter_time <= g_pm_cfg.word4)
            return;
        hal_disable_sta_beacon_filter();
        return;
    }

    g_pm.beacon_filter_time = WIFI_PWR_NOW_REG;
    if (g_pm.update_at_next_beacon) {
        hal_disable_sta_beacon_filter();
        return;
    }

    if (g_pm.on_channel && !g_pm.sending_probe) {
        hal_set_sta_beacon_filter(g_pm.aid);
        hal_enable_sta_beacon_filter();
    }
}

void pm_beacon_timestamp_statistic(const uint64_t *timestamp)
{
    uint32_t bcndly;

    if (!timestamp)
        return;

    bcndly = g_pm_cnt.bcndly;
    g_pm_cnt.bcndly = ((uint32_t)(*timestamp % g_pm.beacon_interval) - bcndly) / g_pm_cnt.beacon + bcndly;
}

void pm_beacon_misc_process(const uint64_t *timestamp)
{
    pm_beacon_timestamp_statistic(timestamp);
}

bool pm_is_in_wifi_slice_threshold(uint64_t now, uint32_t threshold)
{
    int ret;

    pm_coex_recalculate_wifi_time_slice(now, false);
    if (!g_osi_funcs_p->_coex_status_get()) {
        ret = 1;
    } else if (now >= g_pm.wifi_slice_sleep_time || g_pm.wifi_slice_sleep_time - now < threshold) {
        ret = 0;
    } else if (!g_pm.byte1131) {
        ret = 1;
    } else if ((uint32_t)now >= g_pm.time1152) {
        ret = 0;
    } else {
        ret = g_pm.time1152 - (uint32_t)now >= threshold;
    }

    return ret;
}

void pm_coex_schm_process_restart(void)
{
    g_osi_funcs_p->_coex_schm_process_restart();
}

void pm_active_timeout_process(void *data)
{
    g_pm_cnt.actto++;

    if (!g_pm.byte14 || !g_pm.on_channel || g_pm.sending_probe || g_pm.state != PM_STATE_WAKED)
        return;

    if (g_pm.byte20 || ppCheckTxIdle(1))
        pm_enable_active_timer();
    else
        pm_go_to_sleep();
}

void pm_dream_timeout_process(void)
{
    g_pm.byte20 = false;
    pm_enable_sleep_delay_timer();
}

void pm_sleep_delay_timeout_process(void)
{
    g_pm.sleep_delay_timer_armed = false;
    if (g_pm.state == PM_STATE_DREAM)
        pm_sleep();
}

void pm_disconnected_sleep_delay_timeout_process(void)
{
    g_pm.sleep_delay_timer_armed = false;
    if (g_pm.disconnected_state == PM_DISCONNECTED_WAKE)
        pm_disconnected_sleep();
}

void pm_coex_restart_timeout_process(void)
{
    if (g_osi_funcs_p->_coex_status_get() && !g_pm.word404)
        pm_coex_schm_process_restart();
}

WIFI_SLP_RX_IRAM_SECTION(45) void pm_mac_modem_clear_rf_power_state(void)
{
    tsf_hal_clear_mac_modem_rf_power_state();
}

__attribute__((weak)) WIFI_SLP_RX_IRAM_SECTION(46) uint32_t pm_mac_modem_rf_already_enabled(void)
{
    return tsf_hal_get_mac_modem_rf_power_state();
}

WIFI_SLP_RX_IRAM_SECTION(49) void pm_mac_enable_tsf_tbtt_soc_wakeup(struct pm *pm)
{
    tsf_hal_set_tbtt_intr_enable(pm->tsf);
    tsf_hal_set_tbtt_soc_wakeup_enable(pm->tsf);
    pwr_hal_set_mac_modem_beacon_miss_timeout(pm->beacon_miss_timeout);
    pwr_hal_set_mac_modem_beacon_miss_intr_enable();
    pwr_hal_set_mac_modem_beacon_miss_limit(pm->beacon_miss_limit);
    pwr_hal_set_mac_modem_beacon_miss_limit_exceeded_wakeup_enable();

    if (pm->beacon_filter_allowed) {
        pwr_hal_set_beacon_filter_frame_crc_state(pm->frame_crc_state);
        pwr_hal_set_beacon_filter_unicast_wakeup_enable();
        if (pm->broadcast_wakeup)
            pwr_hal_set_beacon_filter_broadcast_wakeup_enable();
        else
            pwr_hal_set_beacon_filter_broadcast_wakeup_disable();

        if (pm->beacon_abort) {
            pwr_hal_set_beacon_filter_abort_length(pm->abort_length);
            pwr_hal_set_beacon_filter_abort_enable();
            pwr_hal_set_beacon_filter_force_sync_limit(pm->force_sync_limit);
            pwr_hal_set_beacon_filter_force_sync_enable();
            tsf_hal_set_tsf_time_deviation(pm->tsf_time_deviation);
            tsf_hal_set_rx_beacon_abort_tsf_time_deviation_sync_enable();
            tsf_hal_set_tsf_time_deviation_sync_enable();
        }
    }

    if (pm->tbtt_auto_period_enable) {
        pwr_hal_set_mac_modem_tbtt_auto_period_enable();
        pwr_hal_set_mac_modem_tbtt_auto_period_interval(pm->tbtt_auto_period_interval);
    } else {
        pwr_hal_set_mac_modem_tbtt_auto_period_disable();
    }
}

WIFI_SLP_RX_IRAM_SECTION(50) void pm_mac_disable_tsf_tbtt_soc_wakeup(struct pm *pm)
{
    tsf_hal_set_tbtt_soc_wakeup_disable(pm->tsf);
    tsf_hal_set_tbtt_intr_disable(pm->tsf);
    pwr_hal_set_mac_modem_tbtt_auto_period_disable();
    pwr_hal_set_mac_modem_beacon_miss_intr_disable();
    pwr_hal_set_mac_modem_beacon_miss_limit_exceeded_wakeup_disable();
}

WIFI_SLP_RX_IRAM_SECTION(51) void pm_mac_enable_tsf_tbtt_modem_wakeup(struct pm *pm)
{
    tsf_hal_set_tbtt_intr_enable(pm->tsf);
    tsf_hal_set_tbtt_modem_wakeup_enable(pm->tsf);
    tsf_hal_set_tbtt_rf_ctrl_enable(pm->tsf);
    tsf_hal_set_tbtt_rf_ctrl_wait_cycles(pm->rf_ctrl_wait_cycles);
    pwr_hal_set_mac_modem_beacon_miss_timeout(pm->beacon_miss_timeout);
    pwr_hal_set_mac_modem_beacon_miss_intr_enable();
    pwr_hal_set_mac_modem_beacon_miss_limit(pm->beacon_miss_limit);
    pwr_hal_set_mac_modem_beacon_miss_limit_exceeded_wakeup_enable();
    pwr_hal_set_mac_modem_state_sleep_limit(pm->sleep_limit);
    pwr_hal_set_mac_modem_state_sleep_limit_exceeded_wakeup_enable();

    if (pm->beacon_filter_allowed) {
        pwr_hal_set_beacon_filter_enable();
        pwr_hal_set_beacon_filter_frame_crc_state(pm->frame_crc_state);
        pwr_hal_set_beacon_filter_unicast_wakeup_enable();
        if (pm->broadcast_wakeup)
            pwr_hal_set_beacon_filter_broadcast_wakeup_enable();
        else
            pwr_hal_set_beacon_filter_broadcast_wakeup_disable();

        if (pm->beacon_abort) {
            pwr_hal_set_beacon_filter_abort_length(pm->abort_length);
            pwr_hal_set_beacon_filter_abort_enable();
            pwr_hal_set_beacon_filter_force_sync_limit(pm->force_sync_limit);
            pwr_hal_set_beacon_filter_force_sync_enable();
            tsf_hal_set_tsf_time_deviation(pm->tsf_time_deviation);
            tsf_hal_set_rx_beacon_abort_tsf_time_deviation_sync_enable();
            tsf_hal_set_tsf_time_deviation_sync_enable();
        }

        if (pm->force_dump) {
            pwr_hal_set_beacon_filter_force_dump_limit(pm->force_dump_limit);
            pwr_hal_set_beacon_filter_force_dump_enable();
        }
    }

    pwr_hal_set_mac_modem_state_wakeup_protect_enable();
    pwr_hal_set_mac_modem_state_wakeup_protect_early_time(pm->wakeup_protect_early_time);

    if (pm->tbtt_auto_period_enable) {
        pwr_hal_set_mac_modem_tbtt_auto_period_enable();
        pwr_hal_set_mac_modem_tbtt_auto_period_interval(pm->tbtt_auto_period_interval);
    } else {
        pwr_hal_set_mac_modem_tbtt_auto_period_disable();
    }

    tsf_hal_set_modem_close_rf_delay_cycles(24);
}

WIFI_SLP_RX_IRAM_SECTION(52) void pm_mac_disable_tsf_tbtt_modem_wakeup(struct pm *pm)
{
    tsf_hal_set_tbtt_modem_wakeup_disable(pm->tsf);
    tsf_hal_set_tbtt_intr_disable(pm->tsf);
    tsf_hal_set_tbtt_rf_ctrl_disable(pm->tsf);
    pwr_hal_set_mac_modem_tbtt_auto_period_disable();
    pwr_hal_set_mac_modem_beacon_miss_intr_disable();
    pwr_hal_set_mac_modem_beacon_miss_limit_exceeded_wakeup_disable();
    pwr_hal_set_mac_modem_state_sleep_limit_exceeded_wakeup_disable();
    pwr_hal_set_mac_modem_state_wakeup_protect_disable();
    pwr_hal_clear_mac_modem_state_wakeup_protect_signal();
}

WIFI_SLP_RX_IRAM_SECTION(54) bool pm_mac_modem_params_rt_update(struct pm *pm)
{
    uint16_t sleep_limit = pm->sleep_limit;
    bool auto_period_changed = pm_mac_modem_tsf_tbtt_auto_period_enable_update(pm);
    uint32_t rf_ctrl_wait_cycles = pm->rf_ctrl_wait_cycles;
    bool beacon_filter_allowed;
    int ret;

    if (rf_ctrl_wait_cycles != g_pm_cfg.rf_ctrl_wait_cycle)
        pm->rf_ctrl_wait_cycles = g_pm_cfg.rf_ctrl_wait_cycle;

    beacon_filter_allowed = pm->beacon_filter_allowed;
    pm->beacon_filter_allowed = pm_allow_to_enable_bcn_filter();

    ret = 1;
    if (pm->sleep_limit == sleep_limit && !auto_period_changed && pm->rf_ctrl_wait_cycles == rf_ctrl_wait_cycles)
        ret = pm->beacon_filter_allowed ^ beacon_filter_allowed;

    return ret;
}

WIFI_SLP_RX_IRAM_SECTION(55) void pm_mac_try_enable_modem_state(struct pm *pm)
{
    uint8_t state = pm->modem_state;
    bool changed;

    if (!pm->byte14 || pm_is_twt_start())
        pm->modem_state = PM_MODEM_STATE_DISABLED;
    else if (ptr_beacon_offset_funcs->is_sampling && ptr_beacon_offset_funcs->is_sampling())
        pm->modem_state = PM_MODEM_STATE_SAMPLING;
    else if (pm->modem_state_force && g_pm_cfg.modem_state_enable && g_pm_cfg.light_sleep_enable &&
             !pm->force_soc_wakeup)
        pm->modem_state = PM_MODEM_STATE_MODEM;
    else
        pm->modem_state = PM_MODEM_STATE_SOC;

    if (pm->modem_state == PM_MODEM_STATE_DISABLED) {
        if (state != PM_MODEM_STATE_DISABLED) {
            pm_mac_disable_tsf_tbtt_soc_wakeup(pm);
            pm_mac_disable_tsf_tbtt_modem_wakeup(pm);
        }
    } else if (pm->modem_state == PM_MODEM_STATE_SAMPLING) {
        if (state != PM_MODEM_STATE_SAMPLING) {
            pm_mac_disable_tsf_tbtt_soc_wakeup(pm);
            pm_mac_disable_tsf_tbtt_modem_wakeup(pm);
            tsf_hal_set_tbtt_intr_enable(pm->tsf);
            tsf_hal_set_tbtt_soc_wakeup_enable(pm->tsf);
        }
    } else if (pm->modem_state == PM_MODEM_STATE_MODEM) {
        changed = pm_mac_modem_params_rt_update(pm);
        if (pm->modem_state != state) {
            pm_mac_disable_tsf_tbtt_soc_wakeup(pm);
            pm_mac_enable_tsf_tbtt_modem_wakeup(pm);
        } else if (changed) {
            pm_mac_enable_tsf_tbtt_modem_wakeup(pm);
        }
    } else {
        pm_mac_modem_params_rt_update(pm);
        pm_mac_disable_tsf_tbtt_modem_wakeup(pm);
        pm_mac_enable_tsf_tbtt_soc_wakeup(pm);
    }

    if (pm->modem_state != state)
        WIFI_LOGD(56, WIFI_LOG_MODULE_WIFI, PM_LOG_SUBMODULE, "mms: %u->%u", state, pm->modem_state);
}

void pm_modem_state_configure(bool enable)
{
    g_pm_cfg.modem_state_enable = enable;
}

void pm_light_sleep_configure(bool enable)
{
    g_pm_cfg.light_sleep_enable = enable;
}

void pm_mac_force_disable_modem_state(void)
{
    g_pm.modem_state_force = false;
    pm_mac_try_enable_modem_state(&g_pm);
}

void pm_mac_force_enable_modem_state(void)
{
    g_pm.modem_state_force = true;
}

void pm_mac_modem_force_onoff(bool on)
{
    g_pm.modem_state_force = on;
}

void pm_force_soc_wakeup(void)
{
    g_pm.force_soc_wakeup = true;
    if (g_pm.modem_state_force && g_pm.modem_state == PM_MODEM_STATE_MODEM)
        pm_mac_try_enable_modem_state(&g_pm);
}

void pm_coex_separate_connectionless_window(void)
{
    int64_t now;
    uint64_t window;
    uint64_t slice_end;

    if (!g_osi_funcs_p->_coex_status_get())
        return;

    if (g_pm.disconnected_state <= 1 && !g_pm.byte14)
        return;

    now = g_osi_funcs_p->_esp_timer_get_time();
    if (g_pm.byte396 && g_pm.connectionless_wake_interval) {
        int64_t left;

        g_osi_funcs_p->_timer_disarm(&g_pm.connectionless_wake_interval_timer);
        left = g_pm.time424 + g_pm.time416 - now;
        g_pm.time424 = left < 0 ? 0 : left;
    }

    window = g_pm.time424;
    slice_end = g_pm.wifi_slice_end;
    if (!window)
        goto sleep;

    if (!g_pm.connectionless_wake_interval) {
        g_osi_funcs_p->_timer_disarm(&g_pm.connectionless_wake_window_timer);
        g_osi_funcs_p->_timer_arm_us(&g_pm.connectionless_wake_window_timer,
                                     pm_coex_schm_overall_period_get() * g_osi_funcs_p->_coex_schm_interval_get() * 100,
                                     false);
        if (now >= slice_end)
            goto sleep;

        window = g_pm.wifi_slice_end - now;
        g_osi_funcs_p->_coex_wifi_request(1, 0, window);
    } else if (now < slice_end) {
        uint64_t left = slice_end - now;

        if (left < window)
            window = left;
        g_osi_funcs_p->_coex_wifi_request(1, 0, left);
        goto wake;
    } else {
        int64_t next_wake = g_pm.time408 + g_pm.connectionless_wake_interval * 1000 - now;
        int64_t next_slice = g_pm.non_wifi_slice_time + slice_end - now;
        uint64_t wake_left = next_wake < 0 ? 0 : next_wake;
        uint64_t slice_left = next_slice < 0 ? 0 : next_slice;

        if (wake_left < slice_left) {
            g_osi_funcs_p->_coex_wifi_request(38, 0, window);
        } else if ((wake_left - slice_left) * 2 < window) {
            window = slice_left + window - wake_left;
            g_osi_funcs_p->_coex_wifi_request(38, 0, window);
        } else {
            window = 0;
        }

        if (window < g_pm.time424)
            pm_force_soc_wakeup();
    }

    if (!window)
        goto sleep;

wake:
    if (!g_pm.byte396) {
        pm_wake_up();
        g_pm.byte396 = 1;
        wifi_gpio_debug(17, 0);
    }

    if (g_pm.connectionless_wake_interval)
        g_osi_funcs_p->_timer_arm_us(&g_pm.connectionless_wake_interval_timer, window, false);
    g_pm.time416 = g_osi_funcs_p->_esp_timer_get_time();
    return;

sleep:
    if (g_pm.byte396) {
        g_pm.byte396 = 0;
        wifi_gpio_debug(17, 1);
        pm_wake_done();
    }
}

WIFI_SLP_IRAM_SECTION(21) void pm_update_by_connectionless_status(void)
{
    int status;
    int duration;

    g_osi_funcs_p->_timer_disarm(&g_pm.connectionless_wake_window_timer);
    g_osi_funcs_p->_timer_disarm(&g_pm.connectionless_wake_interval_timer);
    g_pm.byte400 = 0;
    if (g_pm.byte396) {
        g_pm.byte396 = 0;
        wifi_gpio_debug(17, 1);
        pm_wake_done();
    }
    if (g_pm.disconnected_state <= 1 && !g_pm.byte14)
        return;
    status = pm_get_connectionless_status();
    if (g_pm.connectionless_wake_interval) {
        wifi_event_post(22, NULL, 0);
        g_osi_funcs_p->_timer_arm_us(&g_pm.connectionless_wake_window_timer,
                                    g_pm.connectionless_wake_interval * 1000, false);
        g_pm.time408 = g_osi_funcs_p->_esp_timer_get_time();
        wifi_gpio_debug(16, 2);
        g_pm.byte400 = 1;
    }
    if (status == -2) {
        g_pm.time424 = 65535;
    } else {
        if (status == -1)
            duration = g_pm.connectionless_wake_interval;
        else
            duration = (uint16_t)status;
        duration *= 1000;
        g_pm.time424 = duration;
    }
    if (g_osi_funcs_p->_coex_status_get()) {
        if (g_pm.modem_state == PM_MODEM_STATE_MODEM)
            pm_coex_recalculate_wifi_time_slice(g_osi_funcs_p->_esp_timer_get_time(), false);
        pm_coex_separate_connectionless_window();
    } else if (status) {
        pm_wake_up();
        g_pm.byte396 = 1;
        wifi_gpio_debug(17, 0);
        if (status > 0)
            g_osi_funcs_p->_timer_arm_us(&g_pm.connectionless_wake_interval_timer,
                                        (uint16_t)status * 1000, false);
    }
}

void pm_coex_schm_process(void)
{
    const struct pm_coex_schm_phase *phase = g_osi_funcs_p->_coex_schm_curr_phase_get();
    uint64_t now;
    uint64_t duration;
    uint64_t end;
    uint8_t period;
    uint32_t interval;

    if (!phase)
        return;

    now = g_osi_funcs_p->_esp_timer_get_time();
    period = g_osi_funcs_p->_coex_schm_curr_period_get();
    interval = g_osi_funcs_p->_coex_schm_interval_get();
    duration = phase->percent * interval * period;
    end = now + duration;

    if (phase->wifi_slice_start) {
        if (!(g_pm.word404 & ~BIT(6))) {
            if (ppCheckTxIdle(1)) {
                g_osi_funcs_p->_coex_wifi_request(1, 0, end - g_osi_funcs_p->_esp_timer_get_time());
                pm_disconnected_wake();
            }
            g_pm.in_wifi_slice = true;
        } else {
            g_osi_funcs_p->_coex_wifi_request(1, 0, end - g_osi_funcs_p->_esp_timer_get_time());
        }

        g_pm.wifi_slice_end = end;
        g_pm.non_wifi_slice_time =
            pm_coex_schm_overall_period_get() * g_osi_funcs_p->_coex_schm_interval_get() * 100 - duration;
        pm_coex_separate_connectionless_window();
        if (!pm_is_sleeping() && (!g_pm.byte14 || (g_pm.on_channel && !g_pm.byte1130)))
            hal_pm_unblock_txq();
    }

    if (phase->wifi_slice_sleep) {
        wifi_gpio_debug(7, 0);
        if (g_pm.byte14)
            g_pm.wifi_slice_sleep_time = end - g_pm.sleep_delay_time;
        else
            g_pm.wifi_slice_sleep_time = end - 1000;
        g_osi_funcs_p->_timer_disarm(&g_pm.wifi_slice_timer);
        g_osi_funcs_p->_timer_arm_us(&g_pm.wifi_slice_timer,
                                     g_pm.wifi_slice_sleep_time - g_osi_funcs_p->_esp_timer_get_time(), false);
    }

    if (phase->wifi_slice_end) {
        if (!pm_is_sleeping())
            g_osi_funcs_p->_coex_wifi_request(1, 0, end - g_osi_funcs_p->_esp_timer_get_time());
        WIFI_MAC_TX_BLOCKS_REG |= PM_TX_BLOCKS_M;
    }
}

WIFI_SLP_IRAM_SECTION(43) void pm_connectionless_wake_window_timeout_process(void)
{
    if (g_pm.disconnected_state <= 1 && !g_pm.byte14)
        return;

    if (g_osi_funcs_p->_coex_status_get()) {
        pm_coex_separate_connectionless_window();
    } else if (g_pm.byte396 && pm_get_connectionless_status() > 0) {
        g_pm.byte396 = 0;
        wifi_gpio_debug(17, 1);
        pm_wake_done();
    }
}

void pm_coex_go_to_sleep(bool slice_end)
{
    g_osi_funcs_p->_esp_timer_get_time();
    if (!g_pm.on_channel || g_pm.sending_probe)
        return;

    wifi_gpio_debug(7, 1);
    if (!g_osi_funcs_p->_coex_status_get())
        return;

    if (!g_pm.word404 || g_pm.word404 == 64) {
        if (slice_end)
            g_pm.in_wifi_slice = false;
        if (!g_pm.word404 && ppCheckTxIdle(1)) {
            g_osi_funcs_p->_timer_disarm(&g_pm.timer1096);
            g_osi_funcs_p->_timer_arm_us(&g_pm.timer1096, g_pm.non_wifi_slice_time + 1000, false);
        }
        if (g_pm.disconnected_state == PM_DISCONNECTED_WAKE)
            pm_enable_disconnected_sleep_delay_timer();
    } else if (g_pm.word404 == 4) {
        if (slice_end)
            g_pm.in_wifi_slice = false;
        g_pm.byte1129 = g_pm.byte19;
        g_pm.byte19 = false;
        g_pm.byte20 = false;
        WIFI_MAC_TX_BLOCKS_REG |= PM_TX_BLOCKS_M;
        if (!g_pm.state || g_pm.sending_wake_null) {
            if (g_pm_cfg.byte0 || g_pm.coex_active_cnt || ppCheckTxConnTrafficIdle(1))
                g_pm.byte27 = true;
            if (ppCheckTxConnTrafficIdle(1))
                pm_force_soc_wakeup();
            pm_go_to_sleep();
        } else if (g_pm.state == 1) {
            pm_enable_sleep_delay_timer();
        }
    }
}

void pm_coex_slice_timeout_process(void)
{
    pm_coex_go_to_sleep(true);
}

WIFI_SLP_IRAM_SECTION(42) void pm_connectionless_wake_interval_timeout_process(void)
{
    g_pm.byte400 = 0;
    if (g_pm.byte14 && hal_get_time_to_sta_next_tbtt() < (uint64_t)g_pm.connectionless_wake_interval * 1000) {
        if (g_pm.modem_state == PM_MODEM_STATE_MODEM)
            pm_force_soc_wakeup();
    } else {
        pm_update_by_connectionless_status();
    }
}

WIFI_IRAM_SECTION(57) void pm_twt_process(wifi_twt_type_t type, bool awake)
{
    int busy;

    if (awake) {
        if (g_pm.state) {
            if (g_pm.state != PM_STATE_DREAM && g_pm.state != PM_STATE_TWT_SLEEP) {
                pm_set_state(PM_STATE_SLEEP);
                pm_dream();
            }
            pm_set_state(PM_STATE_WAKED);
            ppProcessWaitingQueue();
        }

        if (g_pm_cfg.twt_post_wakeup_event) {
            uint32_t bitmap = g_pm.twt[type].flow_bitmap;
            wifi_event_sta_twt_wakeup_t event = { .twt_type = type };

            while (bitmap) {
                event.flow_id = __builtin_ctz(bitmap);
                wifi_event_post(WIFI_EVENT_TWT_WAKEUP, &event, sizeof(event));
                bitmap &= bitmap - 1;
            }
        }
    } else {
        if (pm_is_twt_awake())
            return;

        busy = ppCheckTxQIdle(1);
        if (g_pm.state == PM_STATE_SLEEP)
            return;

        pm_set_state(PM_STATE_TWT_SLEEP);
        if (!busy)
            pm_sleep();
    }
}

WIFI_RX_IRAM_SECTION(61) void pm_rx_data_process(bool multicast, bool more_data)
{
    if (!pm_check_state())
        return;

    pm_incr_coex_active_cnt();
    pm_incr_twt_active_cnt();
    if (g_pm.state == PM_STATE_DREAM) {
        if (!g_pm.in_wifi_slice)
            return;
        if (multicast) {
            if (more_data) {
                g_pm.byte20 = true;
                pm_enable_dream_timer();
            } else {
                g_pm.byte20 = false;
                pm_disable_dream_timer();
                pm_enable_sleep_delay_timer();
            }
        } else if (more_data) {
            g_pm.byte20 = true;
        } else {
            g_pm.byte20 = false;
        }
        if (pm_is_twt_start())
            g_pm.byte20 = false;
    } else if (g_pm.state == PM_STATE_WAKED) {
        pm_enable_active_timer();
    }
}

WIFI_RX_IRAM_SECTION(62) void pm_hmac_rx_data_process(void)
{
}

void pm_tx_data_done_process(int acked, int multicast, int data)
{
    if (acked) {
        if (!g_mesh_is_started || !multicast) {
            pm_incr_twt_active_cnt();
            sta_reset_beacon_timeout();
        }
        if (data && g_osi_funcs_p->_esp_timer_get_time() - g_pm.time1088 > 100000) {
            pm_enable_keep_alive_timer();
            g_pm.time1088 = g_osi_funcs_p->_esp_timer_get_time();
        }
    }

    if (!ppCheckTxIdle(1)) {
        if (g_pm.byte14) {
            if (g_pm.state == PM_STATE_DREAM)
                pm_enable_sleep_delay_timer();
        } else {
            pm_enable_disconnected_sleep_delay_timer();
        }
    }

    if (!pm_check_state() || !data)
        return;

    pm_incr_coex_active_cnt();
    if (pm_is_twt_start()) {
        if (g_pm.state != PM_STATE_SLEEP && !pm_is_twt_awake())
            pm_sleep();
    } else {
        if (!g_pm.in_wifi_slice)
            g_pm.byte27 = true;
        if (g_pm.state == PM_STATE_WAKED)
            pm_enable_active_timer();
    }
}

bool pm_tx_null_data_done_quick_wake_process(bool success)
{
    if (!g_pm.tbtt_quick_wake)
        return true;
    if (success)
        sta_reset_beacon_timeout();

    if (g_pm.byte19) {
        g_pm.byte19 = false;
        g_osi_funcs_p->_coex_wifi_release(0);
        hal_clear_rx_beacon_pti();
        return true;
    }

    if (!g_pm.byte20 && !ppCheckTxIdle(1)) {
        if (!g_pm.sending_sleep_null)
            pm_send_nullfunc(true);
        return false;
    }

    return true;
}

int pm_go_to_wake(int arg0, int arg1)
{
    bool sending_keep_alive;
    int idle;

    if (!g_pm.byte14 || !g_pm.on_channel)
        return 0;

    sending_keep_alive = g_pm.sending_keep_alive;
    if (g_pm.sending_probe && !sending_keep_alive)
        return 0;

    if (!g_pm.in_wifi_slice) {
        g_pm.byte27 = true;
        return 1;
    }

    if (pm_is_twt_start())
        return 2;

    if (g_pm.state == PM_STATE_SLEEP)
        pm_dream();

    if (arg0 && g_mesh_is_started && !g_mesh_is_root && g_mesh_init_ps_type) {
        esp_mesh_quick_funcs.fn140(0, &g_pm.sending_sleep_null, &g_pm.sending_wake_null);
        return 2;
    }

    if (!g_pm.sending_wake_null && !arg1) {
        idle = ppCheckTxConnTrafficIdle(1);
        if (idle) {
            g_pm.sending_wake_null = true;
            pm_tx_null_data_done_process(false, 1, 0);
        }

        if (pm_is_in_wifi_slice_threshold(g_osi_funcs_p->_esp_timer_get_time(), 5000)) {
            pm_send_nullfunc(false);
            return 3;
        }

        if (idle)
            return 2;

        g_pm.byte27 = true;
        return 1;
    }

    if (sending_keep_alive) {
        pm_send_nullfunc(false);
    } else {
        g_pm.sending_wake_null = true;
        pm_tx_null_data_done_process(false, 1, 0);
    }

    return 2;
}

void pm_send_probe_stop(void)
{
    if (g_pm.disconnected_state <= 1 && !g_pm.byte14)
        return;
    if (!g_pm.sending_probe)
        return;

    g_pm.sending_probe = false;
    if (g_pm.send_wake_null_on_channel || g_pm.byte1068 || g_pm.byte27 || ppCheckTxConnTrafficIdle(1))
        pm_go_to_wake(0, 0);
    pm_enable_active_timer();
    pm_wake_done();
}

void pm_on_channel(void)
{
    int ret;

    if ((g_pm.disconnected_state < 2 && !g_pm.byte14) || g_pm.on_channel) {
        g_pm.on_channel = true;
        return;
    }

    g_pm.on_channel = true;
    if (!g_pm.byte14) {
        pm_wake_done();
        return;
    }

    if (g_pm.in_wifi_slice)
        hal_pm_unblock_txq();
    pm_coex_update_rx_beacon_pti(true);
    if (g_pm.send_wake_null_on_channel || g_pm.byte1068 || g_pm.byte27 || ppCheckTxConnTrafficIdle(1)) {
        g_pm.byte692 = true;
        ret = pm_go_to_wake(0, 0);
        if (ret == 2) {
            g_pm.byte692 = false;
            g_pm.send_wake_null_on_channel = false;
        } else if (ret) {
            g_pm.send_wake_null_on_channel = false;
        }
    } else {
        g_pm.send_wake_null_on_channel = false;
    }

    if (g_pm.force_return_home_chan)
        g_pm.force_return_home_chan = false;
    if (g_pm.byte27)
        pm_force_soc_wakeup();
    pm_wake_done();
    pm_enable_active_timer();
}

int pm_offchan_ready_or_defer(pm_offchan_ready_cb_t cb, void *ctx)
{
    if (!g_pm.on_channel)
        return 2;

    pm_off_channel();
    if (!g_pm.byte14)
        return 0;

    if (g_pm.sending_sleep_null) {
        g_offchan_ready_cb = cb;
        g_offchan_ready_ctx = ctx;
        return 1;
    }

    if (g_pm.state)
        return 0;

    WIFI_LOGE(32, WIFI_LOG_MODULE_6, PM_LOG_SUBMODULE, "failed to send NULL frame");
    pm_on_channel();

    return 2;
}

void pm_update_params(void)
{
    uint32_t tbtt_ahead_time;

    if (!g_pm.tbtt_count) {
        union {
            uint64_t time;
            struct {
                uint32_t lo;
                uint32_t hi;
            };
        } tsf;
        uint64_t time;

        hal_get_sta_tsf(&tsf.lo, &tsf.hi);
        time = tsf.time + g_pm.word44;
        g_pm.time280 = time + g_pm.beacon_offset - time % g_pm.beacon_interval;
    }

    if (!g_osi_funcs_p->_coex_status_get()) {
        g_pm.active_time = g_pm_cfg.sleep_min_active_time;
        tbtt_ahead_time = g_pm_cfg.word8;
    } else {
        if (g_pm.coex_pwr)
            g_pm.active_time = g_pm_cfg.sleep_min_active_time;
        else
            g_pm.active_time = pm_coex_schm_overall_period_get() * g_pm.beacon_interval;
        tbtt_ahead_time = g_pm_cfg.word12;
    }

    if (g_pm.word44 != tbtt_ahead_time || g_pm.word48 != g_pm_cfg.light_sleep_wake_ahead_time) {
        g_pm.word44 = tbtt_ahead_time;
        g_pm.word48 = g_pm_cfg.light_sleep_wake_ahead_time;
        if (pm_is_twt_start()) {
            hal_set_sta_light_sleep_wake_ahead_time(g_pm.word48);
        } else {
            hal_set_sta_tbtt_ahead_time(g_pm.word44);
            hal_set_sta_light_sleep_wake_ahead_time(g_pm.word48 + g_pm.word44);
        }
    }

    if (g_pm.slowclk_cal != g_osi_funcs_p->_slowclk_cal_get()) {
        g_pm.slowclk_cal = g_osi_funcs_p->_slowclk_cal_get();
        hal_timer_update_by_rtc(true, g_pm.slowclk_cal);
    }

    if (g_osi_funcs_p->_coex_status_get() != g_pm.byte13) {
        pm_update_at_next_beacon();
        if (g_pm.byte13 == 1 && g_pm.sleep_type == WIFI_PS_NONE) {
            g_pm.byte1068 = 1;
            pm_go_to_wake(0, 0);
        }
        g_pm.byte13 = g_osi_funcs_p->_coex_status_get();
    }
}

WIFI_SLP_RX_IRAM_SECTION(39) void pm_process_tim(bool unicast, bool multicast)
{
    uint8_t state = g_pm.state;

    if (state == PM_STATE_DREAM) {
        if (unicast) {
            uint64_t now = g_osi_funcs_p->_esp_timer_get_time();

            if (pm_is_in_wifi_slice_threshold(now, 5000)) {
                g_pm.byte20 = true;
                if (now < g_pm.wifi_slice_end)
                    g_osi_funcs_p->_coex_wifi_request(1, 0, g_pm.wifi_slice_end - now);
                pm_go_to_wake(1, 0);
                g_pm_cnt.timset++;
            } else {
                g_pm.byte27 = true;
            }
        } else if (multicast) {
            uint64_t now = g_osi_funcs_p->_esp_timer_get_time();

            if (pm_is_in_wifi_slice_threshold(now, 1000)) {
                g_pm.byte20 = true;
                pm_enable_dream_timer();
                if (now < g_pm.wifi_slice_end) {
                    uint64_t remaining = g_pm.wifi_slice_end - now;
                    uint32_t duration = g_pm.word60;

                    if (remaining < duration)
                        duration = remaining;
                    g_osi_funcs_p->_coex_wifi_request(2, 0, duration);
                }
                g_pm_cnt.dtimset++;
            }
        } else {
            g_pm.byte20 = false;
            if (!pm_is_twt_start() && !g_pm.sending_wake_null && !g_pm.sending_sleep_null) {
                pm_disable_sleep_delay_timer();
                pm_sleep();
            }
        }
    } else if (state == PM_STATE_WAKED && !unicast && !multicast) {
        g_pm.byte20 = false;
        if (g_pm.tbtt_quick_wake) {
            pm_disable_active_timer();
            pm_active_timeout_process(NULL);
        }
    }
    if (pm_is_twt_start())
        g_pm.byte20 = false;
}

WIFI_SLP_RX_IRAM_SECTION(59) void pm_rx_beacon_process(const struct ieee80211_tim_ie *tim, const uint64_t *timestamp, bool arg2)
{
    bool multicast = false;
    bool unicast = g_pm.on_channel;

    g_pm.byte1129 = 0;
    g_pm.byte19 = 0;
    if (!unicast) {
        g_osi_funcs_p->_coex_wifi_release(0);
        hal_clear_rx_beacon_pti();
        return;
    }

    wifi_gpio_debug(1, 2);
    if (arg2) {
        sta_reset_beacon_timeout();
        unicast = false;
    } else if (tim) {
        uint16_t aid = g_pm.aid & 0x3fff;
        uint8_t bitctl = tim->bitctl;
        bool group = bitctl & 1;
        uint8_t bit;

        if (g_pm.byte448)
            group = tim->bitmap[g_pm.byte448 >> 3] & BIT(g_pm.byte448 & 7);

        bit = 1;
        if (aid) {
            uint16_t index = aid >> 3;
            uint8_t offset = bitctl & 0xfe;
            uint8_t last = tim->len - 4 + offset;

            bit = 0;
            if (index >= offset && index <= last)
                bit = tim->bitmap[index - offset] >> (g_pm.aid & 7) & 1;
        }

        unicast = bit;
        if (!g_pm_cfg.byte40)
            multicast = group;
    }

    pm_process_tim(unicast, multicast);
    g_osi_funcs_p->_coex_wifi_release(0);
    hal_clear_rx_beacon_pti();
    pm_incr_twt_active_cnt();
}

void pm_coex_tbtt_process(uint64_t tbtt)
{
    g_osi_funcs_p->_timer_disarm(&g_pm.wifi_slice_timer);
    g_pm.in_wifi_slice = true;

    if (g_osi_funcs_p->_coex_status_get()) {
        if (g_pm.on_channel)
            g_pm.wifi_slice_sleep_time = tbtt + pm_coex_schm_overall_period_get() * g_pm.beacon_interval;
        else
            g_pm.wifi_slice_sleep_time = tbtt + g_pm.beacon_interval;
        if (g_pm.on_channel) {
            g_osi_funcs_p->_coex_schm_interval_set(g_pm.beacon_interval / 100);
            pm_coex_schm_process_restart();
            g_osi_funcs_p->_coex_wifi_request(0, 0, g_pm.word60);
        }
    } else {
        if (pm_is_sleeping())
            return;

        if (!g_pm.byte14 || (g_pm.on_channel && !g_pm.byte1130)) {
            hal_pm_unblock_txq();
            if (ppCheckTxConnTrafficIdle(1) && g_pm.on_channel)
                pm_go_to_wake(0, 1);
        }
        return;
    }

    g_pm.coex_active_cnt = 0;
    if (!pm_is_sleeping() && (!g_pm.byte14 || (g_pm.on_channel && !g_pm.byte1130)))
        hal_pm_unblock_txq();
    if ((!g_pm.sleep_type || g_pm.byte27) && g_pm.on_channel) {
        g_pm.byte27 = false;
        pm_go_to_wake(1, 0);
    }
}

void pm_keep_alive_timeout_process(void)
{
    pm_enable_keep_alive_timer();
    if (!g_pm.byte14 || !g_pm.on_channel || g_pm.sending_probe) {
        if (!g_pm.on_channel) {
            g_pm.send_wake_null_on_channel = true;
            g_pm.sending_keep_alive = true;
            g_pm.force_return_home_chan = true;
        }
        return;
    }

    if (g_pm.sending_keep_alive || g_pm.byte694)
        return;

    if (pm_is_twt_start()) {
        if (g_pm_cfg.bss_max_idle_enable || (pm_is_twt_active_cnt_zero() && g_pm_cfg.twt_enable_keep_alive)) {
            g_pm.byte694 = true;
        } else {
            pm_reset_twt_active_cnt();
            return;
        }
    }

    g_pm.sending_keep_alive = true;
    if (!g_pm.sleep_type) {
        pm_go_to_wake(0, 0);
    } else if (g_pm.state != PM_STATE_WAKED) {
        pm_dream();
        pm_send_nullfunc(true);
    } else {
        pm_send_nullfunc(false);
    }
    WIFI_LOGD(44, WIFI_LOG_MODULE_6, PM_LOG_SUBMODULE, "sending keep alive frame");
}

WIFI_EXTRA_IRAM_SECTION(60) bool pm_tx_data_process(uint32_t ifidx, int data)
{
    bool ret = false;
    uint64_t now;
    int wake;
    bool mesh_started;

    if (ifidx == 0 && pm_is_twt_start()) {
        if (g_pm.sending_keep_alive || g_pm.byte694)
            return false;
        return g_pm.state != PM_STATE_WAKED;
    }

    mesh_started = g_mesh_is_started;
    if (mesh_started && !g_mesh_is_root && g_mesh_init_ps_type) {
        esp_mesh_quick_funcs.fn128(&ret);
        return ret;
    }

    if (g_pm.byte2 != ifidx)
        return ret;

    if (mesh_started) {
        if (!pm_check_state())
            return ret;
    } else {
        pm_check_state();
    }

    if (!g_pm.byte14) {
        now = g_osi_funcs_p->_esp_timer_get_time();
        if (pm_is_in_wifi_slice_threshold(now, 5000)) {
            if (now < g_pm.wifi_slice_end)
                g_osi_funcs_p->_coex_wifi_request(1, 0, g_pm.wifi_slice_end - now);
            pm_disconnected_wake();
        } else {
            uint64_t next = g_pm.wifi_slice_end + g_pm.non_wifi_slice_time;

            if (now < next) {
                g_osi_funcs_p->_timer_disarm(&g_pm.timer1096);
                g_osi_funcs_p->_timer_arm_us(&g_pm.timer1096, next - now, false);
            } else {
                pm_coex_schm_process_restart();
            }
        }
        return ret;
    }

    if (g_pm.state == PM_STATE_DREAM) {
        now = g_osi_funcs_p->_esp_timer_get_time();
        if (pm_is_in_wifi_slice_threshold(now, 5000)) {
            if (now < g_pm.wifi_slice_end && g_pm.on_channel)
                g_osi_funcs_p->_coex_wifi_request(1, 0, g_pm.wifi_slice_end - now);
            if (!data)
                return ret;
            wake = pm_go_to_wake(0, 1);
            if (wake == 0 || wake == 1)
                ret = true;
        } else {
            if (!data)
                return ret;
            g_pm.byte27 = true;
            ret = true;
            pm_force_soc_wakeup();
        }
    } else if (g_pm.state == PM_STATE_SLEEP) {
        now = g_osi_funcs_p->_esp_timer_get_time();
        if (pm_is_in_wifi_slice_threshold(now, 5000)) {
            if (now < g_pm.wifi_slice_end && g_pm.on_channel)
                g_osi_funcs_p->_coex_wifi_request(1, 0, g_pm.wifi_slice_end - now);
            pm_dream();
            if (data) {
                wake = pm_go_to_wake(0, 1);
                if (wake == 0 || wake == 1)
                    ret = true;
            }
        } else if (data) {
            g_pm.byte27 = true;
            ret = true;
            pm_force_soc_wakeup();
        }
        g_pm_cnt.txwake++;
    } else if (g_pm.state == PM_STATE_WAKED) {
        if (!data)
            return ret;
        if (g_pm.sleep_type)
            pm_enable_active_timer();
    }

    if (data)
        pm_incr_coex_active_cnt();

    return ret;
}

void pm_send_sleep_null_cb(struct esf_buf *eb)
{
    pm_tx_null_data_done_process(true, eb->txinfo->byte19, eb->txinfo->flags & 1);
}

void pm_send_wake_null_cb(struct esf_buf *eb)
{
    pm_tx_null_data_done_process(false, eb->txinfo->byte19, eb->txinfo->flags & 1);
}

void pm_tx_null_data_done_process(uint8_t sleep, uint8_t status, uint32_t encrypted)
{
    bool success;
    bool on_channel;
    bool keep_alive;

    success = false;
    if (g_mesh_is_started && !g_mesh_is_root && g_mesh_init_ps_type) {
        if (status) {
            esp_mesh_quick_funcs.fn132(sleep, status, g_pm.byte9);
        } else {
            status = 1;
            success = true;
        }
    }

    if (status == 1)
        success = true;

    on_channel = g_pm.on_channel;
    keep_alive = g_pm.sending_keep_alive;
    if (((!on_channel || g_pm.sending_probe) && !keep_alive) || (!sleep && g_pm.byte9 > 15))
        success = true;

    if ((!g_mesh_is_started || success) && !pm_check_state() && !g_pm.byte14) {
        g_pm.byte692 = false;
        pm_offchan_execute_ready_cb(0);
        return;
    }

    if (pm_is_twt_start()) {
        pm_tx_null_data_done_twt_process(sleep, status);
        pm_offchan_execute_ready_cb(0);
        return;
    }

    if (!g_pm.sending_wake_null && !g_pm.sending_sleep_null)
        return;

    if (success) {
        if (g_pm.state == PM_STATE_SLEEP)
            pm_dream();

        if (g_pm.sending_keep_alive) {
            if (!g_ic.ic_vap[0]) {
                WIFI_LOGD(63, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "pm tx null: sta not start");
                return;
            }

            if (g_ic.ic_vap[0]->iv_bss &&
                (!g_ic.ic_vap[0]->iv_bss->ni_bss_max_idle_protected || encrypted)) {
                pm_enable_keep_alive_timer();
                g_pm.time1088 = g_osi_funcs_p->_esp_timer_get_time();
                g_pm.sending_keep_alive = false;
                WIFI_LOGD(64, WIFI_LOG_MODULE_6, PM_LOG_SUBMODULE, "%s null date to keep alive send successfully",
                          encrypted ? "encrypted" : "unencrypted");
            }
        }

        if (!sleep) {
            g_pm.byte9 = 0;
            if (g_pm.sending_wake_null) {
                if (g_pm.byte1068)
                    g_pm.byte1068 = 0;
                g_pm.sending_wake_null = false;
                if (g_pm.in_wifi_slice) {
                    if (pm_tx_null_data_done_quick_wake_process(status == 1)) {
                        g_pm.byte20 = 0;
                        pm_set_state(PM_STATE_WAKED);
                        pm_enable_active_timer();
                        g_pm_cnt.null0++;
                        ppProcessWaitingQueue();
                    }
                } else {
                    g_pm.byte27 = true;
                }
            }
        } else {
            g_pm.byte10 = 0;
            if (g_pm.sending_sleep_null) {
                g_pm.sending_sleep_null = false;
                if ((g_pm.tbtt_quick_wake && (!g_osi_funcs_p->_coex_status_get() || !g_pm.byte27)) ||
                    (g_pm.byte1131 && g_osi_funcs_p->_esp_timer_get_time() >= g_pm.time1152))
                    pm_sleep();
                else
                    pm_enable_sleep_delay_timer();
                g_pm_cnt.null1++;
            }
            pm_offchan_execute_ready_cb(0);
        }

        g_pm.byte692 = false;
        return;
    }

    if (!sleep) {
        if (!g_pm.sending_wake_null)
            return;

        g_pm.sending_wake_null = false;
        if (pm_is_in_wifi_slice_threshold(g_osi_funcs_p->_esp_timer_get_time(), 5000)) {
            g_pm.byte9++;
            pm_send_nullfunc(false);
            return;
        }

        g_pm.byte9 = 0;
        g_pm.byte27 = true;
    } else if (sleep == 1) {
        if (!g_pm.sending_sleep_null)
            return;

        g_pm.sending_sleep_null = false;
        if (g_pm.in_wifi_slice) {
            g_pm.byte10++;
            pm_send_nullfunc(true);
            return;
        }

        g_pm.byte10 = 0;
        g_pm.byte27 = sleep;
        pm_enable_sleep_delay_timer();
        pm_offchan_execute_ready_cb(1);
    }
}

void pm_on_coex_schm_process_restart(void)
{
    pm_coex_schm_process_restart();
}

void pm_on_coex_schm_status_config(int status)
{
    if (!status)
        status = pm_get_connectionless_status() ? 64 : 0;

    g_osi_funcs_p->_coex_schm_status_bit_clear(0, 0xffff);
    g_osi_funcs_p->_coex_schm_status_bit_set(0, status);
    g_pm.word404 = status;
    if (!status || status == 64)
        g_osi_funcs_p->_coex_schm_interval_set(1000);
    else if (status == 1)
        g_osi_funcs_p->_coex_schm_interval_set(100);
    else if (status == 2)
        g_osi_funcs_p->_coex_schm_interval_set(g_pm.byte1069 ? 100 : 240);
    else if (status == 4)
        g_osi_funcs_p->_coex_schm_interval_set(g_pm.beacon_interval / 100);
}

void pm_on_coex_start(void)
{
    if (!g_pm.word404)
        pm_on_coex_schm_status_config(0);
    pm_coex_schm_process_restart();
    pm_update_by_connectionless_status();

    if (!g_pm.sleep_type) {
        WIFI_LOGI(67, WIFI_LOG_MODULE_6, PM_LOG_SUBMODULE,
                  "Coexist!!! Wi-Fi station would only keep waked when available\n");
        g_pm.byte1068 = 0;
    }
}

WIFI_RX_IRAM_SECTION(69) void pm_on_data_rx(const uint8_t *addr, uint8_t ifidx, const uint8_t *da, uint8_t fc1)
{
    if (pm_sleep_for(addr))
        pm_rx_data_process(da[0] & 1, (fc1 >> 5) & 1);
}

WIFI_EXTRA_IRAM_SECTION(70) bool pm_on_data_tx(uint32_t ifidx, int data)
{
    return pm_tx_data_process(ifidx, data);
}

void pm_on_data_tx_done(int acked, int multicast, int data, int twt_awake)
{
    pm_tx_data_done_process(acked, multicast, data);
}

void pm_on_sample_beacon(void)
{
    if (!g_pm.byte14 || !g_pm_cfg.beacon_monitor_enable || g_pm.tbtt_quick_wake)
        return;

    if (ptr_beacon_offset_funcs->sample_start)
        ptr_beacon_offset_funcs->sample_start();
    if (ptr_beacon_offset_funcs->is_sampling && ptr_beacon_offset_funcs->is_sampling())
        pm_update_at_next_beacon();
}

WIFI_SLP_RX_IRAM_SECTION(5) void pm_scale_listen_interval(void)
{
    uint32_t requested = wifi_nvs_get_sta_listen_interval() * 102400;
    uint32_t beacon_interval = g_pm.beacon_interval;
    uint16_t interval = requested / beacon_interval;
    uint8_t dtim;
    uint16_t lower, upper;

    if (!interval)
        interval = 1;
    dtim = g_pm.dtim_period;
    if (interval < dtim) {
        upper = interval;
        while (dtim % upper)
            upper++;
        lower = interval;
        while (dtim % lower)
            lower--;
    } else {
        lower = interval - interval % dtim;
        upper = lower + dtim;
    }
    if (upper - interval <= interval - lower)
        lower = upper;

    if (g_pm.listen_interval != lower) {
        WIFI_LOGI(6, WIFI_LOG_MODULE_6, PM_LOG_SUBMODULE,
                  "dp: %u, bi: %u, li: %u, scale listen interval from %u us to %u us", dtim, beacon_interval,
                  lower, wifi_nvs_get_sta_listen_interval() * 102400, lower * g_pm.beacon_interval);
        g_pm.listen_interval = lower;
        if (g_pm.sleep_type == 2)
            g_pm.update_at_next_beacon = true;
    }

    pm_coex_pwr_update();
    pm_on_sample_beacon();
}

WIFI_SLP_RX_IRAM_SECTION(12) uint8_t pm_parse_beacon(uint8_t *frm, uint8_t *efrm, struct ieee80211_tim_ie **tim, uint64_t **timestamp)
{
    struct ieee80211_beacon_body *body;
    uint16_t interval;
    uint32_t beacon_interval;
    bool zero_len = false;
    uint32_t dtim_period;
    uint32_t count, period;
    uint8_t ret;
    uint8_t known;
    struct ieee80211_tim_ie *t;

    if (efrm - frm < 12)
        return 0;

    body = (struct ieee80211_beacon_body *)frm;
    *timestamp = &body->timestamp;
    interval = body->beacon_int;
    beacon_interval = interval << 10;
    if (!beacon_interval) {
        beacon_interval = 100 * 1024;
        if (!g_pm.byte17) {
            WIFI_LOGI(13, WIFI_LOG_MODULE_6, PM_LOG_SUBMODULE, "Beacon interval IE of Beacon frame is 0.");
            pm_illegal_beacon_logger();
        }
    }

    frm += 12;
    pm_parse_mbssid_element(frm, efrm - frm);
    while (efrm - frm > 1) {
        if (frm[1] + 1 >= efrm - frm)
            break;
        if (!frm[1])
            zero_len = true;
        if (frm[0] == IEEE80211_ELEMID_TIM) {
            *tim = (struct ieee80211_tim_ie *)frm;
            break;
        }
        frm += frm[1] + 2;
    }

    g_pm_cfg.beacon_filter_enable = !zero_len;
    g_pm.modem_state_force = !zero_len;
    g_pm.beacon_abort = !zero_len;

    t = *tim;
    known = g_pm.byte17;
    if (!t) {
        dtim_period = 0;
        if (!known) {
            WIFI_LOGI(14, WIFI_LOG_MODULE_6, PM_LOG_SUBMODULE, "There is no TIM IE in Beacon frame.");
            pm_illegal_beacon_logger();
        }
    } else {
        dtim_period = t->period;
        if (!dtim_period) {
            dtim_period = 1;
            if (!known) {
                WIFI_LOGI(15, WIFI_LOG_MODULE_6, PM_LOG_SUBMODULE, "DTIM PERIOD of Beacon frame is 0.");
                pm_illegal_beacon_logger();
            }
        }
    }

    ret = g_pm.byte17;
    if (ret) {
        if (g_pm.beacon_interval != beacon_interval) {
            g_pm.beacon_interval = beacon_interval;
            pm_scale_listen_interval();
            if (g_osi_funcs_p->_coex_status_get() && g_pm.on_channel)
                g_osi_funcs_p->_coex_schm_interval_set(beacon_interval / 100);
            g_pm.update_at_next_beacon = true;
        }

        if (*tim && (g_pm.dtim_period != dtim_period || (g_pm.byte19 && (*tim)->count))) {
            bool changed = g_pm.dtim_period != dtim_period;

            g_pm.dtim_period = dtim_period;
            if (changed)
                pm_scale_listen_interval();
            if ((!g_osi_funcs_p->_coex_status_get() || g_pm.coex_pwr) && g_pm.sleep_type != WIFI_PS_NONE) {
                pm_get_tbtt_count(&count, &period);
                if (!count)
                    g_pm.update_at_next_beacon = true;
            }
        }

    } else {
        g_pm.beacon_interval = beacon_interval;
        if (*tim)
            g_pm.dtim_period = dtim_period;
        if (!g_pm.dtim_period)
            g_pm.dtim_period = 1;
        pm_scale_listen_interval();
        if (g_osi_funcs_p->_coex_status_get() && g_pm.on_channel)
            g_osi_funcs_p->_coex_schm_interval_set(beacon_interval / 100);
        g_pm.byte17 = true;
        g_pm.update_at_next_beacon = true;
        WIFI_LOGI(16, WIFI_LOG_MODULE_6, PM_LOG_SUBMODULE, "AP's beacon interval = %u us, DTIM period = %u",
                  g_pm.beacon_interval, g_pm.dtim_period);
        ret = 1;
    }

    return ret;
}

WIFI_SLP_RX_IRAM_SECTION(68) void pm_on_beacon_rx(uint32_t arg, uint8_t *frm, uint8_t *efrm, bool probe)
{
    uint64_t tsf = 0;
    uint64_t *timestamp = NULL;
    struct ieee80211_tim_ie *tim = NULL;
    uint8_t parsed;
    bool local;

    if (g_osi_funcs_p->_coex_status_get() && pm_coex_schm_overall_period_get() != 1)
        pm_beacon_monitor_tbtt_stop(&g_pm);
    if (g_mesh_is_root && g_mesh_init_ps_type && esp_mesh_quick_funcs.fn148)
        esp_mesh_quick_funcs.fn148();
    if (!g_pm.byte14)
        return;

    local = pm_local_tsf_process(&tsf);
    parsed = 0;
    if (!probe)
        parsed = pm_parse_beacon(frm, efrm, &tim, &timestamp);

    if (ptr_beacon_offset_funcs->is_sampling && ptr_beacon_offset_funcs->is_sampling() && parsed)
        pm_update_next_tbtt(arg, timestamp, tim);
    else if (parsed || local)
        pm_update_next_tbtt(arg, &tsf, tim);

    pm_mac_try_enable_modem_state(&g_pm);
    if (g_pm_cfg.beacon_filter_enable)
        pm_set_beacon_filter(probe);
    else
        hal_disable_sta_beacon_filter();

    g_pm.half32++;
    g_pm_cnt.beacon++;
    pm_rx_beacon_process(tim, timestamp, probe);
    pm_beacon_timestamp_statistic(timestamp);
    if (ptr_beacon_offset_funcs->check)
        ptr_beacon_offset_funcs->check(timestamp, arg);
}

void pm_on_probe_resp_rx(uint16_t interval, uint32_t arg, uint64_t timestamp)
{
    uint32_t beacon_interval;
    uint64_t tsf;

    if (!g_pm.byte14)
        return;

    beacon_interval = interval << 10;
    if (!beacon_interval)
        beacon_interval = 100 * 1024;
    if (g_pm.beacon_interval != beacon_interval) {
        g_pm.beacon_interval = beacon_interval;
        pm_scale_listen_interval();
    }
    if (g_osi_funcs_p->_coex_status_get())
        g_osi_funcs_p->_coex_schm_interval_set(g_pm.beacon_interval / 100);
    g_pm.time104 = timestamp;
    g_pm.update_at_next_beacon = true;
    tsf = timestamp;
    pm_update_next_tbtt(arg, &tsf, NULL);
}

void pm_disconnected_start(void)
{
    g_pm.wake_cnt = 0;
    pm_on_coex_schm_status_config(0);
    if (g_osi_funcs_p->_coex_status_get())
        pm_coex_schm_process_restart();
    g_pm.wake_cnt++;
    if (!g_pm.disconnected_state)
        return;

    pm_disable_disconnected_sleep_delay_timer();
    g_pm.on_channel = true;
    g_pm.disconnected_state = PM_DISCONNECTED_WAKE;
    g_pm.sending_probe = false;
    g_pm.byte396 = 0;
    wifi_gpio_debug(3, 1);
    wifi_gpio_debug(4, 1);
    wifi_gpio_debug(5, 0);
    pm_update_by_connectionless_status();
}

void pm_disconnected_stop(void)
{
    g_pm.wake_cnt = 0;
    g_osi_funcs_p->_timer_disarm(&g_pm.wifi_slice_timer);
    if (!g_pm.disconnected_state)
        return;

    pm_disable_disconnected_sleep_delay_timer();
    g_pm.disconnected_state = 1;
    wifi_gpio_debug(3, 0);
    wifi_gpio_debug(4, 1);
    wifi_gpio_debug(5, 1);
    pm_update_by_connectionless_status();
}

void pm_tbtt_quick_wake_configure(bool enable)
{
    g_pm.tbtt_quick_wake = enable;
    if (enable && ptr_beacon_offset_funcs->reset)
        ptr_beacon_offset_funcs->reset();
}

void pm_start(uint8_t ifidx, uint16_t aid, const uint8_t *bssid, uint16_t beacon_interval, uint32_t arg4, uint64_t tsf,
              const uint8_t *trans_bssid, uint8_t max_indicator, uint8_t index, bool he)
{
    static ETSTimer beacon_monitor_data;
    uint8_t pti;

    if (g_pm.byte14)
        return;

    if (ptr_beacon_offset_funcs->init)
        ptr_beacon_offset_funcs->init();

    WIFI_LOGI(71, WIFI_LOG_MODULE_6, PM_LOG_SUBMODULE, "pm start, type: %d, twt_start:%d\n", g_pm.sleep_type,
              pm_is_twt_start());
    WIFI_LOGI(72, WIFI_LOG_MODULE_6, PM_LOG_SUBMODULE,
              "pm start, type:%d, aid:0x%x, trans-BSSID:%02x:%02x:%02x:%02x:%02x:%02x, BSSID[5]:0x%x, "
              "mbssid(max-indicator:%d, index:%d), he:%d",
              g_pm.sleep_type, aid, trans_bssid[0], trans_bssid[1], trans_bssid[2], trans_bssid[3], trans_bssid[4],
              trans_bssid[5], bssid[5], max_indicator, index, he);

    g_pm.on_channel = true;
    g_pm.sending_probe = false;
    g_pm.aid = aid;
    g_pm.byte449 = he;
    memcpy(g_pm.addr441, trans_bssid, 6);
    g_pm.byte447 = max_indicator;
    g_pm.byte448 = index;
    g_pm.byte450 = false;
    g_pm.byte740 = false;
    g_pm.byte2 = ifidx;
    memcpy(g_pm.bssid, bssid, 6);
    g_pm.time152 = 0;
    g_pm.sending_wake_null = false;
    g_pm.sending_sleep_null = false;
    g_pm.sending_keep_alive = false;
    g_pm.byte9 = 0;
    g_pm.byte10 = 0;
    g_pm.word72 = 0;
    g_pm.coex_active_cnt = 0;
    g_pm.time144 = g_osi_funcs_p->_esp_timer_get_time();
    g_pm.sleep_start_time = g_osi_funcs_p->_esp_timer_get_time();
    g_pm.time136 = g_osi_funcs_p->_esp_timer_get_time();
    g_pm.time88 = g_osi_funcs_p->_esp_timer_get_time();
    g_pm.beacon_interval = beacon_interval << 10;
    if (!g_pm.beacon_interval)
        g_pm.beacon_interval = 100 << 10;
    if (g_osi_funcs_p->_coex_status_get())
        g_osi_funcs_p->_coex_schm_interval_set(g_pm.beacon_interval / 100);

    g_pm.dtim_period = 1;
    pm_scale_listen_interval();
    g_pm.in_wifi_slice = true;
    g_pm.byte27 = false;
    g_pm.send_wake_null_on_channel = false;
    g_pm.byte13 = g_osi_funcs_p->_coex_status_get();
    g_pm.byte1068 = 0;
    g_pm.time104 = tsf;
    g_pm.update_at_next_beacon = true;
    hal_set_sta_tsf_wakeup(true);
    g_pm.last_tbtt_time = 0;
    g_pm.beacon_duration = 0;
    g_pm.byte1128 = false;
    dbg_lmac_ps_statis_reset();
    {
        uint64_t next_tsf = tsf;

        pm_update_next_tbtt(arg4, &next_tsf, NULL);
    }

    pti = pm_coex_update_rx_beacon_pti(true);
    hal_set_rx_beacon_time(g_pm.word60, g_pm_cfg.word24);
    WIFI_LOGI(73, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0),
              "set rx beacon pti, rx_bcn_pti: %d, bcn_timeout: %d, mt_pti: %d, mt_time: %d", pti, g_pm.word60, pti,
              g_pm_cfg.word24);
    wDev_BeaconMemory_Init();

    g_pm.modem_state_force = true;
    g_pm.modem_state = PM_MODEM_STATE_SOC;
    g_pm.broadcast_wakeup = g_pm_cfg.broadcast_wakeup ? true : false;
    g_pm.beacon_abort = g_pm_cfg.beacon_abort ? true : false;
    g_pm.tbtt_auto_period_enable = g_pm_cfg.beacon_monitor_enable;
    g_pm.rf_ctrl_wait_cycles = g_pm_cfg.rf_ctrl_wait_cycle;
    g_pm.tsf = 0;
    g_pm.beacon_miss_timeout = g_pm_cfg.beacon_loss_timeout << 10;
    g_pm.force_dump = false;
    g_pm.beacon_miss_limit = g_pm_cfg.beacon_loss_threshold;
    g_pm.sleep_limit = g_pm_cfg.modem_state_consecutive;
    g_pm.wakeup_protect_early_time = 900;
    g_pm.tbtt_auto_period_interval = g_pm.beacon_interval >> 10;
    g_pm.tsf_time_deviation = g_pm_cfg.tsf_time_sync_deviation << 10;
    g_pm.force_sync_limit = 10;
    g_pm.force_dump_limit = 10;
    g_pm.abort_length = 0;
    g_pm.frame_crc_state = 2;
    g_pm.beacon_monitor.tbtt_timer = &beacon_monitor_data;
    g_osi_funcs_p->_timer_setfn(&beacon_monitor_data, pm_beacon_monitor_tbtt_timeout, &g_pm);
    pm_enable_active_timer();
    pm_on_coex_schm_status_config(4);
    g_pm.force_soc_wakeup = false;
    g_pm.beacon_filter_allowed = true;
    g_pm.byte1069 = true;
    if (g_pm.disconnected_state)
        g_pm.disconnected_state = 1;

    wifi_gpio_debug(3, 1);
    wifi_gpio_debug(4, 1);
    wifi_gpio_debug(5, 0);
    g_pm.byte14 = true;
    g_pm.byte1130 = 0;
    g_offchan_ready_cb = NULL;
    g_pm.force_return_home_chan = false;
    g_offchan_ready_ctx = NULL;
    pm_update_by_connectionless_status();
}

void pm_deattach(void)
{
    if (g_pm.byte0 == 1) {
        g_osi_funcs_p->_timer_done(&g_pm.dream_timer);
        g_osi_funcs_p->_timer_done(&g_pm.active_timer);
        g_osi_funcs_p->_timer_done(&g_pm.sleep_delay_timer);
        g_osi_funcs_p->_timer_done(&g_pm.wifi_slice_timer);
        g_osi_funcs_p->_timer_done(&g_pm.disconnected_sleep_delay_timer);
        g_osi_funcs_p->_timer_done(&g_pm.connectionless_wake_window_timer);
        g_osi_funcs_p->_timer_done(&g_pm.connectionless_wake_interval_timer);
        g_osi_funcs_p->_timer_done(&g_pm.beacon_monitor.timer);
        g_osi_funcs_p->_timer_done(&g_pm.keep_alive_timer);
        g_osi_funcs_p->_timer_done(&g_pm.timer1096);
        g_osi_funcs_p->_timer_done(&g_pm.twt_keep_alive_timer);
        hal_set_sta_tsf_wakeup(true);
        g_pm.byte0 = 0;
    }
}

void pm_set_sleep_type(int type)
{
    int old;

    WIFI_LOGI(76, WIFI_LOG_MODULE_6, PM_LOG_SUBMODULE, "Set ps type: %d, coexist: %d\n", type,
              g_osi_funcs_p->_coex_status_get());
    if (type == WIFI_PS_NONE && g_osi_funcs_p->_coex_status_get())
        WIFI_LOGI(77, WIFI_LOG_MODULE_6, PM_LOG_SUBMODULE,
                  "Coexist!!! Wi-Fi station would only keep waked when available\n");

    if (g_pm.byte14 && g_pm.sleep_type != type)
        pm_update_at_next_beacon();

    old = g_pm.sleep_type;
    g_pm.sleep_type = type;
    if (pm_is_twt_start() && type == WIFI_PS_NONE) {
        g_pm.byte1040 = 1;
        ieee80211_twt_teardown_all();
    }

    if (g_pm.byte14 && g_osi_funcs_p->_coex_status_get() != 1) {
        if (old == WIFI_PS_NONE) {
            if (type == WIFI_PS_MIN_MODEM || type == WIFI_PS_MAX_MODEM)
                pm_enable_active_timer();
        } else if (type == WIFI_PS_NONE && (old == WIFI_PS_MIN_MODEM || old == WIFI_PS_MAX_MODEM)) {
            if (g_pm.state) {
                pm_dream();
                pm_set_state(PM_STATE_WAKED);
                pm_go_to_wake(0, 0);
            }
            pm_disable_active_timer();
        }
    }

    pm_coex_pwr_update();
}

int pm_get_sleep_type(void)
{
    return g_pm.sleep_type;
}

void pm_beacon_monitor_configure(const wifi_beacon_monitor_config_t *config)
{
    g_pm_cfg.beacon_monitor_enable = config->enable;
    if (!config->enable)
        return;

    g_pm_cfg.beacon_loss_timeout = config->loss_timeout;
    g_pm_cfg.beacon_loss_threshold = config->loss_threshold;
    g_pm_cfg.beacon_delta_intr_early = config->delta_intr_early;
    g_pm_cfg.beacon_delta_loss_timeout = config->delta_loss_timeout;
    g_pm_cfg.beacon_abort = config->beacon_abort;
    g_pm_cfg.broadcast_wakeup = config->broadcast_wakeup;
    g_pm_cfg.tsf_time_sync_deviation = config->tsf_time_sync_deviation;
    g_pm_cfg.modem_state_consecutive = config->modem_state_consecutive;
    g_pm_cfg.beacon_drop = config->beacon_drop;
}

void pm_update_modem_sleep_default_params(void)
{
    g_pm_cfg.word8 = 220;
}

void pm_update_light_sleep_default_params(int min_freq_mhz, int max_freq_mhz)
{
    g_pm_cfg.word8 = 220;
    if (min_freq_mhz == 40)
        g_pm_cfg.word44 = 124;

    switch (max_freq_mhz) {
    case 80:
        g_pm_cfg.word8 = 70;
        g_pm_cfg.word80 = 150;
        break;
    case 160:
        g_pm_cfg.word8 = 70;
        g_pm_cfg.word80 = 120;
        break;
    }
}

void pm_set_sleep_min_active_time(uint32_t time)
{
    g_pm_cfg.sleep_min_active_time = time;
}

void pm_set_keep_alive_time(uint32_t time)
{
    g_pm_cfg.keep_alive_time = time;
}

uint32_t pm_get_keep_alive_time(void)
{
    return g_pm_cfg.keep_alive_time;
}

void pm_set_sleep_wait_broadcast_data_time(uint32_t time)
{
    g_pm_cfg.wait_broadcast_data_time = time;
}

void pm_scan_lock(void)
{
}

void pm_scan_unlock(void)
{
}

void pm_try_scan_unlock(void)
{
}

void pm_force_scan_unlock(void)
{
}

uint32_t pm_get_idle_wait_time(void)
{
    return 0;
}

bool pm_enable_sta_disconnected_power_management(bool enable)
{
    if (g_pm.disconnected_state > 1 || g_pm.byte14)
        return false;

    if (enable)
        g_pm.disconnected_state = 1;
    else
        g_pm.disconnected_state = 0;

    return true;
}

void pm_register_connectionless_wake_window(uint16_t *window)
{
    struct pm_connectionless_window *node, *prev;
    struct pm_connectionless_window head;

    if (!window)
        return;
    if (!*window)
        return;

    node = g_osi_funcs_p->_wifi_malloc(sizeof(*node));
    if (!node)
        return;

    node->window = window;
    node->next = NULL;
    head.next = g_pm.connectionless_wake_window;
    prev = &head;
    while (prev->next) {
        if (*prev->next->window < *window) {
            node->next = prev->next;
            break;
        }
        prev = prev->next;
    }
    prev->next = node;
    g_pm.connectionless_wake_window = head.next;
    pm_update_by_connectionless_status();
    if (!g_pm.byte14) {
        pm_on_coex_schm_status_config(0);
        if (g_osi_funcs_p->_coex_status_get())
            pm_coex_schm_process_restart();
    }
}

void pm_unregister_connectionless_wake_window(uint16_t *window)
{
    struct pm_connectionless_window *prev;
    struct pm_connectionless_window head;

    if (!window)
        return;

    head.next = g_pm.connectionless_wake_window;
    prev = &head;
    while (prev->next) {
        struct pm_connectionless_window *node = prev->next;

        if (node->window == window) {
            prev->next = node->next;
            g_osi_funcs_p->_free(node);
            break;
        }
        prev = node;
    }
    g_pm.connectionless_wake_window = head.next;
    pm_update_by_connectionless_status();
    if (!g_pm.byte14) {
        pm_on_coex_schm_status_config(0);
        if (g_osi_funcs_p->_coex_status_get())
            pm_coex_schm_process_restart();
    }
}

void pm_connectionless_module_set_wake_interval(uint16_t interval)
{
    g_pm.connectionless_wake_interval = interval;
    pm_update_by_connectionless_status();
}

bool pm_is_hw_beacon_filter_active(void)
{
    if (!g_pm.byte14)
        return false;

    return g_pm_cfg.beacon_filter_enable;
}

IRAM_SECTION(78) void pm_clear_wakeup_signal(void)
{
    hal_tsf_clear_soc_wakeup_request();
    pwr_hal_clear_mac_modem_state_wakeup_protect_signal();
    WIFI_PWR_REG_010 |= WIFI_PWR_REG_010_BIT0_M;
}

void pm_stop(void)
{
    if (!g_pm.byte14)
        return;

    hal_pm_unblock_txq();
    pm_disable_sleep_delay_timer();
    pm_disable_active_timer();
    hal_disable_sta_tbtt();
    hal_set_sta_tsf_wakeup(false);
    pm_clear_wakeup_signal();
    if (g_pm_cfg.beacon_filter_enable)
        hal_disable_sta_beacon_filter();
    pm_coex_update_rx_beacon_pti(false);
    g_osi_funcs_p->_timer_disarm(&g_pm.dream_timer);
    g_pm.aid = 0;

    if (g_pm.state != PM_STATE_WAKED) {
        pm_dream();
        pm_set_state(PM_STATE_WAKED);
        ppProcessWaitingQueue();
    }

    WIFI_LOGI(74, WIFI_LOG_MODULE_6, PM_LOG_SUBMODULE, "pm stop, total sleep time: %llu us / %llu us\n", g_pm.time152,
              g_osi_funcs_p->_esp_timer_get_time() - g_pm.time144);

    if (g_pm.sending_probe)
        pm_wake_done();

    g_pm.dtim_period = 1;
    g_pm.in_wifi_slice = true;
    g_pm.byte27 = false;
    g_pm.beacon_monitor.loss_count = 0;
    g_pm.beacon_monitor.loss_threshold = 3;
    g_pm.sending_probe = false;
    g_pm.byte17 = 0;
    g_pm.byte14 = false;
    g_pm.beacon_monitor.enable = false;
    g_pm.beacon_monitor.byte25 = 0;
    g_pm.byte449 = false;
    g_pm.byte1068 = 0;
    pm_mac_force_disable_modem_state();
    g_pm.modem_state = PM_MODEM_STATE_SOC;
    g_pm.tsf = 0;
    g_pm.rf_ctrl_wait_cycles = 0;
    g_pm.sleep_limit = 0;
    pm_coex_pwr_update();
    pm_on_coex_schm_status_config(0);

    if (g_osi_funcs_p->_coex_status_get())
        pm_coex_schm_process_restart();

    if (ptr_beacon_offset_funcs->deinit)
        ptr_beacon_offset_funcs->deinit();

    if (g_pm.disconnected_state) {
        g_pm.disconnected_state = PM_DISCONNECTED_WAKE;
        if (!g_pm.wake_cnt)
            pm_enable_disconnected_sleep_delay_timer();
    }

    pm_update_by_connectionless_status();

    if (g_mesh_is_started && !g_mesh_is_root && g_mesh_init_ps_type) {
        uint64_t total = g_osi_funcs_p->_esp_timer_get_time() - g_pm.time144;

        WIFI_LOGI(75, WIFI_LOG_MODULE_6, PM_LOG_SUBMODULE,
                  "(mesh)pm stop, sleep:%lld secs, total:%lld secs, current active set:%d, running:%.02f",
                  g_pm.time152 >> 20, total >> 20, esp_mesh_get_running_active_duty_cycle(),
                  (float)g_pm.time152 / (float)total);
        ieee80211_hostapd_beacon_txcb(NULL);
    }

    g_pm_cfg.bss_max_idle_enable = false;
}

void pm_attach(void)
{
    memset(&g_pm, 0, sizeof(g_pm));
    g_pm.sleep_type = 1;
    pm_set_state(PM_STATE_WAKED);
    g_pm.word44 = g_pm_cfg.word8;
    g_pm.word48 = g_pm_cfg.light_sleep_wake_ahead_time;
    g_pm.word60 = g_pm_cfg.word20;
    g_pm.dtim_period = 1;
    g_pm.listen_interval = 1;
    g_pm.beacon_interval = 100 * 1024;
    g_pm.active_time = g_pm_cfg.sleep_min_active_time;
    g_pm.coex_period = 1;
    g_pm.in_wifi_slice = true;
    g_pm.byte27 = false;
    g_pm.dream_time = g_pm_cfg.wait_broadcast_data_time;
    g_pm.sleep_delay_time = g_pm_cfg.word36;
    g_pm.on_channel = true;
    g_pm.beacon_monitor.loss_count = 0;
    g_pm.beacon_monitor.loss_threshold = 3;
    g_pm.word72 = 0;
    g_pm.noise_check_enable = false;
    g_pm.beacon_monitor.byte25 = 0;
    g_pm.beacon_monitor.delta_intr_early = 0;
    g_pm.beacon_monitor.delta_loss_timeout = 0;
    g_pm.tbtt_quick_wake = false;

    ppRegisterTxCallback(pm_send_sleep_null_cb, 5, false);
    ppRegisterTxCallback(pm_send_wake_null_cb, 6, false);
    g_osi_funcs_p->_timer_setfn(&g_pm.dream_timer, pm_dream_timeout, NULL);
    g_osi_funcs_p->_timer_setfn(&g_pm.active_timer, pm_active_timeout, NULL);
    g_osi_funcs_p->_timer_setfn(&g_pm.sleep_delay_timer, pm_sleep_delay_timeout, NULL);
    g_osi_funcs_p->_timer_setfn(&g_pm.wifi_slice_timer, pm_coex_slice_wifi_timeout, NULL);
    g_osi_funcs_p->_timer_setfn(&g_pm.disconnected_sleep_delay_timer, pm_disconnected_sleep_delay_timeout, NULL);
    g_osi_funcs_p->_timer_setfn(&g_pm.connectionless_wake_window_timer, pm_connectionless_wake_interval_timeout, NULL);
    g_osi_funcs_p->_timer_setfn(&g_pm.connectionless_wake_interval_timer, pm_connectionless_wake_window_timeout, NULL);
    g_osi_funcs_p->_timer_setfn(&g_pm.beacon_monitor.timer, pm_beacon_monitor_timeout, &g_pm);
    g_osi_funcs_p->_timer_setfn(&g_pm.keep_alive_timer, pm_keep_alive_timeout, NULL);
    g_osi_funcs_p->_timer_setfn(&g_pm.timer1096, pm_coex_restart_timeout, NULL);
    g_osi_funcs_p->_timer_setfn(&g_pm.twt_keep_alive_timer, pm_twt_keep_alive_timeout, NULL);
    g_pm.time424 = 0;
    g_pm.disconnected_state = 0;
    g_pm.connectionless_wake_interval = 0;

    g_osi_funcs_p->_wifi_clock_enable();
    g_pm.modem_state = 3;
    pm_mac_try_enable_modem_state(&g_pm);
    hal_set_sta_tsf_wakeup(false);
    pm_clear_wakeup_signal();
    g_osi_funcs_p->_wifi_clock_disable();
    g_pm.byte1069 = true;
    g_pm.byte0 = 1;
}

WIFI_SLP_RX_IRAM_SECTION(79) void pm_set_beacon_duration(uint32_t duration)
{
    if (g_pm.beacon_duration == duration)
        return;

    if (!g_pm.beacon_duration)
        pm_on_sample_beacon();
    WIFI_LOGD(80, WIFI_LOG_MODULE_WIFI, PM_LOG_SUBMODULE, "bcnd: %lu -> %lu", g_pm.beacon_duration, duration);
    g_pm.beacon_duration = duration;
}

uint32_t pm_get_beacon_duration(void)
{
    return g_pm.beacon_duration;
}

void pm_beacon_add_total_counter(void)
{
    g_pm.beacon_total_count++;
    if (ptr_beacon_offset_funcs->add_total_counter)
        ptr_beacon_offset_funcs->add_total_counter();
}

WIFI_SLP_RX_IRAM_SECTION(58) void pm_tbtt_process(int *twt_index)
{
    uint64_t now = g_osi_funcs_p->_esp_timer_get_time();
    bool byte19;
    uint64_t interval;
    int twt;

    pm_check_state();
    if (!g_pm.byte14) {
        g_osi_funcs_p->_timer_disarm(&g_pm.wifi_slice_timer);
        g_pm.in_wifi_slice = true;
        hal_pm_unblock_txq();
        pm_clear_wakeup_signal();
        return;
    }

    if (pm_beacon_miss_exceeded_wakeup_disabled() && pwr_hal_get_mac_modem_beacon_miss_limit_exceeded_status() &&
        g_pm.modem_state == PM_MODEM_STATE_MODEM) {
        pm_clear_wakeup_signal();
        pwr_hal_clear_mac_modem_rx_beacon_miss_counter();
        pwr_hal_clear_mac_modem_beacon_miss_intr_filter();
        return;
    }

    byte19 = g_pm.byte19;
    if (!pm_is_twt_start())
        g_pm.byte19 = true;
    pm_save_tbtt_info(&g_pm);

    if (g_pm_cfg.beacon_monitor_enable && !g_pm.tbtt_quick_wake && g_pm.byte14 &&
        g_pm.tbtt_count < g_pm.beacon_miss_limit) {
        if (!ptr_beacon_offset_funcs->is_sampling || !ptr_beacon_offset_funcs->is_sampling())
            pm_beacon_add_total_counter();
    }

    if (!pm_enable_beacon_monitor_timer(&g_pm)) {
        if (!g_pm_cfg.beacon_monitor_enable || g_pm.tbtt_quick_wake || !g_pm.byte14 ||
            pm_beacon_monitor_tbtt_allowed(&g_pm)) {
            if (g_osi_funcs_p->_coex_status_get() && pm_coex_schm_overall_period_get() != 1)
                pm_beacon_monitor_tbtt_start(&g_pm);
        }
    }

    wifi_gpio_debug(0, 2);
    if (g_pm.state == PM_STATE_SLEEP) {
        pm_dream();
        g_pm.byte20 = false;
        g_pm_cnt.tbttdrm++;
    }

    if (!(byte19 || (g_osi_funcs_p->_coex_status_get() && g_pm.byte1129)) || !g_pm.on_channel)
        g_pm.last_tbtt_time = WIFI_PWR_NOW_REG;

    twt = twt_index ? *twt_index : 2;
    if (pm_is_twt_start() && twt != 2)
        pm_twt_process(twt, true);

    g_pm.noise_check_count++;
    g_pm_cnt.tbtt++;
    pm_coex_tbtt_process(now);
    pm_noise_check();
    if (pm_mesh_set_next_tbtt())
        return;

    pm_set_next_tbtt();
    if (g_pm.tbtt_quick_wake && g_pm.on_channel && !g_pm.sending_probe)
        pm_go_to_wake(0, 0);
    pm_update_params();
    if (!g_pm.byte400)
        pm_update_by_connectionless_status();
    pm_clear_wakeup_signal();

    if (pwr_hal_get_mac_modem_state_sleep_limit_exceeded_status())
        pwr_hal_clear_mac_modem_rx_beacon_sleep_counter();

    if (pwr_hal_get_mac_modem_beacon_miss_limit_exceeded_status()) {
        pwr_hal_clear_mac_modem_rx_beacon_miss_counter();
        if (pm_beacon_miss_exceeded_wakeup_disabled())
            pwr_hal_clear_mac_modem_beacon_miss_intr_filter();
    }

    g_pm.force_soc_wakeup = false;

    if (g_pm.sleep_type == WIFI_PS_NONE)
        interval = g_pm.beacon_interval;
    else if (g_pm.sleep_type == WIFI_PS_MIN_MODEM)
        interval = g_pm.beacon_interval * g_pm.dtim_period;
    else if (g_pm.sleep_type == WIFI_PS_MAX_MODEM)
        interval = g_pm.beacon_interval * g_pm.listen_interval;
    else
        interval = g_pm.beacon_interval;

    bss_color_check_collision_status(interval);
}

WIFI_SLP_RX_IRAM_SECTION(41) void pm_beacon_monitor_tbtt_timeout_process(struct pm *pm)
{
    g_osi_funcs_p->_timer_disarm(pm->beacon_monitor.tbtt_timer);
    pm_tbtt_process(NULL);
}

WIFI_SLP_RX_IRAM_SECTION(65) void pm_on_tbtt(uint32_t events)
{
    if (!pm_is_twt_start() && (events & WIFI_PWR_TBTT_INT_M(0)))
        pm_tbtt_process(NULL);
}

WIFI_SLP_RX_IRAM_SECTION(66) void pm_on_tsf_timer(uint32_t events)
{
    if (pm_is_twt_start() || g_pm.byte451 || g_pm.byte741) {
        if (events & PM_TWT_TIMER_EVENTS)
            pm_twt_on_tsf_timer(events);
        return;
    }

    if (events & WIFI_PWR_TIMER_INT_M(0))
        pm_tbtt_process(NULL);
}

void pm_beacon_add_loss_counter(void)
{
    g_pm.beacon_loss_count++;
    if (ptr_beacon_offset_funcs->add_loss_counter)
        ptr_beacon_offset_funcs->add_loss_counter();
}

WIFI_SLP_RX_IRAM_SECTION(40) void pm_beacon_monitor_timeout_process(struct pm *pm)
{
    if (!g_pm_cfg.beacon_monitor_enable || pm->tbtt_quick_wake || !pm->byte14)
        return;

    pm_beacon_add_loss_counter();
    if (pm->state == PM_STATE_DREAM && pm->beacon_monitor.loss_count++ < pm->beacon_monitor.loss_threshold) {
        pm->byte19 = false;
        pm->beacon_monitor.byte25 = pm->beacon_monitor.delta_loss_timeout * pm->beacon_monitor.loss_count;
        g_osi_funcs_p->_coex_wifi_release(0);
        hal_clear_rx_beacon_pti();
        pm_sleep();
    }
    wifi_gpio_debug(2, 2);
}

__attribute__((weak)) WIFI_SLP_RX_IRAM_SECTION(47) void pm_on_mac_modem_beacon_miss(uint32_t payload)
{
    if (g_pm_cfg.beacon_monitor_enable && !g_pm.tbtt_quick_wake) {
        if (g_pm.byte14 && g_pm.tbtt_count < g_pm.beacon_miss_limit)
            pm_beacon_add_loss_counter();
    }

    if (g_pm.byte14 && g_pm.state == PM_STATE_DREAM) {
        g_pm.byte19 = false;
        pm_sleep();
    }

    wifi_gpio_debug(2, 2);
}

void pm_beacon_loss_info_get(uint32_t *total, uint32_t *loss)
{
    *total = g_pm.beacon_total_count;
    *loss = g_pm.beacon_loss_count;
}

void pm_beacon_loss_info_clean(void)
{
    g_pm.beacon_loss_count = 0;
    g_pm.beacon_total_count = 0;
}

uint32_t pm_get_tx_blocks_retention_mask(void)
{
    uint32_t mask = ~0u;

    if (g_pm.byte14 && (!g_pm.on_channel || g_pm.byte1130))
        mask = ~PM_TX_BLOCKS_M;

    return mask;
}
