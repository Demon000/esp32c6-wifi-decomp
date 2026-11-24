#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "ieee80211.h"
#include "net80211_api.h"
#include "net80211_types.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"
#include "wifi_osi.h"

#define CNX_LOGE(n, format, ...) \
    WIFI_LOGE(n, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), format, ##__VA_ARGS__)

#define CNX_LOGD(n, format, ...) \
    WIFI_LOGD(n, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), format, ##__VA_ARGS__)

#define IEEE80211_NODE_AUTH 0x0001

#define CNX_TIMER_SIG 7
#define CNX_TIMER_CSA 3
#define CNX_TIMER_PROBE_SEND 4
#define CNX_TIMER_BEACON 5
#define CNX_TIMER_HANDSHAKE 6
#define CNX_TIMER_AUTH 11
#define CNX_TIMER_ASSOC 13
#define CNX_TIMER_CONNECT_NEXT_AP 32

/* join_deny_flag bits. */
#define JOIN_DENY_TOOMANY_ENABLE 0x1
#define JOIN_DENY_TOOMANY 0x2
#define JOIN_DENY_STACONNECTED_EVENT 0x4

int ieee80211_timer_process(uint32_t sig, uint8_t type, void *arg);
void ieee80211_sta_new_state(struct ieee80211com *ic, int state, int arg);
void cnx_do_handoff(void);
uint64_t hal_get_tsf_time(uint32_t tsf);
bool pm_is_twt_start(void);
int ieee80211_setup_rateset(uint8_t *rs, const uint8_t *rates, const uint8_t *xrates, int flags);

static uint8_t join_deny_flag = JOIN_DENY_STACONNECTED_EVENT;

struct cnx_mgr g_cnxMgr;

bool ap_no_lr;

void cnx_connect_next_ap_timeout(void *arg)
{
    ieee80211_timer_process(CNX_TIMER_SIG, CNX_TIMER_CONNECT_NEXT_AP, NULL);
}

void cnx_handshake_timeout(void *arg)
{
    ieee80211_timer_process(CNX_TIMER_SIG, CNX_TIMER_HANDSHAKE, NULL);
}

bool cnx_csa_fn(void *arg)
{
    ieee80211_timer_process(CNX_TIMER_SIG, CNX_TIMER_CSA, arg);

    return true;
}

void cnx_auth_timeout(void *arg)
{
    ieee80211_timer_process(CNX_TIMER_SIG, CNX_TIMER_AUTH, NULL);
}

void cnx_auth_timeout_process(void)
{
    CNX_LOGE(30, "auth timeout, dropping to S_INIT");
    ieee80211_sta_new_state(&g_ic, IEEE80211_S_INIT, 512);
}

void cnx_assoc_timeout(void *arg)
{
    ieee80211_timer_process(CNX_TIMER_SIG, CNX_TIMER_ASSOC, NULL);
}

void cnx_assoc_timeout_process(void)
{
    CNX_LOGD(31, "assoc timeout");
    ieee80211_sta_new_state(&g_ic, IEEE80211_S_INIT, 1024);
}

bool wl_is_ap_no_lr(void)
{
    return ap_no_lr;
}

void wl_clear_ap_no_lr(void)
{
    ap_no_lr = false;
}

bool cnx_check_bssid_in_blacklist(const uint8_t *bssid)
{
    for (struct cnx_blacklist *entry = g_cnxMgr.blacklist; entry; entry = entry->next) {
        if (!memcmp(bssid, entry->bssid, sizeof(entry->bssid)))
            return true;
    }

    return false;
}

void cnx_connect_next_ap_timeout_process(void)
{
    CNX_LOGD(28, "Try to connect with next matched AP");
    cnx_do_handoff();
}

void cnx_update_bss(struct ieee80211_node *ni, const struct ieee80211_scanparams *sp,
                    const struct ieee80211_frame *wh)
{
    memcpy(ni->ni_macaddr, wh->i_addr3, IEEE80211_ADDR_LEN);
    ieee80211_setup_rateset(ni->ni_rates, sp->rates, sp->xrates, 15);
}

uint64_t esp_mesh_get_tsf_time(void)
{
    return hal_get_tsf_time(0);
}

bool cnx_is_any_node_connected(void)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_AP];

    if (!vap)
        return false;

    /* The vendor indexes iv_aid_node up to ap_max_connection without
     * switching to iv_aid_node_ext. */
    for (int aid = 1; aid <= g_wifi_nvs->ap_max_connection; aid++) {
        if (vap->iv_aid_node[aid])
            return true;
    }

    return false;
}

bool cnx_is_any_node_connecting(void)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_AP];
    struct ieee80211_node *ni;

    if (!vap)
        return false;

    for (int aid = 1; aid <= g_wifi_nvs->ap_max_connection; aid++) {
        if (aid <= IEEE80211_AID_NODE_MAX)
            ni = vap->iv_aid_node[aid];
        else
            ni = vap->iv_aid_node_ext[aid - IEEE80211_AID_NODE_MAX - 1];

        if (ni && !(ni->ni_flags & IEEE80211_NODE_AUTH))
            return true;
    }

    return false;
}

bool wifi_softap_staconnected_event_policy(int enable)
{
    if (enable == 1) {
        join_deny_flag |= JOIN_DENY_STACONNECTED_EVENT;
        return true;
    }

    if (enable == 0) {
        join_deny_flag &= ~JOIN_DENY_STACONNECTED_EVENT;
        return true;
    }

    return false;
}

bool wifi_softap_toomany_deny(void)
{
    wifi_mode_t mode = g_wifi_nvs->mode;

    if ((mode == WIFI_MODE_AP || mode == WIFI_MODE_APSTA) && (join_deny_flag & JOIN_DENY_TOOMANY_ENABLE)) {
        join_deny_flag |= JOIN_DENY_TOOMANY;
        return true;
    }

    return false;
}

int cnx_stop_obss_scan(void)
{
    struct ieee80211_node *ni = g_ic.ic_vap[NET80211_IF_STA]->iv_bss;

    if (ni) {
        g_osi_funcs_p->_timer_disarm(ni->ni_obss_scan_timer);
        g_osi_funcs_p->_timer_done(ni->ni_obss_scan_timer);
    }

    return 0;
}

WIFI_SLP_RX_IRAM_SECTION(116) uint16_t ieee80211_get_nvs_sta_inactive_time(void)
{
    return g_wifi_nvs->sta_inactive_time;
}

WIFI_SLP_RX_IRAM_SECTION(117) uint16_t sta_get_beacon_timeout(void)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_STA];

    if (vap && vap->iv_bss && vap->iv_state == IEEE80211_S_RUN) {
        if (pm_is_twt_start())
            return vap->half576;

        return vap->iv_inactive_time;
    }

    return g_wifi_nvs->sta_inactive_time;
}

