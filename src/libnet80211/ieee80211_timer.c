#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "net80211_api.h"
#include "net80211_types.h"
#include "wifi_log.h"
#include "wifi_osi.h"

#define TIMER_SUBMODULE WIFI_LOG_SUBMODULE(16)

#define TIMER_LOG_DESTROYED(n, mode) \
    WIFI_LOGI(n, WIFI_LOG_MODULE_WIFI, TIMER_SUBMODULE, "%s mode switch cause " mode " destroyed", __FUNCTION__)

#define IEEE80211_TIMER_NUM 35

/* A timer expiry posted to the Wi-Fi task. */
struct ieee80211_timer_event {
    uint8_t type;
    void *arg;
};

struct ieee80211_timer_info {
    uint8_t type;
    bool (*handler)(struct ieee80211_timer_event *ev);
};

void ieee80211_ampdu_age_all(void *arg);
void addba_timeout_process(void *arg);
uint32_t cnx_csa_fn_process(void);
void ieee80211_ftm_sess_timeout_process(void *arg);
void ieee80211_ftm_req_timeout_process(void *arg);
void ieee80211_tx_ftm_msmt_process(void *arg);
void ieee80211_send_ftmr_process(void *arg);
void ap_try_sa_query_process(void *arg);
void ap_sa_query_timeout_process(void *arg);
void esp_sta_reset_rmac_process(void);
void send_wake_null_timeout_process(void);
void cnx_connect_next_ap_timeout_process(void);
void btwt_setup_dwell_timeout_fn_process(void *arg);
void btwt_setup_timeout_fn_process(void *arg);
void itwt_information_timeout_fn_process(void *arg);
void itwt_probe_timeout_fn_process(void *arg);
void itwt_setup_dwell_timeout_fn_process(const uint8_t *dialog_token);
void itwt_setup_timeout_fn_process(void *arg);
void cnx_sta_color_change_fn_process(void *arg);
void sta_retry_assoc(void);
void sta_sa_query_process_timeout(void);
void sta_try_sa_query_process(void);
void cnx_assoc_timeout_process(void);
void cnx_auth_timeout_process(void);
void chm_end_op_timeout_process(void *arg);
void cnx_handshake_timeout_process(void);
void cnx_beacon_timeout_process(void);
void mgd_probe_send_timeout_process(void);
void scan_enter_oper_channel_process(void *arg);
void scan_inter_channel_timeout_process(void *arg);
void hostap_handle_timer_process(void *arg);
void ieee80211_hostap_send_beacon_process(void *arg);
int wifi_api_lock(void);
void wifi_api_unlock(void);
int wifi_get_init_state(void);
bool pp_post(uint32_t sig, uint32_t par);

static bool ieee80211_timer_connect(struct ieee80211_timer_event *ev)
{
    return true;
}

static bool ieee80211_ampdu_age_handle(struct ieee80211_timer_event *ev)
{
    ieee80211_ampdu_age_all(ev->arg);

    return true;
}

static bool ieee80211_addba(struct ieee80211_timer_event *ev)
{
    addba_timeout_process(ev->arg);

    return true;
}

static bool ieee80211_csa(struct ieee80211_timer_event *ev)
{
    if (!g_ic.byte495)
        return false;

    cnx_csa_fn_process();

    return true;
}

static bool ieee80211_ftm_sess_timeout(struct ieee80211_timer_event *ev)
{
    ieee80211_ftm_sess_timeout_process(ev->arg);

    return true;
}

static bool ieee80211_ftm_req_timeout(struct ieee80211_timer_event *ev)
{
    ieee80211_ftm_req_timeout_process(ev->arg);

    return true;
}

static bool ieee80211_tx_ftm_msmt(struct ieee80211_timer_event *ev)
{
    ieee80211_tx_ftm_msmt_process(ev->arg);

    return true;
}

static bool ieee80211_send_ftmr(struct ieee80211_timer_event *ev)
{
    ieee80211_send_ftmr_process(ev->arg);

    return true;
}

__attribute__((weak)) bool ieee80211_ap_try_sa_query(struct ieee80211_timer_event *ev)
{
    if (!g_ic.ic_vap[NET80211_IF_AP]) {
        TIMER_LOG_DESTROYED(17, "ap");
        return false;
    }

    ap_try_sa_query_process(ev->arg);

    return true;
}

__attribute__((weak)) bool ieee80211_ap_sa_query_timeout(struct ieee80211_timer_event *ev)
{
    if (!g_ic.ic_vap[NET80211_IF_AP]) {
        TIMER_LOG_DESTROYED(18, "ap");
        return false;
    }

    ap_sa_query_timeout_process(ev->arg);

    return true;
}

static bool ieee80211_sta_reset_rmac(struct ieee80211_timer_event *ev)
{
    if (!g_ic.ic_vap[NET80211_IF_STA]) {
        TIMER_LOG_DESTROYED(28, "sta");
        return false;
    }

    esp_sta_reset_rmac_process();

    return true;
}

static bool ieee80211_send_wake_null(struct ieee80211_timer_event *ev)
{
    if (!g_ic.ic_vap[NET80211_IF_STA]) {
        TIMER_LOG_DESTROYED(27, "sta");
        return false;
    }

    send_wake_null_timeout_process();

    return true;
}

static bool ieee80211_cnx_connect_next_ap(struct ieee80211_timer_event *ev)
{
    if (!g_ic.ic_vap[NET80211_IF_STA]) {
        TIMER_LOG_DESTROYED(26, "sta");
        return false;
    }

    cnx_connect_next_ap_timeout_process();

    return true;
}

static bool ieee80211_btwt_setup_dwell(struct ieee80211_timer_event *ev)
{
    if (!g_ic.ic_vap[NET80211_IF_STA]) {
        TIMER_LOG_DESTROYED(25, "sta");
        return false;
    }

    btwt_setup_dwell_timeout_fn_process(ev->arg);

    return true;
}

static bool ieee80211_btwt_setup_timeout(struct ieee80211_timer_event *ev)
{
    if (!g_ic.ic_vap[NET80211_IF_STA]) {
        TIMER_LOG_DESTROYED(24, "sta");
        return false;
    }

    btwt_setup_timeout_fn_process(ev->arg);

    return true;
}

static bool ieee80211_itwt_information_timeout(struct ieee80211_timer_event *ev)
{
    if (!g_ic.ic_vap[NET80211_IF_STA]) {
        TIMER_LOG_DESTROYED(23, "sta");
        return false;
    }

    itwt_information_timeout_fn_process(ev->arg);

    return true;
}

static bool ieee80211_itwt_probe(struct ieee80211_timer_event *ev)
{
    if (!g_ic.ic_vap[NET80211_IF_STA]) {
        TIMER_LOG_DESTROYED(22, "sta");
        return false;
    }

    itwt_probe_timeout_fn_process(ev->arg);

    return true;
}

static bool ieee80211_itwt_setup_dwell(struct ieee80211_timer_event *ev)
{
    if (!g_ic.ic_vap[NET80211_IF_STA]) {
        TIMER_LOG_DESTROYED(21, "sta");
        return false;
    }

    itwt_setup_dwell_timeout_fn_process(ev->arg);

    return true;
}

static bool ieee80211_itwt_setup_timeout(struct ieee80211_timer_event *ev)
{
    if (!g_ic.ic_vap[NET80211_IF_STA]) {
        TIMER_LOG_DESTROYED(20, "sta");
        return false;
    }

    itwt_setup_timeout_fn_process(ev->arg);

    return true;
}

static bool ieee80211_color_change(struct ieee80211_timer_event *ev)
{
    if (!g_ic.ic_vap[NET80211_IF_STA]) {
        TIMER_LOG_DESTROYED(19, "sta");
        return false;
    }

    cnx_sta_color_change_fn_process(ev->arg);

    return true;
}

static bool ieee80211_sta_retry_assoc(struct ieee80211_timer_event *ev)
{
    if (!g_ic.ic_vap[NET80211_IF_STA]) {
        TIMER_LOG_DESTROYED(16, "sta");
        return false;
    }

    sta_retry_assoc();

    return true;
}

static bool ieee80211_sta_sa_query_timeout(struct ieee80211_timer_event *ev)
{
    if (!g_ic.ic_vap[NET80211_IF_STA]) {
        TIMER_LOG_DESTROYED(15, "sta");
        return false;
    }

    sta_sa_query_process_timeout();

    return true;
}

static bool ieee80211_sta_try_sa_query(struct ieee80211_timer_event *ev)
{
    if (!g_ic.ic_vap[NET80211_IF_STA]) {
        TIMER_LOG_DESTROYED(14, "sta");
        return false;
    }

    sta_try_sa_query_process();

    return true;
}

static bool ieee80211_assoc(struct ieee80211_timer_event *ev)
{
    if (!g_ic.ic_vap[NET80211_IF_STA]) {
        TIMER_LOG_DESTROYED(12, "sta");
        return false;
    }

    cnx_assoc_timeout_process();

    return true;
}

static bool ieee80211_auth(struct ieee80211_timer_event *ev)
{
    if (!g_ic.ic_vap[NET80211_IF_STA]) {
        TIMER_LOG_DESTROYED(11, "sta");
        return false;
    }

    cnx_auth_timeout_process();

    return true;
}

static bool ieee80211_chm_dwell(struct ieee80211_timer_event *ev)
{
    if (!g_ic.ic_vap[NET80211_IF_STA]) {
        TIMER_LOG_DESTROYED(9, "sta");
        return false;
    }

    chm_end_op_timeout_process(ev->arg);

    return true;
}

static bool ieee80211_handshake(struct ieee80211_timer_event *ev)
{
    if (!g_ic.ic_vap[NET80211_IF_STA]) {
        TIMER_LOG_DESTROYED(8, "sta");
        return false;
    }

    cnx_handshake_timeout_process();

    return true;
}

static bool ieee80211_beacon(struct ieee80211_timer_event *ev)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_STA];

    if (!vap) {
        TIMER_LOG_DESTROYED(6, "sta");
        return false;
    }

    if (!vap->iv_bss) {
        WIFI_LOGI(7, WIFI_LOG_MODULE_WIFI, TIMER_SUBMODULE, "sta has disconnected from AP", __FUNCTION__);
        return false;
    }

    cnx_beacon_timeout_process();

    return true;
}

static bool ieee80211_probe_send(struct ieee80211_timer_event *ev)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_STA];

    if (!vap) {
        TIMER_LOG_DESTROYED(4, "sta");
        return false;
    }

    if (!vap->iv_bss) {
        WIFI_LOGI(5, WIFI_LOG_MODULE_WIFI, TIMER_SUBMODULE, "sta has disconnected from AP", __FUNCTION__);
        return false;
    }

    mgd_probe_send_timeout_process();

    return true;
}

static bool ieee80211_scan_enter_op_chan(struct ieee80211_timer_event *ev)
{
    if (!g_ic.ic_vap[NET80211_IF_STA]) {
        TIMER_LOG_DESTROYED(3, "sta");
        return false;
    }

    scan_enter_oper_channel_process(ev->arg);

    return true;
}

static bool ieee80211_scan_inter_chan(struct ieee80211_timer_event *ev)
{
    if (!g_ic.ic_vap[NET80211_IF_STA]) {
        TIMER_LOG_DESTROYED(2, "sta");
        return false;
    }

    scan_inter_channel_timeout_process(ev->arg);

    return true;
}

static bool ieee80211_hostap_handle(struct ieee80211_timer_event *ev)
{
    if (!g_ic.ic_vap[NET80211_IF_AP]) {
        TIMER_LOG_DESTROYED(13, "ap");
        return false;
    }

    hostap_handle_timer_process(ev->arg);

    return true;
}

static bool ieee80211_send_beacon(struct ieee80211_timer_event *ev)
{
    if (!g_ic.ic_vap[NET80211_IF_AP]) {
        TIMER_LOG_DESTROYED(10, "ap");
        return false;
    }

    ieee80211_hostap_send_beacon_process(NULL);

    return true;
}

struct ieee80211_timer_info g_timer_info[IEEE80211_TIMER_NUM] = {
    { 0, ieee80211_timer_connect },
    { 1, ieee80211_scan_inter_chan },
    { 2, ieee80211_scan_enter_op_chan },
    { 3, ieee80211_csa },
    { 4, ieee80211_probe_send },
    { 5, ieee80211_beacon },
    { 6, ieee80211_handshake },
    { 8, ieee80211_chm_dwell },
    { 9, NULL },
    { 10, ieee80211_addba },
    { 11, ieee80211_auth },
    { 12, NULL },
    { 13, ieee80211_assoc },
    { 14, ieee80211_sta_try_sa_query },
    { 15, ieee80211_sta_sa_query_timeout },
    { 24, ieee80211_ap_sa_query_timeout },
    { 23, ieee80211_ap_try_sa_query },
    { 16, ieee80211_sta_retry_assoc },
    { 17, NULL },
    { 18, ieee80211_ampdu_age_handle },
    { 25, ieee80211_color_change },
    { 26, ieee80211_itwt_setup_timeout },
    { 27, ieee80211_itwt_setup_dwell },
    { 28, ieee80211_itwt_probe },
    { 29, ieee80211_itwt_information_timeout },
    { 30, ieee80211_btwt_setup_timeout },
    { 31, ieee80211_btwt_setup_dwell },
    { 19, NULL },
    { 20, NULL },
    { 21, NULL },
    { 22, NULL },
    { 32, ieee80211_cnx_connect_next_ap },
    { 33, ieee80211_send_wake_null },
    { 34, ieee80211_sta_reset_rmac },
    { 0, NULL },
};

void ieee80211_register_ftm_timer(void)
{
    for (int i = 0; i < IEEE80211_TIMER_NUM; i++) {
        if (g_timer_info[i].type == 19)
            g_timer_info[i].handler = ieee80211_send_ftmr;
        if (g_timer_info[i].type == 20)
            g_timer_info[i].handler = ieee80211_tx_ftm_msmt;
        if (g_timer_info[i].type == 21)
            g_timer_info[i].handler = ieee80211_ftm_req_timeout;
        if (g_timer_info[i].type == 22)
            g_timer_info[i].handler = ieee80211_ftm_sess_timeout;
    }
}

void ieee80211_register_hostap_timer(void)
{
    for (int i = 0; i < IEEE80211_TIMER_NUM; i++) {
        if (g_timer_info[i].type == 9)
            g_timer_info[i].handler = ieee80211_send_beacon;
        if (g_timer_info[i].type == 12)
            g_timer_info[i].handler = ieee80211_hostap_handle;
    }
}

bool ieee80211_timer_do_process(struct ieee80211_timer_event *ev)
{
    uint8_t type;
    uint8_t i;

    if (!ev) {
        WIFI_LOGW(29, WIFI_LOG_MODULE_WIFI, TIMER_SUBMODULE, "timer e\n");
        return false;
    }

    type = ev->type;
    if (type < IEEE80211_TIMER_NUM && g_timer_info[type].type == type) {
        i = type;
    } else {
        for (i = 0; i < IEEE80211_TIMER_NUM; i++) {
            if (g_timer_info[i].type == type)
                break;
        }

        if (i == IEEE80211_TIMER_NUM) {
            WIFI_LOGW(30, WIFI_LOG_MODULE_WIFI, TIMER_SUBMODULE, "no timer handle\n");
            g_osi_funcs_p->_free(ev);
            return false;
        }
    }

    if (g_timer_info[i].handler)
        g_timer_info[i].handler(ev);

    g_osi_funcs_p->_free(ev);

    return true;
}

int ieee80211_timer_process(uint32_t sig, uint8_t type, void *arg)
{
    struct ieee80211_timer_event *ev;
    int ret;

    ret = wifi_api_lock();
    if (ret) {
        WIFI_LOGE(31, WIFI_LOG_MODULE_WIFI, TIMER_SUBMODULE, "timeout but fail to get lock, type=%d", type);
        return ret;
    }

    if (wifi_get_init_state() != 3) {
        wifi_api_unlock();
        WIFI_LOGE(32, WIFI_LOG_MODULE_WIFI, TIMER_SUBMODULE, "timeout when WiFi un-init, type=%d", type);
        return ESP_ERR_WIFI_NOT_INIT;
    }

    ev = g_osi_funcs_p->_wifi_malloc(sizeof(*ev));
    if (ev) {
        ev->type = type;
        ev->arg = arg;
        if (pp_post(sig, (uint32_t)ev)) {
            wifi_api_unlock();
            g_osi_funcs_p->_free(ev);
            WIFI_LOGE(33, WIFI_LOG_MODULE_6, TIMER_SUBMODULE, "fail to post timer, type=%d", type);
            return -1;
        }

        wifi_api_unlock();

        return 0;
    }

    wifi_api_unlock();
    WIFI_LOGE(34, WIFI_LOG_MODULE_6, TIMER_SUBMODULE, "fail to alloc timer, type=%d", type);

    return -1;
}
