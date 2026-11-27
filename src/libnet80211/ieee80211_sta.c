/*-
 * Copyright (c) 2007-2008 Sam Leffler, Errno Consulting
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR
 * IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
 * OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
 * IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT,
 * INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
 * NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "esp_mesh_decls.h"
#include "esp_private/esp_wifi_he_types_private.h"
#include "esp_wifi.h"
#include "rom/ets_sys.h"

#include "chm_types.h"
#include "ieee80211.h"
#include "misc_nvs.h"
#include "net80211_api.h"
#include "net80211_types.h"
#include "pp_types.h"
#include "scan_types.h"
#include "sta_assoc_packets.h"
#include "wdev_types.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"
#include "wifi_osi.h"

/* Feature bits of wifi_init_config_t.feature_caps, ESP-IDF esp_wifi.h. */
#define LE_READ_2(p) ((uint16_t)((p)[0] | ((p)[1] << 8)))

#define WIFI_EVENT_STA_DISCONNECTED 5
#define IEEE80211_STATUS_ALG 13

bool wifi_nvs_compare_cfg_diff(unsigned index, const void *value);

/* Action categories, IEEE 802.11-2020 table 9-51. */
#define IEEE80211_ACTION_CAT_PUBLIC 4
#define IEEE80211_ACTION_CAT_HT 7
#define IEEE80211_ACTION_CAT_UNPROT_WNM 11
#define IEEE80211_ACTION_CAT_SELF_PROT 15
#define IEEE80211_ACTION_CAT_VHT 21
#define IEEE80211_ACTION_CAT_UNPROT_S1G 22
#define IEEE80211_ACTION_CAT_VENDOR_PROTECTED 126
#define IEEE80211_ACTION_CAT_VENDOR 127

/* The carrier sense threshold state of the dynamic carrier sense algorithm. */
struct dynamic_cs {
    int8_t min_thres;
    int8_t max_thres;
    int8_t rssi;
    uint8_t margin;
    uint32_t update_time;
    int8_t thres;
    uint8_t pad9[3];
};

#define IEEE80211_FC0_VERSION_MASK 0x03
#define IEEE80211_FC0_SUBTYPE_NDPA 0x50
#define IEEE80211_QOS_ACKPOLICY 0x60
#define IEEE80211_QOS_AMSDU 0x80
#define IEEE80211_SEQ_SEQ_SHIFT 4
#define IEEE80211_CRC_LEN 4
#define IEEE80211_MGMT_TID 17
#define IEEE80211_HAS_SEQ(type) (((type) & 0x4) == 0)
#define IEEE80211_ADDR_EQ(a1, a2) (memcmp(a1, a2, 6) == 0)
#define IEEE80211_QOS_HAS_SEQ(wh)                                                     \
    (((wh)->i_fc[0] & (IEEE80211_FC0_TYPE_MASK | IEEE80211_FC0_SUBTYPE_QOS)) == \
     (IEEE80211_FC0_TYPE_DATA | IEEE80211_FC0_SUBTYPE_QOS))

/* Set on a frame that the A-MPDU reorder queue passes up again. */
#define ESF_RX_INFO_AMPDU_MPDU 0x020

#define IEEE80211_STATUS_TOOMANY 17
#define IEEE80211_STATUS_INVALID_PMKID 53

#define STA_SET_CONNECT_STATUS(n, status)                                                    \
    do {                                                                                     \
        WIFI_LOGD(n, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "connect status %d -> %d", \
                  g_ic.ic_vap[WIFI_IF_STA]->byte320, status);                                \
        g_ic.ic_vap[WIFI_IF_STA]->byte320 = status;                                          \
    } while (0)

int ieee80211_timer_process(uint32_t sig, uint8_t type, void *arg);
int sta_input(struct ieee80211vap *vap, struct esf_buf *eb, int rssi, int noise);
void sta_eapol_txdone_cb(struct esf_buf *eb);
bool cnx_csa_fn(void *arg);
int wifi_mesh_event_post(int32_t event_id, void *event_data, size_t event_data_size);
struct ieee80211_key *ieee80211_get_key(uint32_t idx);
bool is_off_channel(void);
void pm_enable_send_wake_null_on_channel(void);
void pm_send_nullfunc(void);
void set_rx_sense(int8_t threshold);
int wifi_event_post(int32_t event_id, void *event_data, size_t event_data_size);

extern struct scan_ctx gScanStruct;
extern wifi_rxcb_t sta_rxcb;
extern void (*mesh_rxcb)(int ifx, void *data, uint16_t len, const uint8_t *src, uint16_t seq, int rate);

void sta_recv_ctl(struct ieee80211_node *ni, struct esf_buf *eb, int subtype);
void sta_recv_mgmt(struct ieee80211vap *vap, struct esf_buf *eb, int subtype, int rssi, int nf);
void pm_hmac_rx_data_process(void *data, uint16_t len);
int ieee80211_parse_htc(struct ieee80211_node *ni, struct esf_buf *eb);
void hal_he_set_ersu(bool disable);
int ieee80211_gettid(const void *wh);
int check_bss_queue(const uint8_t *bssid);
int ieee80211_ampdu_reorder(struct ieee80211_node *ni, struct esf_buf *eb);
struct ieee80211_key *ieee80211_crypto_decap(struct ieee80211_node *ni, struct esf_buf *eb, int hdrlen);
struct esf_buf *ieee80211_decap(struct esf_buf *eb, const struct ieee80211_frame *frame, unsigned int len,
                                size_t hdrlen);
struct esf_buf *ieee80211_decap_amsdu(struct ieee80211vap *vap, struct esf_buf *eb);
void cnx_auth_timeout(void *arg);
void cnx_assoc_timeout(void *arg);
void cnx_add_to_blacklist(const uint8_t *bssid);
void cnx_sta_leave(struct ieee80211vap *vap, struct ieee80211_node *ni);
void cnx_sta_associated(struct ieee80211vap *vap, struct ieee80211_node *ni, bool reassoc);
void cnx_remove_all_rc(void);
void cnx_connect_next_ap(void);
void wl_clear_ap_no_lr(void);
void pm_wake_done(void);
void pm_wake_up(void);
void pm_coex_set_reconnect_policy(void);
int mesh_sta_auth_expire_time(void);
int wifi_nvs_reset_current_ap_info(void);
void hal_crypto_enable(uint32_t ifidx, uint8_t alg, uint32_t arg2, bool arg3);
int wifi_get_macaddr(uint8_t ifx, uint8_t *mac);
struct ieee80211_key *get_iav_key(const uint8_t *addr);
int ieee80211_ccmp_decrypt(struct esf_buf *eb, struct ieee80211_key *k);
int ieee80211_decrypt_espnow_pkt(struct esf_buf *eb);
int ieee80211_parse_mbssid(struct ieee80211vap *vap, struct esf_buf *eb, struct ieee80211_scanparams *sp, int isprobe,
                           int rssi);
int scan_parse_beacon(struct esf_buf *eb, struct ieee80211_scanparams *sp, int isprobe);
void cnx_beacon_timeout_process(void);
void pm_on_probe_resp_rx(uint16_t interval, uint32_t arg, uint64_t timestamp);
void pm_send_probe_stop(void);
bool pm_is_twt_start(void);
int sta_recv_assoc(struct ieee80211_node *ni, const uint8_t *frame, const uint8_t *end, int subtype, int rssi);
void sta_auth_sae(struct ieee80211_node *ni, const uint8_t *frame, size_t length, int sequence, int status);

extern volatile bool g_mesh_is_root;
extern struct chm_context *g_chm;
extern struct scan_ctx *g_scan;
extern const uint8_t ieee80211_ethbroadcast[IEEE80211_ADDR_LEN];

uint8_t esp_test_dump_htc;
uint8_t in_rssi_adjust;
uint8_t rssi_index;
int32_t rssi_saved[2];
static uint8_t s_disconnect_evt_pending;
eapol_txcb_t s_eapol_txdone_cb;
static uint8_t s_pending_disconnect_evt[41];
ETSTimer send_wake_null_timer;
ETSTimer sta_csa_timer;
struct dynamic_cs g_dynamic_cs = {
    .min_thres = -99,
    .max_thres = -65,
    .margin = 15,
    .thres = -99,
};
uint8_t send_deauth = 1;

static bool ieee80211_is_action_category_robust(int category)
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

static int sta_assoc_comeback(void *arg)
{
    return ieee80211_timer_process(7, 16, NULL);
}

static int sta_try_sa_query(void *arg)
{
    return ieee80211_timer_process(7, 14, NULL);
}

static int sta_sa_query_timeout(void *arg)
{
    return ieee80211_timer_process(7, 15, NULL);
}

void sta_eapol_txdone_cb(struct esf_buf *eb)
{
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_STA];
    struct ieee80211_frame *wh = (struct ieee80211_frame *)eb->desc->buf;
    struct ieee80211_key *k;
    uint8_t header = 0;
    int hdrlen;
    int len;

    if (eb->bit13)
        wh = (struct ieee80211_frame *)((uint8_t *)wh + 8);

    if ((wh->i_fc[0] & IEEE80211_FC0_TYPE_MASK) != IEEE80211_FC0_TYPE_DATA || eb->txinfo->ifidx || !vap ||
        vap->iv_state != IEEE80211_S_RUN)
        return;

    if (wh->i_fc[1] & IEEE80211_FC1_PROTECTED) {
        k = ieee80211_get_key(4);
        if (k)
            header = k->wk_cipher->ic_header;
    }

    hdrlen = sizeof(struct ieee80211_frame);
    if ((wh->i_fc[1] & IEEE80211_FC1_DIR_MASK) == IEEE80211_FC1_DIR_DSTODS)
        hdrlen += IEEE80211_ADDR_LEN;
    if ((wh->i_fc[0] & (IEEE80211_FC0_TYPE_MASK | IEEE80211_FC0_SUBTYPE_QOS)) ==
        (IEEE80211_FC0_TYPE_DATA | IEEE80211_FC0_SUBTYPE_QOS))
        hdrlen += 2;
    if (wh->i_fc[1] & IEEE80211_FC1_ORDER)
        hdrlen += 4;

    if (eb->txinfo->flags & PP_TXINFO_FLAG_AMPDU)
        len = eb->payload_len - 8 - header;
    else
        len = eb->payload_len - 12 - header;

    if (s_eapol_txdone_cb)
        s_eapol_txdone_cb((uint8_t *)wh + hdrlen + header + 8, len, eb->txinfo->byte19 != 1);
}

void send_wake_null_timeout_process(void)
{
    if (is_off_channel())
        pm_enable_send_wake_null_on_channel();
    else
        pm_send_nullfunc();
}

void wifi_sta_reg_eapol_txdone_cb(eapol_txcb_t cb)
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

WIFI_EXTRA_IRAM_SECTION(50) int sta_rx_eapol(struct ieee80211vap *vap, struct ieee80211_node *ni, struct esf_buf *eb)
{
    uint8_t *frm = (uint8_t *)eb->desc->buf;
    struct ether_header *eh = (struct ether_header *)(eb->bit13 ? frm + 8 : frm);

    if (g_misc_nvs->wps_type && g_misc_nvs->wps_status == 2) {
        if (!g_ic.wps_cb || !g_ic.wps_cb->wps_sm_rx_eapol)
            return 1;

        if (!g_ic.wps_cb->wps_sm_rx_eapol(eh->ether_shost, frm + 14, eb->payload_len - 14))
            WIFI_LOGD(51, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2) | WIFI_LOG_SUBMODULE(5),
                      "wps handle eapol succeed");
        else
            WIFI_LOGD(52, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2) | WIFI_LOG_SUBMODULE(5), "wps handle eapol fail");
        return 1;
    }

    if (eh->ether_type != __builtin_bswap16(ETHERTYPE_PAE) && eh->ether_type != __builtin_bswap16(ETHERTYPE_WAI))
        return (vap->iv_bss->ni_flags & 1) + 1;

    g_osi_funcs_p->_timer_disarm(&send_wake_null_timer);
    g_osi_funcs_p->_timer_done(&send_wake_null_timer);

    if (!(vap->iv_bss->ni_flags & 1) && ni->byte36 != 1 && ni->byte36 != 2)
        return 1;

    if (g_ic.sta_authmode == WPA2_AUTH_ENT || g_ic.sta_authmode == WPA2_AUTH_ENT_SHA256 ||
        g_ic.sta_authmode == WPA2_AUTH_ENT_SHA384_SUITE_B) {
        if (!g_ic.wpa2_cb || !g_ic.wpa2_cb->wpa2_sm_rx_eapol)
            return 1;

        g_ic.wpa2_cb->wpa2_sm_rx_eapol(eh->ether_shost, (uint8_t *)eb->desc->buf, eb->payload_len, ni->ni_macaddr);
        switch (g_ic.wpa2_ent_state) {
        case WPA2_ENT_EAP_STATE_SUCCESS:
            if (g_ic.wpa_cb && g_ic.wpa_cb->wpa_config_bss)
                g_ic.wpa_cb->wpa_config_bss(ni->ni_macaddr);
            break;
        case WPA2_ENT_EAP_STATE_FAIL:
            if (g_ic.wpa2_cb && g_ic.wpa2_cb->wpa2_deinit)
                g_ic.wpa2_cb->wpa2_deinit();
            break;
        }
        return 1;
    }

    if (ni->byte36 == 2) {
        if (eh->ether_type == __builtin_bswap16(ETHERTYPE_WAI) && g_ic.wapi_ops && g_ic.wapi_ops->callback0)
            g_ic.wapi_ops->callback0(eh->ether_shost, (uint8_t *)eb->desc->buf + 14, eb->payload_len - 14);
        return 1;
    }

    WIFI_LOGV(53, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2) | WIFI_LOG_SUBMODULE(5), "wpa_psk start");
    if ((g_ic.sta_authmode == WPA2_AUTH_ENT || g_ic.sta_authmode == WPA2_AUTH_ENT_SHA256 ||
         g_ic.sta_authmode == WPA2_AUTH_ENT_SHA384_SUITE_B) && g_ic.wpa2_ent_state != WPA2_ENT_EAP_STATE_SUCCESS)
        return 1;

    g_osi_funcs_p->_coex_wifi_release(46);
    if (!g_ic.wpa_cb)
        return 1;

    if (!g_ic.wpa_cb->wpa_sta_rx_eapol(eh->ether_shost, (uint8_t *)eb->desc->buf, eb->payload_len))
        WIFI_LOGV(54, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2) | WIFI_LOG_SUBMODULE(5), "wpa_psk handle fail");
    else
        WIFI_LOGV(55, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2) | WIFI_LOG_SUBMODULE(5), "wpa_psk handle succeed");
    return 1;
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
        uint8_t *parameters = node + ieee80211_wme_standard_ac_to_esp_ac(i) * 7;
        int aci_aifsn = ac[0];

        parameters[137] = (aci_aifsn >> 4) & 1;
        parameters[138] = ac[0] & 15;
        parameters[139] = ac[1] & 15;
        parameters[140] = ac[1] >> 4;
        parameters[141] = ac[2];
    }
    return 1;
}

int sta_rx_csa(struct ieee80211vap *from_vap, const struct ieee80211_csa_ie *csa)
{
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_STA];
    struct ieee80211vap *ap_vap = g_ic.ic_vap[WIFI_IF_AP];
    uint8_t cur_chan = vap->iv_channel.chan;

    if (csa->csa_newchan < 1 || csa->csa_newchan > 14) {
        WIFI_LOGW(71, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(15), "sta rx wrong csa channel=%d", csa->csa_newchan);
        return -1;
    }

    if (chm_get_band_from_chan(cur_chan) != chm_get_band_from_chan(csa->csa_newchan))
        return -1;

    if (!g_ic.ic_mesh && g_ic.byte495 == 1)
        return -1;

    if (csa->csa_newchan == cur_chan) {
        if (!g_ic.ic_mesh)
            return -1;

        WIFI_LOGI(73, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(15),
                  "<%s>sta rx csa, unchanged, newchan=%d, old=%d, csa_count:%d", from_vap ? "from beacon" : "from user",
                  csa->csa_newchan, cur_chan, csa->csa_count);
        return -1;
    }

    if (g_ic.ic_mesh && ap_vap && csa->csa_newchan == ap_vap->iv_channel.chan) {
        WIFI_LOGI(74, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(15),
                  "<%s>sta rx csa, unchanged, newchan=%d, old=%d, csa_count:%d", from_vap ? "from beacon" : "from user",
                  csa->csa_newchan, ap_vap->iv_channel.chan, csa->csa_count);
        return -1;
    }

    WIFI_LOGI(75, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(15), "sta rx csa, newchan=%d, old=%d", csa->csa_newchan, cur_chan);

    g_ic.byte495 = 1;
    g_ic.ic_csa_count = csa->csa_count;
    g_ic.ic_csa_chan.chan = csa->csa_newchan;
    g_ic.ic_csa_chan.second = 0;
    if (g_wifi_nvs->mode == WIFI_MODE_APSTA && g_ic.byte494 && csa->csa_count < g_wifi_nvs->ap_csa_count)
        g_ic.ic_csa_count = g_wifi_nvs->ap_csa_count;

    uint8_t count = g_ic.ic_csa_count;

    if (g_wifi_nvs->mode == WIFI_MODE_APSTA)
        count++;

    g_osi_funcs_p->_timer_disarm(&sta_csa_timer);
    g_osi_funcs_p->_timer_done(&sta_csa_timer);
    g_osi_funcs_p->_timer_setfn(&sta_csa_timer, cnx_csa_fn, NULL);

    if (g_ic.ic_mesh) {
        WIFI_LOGI(76, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(15), "<%s>sta rx csa, newchan=%d, old=%d, csa_count:%d",
                  from_vap ? "from beacon" : "from user", csa->csa_newchan, ap_vap ? ap_vap->iv_channel.chan : cur_chan,
                  csa->csa_count);

        mesh_event_channel_switch_t channel_switch = { .channel = g_ic.ic_csa_chan.chan };

        wifi_mesh_event_post(66, &channel_switch, sizeof(channel_switch));
        g_osi_funcs_p->_timer_arm(&sta_csa_timer, g_wifi_nvs->beacon_interval * count, false);
    } else {
        g_osi_funcs_p->_timer_arm(&sta_csa_timer, vap->iv_bss->ni_intval * count, false);
    }

    WIFI_LOGD(77, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "rx csa newchan=%d, old_chan=%d, start csa timer=%d",
              csa->csa_newchan, cur_chan, count);

    return 0;
}

void update_cs_thres(int8_t rssi)
{
    if (g_dynamic_cs.rssi)
        g_dynamic_cs.rssi = (rssi + g_dynamic_cs.rssi * 4) / 5;
    else
        g_dynamic_cs.rssi = rssi;

    if (hal_now() >= g_dynamic_cs.update_time) {
        if (hal_now() - g_dynamic_cs.update_time >= 1000000) {
            g_dynamic_cs.update_time = hal_now();
            g_dynamic_cs.thres = g_dynamic_cs.rssi - g_dynamic_cs.margin;
            if (g_dynamic_cs.thres < g_dynamic_cs.min_thres)
                g_dynamic_cs.thres = g_dynamic_cs.min_thres;
            else if (g_dynamic_cs.thres > g_dynamic_cs.max_thres)
                g_dynamic_cs.thres = g_dynamic_cs.max_thres;

            set_rx_sense(g_dynamic_cs.thres);
        }
    } else {
        g_dynamic_cs.update_time = hal_now();
    }
}

void reset_cs_thres(void)
{
    if (g_ic.dynamic_cs) {
        g_dynamic_cs.rssi = 0;
        g_dynamic_cs.thres = -99;
        set_rx_sense(-99);
    }
}

void ieee80211_parse_obss_scan_param(struct ieee80211_node *ni, const uint8_t *param)
{
    if (ni && param)
        memcpy(ni->ni_obss_scan_param, param, sizeof(ni->ni_obss_scan_param));
}

void hal_enable_sta_tsf(void);
void hal_disable_sta_tsf(void);
void ieee80211_update_bandwidth(struct ieee80211vap *vap);
__attribute__((weak)) void ftm_initiator_cleanup(void);
void wifi_disconnect_process(int reason);
void clear_bss_queue(void);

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

int ieee80211_sta_new_state(struct ieee80211com *ic, enum ieee80211_state nstate, int arg)
{
    static const char *const state_desc[] = { "init", "scan", "auth", "assoc", "cac", "run", "csa", "sleep", "unknown" };
    struct wifi_nvs *nvs = g_wifi_nvs;
    struct ieee80211vap *vap = ic->ic_vap[WIFI_IF_STA];
    uint8_t reason = arg >> 8;
    uint8_t frame_subtype = arg;
    struct wifi_nvs *cfg = wifi_nvs_get();
    enum ieee80211_state ostate = vap->iv_state;
    const char *ostate_name = ostate < 8 ? state_desc[ostate] : "unknown";
    wifi_event_sta_disconnected_t evt;
    struct ieee80211_node *ni;
    int subtype;
    int post;
    int i;

    WIFI_LOGI(3, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "state: %s -> %s (0x%x)", ostate_name,
              nstate < 8 ? state_desc[nstate] : "unknown", arg);
    vap->iv_state = nstate;
    sta_update_power_off_reset_flag(nstate);
    ni = vap->iv_bss;
    if (ni) {
        evt.rssi = ni->ni_rc_rssi;
    } else {
        evt.rssi = -128;
        ni = vap->node232;
    }

    switch (nstate) {
    case IEEE80211_S_INIT:
        if (s_disconnect_evt_pending) {
            wifi_event_post(WIFI_EVENT_STA_DISCONNECTED, s_pending_disconnect_evt, sizeof(s_pending_disconnect_evt));
            s_disconnect_evt_pending = 0;
        }

        g_osi_funcs_p->_coex_wifi_release(1);
        WIFI_LOGD(4, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "stop beacon and connect timers");
        g_osi_funcs_p->_timer_disarm(vap->timer24);
        g_osi_funcs_p->_timer_done(vap->timer24);
        g_osi_funcs_p->_timer_disarm(&vap->iv_mgt_timer);
        g_osi_funcs_p->_timer_done(&vap->iv_mgt_timer);
        pm_on_coex_schm_status_config(0);
        if (g_osi_funcs_p->_coex_status_get())
            pm_on_coex_schm_process_restart();

        switch (ostate) {
        case IEEE80211_S_RUN:
        case IEEE80211_S_SLEEP:
            if (g_ic.ic_vap[WIFI_IF_STA]->byte320 == 1) {
                pm_wake_done();
                pm_coex_set_reconnect_policy();
                if (g_ic.byte516 != 1 && g_ic.byte516 != 2) {
                    g_osi_funcs_p->_timer_disarm(&send_wake_null_timer);
                    g_osi_funcs_p->_timer_done(&send_wake_null_timer);
                }
            }

            switch (frame_subtype) {
            case IEEE80211_FC0_SUBTYPE_DISASSOC:
            case IEEE80211_FC0_SUBTYPE_DEAUTH:
                WIFI_LOGD(5, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "recv deauth/disassoc");
                if (g_ic.sta_pmf_enabled)
                    g_ic.sta_pmf_enabled = 0;
                evt.reason = reason;
                post = 1;
                if (!g_misc_nvs->wps_status) {
                    if (g_ic.ic_vap[WIFI_IF_STA]->byte320 == 5) {
                        STA_SET_CONNECT_STATUS(6, 4);
                    } else {
                        STA_SET_CONNECT_STATUS(7, 2);
                        cnx_add_to_blacklist(ni->ni_macaddr);
                    }
                }
                break;
            case 0:
                if (reason == WIFI_REASON_HANDSHAKE_TIMEOUT || reason == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT) {
                    evt.reason = reason;
                    STA_SET_CONNECT_STATUS(8, 2);
                    WIFI_LOGD(9, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "send deauth for 4 way handshake timeout(%d)",
                              evt.reason);
                    cnx_add_to_blacklist(ni->ni_macaddr);
                    subtype = IEEE80211_FC0_SUBTYPE_DEAUTH;
                    reason = WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT;
                } else if (reason == WIFI_REASON_BEACON_TIMEOUT) {
                    evt.reason = WIFI_REASON_BEACON_TIMEOUT;
                    STA_SET_CONNECT_STATUS(10, 3);
                    WIFI_LOGD(11, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "send diassoc for beacon timeout(%d)",
                              WIFI_REASON_BEACON_TIMEOUT);
                    subtype = IEEE80211_FC0_SUBTYPE_DISASSOC;
                    reason = WIFI_REASON_DISASSOC_DUE_TO_INACTIVITY;
                } else if (reason == WIFI_REASON_AUTH_EXPIRE) {
                    evt.reason = reason;
                    STA_SET_CONNECT_STATUS(12, 6);
                    subtype = IEEE80211_FC0_SUBTYPE_DEAUTH;
                    reason = WIFI_REASON_AUTH_LEAVE;
                } else if (reason == WIFI_REASON_DISASSOC_DUE_TO_INACTIVITY) {
                    evt.reason = reason;
                    STA_SET_CONNECT_STATUS(13, 6);
                    subtype = IEEE80211_FC0_SUBTYPE_DISASSOC;
                    reason = WIFI_REASON_DISASSOC_DUE_TO_INACTIVITY;
                } else if (reason == WIFI_REASON_SA_QUERY_TIMEOUT) {
                    evt.reason = WIFI_REASON_SA_QUERY_TIMEOUT;
                    STA_SET_CONNECT_STATUS(14, 6);
                    subtype = IEEE80211_FC0_SUBTYPE_DISASSOC;
                    reason = WIFI_REASON_DISASSOC_DUE_TO_INACTIVITY;
                } else if (reason != 0) {
                    STA_SET_CONNECT_STATUS(15, 6);
                    if (reason != WIFI_REASON_BSS_TRANSITION_DISASSOC) {
                        evt.reason = reason;
                    } else {
                        evt.reason = WIFI_REASON_ROAMING;
                        g_ic.byte640 = 1;
                    }
                    subtype = IEEE80211_FC0_SUBTYPE_DEAUTH;
                } else {
                    evt.reason = WIFI_REASON_ASSOC_LEAVE;
                    STA_SET_CONNECT_STATUS(16, 6);
                    WIFI_LOGD(17, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "stop beacon/connect timer, send disassoc(%d)",
                              WIFI_REASON_ASSOC_LEAVE);
                    subtype = IEEE80211_FC0_SUBTYPE_DISASSOC;
                    reason = WIFI_REASON_ASSOC_LEAVE;
                }

                post = ieee80211_send_mgmt(ni, subtype, reason);
                break;
            default:
                evt.reason = WIFI_REASON_ASSOC_LEAVE;
                STA_SET_CONNECT_STATUS(18, 6);
                WIFI_LOGD(19, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "send diassoc(%d)", WIFI_REASON_ASSOC_LEAVE);
                post = ieee80211_send_mgmt(ni, IEEE80211_FC0_SUBTYPE_DISASSOC, WIFI_REASON_ASSOC_LEAVE);
                break;
            }

            WIFI_LOGD(20, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "sta leave");
            cnx_sta_leave(vap, ni);
            hal_crypto_enable(0, ic_get_ptk_alg(0), 1, 0);
            ic_del_ptk_and_gtk_alg(0);
            break;
        case IEEE80211_S_ASSOC:
            if (reason == 0 || reason == WIFI_REASON_ASSOC_COMEBACK_TIME_TOO_LONG)
                STA_SET_CONNECT_STATUS(21, 6);
            else if (g_ic.ic_vap[WIFI_IF_STA]->byte320 != 2)
                STA_SET_CONNECT_STATUS(22, 4);

            post = 1;
            if (vap->iv_bss) {
                if (!g_ic.ic_mesh || g_mesh_is_root)
                    cnx_add_to_blacklist(ni->ni_macaddr);
                if (reason == WIFI_REASON_TIMEOUT) {
                    post = ieee80211_send_mgmt(ni, IEEE80211_FC0_SUBTYPE_DEAUTH, WIFI_REASON_TIMEOUT);
                } else if (reason == 0) {
                    g_ic.sta_pmf_enabled = 0;
                    ni->byte764 = 0;
                    post = ieee80211_send_mgmt(ni, IEEE80211_FC0_SUBTYPE_DEAUTH, WIFI_REASON_AUTH_LEAVE);
                }
                pm_wake_done();
                pm_coex_set_reconnect_policy();
                cnx_sta_leave(vap, vap->iv_bss);
            }

            if (frame_subtype == IEEE80211_FC0_SUBTYPE_ASSOC_RESP || frame_subtype == IEEE80211_FC0_SUBTYPE_REASSOC_RESP) {
                if (reason == IEEE80211_STATUS_TOOMANY) {
                    evt.reason = WIFI_REASON_ASSOC_TOOMANY;
                    WIFI_LOGD(23, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "reason: assoc too many(%d)",
                              WIFI_REASON_ASSOC_TOOMANY);
                } else if (reason == IEEE80211_STATUS_INVALID_PMKID) {
                    evt.reason = WIFI_REASON_INVALID_PMKID;
                    WIFI_LOGD(24, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "reason: Invalid PMKID(%d)",
                              WIFI_REASON_INVALID_PMKID);
                } else if (reason == WIFI_REASON_ASSOC_COMEBACK_TIME_TOO_LONG) {
                    evt.reason = WIFI_REASON_ASSOC_COMEBACK_TIME_TOO_LONG;
                    WIFI_LOGD(25, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                              "reason: assoc comeback time too long(%d)", WIFI_REASON_ASSOC_COMEBACK_TIME_TOO_LONG);
                } else {
                    evt.reason = WIFI_REASON_ASSOC_FAIL;
                    WIFI_LOGD(26, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "reason: assoc fail(status - %d)", reason);
                }
            } else if (reason == WIFI_REASON_DISASSOC_DUE_TO_INACTIVITY) {
                evt.reason = reason;
                WIFI_LOGD(27, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "reason: disassoc due to inactivity(%d)",
                          WIFI_REASON_DISASSOC_DUE_TO_INACTIVITY);
            } else if (reason == WIFI_REASON_ASSOC_TOOMANY) {
                evt.reason = reason;
                WIFI_LOGD(28, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "reason: assoc too many(%d)",
                          WIFI_REASON_ASSOC_TOOMANY);
            } else if (reason == WIFI_REASON_TIMEOUT) {
                evt.reason = reason;
                WIFI_LOGD(29, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "reason: Timeout(%d)", WIFI_REASON_TIMEOUT);
            } else if (reason == 0) {
                evt.reason = WIFI_REASON_AUTH_LEAVE;
                WIFI_LOGD(30, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "reason: sta leave(%d)", WIFI_REASON_AUTH_LEAVE);
            } else {
                if (!g_ic.ic_mesh)
                    evt.reason = WIFI_REASON_ASSOC_FAIL;
                else if (reason >= 100 && reason <= 111)
                    evt.reason = reason;
                else
                    evt.reason = WIFI_REASON_AUTH_FAIL;
                WIFI_LOGD(31, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "reason: assoc fail(rc - %d)", reason);
            }
            break;
        case IEEE80211_S_AUTH:
            if (reason == 0) {
                STA_SET_CONNECT_STATUS(32, 6);
            } else {
                if (g_ic.ic_vap[WIFI_IF_STA]->byte320 != 2)
                    STA_SET_CONNECT_STATUS(33, 4);

                if ((reason == WIFI_REASON_AUTH_FAIL || reason == WIFI_REASON_CLASS2_FRAME_FROM_NONAUTH_STA) &&
                    (g_ic.sta_authmode == WPA3_AUTH_PSK || g_ic.sta_authmode == WPA3_AUTH_PSK_EXT_KEY))
                    wifi_nvs_reset_current_ap_info();
            }

            if (reason == WIFI_REASON_AUTH_EXPIRE) {
                evt.reason = reason;
                WIFI_LOGD(34, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "reason: auth expire(%d)",
                          WIFI_REASON_AUTH_EXPIRE);
            } else if (g_ic.ic_mesh) {
                if (reason == WIFI_REASON_ASSOC_TOOMANY || reason == IEEE80211_STATUS_TOOMANY)
                    evt.reason = WIFI_REASON_ASSOC_TOOMANY;
                else if (reason >= 100 && reason <= 111)
                    evt.reason = reason;
                else if (reason == 0)
                    evt.reason = WIFI_REASON_AUTH_LEAVE;
                else
                    evt.reason = WIFI_REASON_AUTH_FAIL;
            } else if (reason == WIFI_REASON_ASSOC_TOOMANY) {
                evt.reason = reason;
                WIFI_LOGD(35, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "reason: assoc too many(%d)",
                          WIFI_REASON_ASSOC_TOOMANY);
            } else if (reason == 0) {
                evt.reason = WIFI_REASON_AUTH_LEAVE;
                WIFI_LOGD(36, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "reason: sta leave(%d)", WIFI_REASON_AUTH_LEAVE);
            } else {
                evt.reason = WIFI_REASON_AUTH_FAIL;
                WIFI_LOGD(37, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "reason: auth fail(%d)", WIFI_REASON_AUTH_FAIL);
            }

            post = 1;
            if (vap->iv_bss) {
                if (!g_ic.ic_mesh || g_mesh_is_root)
                    cnx_add_to_blacklist(ni->ni_macaddr);
                pm_wake_done();
                pm_coex_set_reconnect_policy();
                cnx_sta_leave(vap, vap->iv_bss);
            }
            break;
        default:
            if (!g_ic.ic_mesh)
                return 0;

            WIFI_LOGI(38, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "unexpected state: %s -> %s (%x)", ostate_name,
                      state_desc[nstate], arg);
            post = 1;
            break;
        }

        g_ic.wpa_cb->wpa_sta_disconnected_cb(evt.reason);
        if (arg == 0 && evt.reason == WIFI_REASON_ASSOC_LEAVE)
            cnx_remove_all_rc();

        if (g_cnxMgr.candidate_count) {
            bool all_blacklisted = true;

            for (i = 0; i < g_cnxMgr.candidate_count; i++) {
                if (!g_cnxMgr.candidates[i]->byte1280) {
                    all_blacklisted = false;
                    break;
                }
            }
            if (all_blacklisted)
                cnx_remove_all_rc();
        }

        if ((g_ic.ic_mesh && !g_mesh_is_root) || !g_cnxMgr.candidate_count) {
            memcpy(evt.bssid, vap->iv_bssid, sizeof(evt.bssid));
            memcpy(evt.ssid, nvs->sta_ssid.ssid, sizeof(evt.ssid));
            evt.ssid_len = nvs->sta_ssid.len;
            wl_clear_ap_no_lr();
            WIFI_LOGD(39, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2) | WIFI_LOG_SUBMODULE(5),
                      "Send disconnect event, reason=%d, AP number=%d", evt.reason, g_cnxMgr.candidate_count);
            if (!post) {
                memcpy(s_pending_disconnect_evt, &evt, sizeof(evt));
                s_disconnect_evt_pending = 1;
            } else {
                wifi_event_post(WIFI_EVENT_STA_DISCONNECTED, &evt, sizeof(evt));
            }
        } else {
            pm_wake_up();
            cnx_connect_next_ap();
        }
        break;
    case IEEE80211_S_AUTH:
        if (send_deauth && cfg->sta_pwr_reset && !ni->byte764) {
            send_deauth = 0;
            ieee80211_send_mgmt(ni, IEEE80211_FC0_SUBTYPE_DEAUTH, WIFI_REASON_AUTH_LEAVE);
        }

        pm_on_coex_schm_status_config(2);
        switch (ostate) {
        case IEEE80211_S_INIT:
        case IEEE80211_S_SCAN:
            if (g_ic.ic_vap[WIFI_IF_STA]->byte320 != 1)
                STA_SET_CONNECT_STATUS(40, 1);
            ieee80211_send_mgmt(ni, IEEE80211_FC0_SUBTYPE_AUTH, 1);
            break;
        case IEEE80211_S_AUTH:
        case IEEE80211_S_ASSOC:
            switch (frame_subtype) {
            case IEEE80211_FC0_SUBTYPE_AUTH:
                ieee80211_send_mgmt(ni, IEEE80211_FC0_SUBTYPE_AUTH, 1);
                break;
            case IEEE80211_FC0_SUBTYPE_DEAUTH:
                if (g_ic.byte516 == 6 && !g_ic.ic_appie_auth) {
                    WIFI_LOGW(2, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                              "SAE: skip auth retry (reason=%d), no commit from host - letting auth timer notify host "
                              "instead of sending open auth",
                              reason);
                } else {
                    switch (reason) {
                    case 0:
                    case WIFI_REASON_DISASSOC_DUE_TO_INACTIVITY:
                    case WIFI_REASON_CLASS2_FRAME_FROM_NONAUTH_STA:
                    case WIFI_REASON_CLASS3_FRAME_FROM_NONASSOC_STA:
                    case WIFI_REASON_ASSOC_LEAVE:
                    case WIFI_REASON_ASSOC_NOT_AUTHED:
                    case WIFI_REASON_GROUP_KEY_UPDATE_TIMEOUT:
                        ieee80211_send_mgmt(ni, IEEE80211_FC0_SUBTYPE_AUTH, 1);
                        break;
                    }
                }
                break;
            }
            break;
        case IEEE80211_S_RUN:
            switch (frame_subtype) {
            case IEEE80211_FC0_SUBTYPE_AUTH:
                ieee80211_send_mgmt(ni, IEEE80211_FC0_SUBTYPE_AUTH, 1);
                vap->iv_state = IEEE80211_S_RUN;
                break;
            case IEEE80211_FC0_SUBTYPE_DISASSOC:
            case IEEE80211_FC0_SUBTYPE_DEAUTH:
                if (!g_misc_nvs->wps_status)
                    STA_SET_CONNECT_STATUS(41, 2);
                WIFI_LOGD(42, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                          "stop beacon/connect timer, send disconnect event, reason=%d", reason);
                g_osi_funcs_p->_timer_disarm(vap->timer24);
                g_osi_funcs_p->_timer_done(vap->timer24);
                g_osi_funcs_p->_timer_disarm(&vap->iv_mgt_timer);
                g_osi_funcs_p->_timer_done(&vap->iv_mgt_timer);
                pm_on_coex_schm_status_config(0);
                cnx_sta_leave(vap, ni);
                evt.reason = reason;
                memcpy(evt.bssid, vap->iv_bssid, sizeof(evt.bssid));
                memcpy(evt.ssid, nvs->sta_ssid.ssid, sizeof(evt.ssid));
                evt.ssid_len = nvs->sta_ssid.len;
                wl_clear_ap_no_lr();
                WIFI_LOGD(43, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2) | WIFI_LOG_SUBMODULE(5),
                          "Send disconnect event, reason=%d", evt.reason);
                g_ic.wpa_cb->wpa_sta_disconnected_cb(evt.reason);
                wifi_event_post(WIFI_EVENT_STA_DISCONNECTED, &evt, sizeof(evt));
                break;
            }
            break;
        default:
            return 0;
        }

        if (g_osi_funcs_p->_coex_status_get())
            pm_on_coex_schm_process_restart();

        g_osi_funcs_p->_timer_disarm(&vap->iv_mgt_timer);
        g_osi_funcs_p->_timer_done(&vap->iv_mgt_timer);
        g_osi_funcs_p->_timer_setfn(&vap->iv_mgt_timer, cnx_auth_timeout, NULL);
        if (g_ic.byte516 == 6) {
            WIFI_LOGD(44, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "start %dms AUTH timer", 4000);
            g_osi_funcs_p->_timer_arm(&vap->iv_mgt_timer, 4000, false);
        } else if (g_ic.ic_mesh && !g_mesh_is_root) {
            WIFI_LOGD(45, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "start %dms AUTH timer",
                      mesh_sta_auth_expire_time());
            g_osi_funcs_p->_timer_arm(&vap->iv_mgt_timer, mesh_sta_auth_expire_time(), false);
        } else {
            WIFI_LOGD(46, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "start %dms AUTH timer", 1000);
            g_osi_funcs_p->_timer_arm(&vap->iv_mgt_timer, 1000, false);
        }
        break;
    case IEEE80211_S_ASSOC:
        pm_on_coex_schm_status_config(2);
        if (g_osi_funcs_p->_coex_status_get())
            pm_on_coex_schm_process_restart();

        switch (ostate) {
        case IEEE80211_S_AUTH:
        case IEEE80211_S_ASSOC:
            ieee80211_send_mgmt(ni, IEEE80211_FC0_SUBTYPE_ASSOC_REQ, 0);
            break;
        case IEEE80211_S_SLEEP:
        case IEEE80211_S_RUN:
            ieee80211_send_mgmt(ni, IEEE80211_FC0_SUBTYPE_REASSOC_REQ, 0);
            break;
        default:
            return 0;
        }

        g_osi_funcs_p->_timer_disarm(&vap->iv_mgt_timer);
        g_osi_funcs_p->_timer_done(&vap->iv_mgt_timer);
        g_osi_funcs_p->_timer_setfn(&vap->iv_mgt_timer, cnx_assoc_timeout, NULL);
        if (g_ic.ic_mesh && !g_mesh_is_root) {
            WIFI_LOGD(47, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "restart connect %dms timer for assoc", 1000);
            g_osi_funcs_p->_timer_arm(&vap->iv_mgt_timer, 1000, false);
        } else {
            WIFI_LOGD(48, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "restart connect %dms timer for assoc", 1000);
            g_osi_funcs_p->_timer_arm(&vap->iv_mgt_timer, 1000, false);
        }
        break;
    case IEEE80211_S_RUN:
        if (ostate != IEEE80211_S_AUTH && ostate != IEEE80211_S_ASSOC)
            break;

        if (g_ic.ic_vap[WIFI_IF_STA]->byte320 == 4)
            STA_SET_CONNECT_STATUS(49, 1);
        cnx_sta_associated(vap, ni, arg == IEEE80211_FC0_SUBTYPE_ASSOC_RESP);
        if (g_ic.byte516 == 1 || g_ic.byte516 == 2) {
            cnx_auth_done();
            break;
        }

        g_osi_funcs_p->_timer_disarm(&send_wake_null_timer);
        g_osi_funcs_p->_timer_done(&send_wake_null_timer);
        g_osi_funcs_p->_timer_setfn(&send_wake_null_timer, send_wake_null_timeout, NULL);
        g_osi_funcs_p->_timer_arm(&send_wake_null_timer, 300, false);
        ni->byte36 = 1;
        pm_on_coex_schm_status_config(2);
        if (g_osi_funcs_p->_coex_status_get())
            pm_on_coex_schm_process_restart();

        if (g_ic.byte516 != 7 && g_ic.sta_authmode != WAPI_AUTH_PSK && g_ic.sta_authmode != WAPI_AUTH_CERT)
            break;

        ni->byte36 = 2;
        if (ic->wapi_ops && ic->wapi_ops->callback20)
            ic->wapi_ops->callback20();
        if (ic->wapi_ops && ic->wapi_ops->callback24)
            ic->wapi_ops->callback24((const char *)wifi_sta_get_prof_password(), 0);
        break;
    default:
        break;
    }

    return 0;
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

WIFI_RX_IRAM_SECTION(62) int sta_rx_cb(struct esf_buf *eb, int rssi, int noise)
{
    return sta_input(g_ic.ic_vap[WIFI_IF_STA], eb, rssi, noise);
}

bool ieee80211_alloc_challenge(struct ieee80211vap *vap);
int ieee80211_send_action(struct ieee80211_node *ni, int category, int action, void *arg);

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
        g_osi_funcs_p->_timer_disarm(&vap->iv_mgt_timer);
        g_osi_funcs_p->_timer_done(&vap->iv_mgt_timer);
        g_osi_funcs_p->_timer_setfn(&vap->iv_mgt_timer, cnx_auth_timeout, NULL);
        g_osi_funcs_p->_timer_arm(&vap->iv_mgt_timer, 2000, false);
        break;
    case 2:
        g_ic.byte527 = 0;
        break;
    }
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

const uint8_t *ieee80211_find_ie(int id, const uint8_t *ies, int length);
int ieee80211_setup_rates(struct ieee80211_node *ni, const uint8_t *rates, const uint8_t *xrates, int flags);
void ieee80211_wme_updateparams(void *arg, const void *wme);
void ieee80211_ht_node_init(struct ieee80211_node *ni);
void ieee80211_ht_updateparams(struct ieee80211_node *ni, const uint8_t *cap, const uint8_t *info);
int ieee80211_setup_htrates(struct ieee80211_node *ni, const uint8_t *cap, int flags);
void ieee80211_setup_basic_htrates(struct ieee80211_node *ni, const uint8_t *info);
int ieee80211_is_he_cipher(void);
void ieee80211_he_node_init(struct ieee80211_node *ni);
void ieee80211_he_updateparams(struct ieee80211_node *ni, const uint8_t *cap, const uint8_t *op,
                              const uint8_t *mu_edca, const uint8_t *spatial_reuse,
                              const uint8_t *uora, const uint8_t *bss_color_change);
int ieee80211_update_twt(struct ieee80211_node *ni, const uint8_t *ie);
void ieee80211_set_bss_max_idle_period(struct ieee80211_node *ni, const uint8_t *ie);
void ieee80211_parse_obss_scan_param(struct ieee80211_node *ni, const uint8_t *ie);
void ieee80211_set_shortslottime(struct ieee80211com *ic, int enabled);
void ieee80211_parse_extcap(struct ieee80211_node *ni, const uint8_t *ie, uint8_t subtype, const uint8_t *sender);
int ieee80211_is_lr_only(struct ieee80211_node *ni);
void wifi_set_rx_policy(int policy);

int sta_recv_assoc(struct ieee80211_node *ni, const uint8_t *frame, const uint8_t *end, int subtype, int rssi)
{
    struct ieee80211vap *vap;
    const struct sta_assoc_response *response = (const struct sta_assoc_response *)frame;
    const uint8_t *ie;
    uint16_t capinfo;
    uint16_t status;
    uint16_t associd;

    NET80211_ASSERT(93, ni && ni->ni_vap, "ieee80211_sta.c", 2920);
    vap = ni->ni_vap;
    capinfo = response->capinfo;
    status = response->status;
    associd = response->associd;
    ie = response->ies;
    if (status) {
        if (status == 30) {
            const struct sta_assoc_timeout_ie *timeout =
                (const struct sta_assoc_timeout_ie *)ieee80211_find_ie(56, ie, end - ie);

            if (timeout && (const uint8_t *)timeout + sizeof(*timeout) <= end && timeout->type == 3 && timeout->value) {
                if (timeout->value > 5000) {
                    WIFI_LOGE(94, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                              "Association refused temporarily, comeback time %lu (TUs) too long, max allowed 5000 (TUs)", timeout->value);
comeback_failed:
                    ieee80211_sta_new_state(&g_ic, 0, 0xd010);
                    return 0;
                }
                if (++ni->ni_assoc_comeback_count >= 2) {
                    WIFI_LOGE(95, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                              "Association refused too many times, max allowed 1");
                    goto comeback_failed;
                }
                WIFI_LOGI(96, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                          "Association refused temporarily time %lu, comeback time %lu (TUs)",
                          timeout->value, timeout->value + 100);
                g_osi_funcs_p->_timer_disarm(&vap->iv_mgt_timer);
                g_osi_funcs_p->_timer_done(&vap->iv_mgt_timer);
                g_osi_funcs_p->_timer_disarm(vap->timer84);
                g_osi_funcs_p->_timer_done(vap->timer84);
                g_osi_funcs_p->_timer_setfn(vap->timer84, sta_assoc_comeback, NULL);
                g_osi_funcs_p->_timer_arm_us(vap->timer84, (timeout->value + 100) * 1024, false);
                return 0;
            }
        }
        if (status == 18) {
            WIFI_LOGE(97, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                      "Set status to INIT, status:%d(Refused basic rates mismatch). maybe AP accept 11ax-only clients...", 18);
        } else {
            WIFI_LOGE(98, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "Set status to INIT");
        }
        ieee80211_sta_new_state(&g_ic, 0, (status << 8) | 0x10);
        return -1;
    }
    {
        const uint8_t *rates = NULL;
        const uint8_t *xrates = NULL;
        const uint8_t *wme = NULL;
        const uint8_t *htcap = NULL;
        const uint8_t *htinfo = NULL;
        const uint8_t *mesh4 = NULL;
        const uint8_t *mesh20 = NULL;
        const uint8_t *mesh24 = NULL;
        const uint8_t *hecap = NULL;
        const uint8_t *heop = NULL;
        const uint8_t *mu_edca = NULL;
        const uint8_t *spatial_reuse = NULL;
        const uint8_t *uora = NULL;
        const uint8_t *bss_color_change = NULL;
        const uint8_t *twt = NULL;
        const uint8_t *bss_max_idle = NULL;
        const uint8_t *obss_scan = NULL;
        const uint8_t *rsn = NULL;
        const uint8_t *owe_dh = NULL;
        uint8_t owe_dh_len = 0;

        while (end - ie > 1) {
            if (end - ie <= ie[1] + 1)
                return -1;
            switch (*ie) {
            case 1:
                rates = ie;
                break;
            case 50:
                xrates = ie;
                break;
            case 45:
                htcap = ie;
                break;
            case 61:
                htinfo = ie;
                break;
            case 48:
                rsn = ie;
                break;
            case 74:
                obss_scan = ie;
                break;
            case 90:
                bss_max_idle = ie;
                break;
            case 127:
                ieee80211_parse_extcap(ni, ie, 0x10, response->header.i_addr2);
                break;
            case 216:
                twt = ie;
                break;
            case 255:
                if (!ie[1]) {
                    WIFI_LOGW(99, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "eid = 255, invalid length:%d", ie[1]);
                    break;
                }
                switch (ie[2]) {
                default:
                    switch (ie[2]) {
                    case 36:
                        heop = ie;
                        break;
                    case 38:
                        mu_edca = ie;
                        break;
                    case 39:
                        spatial_reuse = ie;
                        break;
                    case 37:
                        uora = ie;
                        break;
                    case 42:
                        bss_color_change = ie;
                        break;
                    }
                    break;
                case 32:
                    owe_dh_len = ie[1];
                    owe_dh = ie;
                    break;
                case 35:
                    hecap = ie;
                    break;
                }
                break;
            case 221:
                if (ie[1] >= 4 && ((const struct sta_assoc_vendor_ie *)ie)->oui_type == 0x02f25000) {
                    wme = ie;
                } else if (g_ic.ic_lora_ie[0] && ie[1] >= 4 &&
                           ((const struct sta_assoc_vendor_ie *)ie)->oui_type == 0x0734fe18) {
                    ieee80211_setup_lr_rates(ni, ie + 7, 0);
                    if (ieee80211_is_lr_only(ni))
                        ieee80211_setup_phy_mode(ni, 0, 0, 0);
                } else if (vap->iv_flags_ht & 0x10000000) {
                    if (ie[1] > 3) {
                        if (((const struct sta_assoc_vendor_ie *)ie)->oui_type == 0x334c9000) {
                            if (!htcap)
                                htcap = ie;
                        } else if (((const struct sta_assoc_vendor_ie *)ie)->oui_type == 0x344c9000) {
                            if (!htinfo)
                                htcap = ie;
                        }
                    }
                } else if (g_ic.ic_mesh && !esp_mesh_quick_funcs.callback8(ie, response->header.i_addr2)) {
                    if (esp_mesh_quick_funcs.callback76(ie))
                        mesh4 = ie;
                    else if (esp_mesh_quick_funcs.callback80(ie))
                        mesh20 = ie;
                    else if (esp_mesh_quick_funcs.callback104(ie))
                        mesh24 = ie;
                } else if (ie[1] > 3) {
                    if (((const struct sta_assoc_vendor_ie *)ie)->oui_type == 0xdd34fe18) {
                        if (g_ic.ic_user_ie_manufacturer_recv_cb)
                            ((void (*)(int, const uint8_t *, const uint8_t *, const uint8_t *, uint8_t, int))
                             g_ic.ic_user_ie_manufacturer_recv_cb)(
                                4, response->header.i_addr2, ie + 7, ie + 10, ie[1] - 8, rssi);
                    } else if ((((const struct sta_assoc_vendor_ie *)ie)->oui_type & 0xffffff) != 0x34fe18 &&
                               g_ic.vnd_ie_cb) {
                        ((void (*)(void *, int, const uint8_t *, const uint8_t *, int))g_ic.vnd_ie_cb)(
                            g_ic.vnd_ie_cb_ctx, 4, response->header.i_addr2, ie, rssi);
                    }
                }
                break;
            }
            ie += ie[1] + 2;
        }
        if (!rates || rates[1] > 15 || (xrates && xrates[1] > 15 - rates[1]))
            return -1;
        ieee80211_setup_rates(ni, rates, xrates, 0x2f);
        ni->ni_capinfo = capinfo;
        ni->ni_associd = associd;
        if (!vap->iv_jointime)
            vap->iv_jointime = hal_now();
        if ((vap->iv_flags & 0x2000) && wme && ieee80211_parse_wmeparams(ni, wme) >= 0) {
            ni->ni_flags |= 2;
            ieee80211_wme_updateparams(ni, ni->ni_wme_params);
        } else {
            ni->ni_flags &= ~2;
        }
        if (htcap && htinfo && (vap->iv_flags_ht & 0x80000)) {
            ieee80211_ht_node_init(ni);
            ieee80211_ht_updateparams(ni, htcap, htinfo);
            ieee80211_setup_htrates(ni, htcap, 0x30);
            ieee80211_setup_basic_htrates(ni, htinfo);
        }
        if (hecap && heop && (vap->word552 & 1) && ieee80211_is_he_cipher() && (ni->ni_flags & 0x200000)) {
            ieee80211_he_node_init(ni);
            ieee80211_he_updateparams(ni, hecap, heop, mu_edca, spatial_reuse, uora, bss_color_change);
        }
        if (twt)
            ieee80211_update_twt(ni, twt);
        if (bss_max_idle && sta_is_bss_max_idle_enabled())
            ieee80211_set_bss_max_idle_period(ni, bss_max_idle);
        if (g_ic.ic_mesh) {
            esp_mesh_quick_funcs.callback4(subtype, response->header.i_addr2, mesh4, rssi);
            esp_mesh_quick_funcs.callback20(response->header.i_addr2, mesh20);
            esp_mesh_quick_funcs.callback24(subtype, response->header.i_addr2, mesh24, NULL);
        }
        if (g_ic.word580 & 1)
            ieee80211_parse_obss_scan_param(ni, obss_scan);
        ieee80211_set_shortslottime(&g_ic, ni->ni_capinfo & 0x400);
        if ((ni->ni_phymode == 2 || ni->ni_phymode == 3) && (ni->ni_erp & 2))
            g_ic.ic_flags |= 0x100000;
        else
            g_ic.ic_flags &= ~0x100000;
        g_ic.cnx_mgr->current_bss = ni;
        ic_update_sta_tsf(ni->ni_tsf_rx_time, ni->ni_tstamp);
        if (g_ic.sta_authmode == 15) {
            unsigned rsn_len = rsn ? rsn[1] : 0;

            if (g_ic.wpa_cb->owe_process_assoc_resp(rsn, rsn_len, owe_dh, owe_dh_len)) {
                WIFI_LOGE(100, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "Processing association response failed");
                return -1;
            }
        }
        WIFI_LOGD(101, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2) | WIFI_LOG_SUBMODULE(3),
                  "filter: set rx policy=%d", 6);
        wifi_set_rx_policy(6);
        ieee80211_sta_new_state(&g_ic, 5, subtype);
        ni->ni_assoc_comeback_count = 0;
        return 0;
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

void sta_recv_mgmt(struct ieee80211vap *vap, struct esf_buf *eb, int subtype, int rssi, int nf)
{
    struct ieee80211_node *ni = vap->iv_bss;
    struct ieee80211_frame *wh;
    uint8_t mac[IEEE80211_ADDR_LEN];
    uint8_t *frm;
    uint8_t *efrm;
    int isprobe = 0;
    int ret;

    wifi_get_macaddr(WIFI_IF_STA, mac);
    if (eb->bit13)
        wh = (struct ieee80211_frame *)((uint8_t *)eb->desc->buf + 8);
    else
        wh = (struct ieee80211_frame *)eb->desc->buf;
    frm = (uint8_t *)&wh[1];
    efrm = frm + eb->payload_len;

    switch (subtype) {
    case IEEE80211_FC0_SUBTYPE_PROBE_RESP:
        isprobe = 1;
        /* fall through */
    case IEEE80211_FC0_SUBTYPE_BEACON: {
        struct ieee80211_scanparams scan;

        memset(&scan, 0, sizeof(scan));
        g_hmac_cnt.sta_rx.bcn_probe++;
        if (vap->iv_bss && IEEE80211_ADDR_EQ(wh->i_addr2, vap->iv_bss->ni_macaddr)) {
            if (!isprobe && !(gScanStruct.byte70 & 1) && g_ic.dynamic_cs)
                update_cs_thres(rssi);
            if (!isprobe) {
                if (in_rssi_adjust) {
                    if (MAX(MAX(rssi_saved[1], rssi_saved[0]), rssi) < -45)
                        in_rssi_adjust = 0;
                } else if (rssi > -25) {
                    in_rssi_adjust = 1;
                }
                rssi_saved[rssi_index] = rssi;
                rssi_index = (rssi_index + 1) & 1;
            }
            if (ni->ni_itwt_probe_pending) {
                wifi_event_sta_itwt_probe_t event;

                WIFI_LOGW(78, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(12), "(itwt)receive %s from the associated ap",
                          isprobe ? "probe response" : "beacon");
                ni->ni_itwt_probe_pending = 0;
                event = (wifi_event_sta_itwt_probe_t){ .status = ITWT_PROBE_SUCCESS };
                wifi_event_post(WIFI_EVENT_ITWT_PROBE, &event, sizeof(event));
                g_osi_funcs_p->_timer_disarm(&itwt_probe_timer);
                g_osi_funcs_p->_timer_done(&itwt_probe_timer);
                pm_wake_done();
            }
        }
        if (ni) {
            if ((wh->i_fc[1] & IEEE80211_FC1_DIR_MASK) == IEEE80211_FC1_DIR_NODS &&
                IEEE80211_ADDR_EQ(wh->i_addr3, ni->ni_macaddr) && !ni->byte759)
                ni->byte759 = 1;
        }

        if (g_ic.ic_mesh) {
            if (ieee80211_parse_beacon(vap->node232, eb, &scan, isprobe, rssi))
                return;
        } else {
            if (ieee80211_parse_mbssid(vap, eb, &scan, isprobe, rssi))
                return;
            if (ieee80211_parse_beacon(vap->node232, eb, &scan, isprobe, rssi))
                return;
        }
        if (g_ic.ic_mesh && !scan.mesh_association && ieee80211_sta_is_connected() &&
            !IEEE80211_ADDR_EQ(scan.bssid, vap->iv_bss->ni_macaddr))
            return;

        if (ieee80211_sta_is_connected() && scan.chan >= 1 && scan.chan <= 13 && g_chm->home.chan != scan.chan &&
            g_ic.byte495 != 1 && (!(gScanStruct.byte70 & 1) || (g_scan->type & BIT(15))) && g_ic.ic_mesh) {
            struct {
                uint8_t byte0;
                uint8_t byte1;
                uint8_t duty;
                uint16_t beacon_interval;
            } event;

            if (g_mesh_is_root) {
                wifi_disconnect_process(0);
                return;
            }
            event.byte0 = 1;
            wifi_mesh_event_post(65, &event, sizeof(event));
        }

        if (scan_parse_beacon(eb, &scan, isprobe) == -1) {
            uint8_t chan = eb->rxinfo->channel;
            uint16_t interval;
            uint32_t now;

            if (!ieee80211_sta_is_connected() || g_chm->home.chan != chan)
                return;
            if (!IEEE80211_ADDR_EQ(scan.bssid, ni->ni_macaddr) &&
                !(ni->ni_mbssid_index && IEEE80211_ADDR_EQ(scan.bssid, ni->ni_mbssid_tx_bssid)))
                return;

            interval = vap->iv_inactive_time;
            now = eb->rxinfo->timestamp;
            if (pm_is_twt_start())
                interval = vap->half576;
            if (now - ni->ni_tsf_rx_time > interval * 1000000 && !g_ic.ic_vap[WIFI_IF_STA]->byte148) {
                WIFI_LOGD(79, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5),
                          "Sending beacon timeout, due to possible change in ap config %d", 0);
                g_osi_funcs_p->_timer_disarm(vap->timer24);
                g_osi_funcs_p->_timer_done(vap->timer24);
                cnx_beacon_timeout_process();
            }
            return;
        }

        if (g_ic.ic_mesh) {
            bool connected = ieee80211_sta_is_connected();
            const uint8_t *parent = NULL;
            struct esp_mesh_ie_pair pair;
            struct esp_mesh_ies ies;

            if (connected) {
                struct ieee80211_node *bss = vap->iv_bss;

                parent = bss->ni_macaddr;
                if (IEEE80211_ADDR_EQ(scan.bssid, parent)) {
                    rssi = bss->ni_rc_rssi;
                    esp_mesh_quick_funcs.callback20(scan.bssid, scan.mesh_config);
                }
            }
            pair.association = scan.mesh_association;
            pair.config = scan.mesh_config;
            ies.group = scan.mesh_group;
            ies.network = scan.mesh_network;
            ies.crypto = scan.mesh_crypto;
            ies.id = scan.mesh_id;
            esp_mesh_quick_funcs.callback0(connected, scan.bssid, parent, rssi, &pair, &ies);
        }

        if (!vap->iv_bss || vap->iv_state != IEEE80211_S_RUN)
            return;
        if (g_ic.ic_mesh &&
            (!IEEE80211_ADDR_EQ(scan.bssid, ni->ni_macaddr) || (!g_mesh_is_root && !scan.mesh_association)))
            return;

        if (scan.csa && !isprobe && IEEE80211_ADDR_EQ(wh->i_addr3, ni->ni_macaddr)) {
            if (g_ic.ic_mesh && g_mesh_is_root) {
                struct ieee80211_csa_ie root_csa = {
                    0, 0, 0, scan.csa->csa_newchan, scan.csa->csa_count < 15 ? 15 : scan.csa->csa_count,
                };

                sta_rx_csa(vap, &root_csa);
            } else {
                sta_rx_csa(vap, scan.csa);
            }
        }

        if (!(vap->iv_bss->byte10 & 4))
            return;
        if (!IEEE80211_ADDR_EQ(scan.bssid, ni->ni_macaddr) &&
            !(ni->ni_mbssid_index && IEEE80211_ADDR_EQ(scan.bssid, ni->ni_mbssid_tx_bssid)))
            return;

        if (g_ic.ic_vap[WIFI_IF_STA]->byte148) {
            if (isprobe) {
                ic_update_sta_tsf(ni->ni_tsf_rx_time, ni->ni_tstamp);
                pm_on_probe_resp_rx(ni->ni_intval, ni->ni_tsf_rx_time, ni->ni_tstamp);
            }
            g_ic.ic_vap[WIFI_IF_STA]->byte148 = 0;
            pm_send_probe_stop();
        }
        if (vap->iv_bss->ni_intval < 100 || vap->iv_bss->ni_intval > 60000)
            vap->iv_bss->ni_intval = 100;

        g_osi_funcs_p->_timer_disarm(vap->timer24);
        if (g_ic.ic_mesh) {
            int timeout;

            if (g_mesh_is_root) {
                timeout = vap->iv_bss->ni_intval * 150;
                if (timeout < vap->iv_inactive_time * 1000)
                    timeout = vap->iv_inactive_time * 1000;
            } else {
                timeout = esp_mesh_quick_funcs.callback40() * 1000;
            }
            g_osi_funcs_p->_timer_arm(vap->timer24, timeout, false);
        } else if (pm_is_twt_start()) {
            g_osi_funcs_p->_timer_arm(vap->timer24, vap->half576 * 1000, false);
        } else {
            g_osi_funcs_p->_timer_arm(vap->timer24, vap->iv_inactive_time * 1000, false);
        }
        return;
    }
    case IEEE80211_FC0_SUBTYPE_AUTH: {
        const struct ieee80211_auth_frame *auth = (const struct ieee80211_auth_frame *)wh;
        uint16_t algo;
        uint16_t seq;
        uint16_t status;

        g_hmac_cnt.sta_rx.auth++;
        if (vap->iv_state != IEEE80211_S_AUTH) {
            WIFI_LOGD(80, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "not auth state, ignore");
            return;
        }
        if (efrm - frm < 6)
            return;

        algo = auth->algorithm;
        seq = auth->sequence;
        status = auth->status;
        g_osi_funcs_p->_coex_wifi_release(46);
        if (algo == IEEE80211_AUTH_ALG_SAE && (wh->i_fc[1] & IEEE80211_FC1_RETRY) && g_ic.byte527 == seq) {
            WIFI_LOGD(81, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "Drop duplicate SAE auth: seq=%d", seq);
            return;
        }

        ret = 0;
        if (g_ic.wpa_cb->wpa_sta_rx_mgmt && (g_ic.mgmt_frame_type & BIT(IEEE80211_FC0_SUBTYPE_AUTH >> 4)))
            ret = g_ic.wpa_cb->wpa_sta_rx_mgmt(IEEE80211_FC0_SUBTYPE_AUTH >> 4, frm, efrm - frm, wh->i_addr2, rssi,
                                               eb->rxinfo->channel, 0);
        if (algo == IEEE80211_AUTH_ALG_SHARED) {
            sta_auth_shared(ni, (uint8_t *)wh, auth->ies, efrm, rssi, nf, seq, status);
        } else if (algo == IEEE80211_AUTH_ALG_OPEN) {
            sta_auth_open(ni, (uint8_t *)wh, rssi, nf, seq, status);
        } else if (algo == IEEE80211_AUTH_ALG_FT) {
            if (ret) {
                WIFI_LOGD(82, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "host rejected ft auth resp, ret=%d", ret);
                ieee80211_sta_new_state(&g_ic, IEEE80211_S_INIT, (WIFI_REASON_AUTH_FAIL << 8) | IEEE80211_FC0_SUBTYPE_AUTH);
                return;
            }
            sta_auth_ft(ni, (uint8_t *)wh, rssi, nf, seq, status);
        } else if (algo == IEEE80211_AUTH_ALG_SAE) {
            if (ret == 0x301b)
                return;
            if (ret) {
                WIFI_LOGD(83, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "host rejected sae auth, ret=%d", ret);
                if (vap->iv_state == IEEE80211_S_AUTH)
                    ieee80211_sta_new_state(&g_ic, IEEE80211_S_INIT,
                                            (WIFI_REASON_AUTH_FAIL << 8) | IEEE80211_FC0_SUBTYPE_AUTH);
                return;
            }
            sta_auth_sae(ni, auth->ies, efrm - auth->ies, seq, status);
        }
        return;
    }
    case IEEE80211_FC0_SUBTYPE_ASSOC_RESP:
    case IEEE80211_FC0_SUBTYPE_REASSOC_RESP:
        g_hmac_cnt.sta_rx.assoc++;
        if (vap->iv_state != IEEE80211_S_ASSOC)
            return;

        g_osi_funcs_p->_coex_wifi_release(46);
        if (efrm - frm < 6)
            return;

        WIFI_LOGD(84, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "recv assoc: type=0x%x", subtype);
        if (g_ic.wpa_cb->wpa_sta_rx_mgmt && (g_ic.mgmt_frame_type & BIT(subtype >> 4))) {
            ret = g_ic.wpa_cb->wpa_sta_rx_mgmt(subtype >> 4, frm, efrm - frm, wh->i_addr2, rssi,
                                               eb->rxinfo->channel, 0);
            if (ret) {
                WIFI_LOGD(85, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "host rejected assoc resp, ret=%d", ret);
                ieee80211_sta_new_state(&g_ic, IEEE80211_S_INIT, (WIFI_REASON_ASSOC_FAIL << 8) | subtype);
                return;
            }
        }
        sta_recv_assoc(ni, (uint8_t *)wh, efrm, subtype, rssi);
        return;
    case IEEE80211_FC0_SUBTYPE_DEAUTH: {
        uint16_t reason;

        g_hmac_cnt.sta_rx.deauth++;
        if (vap->iv_state != IEEE80211_S_RUN && vap->iv_state != IEEE80211_S_AUTH &&
            vap->iv_state != IEEE80211_S_ASSOC)
            return;

        if (g_ic.sta_pmf_enabled && (vap->iv_bss->ni_flags & 1)) {
            if (wh->i_fc[1] & IEEE80211_FC1_PROTECTED) {
                if (ieee80211_ccmp_decrypt(eb, g_ic.ic_keys[ni->ni_ucastkey_idx]))
                    return;
                frm = (uint8_t *)eb->desc->buf;
                efrm = frm + eb->payload_len;
            } else if (!(wh->i_addr1[0] & 1)) {
                if (efrm - frm < 2)
                    return;
                reason = ((const struct ieee80211_reason_body *)frm)->reason;
                WIFI_LOGD(86, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "recv unprotected deauth, reason=0x%x",
                          reason);
                if ((reason == WIFI_REASON_CLASS2_FRAME_FROM_NONAUTH_STA ||
                     reason == WIFI_REASON_CLASS3_FRAME_FROM_NONASSOC_STA) && !ni->ni_sa_query_pending)
                    sta_try_sa_query_process();
                return;
            }
        }

        if (efrm - frm < 2)
            return;
        reason = ((const struct ieee80211_reason_body *)frm)->reason;
        WIFI_LOGD(87, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "recv deauth, reason=0x%x", reason);
        ieee80211_sta_new_state(&g_ic, IEEE80211_S_INIT, (reason << 8) | IEEE80211_FC0_SUBTYPE_DEAUTH);
        return;
    }
    case IEEE80211_FC0_SUBTYPE_DISASSOC: {
        uint16_t reason;

        g_hmac_cnt.sta_rx.deauth++;
        if (vap->iv_state != IEEE80211_S_RUN && vap->iv_state != IEEE80211_S_AUTH &&
            vap->iv_state != IEEE80211_S_ASSOC)
            return;
        if (!IEEE80211_ADDR_EQ(wh->i_addr1, mac) && !IEEE80211_ADDR_EQ(wh->i_addr1, ieee80211_ethbroadcast))
            return;

        if (g_ic.sta_pmf_enabled && (vap->iv_bss->ni_flags & 1)) {
            if (wh->i_fc[1] & IEEE80211_FC1_PROTECTED) {
                if (ieee80211_ccmp_decrypt(eb, g_ic.ic_keys[ni->ni_ucastkey_idx]))
                    return;
                frm = (uint8_t *)eb->desc->buf;
                efrm = frm + eb->payload_len;
            } else if (!(wh->i_addr1[0] & 1)) {
                if (efrm - frm < 2)
                    return;
                reason = ((const struct ieee80211_reason_body *)frm)->reason;
                WIFI_LOGD(88, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "recv unprotected disassoc: reason=%d",
                          reason);
                if ((reason == WIFI_REASON_CLASS2_FRAME_FROM_NONAUTH_STA ||
                     reason == WIFI_REASON_CLASS3_FRAME_FROM_NONASSOC_STA) && !ni->ni_sa_query_pending)
                    sta_try_sa_query_process();
                return;
            }
        } else if (wh->i_fc[1] & IEEE80211_FC1_PROTECTED) {
            WIFI_LOGD(89, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "Rxd protected Disassoc without PMF, drop it\n");
            return;
        }

        if (efrm - frm < 2)
            return;
        reason = ((const struct ieee80211_reason_body *)frm)->reason;
        WIFI_LOGD(90, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "recv disassoc: reason=%d", reason);
        ieee80211_sta_new_state(&g_ic, IEEE80211_S_INIT, (reason << 8) | IEEE80211_FC0_SUBTYPE_DISASSOC);
        return;
    }
    case IEEE80211_FC0_SUBTYPE_ACTION: {
        struct ieee80211_key *key;

        g_hmac_cnt.sta_rx.action++;
        if (g_ic.sta_pmf_enabled && (wh->i_fc[1] & IEEE80211_FC1_PROTECTED)) {
            key = get_iav_key(wh->i_addr2);
            if ((wh->i_fc[1] & IEEE80211_FC1_DIR_MASK) == IEEE80211_FC1_DIR_NODS && key &&
                key->wk_keyid == frm[3] >> 6) {
                ret = ieee80211_decrypt_espnow_pkt(eb);
            } else {
                if (!ni)
                    return;
                ret = ieee80211_ccmp_decrypt(eb, g_ic.ic_keys[ni->ni_ucastkey_idx]);
            }
            if (ret)
                return;
            frm = (uint8_t *)eb->desc->buf;
            efrm = frm + eb->payload_len;
        } else {
            if (wh->i_fc[1] & IEEE80211_FC1_PROTECTED) {
                frm += ccmp.ic_header;
                eb->desc->buf = (union esf_buf_head *)frm;
                eb->payload_len -= ccmp.ic_header + ccmp.ic_trailer;
                efrm = frm + eb->payload_len;
            } else {
                key = get_iav_key(wh->i_addr2);
                if ((wh->i_fc[1] & IEEE80211_FC1_DIR_MASK) == IEEE80211_FC1_DIR_NODS &&
                    !IEEE80211_ADDR_EQ(wh->i_addr1, ieee80211_ethbroadcast) && key)
                    return;
            }
            if (ieee80211_is_action_category_robust(frm[0]) && g_ic.sta_pmf_enabled)
                return;
        }

        if (g_ic.wpa_cb->wpa_sta_rx_mgmt && (g_ic.mgmt_frame_type & BIT(IEEE80211_FC0_SUBTYPE_ACTION >> 4)) &&
            (g_ic.mgmt_frame_subtype & BIT(frm[0]))) {
            if (!g_ic.wpa_cb->wpa_sta_rx_mgmt(IEEE80211_FC0_SUBTYPE_ACTION >> 4, frm, efrm - frm, wh->i_addr2, rssi,
                                              eb->rxinfo->channel, 0))
                break;
        }
        if (offchan_in_progress() && !offchan_recv_action((uint8_t *)wh, frm, efrm - frm, eb->rxinfo->channel))
            return;

        {
            bool allowed = frm[0] == IEEE80211_ACTION_CAT_VENDOR_PROTECTED || frm[0] == IEEE80211_ACTION_CAT_VENDOR ||
                           (frm[0] == IEEE80211_ACTION_CAT_PUBLIC && frm[1] == 33);

            if (!ni) {
                if (!allowed)
                    return;
                ni = vap->node232;
                if (!ni)
                    return;
            } else if (!allowed && vap->iv_state != IEEE80211_S_RUN) {
                return;
            }
        }
        if (ieee80211_parse_action(ni, wh, frm, efrm))
            return;
        ieee80211_recv_action(ni, wh, frm, efrm);
        return;
    }
    default:
        WIFI_LOGD(91, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "recv other mgmt packet type=0x%x, discard", subtype);
        return;
    }
}

int WIFI_RX_IRAM_SECTION(56) sta_input(struct ieee80211vap *vap, struct esf_buf *eb, int rssi, int nf)
{
    struct wdev_rx_ctrl *rx_ctrl = eb->buf;
    int len = rx_ctrl->sig_len;
    struct ieee80211_node *ni;
    struct ieee80211_frame *wh;
    const esp_wifi_htc_omc_t *omc;
    struct ieee80211_key *key;
    const uint8_t *bssid;
    uint8_t *frm;
    uint8_t *data;
    uint8_t dir;
    uint8_t type = 0xff;
    uint8_t subtype;
    uint8_t qos;
    uint16_t rxseq;
    bool to_self;
    bool check_dup;
    bool mesh_beacon;
    int hdrspace;
    int tid;
    int ret;
    int rate;

    g_hmac_cnt.sta_rx.all++;
    if (!vap)
        goto out;

    ni = vap->iv_bss;
    if (!ni)
        ni = vap->node232;
    NET80211_ASSERT(57, ni, "ieee80211_sta.c", 1070);

    ni->ni_ant = rx_ctrl->ant;
    if (esp_test_dump_htc)
        ieee80211_parse_htc(ni, eb);

    if (eb->rxinfo->flags & ESF_RX_INFO_AMPDU_MPDU) {
        wh = (struct ieee80211_frame *)eb->desc->buf;
        if (eb->bit13)
            wh = (struct ieee80211_frame *)((uint8_t *)wh + 8);
        dir = wh->i_fc[1] & IEEE80211_FC1_DIR_MASK;
        hdrspace = sizeof(struct ieee80211_frame);
        if ((wh->i_fc[1] & IEEE80211_FC1_DIR_MASK) == IEEE80211_FC1_DIR_DSTODS)
            hdrspace += IEEE80211_ADDR_LEN;
        if (IEEE80211_QOS_HAS_SEQ(wh))
            hdrspace += sizeof(uint16_t);
        if (wh->i_fc[1] & IEEE80211_FC1_ORDER)
            hdrspace += 4;
        type = IEEE80211_FC0_TYPE_DATA;
        subtype = IEEE80211_FC0_SUBTYPE_QOS;
        to_self = false;
        goto resubmit_ampdu;
    }

    if (len < sizeof(struct ieee80211_frame_min))
        goto out;

    wh = (struct ieee80211_frame *)eb->desc->buf;
    if (eb->bit13)
        wh = (struct ieee80211_frame *)((uint8_t *)wh + 8);

    if (wh->i_fc[0] & IEEE80211_FC0_VERSION_MASK)
        goto out;

    dir = wh->i_fc[1] & IEEE80211_FC1_DIR_MASK;
    type = wh->i_fc[0] & IEEE80211_FC0_TYPE_MASK;
    subtype = wh->i_fc[0] & IEEE80211_FC0_SUBTYPE_MASK;
    if (wh->i_fc[1] & IEEE80211_FC1_PROTECTED) {
        if (type == IEEE80211_FC0_TYPE_MGT) {
            if (subtype != IEEE80211_FC0_SUBTYPE_DEAUTH && subtype != IEEE80211_FC0_SUBTYPE_ACTION &&
                subtype != IEEE80211_FC0_SUBTYPE_DISASSOC)
                goto out;
        } else if (type == IEEE80211_FC0_TYPE_DATA && (subtype & 0x70) == IEEE80211_FC0_SUBTYPE_NODATA) {
            wh->i_fc[1] &= ~IEEE80211_FC1_PROTECTED;
        }
    }

    if ((wh->i_fc[1] & IEEE80211_FC1_ORDER) && dir == IEEE80211_FC1_DIR_FROMDS &&
        (type == IEEE80211_FC0_TYPE_MGT ||
         (type == IEEE80211_FC0_TYPE_DATA && (subtype & 0xb0) == IEEE80211_FC0_SUBTYPE_QOS))) {
        omc = (const void *)((uint8_t *)wh + sizeof(struct ieee80211_qosframe));
        if (!(((struct ieee80211_qosframe *)wh)->i_qos[0] & IEEE80211_QOS_ACKPOLICY) && omc->id == 3 &&
            omc->ctrl_id == 1 && ni->ni_er_su_disable != omc->er_su_disable) {
            ni->ni_er_su_disable = omc->er_su_disable;
            hal_he_set_ersu(omc->er_su_disable);
        }
    }

    if (!ni->byte1267 && vap->iv_bss == ni && rx_ctrl->cur_bb_format == RX_BB_FORMAT_HE_ERSU)
        ni->byte1267 = 1;

    bssid = wh->i_addr2;
    to_self = false;
    if (dir == IEEE80211_FC1_DIR_FROMDS)
        to_self = IEEE80211_ADDR_EQ(wh->i_addr1, wh->i_addr3);

    if (g_ic.ic_mesh && type == IEEE80211_FC0_TYPE_MGT && subtype == IEEE80211_FC0_SUBTYPE_BEACON) {
        ret = esp_mesh_quick_funcs.callback28(bssid, 0, rssi);
        if (ret == 2 || ret == 4)
            goto accept;
    }

    if (!IEEE80211_ADDR_EQ(bssid, ni->ni_macaddr)) {
        if (type == IEEE80211_FC0_TYPE_MGT) {
            if (subtype == IEEE80211_FC0_SUBTYPE_ACTION)
                goto accept;

            if ((subtype == IEEE80211_FC0_SUBTYPE_BEACON || subtype == IEEE80211_FC0_SUBTYPE_PROBE_RESP) &&
                ni->ni_mbssid_index && IEEE80211_ADDR_EQ(bssid, ni->ni_mbssid_tx_bssid))
                goto accept;
        } else if (type == IEEE80211_FC0_TYPE_CTL && subtype == IEEE80211_FC0_SUBTYPE_NDPA) {
            goto accept;
        }

        if ((gScanStruct.byte70 & 1) && type == IEEE80211_FC0_TYPE_MGT &&
            (subtype == IEEE80211_FC0_SUBTYPE_BEACON || subtype == IEEE80211_FC0_SUBTYPE_PROBE_RESP))
            goto accept;

        mesh_beacon = g_ic.ic_mesh && type == IEEE80211_FC0_TYPE_MGT && subtype == IEEE80211_FC0_SUBTYPE_BEACON;
        if (!mesh_beacon)
            goto out;
    }

accept:
    vap->iv_noise = nf;
    if (IEEE80211_HAS_SEQ(type) && !IEEE80211_IS_MULTICAST(wh->i_addr1)) {
        tid = ieee80211_gettid(wh);
        rxseq = wh->i_seq;
        eb->half28 = rxseq >> IEEE80211_SEQ_SEQ_SHIFT;
        check_dup = true;
        if (type == IEEE80211_FC0_TYPE_MGT) {
            if (subtype == IEEE80211_FC0_SUBTYPE_ACTION) {
                if (wh->i_fc[1] & IEEE80211_FC1_PROTECTED)
                    frm = (uint8_t *)&wh[1] + 8;
                else
                    frm = (uint8_t *)&wh[1];
                if (frm[0] == IEEE80211_ACTION_CAT_VENDOR && !memcmp(frm + 1, "\x18\xfe\x34", 3)) {
                    if (len >= frm + 8 - (uint8_t *)wh)
                        goto hdr;
                    goto out;
                }
            } else if (subtype == IEEE80211_FC0_SUBTYPE_PROBE_RESP) {
                if (check_bss_queue(bssid)) {
                    WIFI_LOGV(58, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2) | WIFI_LOG_SUBMODULE(5),
                              "probe ap already in q: %02x:%02x:%02x:%02x:%02x:%02x, discard", bssid[0], bssid[1],
                              bssid[2], bssid[3], bssid[4], bssid[5]);
                    goto out;
                }
            } else {
                check_dup = subtype != IEEE80211_FC0_SUBTYPE_AUTH;
            }
            tid = IEEE80211_MGMT_TID;
        } else if (type == IEEE80211_FC0_TYPE_DATA &&
                   (subtype & IEEE80211_FC0_SUBTYPE_QOS_NULL) == IEEE80211_FC0_SUBTYPE_QOS_NULL) {
            goto hdr;
        }

        if (ni->ni_rxseq_reset[tid]) {
            ni->ni_rxseq_reset[tid] = 0;
        } else if (check_dup && (wh->i_fc[1] & IEEE80211_FC1_RETRY) && ni->ni_rxseqs[tid] == rxseq &&
                   vap->node232 != ni) {
            WIFI_LOGV(59, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2) | WIFI_LOG_SUBMODULE(5),
                      "sta recv dup seq=%d tid=%d, discard", rxseq, tid);
            goto out;
        }
        ni->ni_rxseqs[tid] = rxseq;
    }

hdr:
    hdrspace = sizeof(struct ieee80211_frame);
    if ((wh->i_fc[1] & IEEE80211_FC1_DIR_MASK) == IEEE80211_FC1_DIR_DSTODS)
        hdrspace += IEEE80211_ADDR_LEN;
    if (IEEE80211_QOS_HAS_SEQ(wh))
        hdrspace += sizeof(uint16_t);
    if (wh->i_fc[1] & IEEE80211_FC1_ORDER)
        hdrspace += 4;
    eb->prefix_len = hdrspace;
    eb->payload_len = len - IEEE80211_CRC_LEN - hdrspace;
    switch (type) {
    case IEEE80211_FC0_TYPE_DATA:
        g_hmac_cnt.sta_rx.data++;
        if (!vap->iv_bss || len < hdrspace || (dir != IEEE80211_FC1_DIR_FROMDS && dir != IEEE80211_FC1_DIR_DSTODS))
            goto out;

        if (ieee80211_ampdu_reorder(ni, eb)) {
            eb = NULL;
            goto out;
        }
resubmit_ampdu:
        if (dir != IEEE80211_FC1_DIR_FROMDS)
            goto out;

        if (wh->i_fc[1] & IEEE80211_FC1_PROTECTED) {
            key = ieee80211_crypto_decap(ni, eb, hdrspace);
            if (!key)
                goto out;
        } else {
            key = NULL;
            eb->desc->buf = (union esf_buf_head *)((uint8_t *)eb->desc->buf + eb->prefix_len);
        }

        qos = 0;
        if (subtype == IEEE80211_FC0_SUBTYPE_QOS)
            qos = ((struct ieee80211_qosframe *)wh)->i_qos[0];

        eb = ieee80211_decap(eb, wh, len, hdrspace);
        if (!eb)
            goto out;

        if (sta_rx_eapol(vap, ni, eb) == 1)
            goto out;

        if (!key && g_ic.sta_authmode != NONE_AUTH)
            goto out;

        if (qos & IEEE80211_QOS_AMSDU) {
            g_hmac_cnt.sta_rx.amsdu++;
            eb = ieee80211_decap_amsdu(vap, eb);
            if (!eb)
                return IEEE80211_FC0_TYPE_DATA;
        }

        if (g_ic.ic_mesh && eb->word28_bit16) {
            if (vap->iv_state == IEEE80211_S_RUN) {
                int timeout = esp_mesh_quick_funcs.callback40() * 1000;

                g_osi_funcs_p->_timer_arm(vap->timer24, timeout, false);
            }

            data = (uint8_t *)eb->desc->buf;
            frm = data;
            if (eb->bit13)
                frm += 8;
            rx_ctrl = eb->buf;
            rate = rx_ctrl->rate;
            if (rx_ctrl->cur_bb_format == RX_BB_FORMAT_HT) {
                const esp_wifi_htsig_t *ht_sig = (const esp_wifi_htsig_t *)&rx_ctrl->he_siga1;

                rate = ht_sig->mcs + (ht_sig->sgi ? 26 : 16);
            }
            if (mesh_rxcb)
                mesh_rxcb(0, data, eb->payload_len, frm + 6, eb->half28, rate);
            ic_ebuf_recycle_rx(eb);
            return IEEE80211_FC0_TYPE_DATA;
        }

        if (!sta_rxcb)
            goto out;

        pm_hmac_rx_data_process(eb->desc->buf, eb->payload_len);
        if (to_self)
            goto out;

        sta_rxcb(eb->desc->buf, eb->payload_len, eb);
        return IEEE80211_FC0_TYPE_DATA;
    case IEEE80211_FC0_TYPE_MGT:
        g_hmac_cnt.sta_rx.mgmt++;
        if (to_self)
            goto out;

        if (dir != IEEE80211_FC1_DIR_NODS) {
            WIFI_LOGV(60, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2) | WIFI_LOG_SUBMODULE(5), "mgmt dir=%d not NODS",
                      dir);
            goto out;
        }

        if (len < sizeof(struct ieee80211_frame))
            goto out;

        if (g_ic.sta_pmf_enabled && IEEE80211_IS_MULTICAST(wh->i_addr1) && sta_bip_check(eb))
            goto out;

        sta_recv_mgmt(vap, eb, subtype, rssi, nf);
        goto out;
    case IEEE80211_FC0_TYPE_CTL:
        sta_recv_ctl(ni, eb, subtype);
        goto out;
    default:
        goto out;
    }

out:
    if (eb)
        ic_ebuf_recycle_rx(eb);
    return type;
}
