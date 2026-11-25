#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "esp_wifi.h"
#include "rom/ets_sys.h"

#include "ieee80211.h"
#include "net80211_api.h"
#include "net80211_types.h"
#include "pp_types.h"
#include "wdev_types.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"
#include "wifi_osi.h"

/* Feature bits of wifi_init_config_t.feature_caps, ESP-IDF esp_wifi.h. */
#define LE_READ_2(p) ((uint16_t)((p)[0] | ((p)[1] << 8)))

#define WIFI_EVENT_STA_DISCONNECTED 5
#define IEEE80211_STATUS_ALG 13

int wifi_nvs_compare_cfg_diff(unsigned index, const void *value);

/* Action categories, IEEE 802.11-2020 table 9-51. */
#define IEEE80211_ACTION_CAT_PUBLIC 4
#define IEEE80211_ACTION_CAT_HT 7
#define IEEE80211_ACTION_CAT_UNPROT_WNM 11
#define IEEE80211_ACTION_CAT_SELF_PROT 15
#define IEEE80211_ACTION_CAT_VHT 21
#define IEEE80211_ACTION_CAT_UNPROT_S1G 22
#define IEEE80211_ACTION_CAT_VENDOR 127

/* The carrier sense threshold state of the dynamic carrier sense algorithm. */
struct dynamic_cs {
    int8_t byte0;
    int8_t byte1;
    uint8_t byte2;
    uint8_t byte3;
    uint8_t pad4[4];
    int8_t byte8;
    uint8_t pad9[3];
};

int ieee80211_timer_process(uint32_t sig, uint8_t type, void *arg);
int sta_input(struct ieee80211vap *vap, struct esf_buf *eb, int rssi, int noise);
void sta_eapol_txdone_cb(struct esf_buf *eb);
bool is_off_channel(void);
void pm_enable_send_wake_null_on_channel(void);
void pm_send_nullfunc(void);
void set_rx_sense(int8_t threshold);
int wifi_event_post(int32_t event_id, void *event_data, size_t event_data_size);

extern void *sta_rxcb;

uint8_t esp_test_dump_htc;
uint8_t in_rssi_adjust;
uint8_t rssi_index;
int32_t rssi_saved[2];
static uint8_t s_disconnect_evt_pending;
void *s_eapol_txdone_cb;
static uint8_t s_pending_disconnect_evt[41];
ETSTimer send_wake_null_timer;
ETSTimer sta_csa_timer;
struct dynamic_cs g_dynamic_cs = {
    .byte0 = -99,
    .byte1 = -65,
    .byte3 = 15,
    .byte8 = -99,
};
uint8_t send_deauth = 1;

bool ieee80211_is_action_category_robust(int category)
{
    switch (category) {
    case IEEE80211_ACTION_CAT_PUBLIC:
    case IEEE80211_ACTION_CAT_HT:
    case IEEE80211_ACTION_CAT_UNPROT_WNM:
    case IEEE80211_ACTION_CAT_SELF_PROT:
    case 20:
    case IEEE80211_ACTION_CAT_VHT:
    case IEEE80211_ACTION_CAT_UNPROT_S1G:
    case IEEE80211_ACTION_CAT_VENDOR:
        return false;
    default:
        return true;
    }
}

int send_wake_null_timeout(void *arg)
{
    return ieee80211_timer_process(7, 33, NULL);
}

int sta_assoc_comeback(void *arg)
{
    return ieee80211_timer_process(7, 16, NULL);
}

int sta_try_sa_query(void *arg)
{
    return ieee80211_timer_process(7, 14, NULL);
}

int sta_sa_query_timeout(void *arg)
{
    return ieee80211_timer_process(7, 15, NULL);
}

void send_wake_null_timeout_process(void)
{
    if (is_off_channel())
        pm_enable_send_wake_null_on_channel();
    else
        pm_send_nullfunc();
}

void wifi_sta_reg_eapol_txdone_cb(void *cb)
{
    s_eapol_txdone_cb = cb;
    ic_register_tx_cb(sta_eapol_txdone_cb, 3, 1);
}

void ieee80211_sta_tx_disconnect_cb(struct esf_buf *eb)
{
    if (s_disconnect_evt_pending) {
        wifi_event_post(WIFI_EVENT_STA_DISCONNECTED, s_pending_disconnect_evt, sizeof(s_pending_disconnect_evt));
        s_disconnect_evt_pending = 0;
    }
}

void wifi_sta_reg_rxcb(void *cb)
{
    sta_rxcb = cb;
}

int sta_michael_mic_failure(uint16_t is_unicast)
{
    if (g_ic.wpa_cb && g_ic.wpa_cb->wpa_michael_mic_failure)
        return g_ic.wpa_cb->wpa_michael_mic_failure(is_unicast);

    WIFI_LOGE(63, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5), "wpa michael mic failure cb empty");

    return -1;
}

void sta_sae_send_auth(struct ieee80211_node *ni, int sequence, int status)
{
    if (!ni)
        return;

    switch (sequence) {
    case 1:
        g_ic.byte527 = 0;
        ieee80211_send_mgmt(ni, IEEE80211_FC0_SUBTYPE_AUTH, (status << 16) | 1);
        break;
    case 2:
        g_ic.byte527 = 1;
        ieee80211_send_mgmt(ni, IEEE80211_FC0_SUBTYPE_AUTH, (status << 16) | 2);
        pm_on_coex_schm_status_config(2);
        if (g_osi_funcs_p->_coex_status_get())
            pm_on_coex_schm_process_restart();
        break;
    }
}

uint8_t ieee80211_wme_standard_ac_to_esp_ac(uint8_t ac)
{
    const uint8_t esp_ac[4] = { 2, 3, 1, 0 };

    if (ac > 3) {
        WIFI_LOGE(70, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5), "invalid ac=%d", ac);
        return ac;
    }

    return esp_ac[ac];
}

void reset_cs_thres(void)
{
    if (g_ic.dynamic_cs) {
        g_dynamic_cs.byte2 = 0;
        g_dynamic_cs.byte8 = -99;
        set_rx_sense(-99);
    }
}

void ieee80211_parse_obss_scan_param(struct ieee80211_node *ni, const uint8_t *param)
{
    if (ni && param)
        memcpy(ni->ni_obss_scan_param, param, sizeof(ni->ni_obss_scan_param));
}

int sta_bip_check(struct esf_buf *eb)
{
    uint8_t *frame = (uint8_t *)eb->desc->buf;
    int subtype;

    if (eb->bit13)
        frame += 8;

    subtype = frame[0] & IEEE80211_FC0_SUBTYPE_MASK;
    switch (subtype) {
    case IEEE80211_FC0_SUBTYPE_ACTION:
        if (!ieee80211_is_action_category_robust(frame[24]))
            break;
    case IEEE80211_FC0_SUBTYPE_DEAUTH:
    case IEEE80211_FC0_SUBTYPE_DISASSOC:
        if (ieee80211w_get_active_igtk_key_id(WIFI_IF_STA) == 0xffff)
            break;

        if (g_ic.sta_mgmt_group_cipher == 13 || g_ic.sta_mgmt_group_cipher == 14)
            return ieee80211_crypto_gmac_decrypt(WIFI_IF_STA, eb);

        if (g_ic.sta_mgmt_group_cipher == 9)
            return ieee80211_crypto_aes_128_cmac_decrypt(WIFI_IF_STA, eb);
        break;
    }

    return 0;
}

bool sta_is_wpa3_enabled(void)
{
    return (g_wifi_menuconfig.feature_caps & CONFIG_FEATURE_WPA3_SAE_BIT) && !g_ic.sta_wpa3_disabled;
}

bool sta_is_11r_enabled(void)
{
    return (g_wifi_menuconfig.feature_caps & CONFIG_FEATURE_11R_BIT) != 0;
}

bool sta_is_wifi_ent_enabled(void)
{
    return (g_wifi_menuconfig.feature_caps & CONFIG_FEATURE_WIFI_ENT_BIT) != 0;
}

bool sta_is_bss_max_idle_enabled(void)
{
    return (g_wifi_menuconfig.feature_caps & CONFIG_FEATURE_BSS_MAX_IDLE_BIT) != 0;
}

bool sta_support_auto_mode_connect_passive_channel_hidden_ap(void)
{
    return (g_wifi_menuconfig.feature_caps & CONFIG_FEATURE_WIFI_PASSIVE_HIDDEN_AP_BIT) != 0;
}

struct wifi_owe_data *sta_get_owe_data(void)
{
    return &g_wifi_nvs->sta_owe_record;
}

int sta_update_power_off_reset_flag(int state)
{
    struct wifi_nvs *nvs = wifi_nvs_get();
    uint8_t reset;
    int ret = 0;

    if (state == IEEE80211_S_AUTH || state == IEEE80211_S_ASSOC || state == IEEE80211_S_RUN) {
        reset = 1;
    } else if (state == IEEE80211_S_INIT) {
        reset = 0;
    } else {
        return 0;
    }

    if (wifi_nvs_compare_cfg_diff(61, &reset)) {
        nvs->sta_pwr_reset = reset;
        ret = wifi_nvs_set(61, reset, g_ic.ic_storage == WIFI_STORAGE_FLASH);
        if (!ret)
            ret = wifi_nvs_commit();
    }

    return ret;
}

void sta_auth_ft(struct ieee80211_node *ni, const uint8_t *frame, int rssi,
                 int noise, int sequence, int status)
{
    if (!ni || !ni->ni_vap || sequence == 2)
        return;

    WIFI_LOGD(64, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "invaild seq=%d or status %d", sequence, status);
    ieee80211_sta_new_state(&g_ic, IEEE80211_S_INIT,
                           (WIFI_REASON_AUTH_FAIL << 8) | IEEE80211_FC0_SUBTYPE_AUTH);
}

void sta_auth_open(struct ieee80211_node *ni, const uint8_t *frame, int rssi,
                   int noise, int sequence, int status)
{
    struct ieee80211vap *vap;

    if (!ni)
        return;

    vap = ni->ni_vap;
    if (!vap)
        return;

    if (sequence != 2) {
        WIFI_LOGD(65, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "invaild seq=%d", sequence);
        ieee80211_sta_new_state(&g_ic, IEEE80211_S_INIT,
                               (WIFI_REASON_AUTH_FAIL << 8) | IEEE80211_FC0_SUBTYPE_AUTH);
    } else if (status == IEEE80211_STATUS_ALG) {
        g_ic.byte516 = 2;
        WIFI_LOGD(66, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                  "invaild status %d in auth response, retry auth request", status);
        ieee80211_send_mgmt(vap->iv_bss, IEEE80211_FC0_SUBTYPE_AUTH, 1);
    } else if (status) {
        WIFI_LOGD(67, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "invaild status %d in auth response", status);
        ieee80211_sta_new_state(&g_ic, IEEE80211_S_INIT, status << 8);
    }
}

void sta_sa_query_process_timeout(void)
{
    struct ieee80211_node *ni = g_ic.ic_vap[WIFI_IF_STA]->iv_bss;

    if (!ni) {
        WIFI_LOGW(105, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2) | WIFI_LOG_SUBMODULE(16),
                  "BSS already removed, simply leave...");
        return;
    }

    g_osi_funcs_p->_timer_disarm(ni->timer776);
    g_osi_funcs_p->_timer_done(ni->timer776);
    WIFI_LOGI(106, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6),
              "No response to %d SA Queries, reset connection sending disassoc", ni->ni_sa_query_count);
    ni->ni_sa_query_count = 0;
    ni->ni_sa_query_pending = false;
    ieee80211_sta_new_state(&g_ic, IEEE80211_S_INIT, WIFI_REASON_SA_QUERY_TIMEOUT << 8);
}

WIFI_RX_IRAM_SECTION(62) int sta_rx_cb(struct esf_buf *eb, int rssi, int noise)
{
    return sta_input(g_ic.ic_vap[WIFI_IF_STA], eb, rssi, noise);
}

bool ieee80211_alloc_challenge(struct ieee80211vap *vap);
int ieee80211_send_action(struct ieee80211_node *ni, int category, int action, void *arg);
void hal_enable_sta_tsf(void);
void hal_disable_sta_tsf(void);
void ieee80211_update_bandwidth(struct ieee80211vap *vap);
void ftm_initiator_cleanup(void);
void wifi_disconnect_process(int reason);
void clear_bss_queue(void);

void sta_auth_shared(struct ieee80211_node *ni, const uint8_t *frame,
                     const uint8_t *elements, const uint8_t *end,
                     int arg4, int arg5, int sequence, int status)
{
    struct ieee80211vap *vap;
    const uint8_t *challenge = NULL;

    if (!ni)
        return;
    vap = ni->ni_vap;
    if (!vap)
        return;
    if (status == IEEE80211_STATUS_ALG) {
        g_ic.byte516 = 2;
        WIFI_LOGD(68, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                  "invalid status %d in shared auth response, retry auth request", status);
        ieee80211_send_mgmt(ni, IEEE80211_FC0_SUBTYPE_AUTH, 1);
        return;
    }
    if (!(vap->iv_flags & 16) || (g_ic.byte516 != 2 && g_ic.byte516 != 4))
        goto fail;
    if (elements + 1 < end) {
        if (elements[1] + 1 >= end - elements)
            goto fail;
        if (elements[0] == 16)
            challenge = elements;
    } else if (elements == end && sequence == 2 && status == 0) {
        return;
    }
    if ((unsigned)(sequence - 2) <= 1 && (!challenge || challenge[1] != 128))
        goto fail;
    switch (sequence) {
    case 2:
        if (!ieee80211_alloc_challenge(vap))
            return;
        memcpy(vap->iv_challenge, challenge + 2, challenge[1]);
        WIFI_LOGD(69, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "auth_shared: sta send auth, seq=%d", 3);
        ieee80211_send_mgmt(ni, IEEE80211_FC0_SUBTYPE_AUTH, 3);
        break;
    case 4:
        if (vap->iv_challenge) {
            g_osi_funcs_p->_free(vap->iv_challenge);
            vap->iv_challenge = NULL;
        }
        break;
    }
    return;
fail:
    if (vap->iv_state == IEEE80211_S_AUTH)
        ieee80211_sta_new_state(&g_ic, IEEE80211_S_INIT, 6 << 8);
}

void sta_retry_assoc(void)
{
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_STA];

    if (!vap->iv_bss)
        return;
    g_osi_funcs_p->_timer_disarm(vap->timer84);
    g_osi_funcs_p->_timer_done(vap->timer84);
    if (sta_is_wpa3_enabled() && g_ic.byte516 == 6) {
        g_ic.wpa_cb->wpa_sta_clear_curr_pmksa();
        ieee80211_sta_new_state(&g_ic, IEEE80211_S_AUTH, IEEE80211_FC0_SUBTYPE_AUTH);
    } else {
        ieee80211_sta_new_state(&g_ic, IEEE80211_S_ASSOC, 0);
    }
}

void sta_try_sa_query_process(void)
{
    struct ieee80211_node *ni = g_ic.ic_vap[WIFI_IF_STA]->iv_bss;

    if (!ni) {
        WIFI_LOGW(107, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2) | WIFI_LOG_SUBMODULE(16),
                  "BSS already removed, simply leave...");
        return;
    }
    if (!ni->ni_sa_query_count) {
        WIFI_LOGI(108, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6),
                  "starting SA query procedure with AP(%02x:%02x:%02x:%02x:%02x:%02x)",
                  ni->ni_macaddr[0], ni->ni_macaddr[1], ni->ni_macaddr[2],
                  ni->ni_macaddr[3], ni->ni_macaddr[4], ni->ni_macaddr[5]);
        ni->ni_sa_query_pending = true;
        g_osi_funcs_p->_timer_disarm(ni->timer796);
        g_osi_funcs_p->_timer_done(ni->timer796);
        g_osi_funcs_p->_timer_setfn(ni->timer796, (void (*)(void *))sta_sa_query_timeout, NULL);
        g_osi_funcs_p->_timer_arm(ni->timer796, 1024, false);
        g_osi_funcs_p->_timer_disarm(ni->timer776);
        g_osi_funcs_p->_timer_done(ni->timer776);
        g_osi_funcs_p->_timer_setfn(ni->timer776, (void (*)(void *))sta_try_sa_query, NULL);
        g_osi_funcs_p->_timer_arm(ni->timer776, 200, true);
    }
    if (!ni->ni_sa_query_count) {
        g_osi_funcs_p->_get_random((uint8_t *)&ni->ni_sa_query_trans_id, 2);
        ni->ni_sa_query_trans_id %= 65525;
    } else if (ni->ni_sa_query_count == 10) {
        g_osi_funcs_p->_timer_disarm(ni->timer796);
        g_osi_funcs_p->_timer_done(ni->timer796);
        sta_sa_query_process_timeout();
        return;
    } else {
        ni->ni_sa_query_trans_id++;
    }
    ieee80211_send_action(ni, 8, 0, &ni->ni_sa_query_trans_id);
    ni->ni_sa_query_count++;
}

int wifi_station_start(uint8_t *mac)
{
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_STA];
    int flags = g_ic.byte476;

    if (!vap)
        return 0x3007;
    if (vap->byte321 & 2)
        return 0;
    s_disconnect_evt_pending = 0;
    if (g_ic.wpa_cb) {
        g_ic.bss_queue.stqh_first = NULL;
        g_ic.bss_queue.stqh_last = &g_ic.bss_queue.stqh_first;
        g_ic.wpa_cb->wpa_sta_init();
    }
    hal_enable_sta_tsf();
    WIFI_LOGI(102, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0), "enable tsf");
    ic_set_vif(0, 0, mac, 0, (flags >> 4) & 1, g_ic.espnow_init_flag);
    WIFI_LOGD(103, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
              "connect status %d -> %d", g_ic.ic_vap[0]->byte320, 0);
    g_ic.ic_vap[0]->byte320 = 0;
    vap->byte321 |= 2;
    wifi_event_post(2, NULL, 0);
    if (g_ic.ic_vap[WIFI_IF_AP])
        ieee80211_update_bandwidth(g_ic.ic_vap[WIFI_IF_AP]);
    return 0;
}

int wifi_station_stop(void)
{
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_STA];
    int flags;

    if (!vap || !(vap->byte321 & 2))
        return 0;
    flags = g_ic.byte476;
    ftm_initiator_cleanup();
    WIFI_LOGD(104, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
              "connect status %d -> %d", g_ic.ic_vap[0]->byte320, 0);
    g_ic.ic_vap[0]->byte320 = 0;
    vap->byte321 &= ~2;
    wifi_disconnect_process(0);
    if (s_disconnect_evt_pending) {
        wifi_event_post(WIFI_EVENT_STA_DISCONNECTED, s_pending_disconnect_evt, sizeof(s_pending_disconnect_evt));
        s_disconnect_evt_pending = 0;
    }
    ic_set_vif(0, 1, NULL, 0, (flags >> 4) & 1, g_ic.espnow_init_flag);
    hal_disable_sta_tsf();
    clear_bss_queue();
    if (g_ic.wpa_cb)
        g_ic.wpa_cb->wpa_sta_deinit();
    wifi_event_post(3, NULL, 0);
    return 0;
}

void ieee80211_set_bss_max_idle_period(struct ieee80211_node *ni, const uint8_t *ie)
{
    if (!ie)
        return;

    uint16_t period = LE_READ_2(ie + 2);
    uint8_t options = ie[4];

    ni->ni_bss_max_idle_period = period;
    ni->ni_bss_max_idle_protected = options & 1;
    WIFI_LOGI(92, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0), "BSS max idle period:%d(1000TU), protected keep alive:%s",
              ni->ni_bss_max_idle_period, (ie[4] & 1) ? "TRUE" : "FALSE");
}

int ieee80211_parse_wmeparams(struct ieee80211_node *ni, const uint8_t *ie)
{
    uint8_t *node = (uint8_t *)ni;
    uint8_t qosinfo;
    uint8_t count;
    const uint8_t *ac;

    if (ie[1] < 24)
        return -1;
    qosinfo = ie[8];
    count = qosinfo & 15;
    if (node[37] && node[135] == count)
        return 0;
    node[37] = 1;
    node[135] = count;
    node[16] = qosinfo >> 7;
    ac = ie + 10;
    for (int i = 0; i < 4; i++, ac += 4) {
        uint8_t *parameters = node + ieee80211_wme_standard_ac_to_esp_ac((uint8_t)i) * 7;
        int aci_aifsn = ac[0];

        parameters[137] = (aci_aifsn >> 4) & 1;
        parameters[138] = ac[0] & 15;
        parameters[139] = ac[1] & 15;
        parameters[140] = ac[1] >> 4;
        parameters[141] = ac[2];
    }
    return 1;
}

void cnx_auth_timeout(void *arg);

void sta_auth_sae(struct ieee80211_node *ni, const uint8_t *frame, size_t length,
                  int sequence, int status)
{
    struct ieee80211vap *vap;
    uint8_t authmode;

    if (!ni)
        return;
    vap = ni->ni_vap;
    if (!vap || !sta_is_wpa3_enabled())
        return;
    authmode = g_ic.byte516 & ~2;
    if (authmode != 4) {
        if (vap->iv_state == IEEE80211_S_AUTH)
            ieee80211_sta_new_state(&g_ic, IEEE80211_S_INIT, 0xcab0);
        return;
    }
    switch (sequence) {
    case 1:
        if (status == 76)
            return;
        g_osi_funcs_p->_timer_disarm(vap->iv_mgt_timer);
        g_osi_funcs_p->_timer_done(vap->iv_mgt_timer);
        g_osi_funcs_p->_timer_setfn(vap->iv_mgt_timer, cnx_auth_timeout, NULL);
        g_osi_funcs_p->_timer_arm(vap->iv_mgt_timer, 2000, false);
        break;
    case 2:
        g_ic.byte527 = 0;
        break;
    }
}
