#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "esp_bit_defs.h"
#include "esp_wifi.h"

#include "ieee80211.h"
#include "misc_nvs.h"
#include "net80211_api.h"
#include "net80211_types.h"
#include "pp_types.h"
#include "wifi_log.h"
#include "wifi_osi.h"

#define WIFI_EVENT_AP_STACONNECTED 14

#define IEEE80211_S_INIT 0
#define IEEE80211_S_RUN 5

#define IEEE80211_KEY_MAX 25
#define WIFI_APPIE_MAX 11

#define WLAN_EID_RSN 48
#define WLAN_EID_RSNX 244

/* The hardware key slot that matches no default key. */
#define STA_HW_KEY_IDX_NONE 4

/* The channel spacing of an operating class, as in the bw field of the
 * supplicant's global operating class table. */
enum {
    SUPP_OPER_BW20,
    SUPP_OPER_BW40PLUS,
    SUPP_OPER_BW40MINUS,
    SUPP_OPER_BW40,
};

#define SUPP_BW40PLUS_CHANNELS 0x0aaaaaaau
#define SUPP_BW40MINUS_CHANNELS 0x15555554u

#define NI_FLAGS_BIT0 (1u << 0)
#define NI_FLAGS_BIT25 (1u << 25)

/* An entry of the scan results that cnx_rc_search() returns. */
struct cnx_rc {
    uint8_t pad0[1140];
    uint8_t *rsnxe;
    uint8_t pad1144[2];
    uint8_t rsn[122];
    uint8_t *ie41;
    uint8_t *ie43;
};

#define SUPP_LOGE(n, format, ...) \
    WIFI_LOGE(n, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), format, ##__VA_ARGS__)
#define SUPP_LOGD(n, format, ...) \
    WIFI_LOGD(n, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), format, ##__VA_ARGS__)

/* A failed check logs the source file and the vendor's line, then hangs. */
#define SUPP_ASSERT(n, cond, line)                                                                               \
    do {                                                                                                         \
        if (!(cond)) {                                                                                           \
            WIFI_LOGE(n, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(11), "%s %d\n", "ieee80211_supplicant.c", line); \
            while (1) {                                                                                          \
            }                                                                                                    \
        }                                                                                                        \
    } while (0)

bool cnx_auth_done(void);
int cnx_do_handoff_internal(const uint8_t *bssid);
struct cnx_rc *cnx_rc_search(const uint8_t *bssid);
int wifi_ap_sta_sae_auth_done_process(struct ieee80211_ioctl_req *req);
int wifi_ap_remove_sta_node_process(struct ieee80211_ioctl_req *req);
int wifi_set_appie_process(struct ieee80211_ioctl_req *req);
int wifi_wpa2_ent_enable_process(struct ieee80211_ioctl_req *req);
int wifi_wpa2_ent_disable_process(struct ieee80211_ioctl_req *req);
int wifi_set_wps_type_process(struct ieee80211_ioctl_req *req);
int wifi_set_wps_status_process(struct ieee80211_ioctl_req *req);
int wifi_set_wps_cb_process(struct ieee80211_ioctl_req *req);
int wifi_set_rssi_threshold(struct ieee80211_ioctl_req *req);
int wifi_register_mgmt_frame(struct ieee80211_ioctl_req *req);
int wifi_send_mgmt_frame(struct ieee80211_ioctl_req *req);
int wifi_action_tx_process(struct ieee80211_ioctl_req *req);
int wifi_roc_process(struct ieee80211_ioctl_req *req);
int esp_wifi_ipc_internal(wifi_ipc_config_t *cfg, bool sync);
bool wifi_get_macaddr(uint8_t ifx, uint8_t *mac);
int esp_mesh_map_deauth(uint8_t *mac, uint32_t reason);
void wifi_sta_reg_eapol_txdone_cb(void *fn);
int wifi_set_wps_start_flag(bool start);
uint8_t cipher_type_map_public_to_internal(wifi_cipher_type_t cipher);
bool wifi_init_completed(void);
int ppInstallKey(int alg, uint8_t *addr, int key_idx, int set_tx, uint8_t *seq, size_t seq_len, uint8_t *key,
                 size_t key_len, int hw_key_idx);
uint8_t ieee80211_get_spp(uint8_t ifx, const uint8_t *mac);
void ppClearRxFragment(void);

int wifi_sta_connect_internal_process(void *arg);

extern void *g_wifi_global_lock;
extern uint8_t g_sta_connected_flag;

static wifi_wpa_igtk_t s_ap_igtk[2];
static wifi_wpa_igtk_t s_sta_igtk[2];

const char *g_wifi_supplicant_funcs_md5 = "4379bea";

static uint16_t s_ap_igtk_active_idx = 0xffff;
static uint16_t s_sta_igtk_active_idx = 0xffff;

static int cnx_auth_done_internal(void *arg)
{
    return cnx_auth_done() - 1;
}

static int esp_wifi_get_sta_hw_key_idx_internal(int key_idx, enum key_flag key_flag)
{
    if (key_flag & KEY_FLAG_PAIRWISE)
        return STA_HW_KEY_IDX_NONE;

    if (!(key_flag & KEY_FLAG_GROUP))
        return STA_HW_KEY_IDX_NONE;

    if (key_idx == 1 || key_idx == 2)
        return key_idx - 1;

    if (key_idx)
        return STA_HW_KEY_IDX_NONE;

    return 1;
}

uint8_t *esp_wifi_ap_get_prof_pmk_internal(void)
{
    return &g_wifi_nvs->ap_pmk_info[100];
}

uint8_t *esp_wifi_sta_get_prof_pmk_internal(void)
{
    return g_wifi_nvs->sta_pmk;
}

int esp_wifi_sta_update_ap_info_internal(void)
{
    wifi_nvs_set(13, (uintptr_t)g_wifi_nvs->sta_apinfo, !g_ic.ic_storage);
    wifi_nvs_commit();

    return 0;
}

uint8_t *esp_wifi_sta_get_ap_info_prof_pmk_internal(void)
{
    return &g_wifi_nvs->sta_apinfo[g_wifi_nvs->sta_apsw[1] * 140 + 107];
}

struct wifi_ssid *esp_wifi_ap_get_prof_ap_ssid_internal(void)
{
    return &g_wifi_nvs->ap_ssid;
}

struct wifi_ssid *esp_wifi_sta_get_prof_ssid_internal(void)
{
    return &g_wifi_nvs->sta_ssid;
}

uint8_t esp_wifi_ap_get_prof_authmode_internal(void)
{
    return g_wifi_nvs->ap_authmode;
}

uint8_t esp_wifi_ap_get_max_sta_conn(void)
{
    return g_wifi_nvs->ap_max_connection;
}

uint8_t esp_wifi_ap_get_prof_pairwise_cipher_internal(void)
{
    return g_wifi_nvs->ap_pairwise_cipher;
}

uint8_t esp_wifi_ap_get_owe_config_internal(void)
{
    return g_wifi_nvs->ap_owe;
}

uint8_t esp_wifi_ap_get_sae_ext_config_internal(void)
{
    return g_wifi_nvs->ap_sae_ext;
}

uint16_t esp_wifi_ap_get_gtk_rekeying_config_internal(void)
{
    return g_wifi_nvs->ap_gtk_rekey;
}

uint8_t esp_wifi_sta_get_prof_authmode_internal(void)
{
    return g_ic.sta_authmode;
}

void esp_wifi_get_pmf_config_internal(wifi_pmf_config_t *pmf_cfg, uint8_t ifx)
{
    if (ifx == WIFI_IF_STA) {
        pmf_cfg->required = g_wifi_nvs->sta_pmf_required != 0;
        pmf_cfg->capable = g_wifi_nvs->sta_pmf_capable != 0;
    } else {
        pmf_cfg->required = g_wifi_nvs->ap_pmf_required != 0;
        pmf_cfg->capable = g_wifi_nvs->ap_pmf_capable != 0;
    }
}

uint8_t esp_wifi_get_config_sae_pwe_h2e_internal(uint8_t ifx)
{
    if (ifx == WIFI_IF_STA)
        return g_wifi_nvs->sta_sae_h2e;

    if (ifx == WIFI_IF_AP)
        return g_wifi_nvs->ap_sae_h2e;

    SUPP_LOGE(2, "Wrong interface provided to get SAE PWE value");

    return 0;
}

uint8_t *esp_wifi_sta_get_ie(uint8_t *bssid, uint8_t elem_id)
{
    struct cnx_rc *rc;
    uint8_t *ie = NULL;

    if (!g_ic.ic_vap[WIFI_IF_STA])
        return NULL;

    rc = cnx_rc_search(bssid);
    if (rc) {
        switch (elem_id) {
        case WLAN_EID_RSNX:
            ie = rc->rsnxe;
            break;
        case WLAN_EID_RSN:
            ie = rc->rsn;
            break;
        case 41:
            ie = rc->ie41;
            break;
        case 43:
            ie = rc->ie43;
            break;
        default:
            WIFI_LOGD(3, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6), "Invalid element Id for get ie");
            break;
        }
    } else {
        WIFI_LOGD(4, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6), "AP bss not found in rc list");
    }

    return ie;
}

void esp_wifi_sta_disable_wpa2_authmode_internal(void)
{
    if (g_wifi_nvs->sta_transition_disable == 1) {
        SUPP_LOGD(5, "WPA3-Personal transition mode disabled based on AP notification for ssid:%s",
                  g_wifi_nvs->sta_ssid.ssid);
        g_ic.sta_wpa2_authmode_disabled = 1;
    } else {
        SUPP_LOGD(6, "Ignore transition_disable received");
    }
}

uint8_t esp_wifi_sta_get_config_sae_pk_internal(void)
{
    return g_wifi_nvs->sta_sae_pk_mode;
}

void esp_wifi_sta_disable_sae_pk_internal(void)
{
    g_ic.sta_sae_pk = 0;
}

void esp_wifi_enable_sae_pk_only_mode_internal(void)
{
    if (g_wifi_nvs->sta_transition_disable) {
        g_ic.sta_sae_pk_only = 1;
        g_ic.sta_wpa2_authmode_disabled = 1;
    } else {
        SUPP_LOGD(7, "Ignore transition_disable received");
    }
}

void esp_wifi_sta_disable_owe_trans_internal(void)
{
    if (g_wifi_nvs->sta_transition_disable) {
        g_ic.sta_owe_trans_disabled = 1;
        SUPP_LOGD(8, "OWE transition mode disabled based on AP notification for ssid:%s", g_wifi_nvs->sta_ssid.ssid);
    } else {
        SUPP_LOGD(9, "Ignore transition disable received");
    }
}

void esp_wifi_sta_notify_dpp_config_set_internal(bool configured)
{
    g_ic.sta_dpp_configured = configured;
    SUPP_LOGD(10, "DPP credentials %s", configured ? "configured" : "cleared");
}

bool esp_wifi_ap_notify_node_sae_auth_done(uint8_t *mac)
{
    struct ieee80211_ioctl_req *req;

    if (!mac)
        return false;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return false;

    req->cmd = WIFI_IOCTL_AP_STA_SAE_AUTH_DONE;
    req->process = wifi_ap_sta_sae_auth_done_process;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.ptr = mac;

    return ieee80211_ioctl(req) == 0;
}

bool esp_wifi_ap_is_sta_sae_reauth_node(uint8_t *mac)
{
    struct ieee80211_node *ni;

    if (!mac)
        return false;

    ni = cnx_node_search(mac);
    if (!ni)
        return false;

    return (ni->ni_flags >> 24) & 1;
}

uint8_t *esp_wifi_sta_get_sae_identifier_internal(void)
{
    return g_wifi_nvs->sta_sae_h2e_id;
}

bool esp_wifi_sta_is_ap_notify_completed_rsne_internal(void)
{
    return g_ic.sta_ap_notify_completed_rsne != 0;
}

uint8_t *esp_wifi_ap_get_prof_password_internal(void)
{
    return g_wifi_nvs->ap_password;
}

uint8_t *wifi_sta_get_prof_password(void)
{
    return g_wifi_nvs->sta_password;
}

bool wifi_ap_pmf_enabled(void)
{
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_AP];
    int aid;

    if (!vap)
        return false;

    if (!g_wifi_nvs->ap_pmf_capable && !g_wifi_nvs->ap_wpa3_com)
        return false;

    for (aid = 1; aid <= g_wifi_nvs->ap_max_connection; aid++) {
        struct ieee80211_node *ni;

        if (aid <= IEEE80211_AID_NODE_MAX)
            ni = vap->iv_aid_node[aid];
        else
            ni = vap->iv_aid_node_ext[aid - IEEE80211_AID_NODE_MAX - 1];

        if (ni && ni->byte764)
            return true;
    }

    return false;
}

uint8_t *esp_wifi_sta_get_prof_password_internal(void)
{
    return g_wifi_nvs->sta_password;
}

uint8_t esp_wifi_sta_get_reset_nvs_pmk_internal(void)
{
    return g_ic.sta_reset_nvs_pmk;
}

uint8_t esp_wifi_sta_set_reset_nvs_pmk_internal(uint8_t reset_flag)
{
    g_ic.sta_reset_nvs_pmk = reset_flag;

    return 0;
}

bool esp_wifi_sta_prof_is_wpa_internal(void)
{
    return g_ic.sta_authmode == WPA_AUTH_UNSPEC || g_ic.sta_authmode == WPA_AUTH_PSK ||
           g_ic.sta_authmode == WPA_AUTH_CCKM || (g_ic.byte516 == 5 && g_ic.sta_authmode == WPA2_AUTH_ENT);
}

bool esp_wifi_sta_prof_is_wpa2_internal(void)
{
    return g_ic.sta_authmode == WPA2_AUTH_ENT || g_ic.sta_authmode == WPA2_AUTH_PSK ||
           g_ic.sta_authmode == WPA2_AUTH_CCKM || g_ic.sta_authmode == WPA2_AUTH_PSK_SHA256 ||
           g_ic.sta_authmode == WPA2_AUTH_ENT_SHA256 || g_ic.sta_authmode == WPA2_AUTH_ENT_SHA384_SUITE_B ||
           g_ic.sta_authmode == WPA2_AUTH_FT_PSK;
}

bool esp_wifi_sta_prof_is_wapi_internal(void)
{
    return g_ic.sta_authmode == WAPI_AUTH_PSK || g_ic.sta_authmode == WAPI_AUTH_CERT;
}

bool esp_wifi_sta_prof_is_rsn_internal(void)
{
    return g_ic.sta_authmode == WPA2_AUTH_ENT || g_ic.sta_authmode == WPA2_AUTH_PSK ||
           g_ic.sta_authmode == WPA2_AUTH_CCKM || g_ic.sta_authmode == WPA2_AUTH_PSK_SHA256 ||
           g_ic.sta_authmode == WPA3_AUTH_PSK || g_ic.sta_authmode == WPA2_AUTH_ENT_SHA256 ||
           g_ic.sta_authmode == WPA2_AUTH_ENT_SHA384_SUITE_B || g_ic.sta_authmode == WPA2_AUTH_FT_PSK ||
           g_ic.sta_authmode == WPA3_AUTH_OWE || g_ic.sta_authmode == WPA3_AUTH_PSK_EXT_KEY ||
           g_ic.sta_authmode == WPA3_AUTH_DPP || g_ic.sta_authmode == WPA3_AUTH_FT_SAE;
}

uint8_t esp_wifi_sta_get_pairwise_cipher_internal(void)
{
    return g_ic.sta_pairwise_cipher;
}

uint8_t esp_wifi_sta_get_group_cipher_internal(void)
{
    return g_ic.sta_group_cipher;
}

struct ieee80211_key *ieee80211_get_key(uint32_t idx)
{
    if (idx >= IEEE80211_KEY_MAX)
        return NULL;

    return g_ic.ic_keys[idx];
}

bool ieee80211_set_key(uint8_t idx, struct ieee80211_key *k)
{
    struct ieee80211_key *old;

    if (idx >= IEEE80211_KEY_MAX)
        return false;

    if (!k)
        return false;

    old = g_ic.ic_keys[idx];
    if (old == k)
        return true;

    if (old)
        g_osi_funcs_p->_free(old);

    g_ic.ic_keys[idx] = k;

    return true;
}

uint8_t ieee80211_get_sta_gtk_index(void)
{
    return g_ic.ic_vap[WIFI_IF_STA]->iv_bss->ni_gtk_idx;
}

void ieee80211_set_sta_gtk_index(uint8_t keyid, uint8_t idx)
{
    struct ieee80211_node *ni = g_ic.ic_vap[WIFI_IF_STA]->iv_bss;

    ni->ni_gtk_idx = idx;
    ni->ni_gtk_idx_by_keyid[keyid] = idx;
}

bool ieee80211_set_gtk(const uint8_t *mac, uint8_t idx)
{
    struct ieee80211_node *ni;

    SUPP_ASSERT(11, mac != NULL, 392);

    ni = cnx_node_search(mac);
    if (!ni)
        return false;

    ni->ni_gtk_idx = idx;

    return true;
}

uint8_t ieee80211_get_ptk(const uint8_t *mac)
{
    struct ieee80211_node *ni = cnx_node_search(mac);

    if (ni)
        return ni->ni_ucastkey_idx;

    return 0;
}

uint8_t ieee80211_get_spp(uint8_t ifx, const uint8_t *mac)
{
    struct ieee80211_node *ni;

    if (ifx == WIFI_IF_STA) {
        if (!g_ic.ic_vap[WIFI_IF_STA])
            return 0;

        ni = g_ic.ic_vap[WIFI_IF_STA]->iv_bss;
    } else {
        ni = cnx_node_search(mac);
    }

    if (!ni)
        return 0;

    return ni->byte760;
}

bool esp_wifi_wpa_ptk_init_done_internal(uint8_t *mac)
{
    wifi_event_ap_staconnected_t evt;
    struct ieee80211_node *ni;

    ni = cnx_node_search(mac);
    SUPP_ASSERT(12, ni != NULL, 444);

    evt.is_mesh_child = g_ic.ic_mesh ? ni->byte762 : 0;
    ni->ni_flags &= ~NI_FLAGS_BIT25;
    ni->ni_flags |= NI_FLAGS_BIT0;
    memcpy(evt.mac, ni->ni_macaddr, IEEE80211_ADDR_LEN);
    evt.aid = ni->ni_associd;
    wifi_event_post(WIFI_EVENT_AP_STACONNECTED, &evt, sizeof(evt));
    ni->byte36 = 0;

    return true;
}

bool esp_wifi_enable_sta_privacy_internal(void)
{
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_STA];

    if (vap)
        vap->iv_flags |= IEEE80211_F_PRIVACY;

    return true;
}

bool esp_wifi_sta_is_running_internal(void)
{
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_STA];

    if (!vap)
        return false;

    return vap->iv_state == IEEE80211_S_RUN;
}

bool esp_wifi_auth_done_internal(void)
{
    wifi_ipc_config_t cfg = {
        .fn = cnx_auth_done_internal,
        .arg = NULL,
        .arg_size = 0,
    };

    return esp_wifi_ipc_internal(&cfg, false) == 0;
}

int esp_wifi_unregister_wpa2_cb_internal(void)
{
    if (g_ic.wpa2_cb)
        g_osi_funcs_p->_free(g_ic.wpa2_cb);

    g_ic.wpa2_cb = NULL;

    return 0;
}

int esp_wifi_register_wpa2_cb_internal(struct wpa2_funcs *cb)
{
    esp_wifi_unregister_wpa2_cb_internal();
    g_ic.wpa2_cb = cb;

    return 0;
}

int ieee80211_unregister_wapi_cb(void)
{
    if (g_ic.wapi_cb)
        g_osi_funcs_p->_free(g_ic.wapi_cb);

    g_ic.wapi_cb = NULL;

    return 0;
}

int ieee80211_register_wapi_cb(void *cb)
{
    ieee80211_unregister_wapi_cb();
    g_ic.wapi_cb = cb;

    return 1;
}

int esp_wifi_unregister_wpa_cb_internal(void)
{
    if (g_ic.wpa_cb)
        g_osi_funcs_p->_free(g_ic.wpa_cb);

    g_ic.wpa_cb = NULL;

    return 0;
}

int esp_wifi_register_wpa_cb_internal(struct wpa_funcs *cb)
{
    esp_wifi_unregister_wpa_cb_internal();
    g_ic.wpa_cb = cb;

    return 0;
}

int esp_wifi_get_assoc_bssid_internal(uint8_t *bssid)
{
    struct ieee80211vap *vap;

    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);

    vap = g_ic.ic_vap[WIFI_IF_STA];
    if (vap && vap->iv_state == IEEE80211_S_RUN && vap->iv_bss) {
        memcpy(bssid, vap->iv_bss->ni_macaddr, IEEE80211_ADDR_LEN);
        g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
        return 0;
    }

    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);

    return -1;
}

bool ieee80211_sta_is_connected(void)
{
    return g_sta_connected_flag == 1;
}

void *esp_wifi_get_hostap_private_internal(void)
{
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_AP];

    if (vap)
        return vap->iv_hostap_private;

    return NULL;
}

void esp_wifi_deauthenticate_internal(uint8_t reason_code)
{
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_STA];

    if (vap->iv_state && (vap->byte320 == 5 || vap->byte320 == 1 || vap->byte320 == 2))
        ieee80211_sta_new_state(&g_ic, IEEE80211_S_INIT, reason_code << 8);
}

uint16_t esp_wifi_get_spp_attrubute_internal(uint8_t ifx)
{
    if (ifx == WIFI_IF_STA)
        return g_ic.spp_attr[WIFI_IF_STA];

    if (ifx == WIFI_IF_AP)
        return g_ic.spp_attr[WIFI_IF_AP];

    return 0;
}

uint8_t esp_wifi_get_user_init_flag_internal(void)
{
    return g_ic.ic_wifi_state > 1;
}

bool wifi_set_rx_policy(uint8_t policy)
{
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_STA];
    struct ieee80211_node *bss;

    switch (policy) {
    case 0:
        ic_set_mac(0, g_ic.sta_macaddr);
        ic_set_mac(1, g_ic.ap_macaddr);
        ic_set_rx_policy(0, 0, 0, 0);
        ic_set_rx_policy(1, 0, 0, 0);
        ic_set_rx_policy_ubssid_check(0, false);
        break;
    case 1:
        ic_set_mac(0, g_ic.sta_macaddr);
        ic_set_bssid(0, g_ic.sta_macaddr);
        ic_set_rx_policy(0, 0, 1, 1);
        ic_set_rx_policy_ubssid_check(0, false);
        break;
    case 2:
        ic_set_rx_policy(0, 0, 0, 0);
        ic_set_rx_policy_ubssid_check(0, false);
        break;
    case 7:
        ic_set_bssid(0, g_ic.sta_macaddr);
        ic_set_rx_policy(0, 0, 1, 1);
        ic_set_rx_policy_ubssid_check(0, false);
        if (vap->byte572) {
            vap->byte572 = 0;
            ic_set_bssid(2, g_ic.sta_macaddr);
            ic_set_rx_policy(2, 0, 1, 1);
            ic_set_rx_policy_ubssid_check(2, false);
        }
        break;
    case 3:
        ic_set_rx_policy(0, 2, 1, 1);
        ic_set_rx_policy_ubssid_check(0, false);
        break;
    case 4:
        if (vap->iv_state != IEEE80211_S_RUN) {
            ic_set_rx_policy(0, 0, 1, 1);
            ic_set_rx_policy_ubssid_check(0, false);
            break;
        }
        bss = g_ic.cnx_mgr->current_bss;
        ic_set_bssid(0, bss->ni_macaddr);
        if (g_ic.ic_mesh)
            ic_set_rx_policy(0, 2, 1, 1);
        else
            ic_set_rx_policy(0, 1, 1, 1);
        ic_set_rx_policy_ubssid_check(0, true);
        break;
    case 5:
        ic_set_rx_policy(0, 0, 1, 1);
        ic_set_rx_policy_ubssid_check(0, false);
        break;
    case 6:
        ic_set_bssid(0, g_ic.cnx_mgr->current_bss->ni_macaddr);
        if (g_ic.ic_mesh)
            ic_set_rx_policy(0, 2, 1, 1);
        else
            ic_set_rx_policy(0, 1, 1, 1);
        ic_set_rx_policy_ubssid_check(0, true);
        if (vap->byte572) {
            ic_set_mac(2, g_ic.sta_macaddr);
            ic_set_bssid(2, g_ic.cnx_mgr->current_bss->ni_mbssid_tx_bssid);
            ic_set_rx_policy(2, 1, 1, 1);
            ic_set_rx_policy_ubssid_check(2, true);
        }
        break;
    case 8:
        ic_set_mac(1, g_ic.ap_macaddr);
        ic_set_bssid(1, g_ic.ap_macaddr);
        ic_set_rx_policy(1, 0, 1, 1);
        break;
    case 9:
        ic_set_rx_policy(1, 0, 0, 0);
        break;
    case 13:
        g_offchan_ctx.rx_policy = g_ic.byte696;
        if (g_offchan_ctx.allow_broadcast) {
            ic_set_rx_policy(g_offchan_ctx.ifx, 1, 2, 1);
            ic_set_rx_policy_ubssid_check(g_offchan_ctx.ifx, false);
        }
        break;
    default:
        return false;
    }

    g_ic.byte696 = policy;
    return true;
}

bool ieee80211_espnow_get_init_flag(void)
{
    return g_ic.espnow_init_flag;
}

void ieee80211_espnow_set_init_flag(bool flag)
{
    g_ic.espnow_init_flag = flag;
}

bool ieee80211_mt_key_is_mask(uint32_t idx, uint32_t bit)
{
    return (g_ic.ic_mt_key_mask[idx] & (1u << bit)) != 0;
}

bool ieee80211_mt_key_is_mask_zero(uint32_t idx)
{
    return g_ic.ic_mt_key_mask[idx] == 0;
}

void ieee80211_mt_key_set_mask(uint32_t idx, uint32_t bit)
{
    g_ic.ic_mt_key_mask[idx] |= 1u << bit;
}

void ieee80211_mt_key_clear_mask(uint32_t idx, uint32_t bit)
{
    g_ic.ic_mt_key_mask[idx] &= ~(1u << bit);
}

uint8_t *ieee80211_get_mac_addr_from_frame(struct esf_buf *eb)
{
    uint8_t *wh;

    if (!eb)
        return NULL;

    wh = (uint8_t *)eb->desc->buf;
    if (eb->bit13)
        wh += 8;

    return ((struct ieee80211_frame *)wh)->i_addr1;
}

void clear_ic_key(uint32_t idx)
{
    if (idx >= IEEE80211_KEY_MAX)
        return;

    if (g_ic.ic_keys[idx]) {
        g_osi_funcs_p->_free(g_ic.ic_keys[idx]);
        g_ic.ic_keys[idx] = NULL;
    }
}

void esp_wifi_del_key_internal(uint32_t keyslot)
{
    ic_del_key(keyslot);
}

void esp_wifi_set_key_internal(uint8_t ifidx, uint8_t alg, uint8_t keyidx, const uint8_t *addr, uint8_t keyslot,
                               const uint8_t *key, uint8_t keylen)
{
    ic_set_key(ifidx, alg, keyidx, addr, keyslot, key, keylen, !g_ic.sta_pmf_enabled,
               ieee80211_get_spp(ifidx, addr) != 0);
}

int esp_wifi_get_key_internal(uint8_t *ifx, int *alg, int *key_idx, uint8_t *addr, uint8_t hw_key_idx, uint8_t *key,
                              uint8_t key_len)
{
    return ic_get_key(ifx, alg, key_idx, addr, hw_key_idx, key, key_len);
}

int esp_wifi_register_tx_cb_internal(wifi_tx_cb_t fn, u8 id)
{
    ic_register_tx_cb(fn, id, 1);

    return 0;
}

int esp_wifi_register_eapol_txdonecb_internal(eapol_txcb_t fn)
{
    wifi_sta_reg_eapol_txdone_cb(fn);

    return 0;
}

int esp_wifi_get_macaddr_internal(uint8_t if_index, uint8_t *macaddr)
{
    return wifi_get_macaddr(if_index, macaddr) ? 0 : -1;
}

int esp_wifi_ap_deauth_internal(uint8_t *mac, uint32_t reason)
{
    struct ieee80211_ioctl_req *req;
    int ret;

    if (g_ic.ic_mesh)
        return esp_mesh_map_deauth(mac, reason);

    ret = ESP_ERR_INVALID_ARG;
    if (mac) {
        req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
        ret = ESP_OK;
        if (req) {
            req->cmd = WIFI_IOCTL_AP_REMOVE_STA_NODE;
            req->process = wifi_ap_remove_sta_node_process;
            req->byte8 = 0;
            req->byte9 = 0;
            req->byte10 = reason;
            req->arg.ptr = mac;
            ieee80211_ioctl(req);
        }
    }

    return ret;
}

void wifi_init_key(struct ieee80211_key *k)
{
    memset(k, 0, 168);
    memset(k->wk_keyrsc, 0xff, sizeof(k->wk_keyrsc));
}

int esp_wifi_set_ap_key_internal(int alg, const uint8_t *addr, int idx, uint8_t *key, size_t key_len)
{
    struct ieee80211_node *ni;
    struct ieee80211_key *k;
    uint8_t buf[32];
    uint8_t keyslot;

    if (addr[0] & 1) {
        keyslot = idx + 1;
        ieee80211_set_gtk(addr, keyslot);
    } else {
        if (alg == WIFI_WPA_ALG_WEP40 || alg == WIFI_WPA_ALG_WEP104)
            keyslot = idx + 8;
        else
            keyslot = ieee80211_get_ptk(addr);

        ni = cnx_node_search(addr);
        if (ni) {
            switch (alg) {
            case WIFI_WPA_ALG_CCMP:
                ni->ni_pairwise_cipher = WIFI_CIPHER_TYPE_CCMP;
                break;
            case WIFI_WPA_ALG_TKIP:
                ni->ni_pairwise_cipher = WIFI_CIPHER_TYPE_TKIP;
                break;
            case WIFI_WPA_ALG_GCMP:
                ni->ni_pairwise_cipher = WIFI_CIPHER_TYPE_GCMP;
                break;
            case WIFI_WPA_ALG_WEP40:
                ni->ni_pairwise_cipher = WIFI_CIPHER_TYPE_WEP40;
                break;
            case WIFI_WPA_ALG_WEP104:
                ni->ni_pairwise_cipher = WIFI_CIPHER_TYPE_WEP104;
                break;
            default:
                ni->ni_pairwise_cipher = WIFI_CIPHER_TYPE_NONE;
                break;
            }
        }
    }

    if (alg == WIFI_WPA_ALG_NONE) {
        ic_del_key(keyslot);
        if (g_ic.ic_keys[keyslot]) {
            g_osi_funcs_p->_free(g_ic.ic_keys[keyslot]);
            g_ic.ic_keys[keyslot] = NULL;
        }

        ic_del_ptk_and_gtk_alg(WIFI_IF_AP);
        return ESP_OK;
    }

    if (alg == WIFI_WPA_ALG_TKIP) {
        memcpy(buf, key, 16);
        memcpy(&buf[16], &key[24], 8);
        memcpy(&buf[24], &key[16], 8);
    } else {
        memcpy(buf, key, key_len);
    }

    ic_set_key(WIFI_IF_AP, alg, idx, addr, keyslot, buf, key_len, 1, ieee80211_get_spp(WIFI_IF_AP, addr) != 0);
    ppClearRxFragment();

    k = g_osi_funcs_p->_wifi_malloc(offsetof(struct ieee80211_key, wk_key) + key_len);
    if (!k)
        return ESP_ERR_NO_MEM;

    wifi_init_key(k);
    if (alg == WIFI_WPA_ALG_TKIP) {
        k->wk_cipher = &tkip;
        k->wk_keytsc = 1;
    } else if (alg == WIFI_WPA_ALG_CCMP) {
        k->wk_cipher = &ccmp;
    } else if (alg == WIFI_WPA_ALG_GCMP) {
        k->wk_cipher = &gcmp;
    } else if (alg == WIFI_WPA_ALG_WEP40 || alg == WIFI_WPA_ALG_WEP104) {
        k->wk_cipher = &wep;
    }

    k->wk_keyix = keyslot;
    k->wk_keylen = key_len;
    memcpy(k->wk_key, key, key_len);
    ieee80211_set_key(keyslot, k);

    return ESP_OK;
}

int ppInstallKey(int alg, uint8_t *addr, int key_idx, int set_tx, uint8_t *seq, size_t seq_len, uint8_t *key,
                 size_t key_len, int hw_key_idx)
{
    struct ieee80211_key *k;
    int i;

    if (hw_key_idx <= 1)
        ieee80211_set_sta_gtk_index(key_idx, hw_key_idx);

    if (set_tx != 2) {
        ic_del_key(hw_key_idx);
        ic_set_key(WIFI_IF_STA, alg, key_idx, addr, hw_key_idx, key, key_len, !g_ic.sta_pmf_enabled,
                   ieee80211_get_spp(WIFI_IF_STA, addr) != 0);
    }

    if (!set_tx)
        return ESP_OK;

    ppClearRxFragment();
    k = g_osi_funcs_p->_wifi_malloc(offsetof(struct ieee80211_key, wk_key) + key_len);
    if (!k)
        return ESP_ERR_NO_MEM;

    wifi_init_key(k);
    ieee80211_set_key(hw_key_idx, k);
    k->wk_keylen = key_len;
    memcpy(k->wk_key, key, key_len);

    if (alg == WIFI_WPA_ALG_TKIP) {
        k->wk_cipher = &tkip;
    } else {
        switch (alg) {
        case WIFI_WPA_ALG_CCMP:
            k->wk_cipher = &ccmp;
            break;
        case WIFI_WPA_ALG_GCMP:
            k->wk_cipher = &gcmp;
            break;
        case WIFI_WPA_ALG_WEP40:
        case WIFI_WPA_ALG_WEP104:
            k->wk_cipher = &wep;
            break;
        case WIFI_WAPI_ALG_SMS4:
            k->wk_cipher = &sms4;
            for (i = 0; i < sizeof(k->wk_keyrsc) / sizeof(k->wk_keyrsc[0]); i++)
                memcpy(&k->wk_keyrsc[i], seq, sizeof(k->wk_keyrsc[i]));
            break;
        }
    }

    k->wk_keyix = hw_key_idx;
    memcpy(&k->wk_keytsc, seq, sizeof(k->wk_keytsc));

    return ESP_OK;
}

int esp_wifi_set_sta_key_internal(int alg, uint8_t *addr, int key_idx, int set_tx, uint8_t *seq, size_t seq_len,
                                  uint8_t *key, size_t key_len, enum key_flag key_flag)
{
    int hw_key_idx = esp_wifi_get_sta_hw_key_idx_internal(key_idx, key_flag);

    if (key_flag & KEY_FLAG_GROUP) {
        set_tx = 1;
    } else if (key_flag & KEY_FLAG_PAIRWISE) {
        if (key_flag & KEY_FLAG_MODIFY)
            set_tx = 2;
        else if ((key_flag & (KEY_FLAG_RX | KEY_FLAG_TX)) == KEY_FLAG_RX)
            set_tx = 0;

        g_ic.sta_pmf_enabled = 0;
    }

    return ppInstallKey(alg, addr, key_idx, set_tx, seq, seq_len, key, key_len, hw_key_idx);
}

int esp_wifi_get_sta_key_internal(uint8_t *ifx, int *alg, uint8_t *addr, int *key_idx, uint8_t *key, size_t key_len,
                                  enum key_flag key_flag)
{
    int hw_key_idx = esp_wifi_get_sta_hw_key_idx_internal(*key_idx, key_flag);

    if (!(key_flag & KEY_FLAG_GROUP))
        return -1;

    if (hw_key_idx > 0)
        return -1;

    ic_get_key(ifx, alg, key_idx, addr, hw_key_idx, key, key_len);

    return 0;
}

struct wifi_appie *esp_wifi_get_appie_internal(uint8_t type)
{
    if (type >= WIFI_APPIE_MAX)
        return NULL;

    return g_ic.ic_appie[type];
}

int esp_wifi_set_appie_internal(uint8_t type, uint8_t *ie, uint16_t len, uint8_t flag)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_SET_APPIE;
    req->byte8 = type;
    req->byte9 = flag;
    req->byte10 = 0;
    req->arg.value = len;
    req->extra.ptr = ie;
    req->process = wifi_set_appie_process;

    return ieee80211_ioctl(req);
}

int esp_wifi_unset_appie_internal(uint8_t type)
{
    return esp_wifi_set_appie_internal(type, NULL, 0, 0);
}

esp_err_t esp_wifi_sta_wpa2_ent_enable_internal(wifi_wpa2_param_t *param)
{
    struct ieee80211_ioctl_req *req;

    if (!param)
        return ESP_ERR_INVALID_ARG;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_WPA2_ENT_ENABLE;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.ptr = param;
    req->process = wifi_wpa2_ent_enable_process;
    req->extra.ptr = NULL;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_sta_wpa2_ent_disable_internal(wifi_wpa2_param_t *param)
{
    struct ieee80211_ioctl_req *req;

    if (!param)
        return ESP_ERR_INVALID_ARG;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_WPA2_ENT_DISABLE;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.ptr = param;
    req->process = wifi_wpa2_ent_disable_process;
    req->extra.ptr = NULL;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_set_wpa2_ent_state_internal(wpa2_ent_eap_state_t state)
{
    g_ic.wpa2_ent_state = state;

    return 0;
}

int esp_wifi_set_wps_type_internal(uint32_t type)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_set_wps_type_process;
    req->cmd = WIFI_IOCTL_SET_WPS_TYPE;
    req->byte8 = type;

    return ieee80211_ioctl(req);
}

int esp_wifi_get_wps_type_internal(void)
{
    return g_misc_nvs->wps_type;
}

int esp_wifi_get_wps_status_internal(void)
{
    return g_misc_nvs->wps_status;
}

int esp_wifi_set_wps_status_internal(uint32_t status)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_set_wps_status_process;
    req->cmd = WIFI_IOCTL_SET_WPS_STATUS;
    req->byte8 = status;

    return ieee80211_ioctl(req);
}

int esp_wifi_set_wps_cb_internal(struct wps_funcs *wps_cb)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_SET_WPS_CB;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.ptr = wps_cb;
    req->process = wifi_set_wps_cb_process;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_internal_supplicant_header_md5_check(const char *md5)
{
    const char *internal = g_wifi_supplicant_funcs_md5;

    if (!md5)
        return ESP_OK;

    if (strncmp(internal, md5, strlen(internal))) {
        printf("Invalid supplicant md5, internal: %s, idf: %s\n", internal, md5);
        return ESP_ERR_INVALID_ARG;
    }

    return ESP_OK;
}

esp_err_t esp_wifi_set_wps_start_flag_internal(bool start)
{
    return wifi_set_wps_start_flag(start);
}

uint16_t esp_wifi_sta_pmf_enabled(void)
{
    return g_ic.sta_pmf_enabled;
}

wifi_cipher_type_t esp_wifi_sta_get_mgmt_group_cipher(void)
{
    switch (g_ic.sta_mgmt_group_cipher) {
    case 9:
        return WIFI_CIPHER_TYPE_AES_CMAC128;
    case 13:
        return WIFI_CIPHER_TYPE_AES_GMAC128;
    case 14:
        return WIFI_CIPHER_TYPE_AES_GMAC256;
    default:
        return WIFI_CIPHER_TYPE_NONE;
    }
}

uint16_t ieee80211w_get_active_igtk_key_id(uint8_t ifx)
{
    if (ifx == WIFI_IF_STA)
        return s_sta_igtk_active_idx;

    if (ifx == WIFI_IF_AP)
        return s_ap_igtk_active_idx;

    return 0xffff;
}

wifi_wpa_igtk_t *ieee80211w_get_igtk_from_keyidx(uint8_t ifx, uint16_t keyidx)
{
    if (ifx == WIFI_IF_STA) {
        if (keyidx == 4)
            return &s_sta_igtk[0];

        if (keyidx == 5)
            return &s_sta_igtk[1];

        return NULL;
    }

    if (ifx == WIFI_IF_AP) {
        if (keyidx == 4)
            return &s_ap_igtk[0];

        if (keyidx == 5)
            return &s_ap_igtk[1];
    }

    return NULL;
}

bool esp_wifi_use_supp_pmk_cache(void)
{
    return g_ic.byte616;
}

int esp_wifi_set_rssi_threshold(int32_t rssi)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_SET_RSSI_THRESHOLD;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.value = rssi;
    req->process = wifi_set_rssi_threshold;

    return ieee80211_ioctl(req);
}

bool esp_wifi_is_rm_enabled_internal(uint8_t if_index)
{
    return g_wifi_nvs->sta_rrm_enabled != 0;
}

bool esp_wifi_is_btm_enabled_internal(uint8_t if_index)
{
    return g_wifi_nvs->sta_btm_enabled != 0;
}

bool esp_wifi_is_mbo_enabled_internal(uint8_t if_index)
{
    return g_wifi_nvs->sta_mbo_enabled != 0;
}

bool esp_wifi_is_ft_enabled_internal(uint8_t if_index)
{
    return g_wifi_nvs->sta_ft != 0;
}

esp_err_t esp_wifi_register_mgmt_frame_internal(uint32_t type, uint32_t subtype)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_REGISTER_MGMT_FRAME;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.value = type;
    req->extra.value = subtype;
    req->process = wifi_register_mgmt_frame;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_send_mgmt_frm_internal(const wifi_mgmt_frm_req_t *frm)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (!frm)
        return ESP_ERR_INVALID_ARG;

    if (frm->ifx > WIFI_IF_NAN)
        return ESP_ERR_WIFI_IF;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req) + sizeof(*frm) + frm->data_len);
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_SEND_MGMT_FRAME;
    req->process = wifi_send_mgmt_frame;
    req->byte8 = frm->ifx;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.ptr = NULL;
    memcpy(&req->extra, frm, sizeof(*frm) + frm->data_len);

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_action_tx_req(wifi_action_tx_req_t *action)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (!action)
        return ESP_ERR_INVALID_ARG;

    if (action->ifx > WIFI_IF_NAN)
        return ESP_ERR_WIFI_IF;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_ACTION_TX;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->extra.ptr = action;
    req->process = wifi_action_tx_process;
    req->arg.ptr = NULL;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_remain_on_channel(wifi_roc_req_t *roc)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (!roc)
        return ESP_ERR_INVALID_ARG;

    if (roc->ifx > WIFI_IF_NAN)
        return ESP_ERR_WIFI_IF;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_ROC;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->extra.ptr = roc;
    req->process = wifi_roc_process;
    req->arg.ptr = NULL;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_sta_connect_internal(const uint8_t *bssid)
{
    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (!bssid)
        return ESP_ERR_INVALID_ARG;

    wifi_ipc_config_t cfg = {
        .fn = wifi_sta_connect_internal_process,
        .arg = (void *)bssid,
        .arg_size = 0,
    };

    return esp_wifi_ipc_internal(&cfg, true);
}

void esp_wifi_sta_toggle_wpa3_security(bool disable)
{
    g_ic.sta_wpa3_disabled = disable;
}

uint8_t esp_wifi_ap_get_transition_disable_internal(void)
{
    return g_wifi_nvs->ap_transition_disable;
}

void esp_wifi_ap_set_group_mgmt_cipher_internal(wifi_cipher_type_t cipher)
{
    g_ic.ap_group_mgmt_cipher = cipher_type_map_public_to_internal(cipher);
}

bool esp_wifi_is_wpa3_compatible_mode_enabled(uint8_t if_index)
{
    if (if_index == WIFI_IF_AP)
        return g_wifi_nvs->ap_wpa3_com != 0;

    if (if_index != WIFI_IF_STA)
        return false;

    if (g_wifi_nvs->sta_wpa3_com_d)
        return false;

    return g_wifi_nvs->sta_pmf_capable != 0;
}

void esp_wifi_set_sigma_internal(bool flag)
{
    g_ic.byte680 = flag;
}

int esp_wifi_disarm_sta_connection_timer_internal(void)
{
    struct ieee80211vap *vap;

    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    vap = g_ic.ic_vap[WIFI_IF_STA];
    if (vap) {
        void *timer = &vap->iv_mgt_timer;

        g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
        g_osi_funcs_p->_timer_disarm(timer);
        g_osi_funcs_p->_timer_done(timer);
    } else {
        g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
    }
    return 0;
}

int wifi_sta_connect_internal_process(void *arg)
{
    int result = cnx_do_handoff_internal(arg);

    if (result == 1)
        return -1;
    return result == 4 ? -1 : 0;
}

int esp_wifi_set_igtk_internal(uint8_t if_index, const wifi_wpa_igtk_t *igtk)
{
    uint16_t keyid;

    if (if_index == WIFI_IF_STA) {
        g_ic.sta_pmf_enabled = 1;
        keyid = igtk->keyid[1] << 8 | igtk->keyid[0];
        if ((int16_t)(keyid & ~0x100) == 0x400)
            keyid >>= 8;
        keyid &= 0xff;
        if (keyid == 4) {
            s_sta_igtk_active_idx = keyid;
            memcpy(&s_sta_igtk[0], igtk, sizeof(*igtk));
        } else if (keyid == 5) {
            s_sta_igtk_active_idx = keyid;
            memcpy(&s_sta_igtk[1], igtk, sizeof(*igtk));
        } else {
            return -1;
        }
        return 0;
    }
    if (if_index == WIFI_IF_AP) {
        keyid = igtk->keyid[1] << 8 | igtk->keyid[0];
        if (keyid == 4) {
            s_ap_igtk_active_idx = keyid;
            memcpy(&s_ap_igtk[0], igtk, sizeof(*igtk));
        } else if (keyid == 5) {
            s_ap_igtk_active_idx = keyid;
            memcpy(&s_ap_igtk[1], igtk, sizeof(*igtk));
        } else {
            return -1;
        }
        return 0;
    }
    SUPP_LOGD(13, "Invalid interface");
    return -1;
}

static uint8_t ieee80211_scan_op_class_channels(uint8_t min_chan, uint8_t max_chan, uint8_t inc, uint8_t bw,
                                               const struct regdomain *domain,
                                               wifi_scan_channel_bitmap_t *non_pref_channels)
{
    uint8_t supported = 0;

    for (uint8_t channel = min_chan; channel <= max_chan; channel += inc) {
        if (ieee80211_regdomain_chan_in_range(channel)) {
            if (bw == SUPP_OPER_BW20) {
                supported = 1;
            } else if ((unsigned)bw - SUPP_OPER_BW40PLUS <= SUPP_OPER_BW40 - SUPP_OPER_BW40PLUS &&
                       get_channel_max_bandwidth(channel, domain) > WIFI_BW20) {
                if (bw == SUPP_OPER_BW40PLUS && ((SUPP_BW40PLUS_CHANNELS >> CHANNEL_TO_BIT_NUMBER(channel)) & 1))
                    supported = 1;
                else if (bw == SUPP_OPER_BW40MINUS && ((SUPP_BW40MINUS_CHANNELS >> CHANNEL_TO_BIT_NUMBER(channel)) & 1))
                    supported = 1;
            }
        } else if (chm_get_band_from_chan(min_chan) == WIFI_BAND_2G) {
            non_pref_channels->ghz_2_channels |= CHANNEL_TO_BIT(channel);
        }
    }
    return supported;
}

__attribute__((optimize("no-tree-dce")))
uint8_t esp_wifi_op_class_supported_internal(uint8_t op_class, uint8_t min_chan, uint8_t max_chan,
                                            uint8_t inc, uint8_t bw, wifi_scan_channel_bitmap_t *non_pref_channels)
{
    wifi_band_mode_t mode = 0;
    char country[3] = {0};
    const struct regdomain *domain;
    int has_2g = false;

    esp_wifi_get_country_code(country);
    domain = ieee80211_get_regdomain(country);
    esp_wifi_get_band_mode(&mode);
    if (mode == WIFI_BAND_MODE_2G_ONLY || mode == WIFI_BAND_MODE_AUTO)
        has_2g = true;

    if (op_class >= 115 && op_class <= 130)
        return 0;
    if (op_class >= 81 && op_class <= 84 && !has_2g)
        return 0;

    return ieee80211_scan_op_class_channels(min_chan, max_chan, inc, bw, domain, non_pref_channels);
}
