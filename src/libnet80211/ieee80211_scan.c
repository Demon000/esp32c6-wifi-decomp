#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "net80211_api.h"
#include "net80211_types.h"
#include "scan_types.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"
#include "wifi_osi.h"

#define SCAN_LOGD(n, format, ...) \
    WIFI_LOGD(n, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), format, ##__VA_ARGS__)

#define SCAN_LOGV(n, format, ...) \
    WIFI_LOG_AT(n, WIFI_LOG_VERBOSE, "verbose", WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), format, ##__VA_ARGS__)

#define SCAN_TIMER_SIG 7
#define SCAN_TIMER_INTER_CHAN 1
#define SCAN_TIMER_ENTER_OP_CHAN 2

#define SCAN_ACTIVE_TIME_MAX 1500
#define SCAN_PASSIVE_TIME_MAX 1500
#define SCAN_HOME_CHAN_DWELL_MIN 30
#define SCAN_HOME_CHAN_DWELL_MAX 150

#define SCAN_DEFAULT_ACTIVE_MAX 120
#define SCAN_DEFAULT_PASSIVE 360
#define SCAN_DEFAULT_HOME_CHAN_DWELL 30

#define IC_FLAGS_BIT14 BIT(14)

extern struct scan_ctx *g_scan;
extern void *g_wifi_global_lock;

struct scan_ctx gScanStruct;

wifi_scan_default_params_t app_scan_params;

uint16_t scannum;

bool connect_scan_flag;

int ieee80211_timer_process(uint32_t sig, uint8_t type, void *arg);
bool ppCheckTxIdle(int arg);
int scan_start(void *arg, int type, int arg2, int arg3);

void ieee80211_scan_deattach(void)
{
    g_osi_funcs_p->_timer_done(&g_scan->inter_chan_timer);
    g_osi_funcs_p->_timer_done(&g_scan->oper_chan_timer);
}

uint16_t scan_get_apnum(void)
{
    return scannum;
}

void scan_set_current_scan_times(const wifi_scan_time_t *time, uint8_t home_chan_dwell_time)
{
    uint32_t act_max = time->active.max;
    uint32_t act_min = time->active.min;
    uint32_t passive = time->passive;
    uint32_t max = app_scan_params.scan_time.active.max;
    uint32_t min = app_scan_params.scan_time.active.min;

    if (act_max >= 1 && act_max <= SCAN_ACTIVE_TIME_MAX)
        max = act_max;
    else if (act_max > SCAN_ACTIVE_TIME_MAX)
        max = SCAN_ACTIVE_TIME_MAX;

    if (act_min) {
        if (act_min < max)
            min = act_min;
        else if (act_min > SCAN_ACTIVE_TIME_MAX && act_max == SCAN_ACTIVE_TIME_MAX)
            min = SCAN_ACTIVE_TIME_MAX;
    }

    g_scan->act_max = max;
    g_scan->act_min = min;

    if (passive >= 1 && passive <= SCAN_PASSIVE_TIME_MAX)
        g_scan->passive = passive;
    else if (passive > SCAN_PASSIVE_TIME_MAX)
        g_scan->passive = SCAN_PASSIVE_TIME_MAX;

    if (home_chan_dwell_time >= SCAN_HOME_CHAN_DWELL_MIN && home_chan_dwell_time <= SCAN_HOME_CHAN_DWELL_MAX)
        g_scan->home_chan_dwell_time = home_chan_dwell_time;
    else if (home_chan_dwell_time > SCAN_HOME_CHAN_DWELL_MAX)
        g_scan->home_chan_dwell_time = SCAN_HOME_CHAN_DWELL_MAX;
}

void scan_pm_channel_op_cb(void)
{
    if (!(g_scan->byte70 & 1))
        return;

    g_osi_funcs_p->_timer_disarm(&g_scan->inter_chan_timer);
    g_osi_funcs_p->_timer_arm(&g_scan->inter_chan_timer, 0, false);
}

void scan_add_bssid(const uint8_t *bssid)
{
    struct scan_ctx *scan = g_scan;

    memcpy(scan->bssid, bssid, sizeof(scan->bssid));
    scan->bssid_set = 1;
}

void scan_remove_bssid(void)
{
    g_scan->bssid_set = 0;
}

void scan_set_act_duration(uint32_t min, uint32_t max)
{
    g_scan->act_min = min;
    g_scan->act_max = max;
}

void scan_set_pas_duration(uint32_t passive)
{
    g_scan->passive = passive;
}

void scan_set_home_chan_dwell_time(uint8_t time)
{
    g_scan->home_chan_dwell_time = time;
}

void scan_add_probe_ssid(uint32_t idx, const uint8_t *ssid, uint32_t len, uint8_t type)
{
    if (idx > 2)
        return;

    if (type == 1) {
        if (!ssid || len > sizeof(g_scan->probe_ssid[0].ssid))
            return;

        g_scan->probe_ssid[idx].len = len;
        memset(g_scan->probe_ssid[idx].ssid, 0, sizeof(g_scan->probe_ssid[idx].ssid));
        memcpy(g_scan->probe_ssid[idx].ssid, ssid, len);
    }

    g_scan->probe_ssid_type[idx] = type;
}

void scan_remove_probe_ssid(uint32_t idx)
{
    if (idx > 2)
        return;

    g_scan->probe_ssid_type[idx] = 0;
    g_scan->probe_ssid[idx].len = 0;
}

void scan_set_desChan(uint8_t chan)
{
    g_scan->des_chan = chan;
}

uint32_t scan_get_type(void)
{
    return g_scan->type;
}

void cannel_scan_connect_state(void)
{
    if (g_ic.ic_flags & IC_FLAGS_BIT14)
        g_ic.ic_flags &= ~IC_FLAGS_BIT14;
}

void scan_connect_state(void **arg)
{
    void *vap = *arg;

    if (!ppCheckTxIdle(1)) {
        g_ic.ic_flags &= ~IC_FLAGS_BIT14;
        scan_start(vap, 3, 0, 0);
    } else {
        g_ic.ic_flags |= IC_FLAGS_BIT14;
    }
}

bool scan_check_hidden(const uint8_t *ssid_ie)
{
    uint8_t len = ssid_ie[1];

    if (!len)
        return true;

    for (uint8_t i = 0; i < len; i++) {
        if (ssid_ie[2 + i])
            return false;
    }

    return true;
}

void scan_reset_cipher_and_akm(void)
{
    g_ic.byte664 = 0;
    g_ic.sta_sae_pk = 0;
    g_ic.byte516 = 1;
    g_ic.sta_authmode = 1;
    g_ic.sta_pairwise_cipher = 0;
    g_ic.sta_group_cipher = 0;
    g_ic.sta_pmf_enabled = 0;
    g_ic.sta_mgmt_group_cipher = 0;
}

int cnx_get_authtype_strength(uint32_t authmode)
{
    switch (authmode) {
    case WIFI_AUTH_OPEN:
        return 0;
    case WIFI_AUTH_WEP:
        return 1;
    case WIFI_AUTH_WPA_PSK:
        return 2;
    case WIFI_AUTH_WPA2_PSK:
    case WIFI_AUTH_WPA_WPA2_PSK:
        return 4;
    case WIFI_AUTH_ENTERPRISE:
        return 6;
    case WIFI_AUTH_WPA3_PSK:
    case WIFI_AUTH_WPA2_WPA3_PSK:
        return 7;
    case WIFI_AUTH_WAPI_PSK:
        return 5;
    case WIFI_AUTH_OWE:
        return 3;
    case WIFI_AUTH_WPA3_ENT_192:
        return 9;
    case WIFI_AUTH_DPP:
        return 7;
    case WIFI_AUTH_WPA3_ENTERPRISE:
    case WIFI_AUTH_WPA2_WPA3_ENTERPRISE:
        return 8;
    case WIFI_AUTH_WPA_ENTERPRISE:
        return 5;
    case WIFI_AUTH_UNKNOWN:
        return -1;
    default:
        return -1;
    }
}

void free_bss_info(struct scan_bss *bss)
{
    if (!bss) {
        SCAN_LOGD(92, "bss is NULL");
        return;
    }

    if (bss->buf52)
        g_osi_funcs_p->_free(bss->buf52);
    if (bss->buf56)
        g_osi_funcs_p->_free(bss->buf56);
    g_osi_funcs_p->_free(bss);
}

void clear_bss_queue(void)
{
    struct scan_bss *bss;

    SCAN_LOGD(93, "clear scan ap list");
    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    while ((bss = g_ic.bss_queue.stqh_first)) {
        g_ic.bss_queue.stqh_first = bss->next;
        if (!g_ic.bss_queue.stqh_first)
            g_ic.bss_queue.stqh_last = &g_ic.bss_queue.stqh_first;
        free_bss_info(bss);
    }

    scannum = 0;
    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
}

bool check_bss_queue(const uint8_t *bssid)
{
    struct scan_bss *bss;

    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    for (bss = g_ic.bss_queue.stqh_first; bss; bss = bss->next) {
        if (!memcmp(bss->bssid, bssid, sizeof(bss->bssid))) {
            g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
            return true;
        }
    }

    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);

    return false;
}

void scan_set_scan_id(uint32_t id)
{
    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    g_scan->scan_id = id;
    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);

    SCAN_LOGV(122, "set_scan_id=%d", g_scan->scan_id);
}

uint8_t scan_get_scan_id(void)
{
    uint8_t id;

    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    id = g_scan->scan_id;
    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);

    SCAN_LOGV(123, "get_scan_id=%d", g_scan->scan_id);

    return id;
}
