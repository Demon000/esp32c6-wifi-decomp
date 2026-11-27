#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "ieee80211.h"
#include "net80211_api.h"
#include "net80211_types.h"
#include "pp_types.h"
#include "wifi_log.h"
#include "wifi_osi.h"

#define SA_QUERY_LOGE(n, format, ...) \
    WIFI_LOGE(n, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6), format, ##__VA_ARGS__)

#define SA_QUERY_LOGW(n, format, ...) \
    WIFI_LOGW(n, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6), format, ##__VA_ARGS__)

#define SA_QUERY_LOGI(n, format, ...) \
    WIFI_LOGI(n, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6), format, ##__VA_ARGS__)

#define MODE_LOGI(n, format, ...) \
    WIFI_LOGI(n, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0), format, ##__VA_ARGS__)

#define BAND_LOGW(n, format, ...) \
    WIFI_LOGW(n, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), format, ##__VA_ARGS__)

/* ni_flags bits, as in BSD net80211. */
#define IEEE80211_NODE_AUTH 0x0001

/* Action categories, from IEEE 802.11. */
#define IEEE80211_ACTION_CAT_PUBLIC 4
#define IEEE80211_ACTION_CAT_HT 7
#define IEEE80211_ACTION_CAT_SA_QUERY 8
#define IEEE80211_ACTION_CAT_UNPROT_WNM 11
#define IEEE80211_ACTION_CAT_SELF_PROT 15
#define IEEE80211_ACTION_CAT_UNPROT_DMG 20
#define IEEE80211_ACTION_CAT_VHT 21
#define IEEE80211_ACTION_CAT_UNPROT_S1G 22
#define IEEE80211_ACTION_CAT_VENDOR 127

#define IEEE80211_ACTION_SA_QUERY_REQ 0
#define IEEE80211_ACTION_SA_QUERY_RESP 1

#define PP_TX_CB_FREEDOM 8

/* An information element, as in Linux cfg80211. */
struct element {
    uint8_t id;
    uint8_t datalen;
    uint8_t data[];
};

struct ieee80211_sa_query {
    uint8_t category;
    uint8_t action;
    uint16_t transaction_id;
} __attribute__((packed));

int ieee80211_mgmt_output(struct ieee80211_node *ni, struct esf_buf *eb, int subtype);
int ieee80211_send_action(struct ieee80211_node *ni, int category, int action, void *arg);
void ieee80211_get_tx_info_from_eb(struct esf_buf *eb, wifi_tx_info_t *info);
void pp_unregister_tx_cb(uint32_t id);
void ieee80211_recv_action_register(int category, int action, void *func);
void ieee80211_send_action_register(int category, int action, void *func);
void ieee80211_ht_deattach(struct ieee80211vap *vap);
void ieee80211_free_beacon_eb(void);
int chm_get_current_band(void);
void ieee80211_ht_attach(struct ieee80211vap *vap);
void ieee80211_he_attach(struct ieee80211vap *vap);
void ieee80211_he_deattach(struct ieee80211vap *vap);
void ieee80211_crypto_attach(struct ieee80211com *ic);
void ieee80211_proto_attach(struct ieee80211com *ic);
void ieee80211_scan_attach(struct ieee80211com *ic);
void ieee80211_action_vendor_spec_attach(void);
__attribute__((weak)) void ieee80211_ftm_attach(void);
void ieee80211_rfid_locp_recv_reset(void);
int ap_rx_cb(struct esf_buf *eb, int rssi, int noise);
int sta_rx_cb(struct esf_buf *eb, int rssi, int noise);
void sta_michael_mic_failure(void);
void cnx_clear_blacklist(void);
void cnx_remove_all_rc(void);
__attribute__((weak)) bool hostap_query_mac_in_list(const uint8_t *mac, int type);
__attribute__((weak)) int hostap_del_mac_info_from_list(const uint8_t *mac, int type);
static int ieee80211_recv_sa_query_resp(struct ieee80211_node *ni, const struct ieee80211_frame *wh, const uint8_t *frm);
void ieee80211_ftm_detach(void);
void ieee80211_scan_deattach(void);
int ieee80211_phy_deinit(void);

extern void *g_wifi_global_lock;

const char *libnet80211_reversion_remote = "0c344e0-remote";

const char *libnet80211_reversion_git = "0c344e0";

struct ieee80211com g_ic;

const uint8_t ieee80211_ethbroadcast[IEEE80211_ADDR_LEN] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };

const uint8_t ieee80211_opcap[8] = { 1, 0, 0, 0, 0, 4, 0, 0 };

static int ieee80211_send_sa_query(struct ieee80211_node *ni, int action, uint16_t transaction_id)
{
    struct ieee80211_sa_query *sa;
    struct esf_buf *eb;
    int ret;

    eb = ieee80211_get_robustmgtframe((uint8_t **)&sa, sizeof(struct ieee80211_frame), sizeof(*sa), ni);
    if (!eb) {
        SA_QUERY_LOGE(7, "Mem alloc fail for SA Query");
        return 1;
    }

    eb->txinfo->flags |= 1;
    eb->prefix_len = sizeof(struct ieee80211_frame);
    sa->category = IEEE80211_ACTION_CAT_SA_QUERY;
    sa->action = action;
    sa->transaction_id = transaction_id;
    eb->payload_len = sizeof(*sa);
    ieee80211_set_tx_desc(ni, eb, 7, 0, 0);

    ret = ieee80211_mgmt_output(ni, eb, IEEE80211_FC0_SUBTYPE_ACTION);
    if (!ret)
        SA_QUERY_LOGI(8, "Send SA Query %s with transaction id %x", action == IEEE80211_ACTION_SA_QUERY_REQ ? "req" : "resp", sa->transaction_id);

    return ret;
}

static int ieee80211_send_sa_query_resp(struct ieee80211_node *ni, int category, int action, void *arg)
{
    if (!ni->byte764 || !(ni->ni_flags & IEEE80211_NODE_AUTH))
        return -1;

    return ieee80211_send_sa_query(ni, IEEE80211_ACTION_SA_QUERY_RESP, *(uint16_t *)arg);
}

static int ieee80211_send_sa_query_req(struct ieee80211_node *ni, int category, int action, void *arg)
{
    if (!ni->byte764 || !(ni->ni_flags & IEEE80211_NODE_AUTH))
        return -1;

    return ieee80211_send_sa_query(ni, IEEE80211_ACTION_SA_QUERY_REQ, *(uint16_t *)arg);
}

static int ieee80211_recv_sa_query_req(struct ieee80211_node *ni, const struct ieee80211_frame *wh,
                                       const uint8_t *frm)
{
    if (!ni->byte764 || !(ni->ni_flags & IEEE80211_NODE_AUTH))
        return -1;

    return ieee80211_send_action(ni, IEEE80211_ACTION_CAT_SA_QUERY, IEEE80211_ACTION_SA_QUERY_RESP,
                                 (void *)(frm + 2));
}

static int ieee80211_recv_sa_query_resp(struct ieee80211_node *ni, const struct ieee80211_frame *wh,
                                        const uint8_t *frm)
{
    if (!ni->byte764 || !(ni->ni_flags & IEEE80211_NODE_AUTH))
        return -1;

    if (!ni->ni_sa_query_pending)
        return 0;

    int tid = frm[3] << 8 | frm[2];
    uint32_t trans_id = ni->ni_sa_query_trans_id;
    int diff = ni->ni_sa_query_count + tid - trans_id;

    if (diff > 0 && tid <= ni->ni_sa_query_trans_id) {
        SA_QUERY_LOGI(9, "Rxd SA Query resp with matching transaction id %x", tid);
        g_osi_funcs_p->_timer_disarm(ni->timer776);
        g_osi_funcs_p->_timer_done(ni->timer776);
        g_osi_funcs_p->_timer_disarm(ni->timer796);
        g_osi_funcs_p->_timer_done(ni->timer796);
        SA_QUERY_LOGW(10, "This was attack!!! <%02x:%02x:%02x:%02x:%02x:%02x> responded within %d SA Query attempts.",
                      ni->ni_macaddr[0], ni->ni_macaddr[1], ni->ni_macaddr[2], ni->ni_macaddr[3], ni->ni_macaddr[4],
                      ni->ni_macaddr[5], ni->ni_sa_query_count);
        ni->ni_sa_query_pending = false;
        ni->ni_sa_query_count = 0;
        if (hostap_query_mac_in_list(ni->ni_macaddr, 1))
            hostap_del_mac_info_from_list(ni->ni_macaddr, 1);
    }

    return 0;
}





const char *band2str(int band)
{
    if (band == WIFI_BAND_2G)
        return "2G";

    if (band == WIFI_BAND_5G)
        return "5G";

    BAND_LOGW(2, "unknown band:%d", band);

    return "unknown";
}

void ieee80211_rate_ref_init(void)
{
    g_ic.byte473 = 1;
    g_ic.byte474 = 0;
    g_ic.byte476 = 0;
}

void ieee80211_get_tx_info_from_eb(struct esf_buf *eb, wifi_tx_info_t *info)
{
    struct esf_tx_info *txinfo = eb->txinfo;
    struct esf_dma_desc *desc;
    struct ieee80211_frame *wh;

    info->ifidx = txinfo->ifidx;
    desc = eb->desc;
    if (eb->bit13) {
        desc->buf = (union esf_buf_head *)((uint8_t *)desc->buf + 8);
        eb->prefix_len -= 8;
        eb->bit13 = 0;
        desc->length -= 8;
    }

    info->data_len = eb->payload_len - 4;
    info->data = (uint8_t *)desc->buf;
    info->tx_status = txinfo->byte19 != 1;
    info->rate = txinfo->rate;
    wh = (struct ieee80211_frame *)desc->buf;
    if (eb->bit13)
        wh = (struct ieee80211_frame *)((uint8_t *)wh + 8);
    info->des_addr = wh->i_addr1;
    info->src_addr = wh->i_addr2;
}

void ieee80211_freedom_inside_cb(struct esf_buf *eb)
{
    wifi_tx_info_t info;
    esp_wifi_80211_tx_done_cb_t cb;

    memset(&info, 0, sizeof(info));
    cb = g_ic.ic_80211_tx_cb;
    if (cb) {
        ieee80211_get_tx_info_from_eb(eb, &info);
        cb(&info);
    }
}

void ieee80211_freedom_init(void)
{
    g_ic.ic_80211_tx_cb = NULL;
    ic_register_tx_cb(ieee80211_freedom_inside_cb, PP_TX_CB_FREEDOM, 0);
}

void ieee80211_freedom_deinit(void)
{
    g_ic.ic_80211_tx_cb = NULL;
    pp_unregister_tx_cb(PP_TX_CB_FREEDOM);
}

void ieee80211_user_ie_init(void)
{
    for (int i = 0; i < 5; i++)
        g_ic.ic_user_ie[i] = NULL;
    g_ic.ic_user_ie_manufacturer_recv_cb = NULL;
    memset(g_ic.ic_vendor_ie, 0, sizeof(g_ic.ic_vendor_ie));
    g_ic.vnd_ie_cb = NULL;
    g_ic.vnd_ie_cb_ctx = NULL;
    g_ic.vnd_ie_cb_with_ret = NULL;
    g_ic.vnd_ie_cb_with_ret_ctx = NULL;
}

int ieee80211_ifattach(void)
{
    struct ieee80211vap *sta = g_ic.ic_vap[NET80211_IF_STA];
    struct ieee80211vap *ap = g_ic.ic_vap[NET80211_IF_AP];
    int ret;

    if (sta) {
        sta->word324 = 0;
        sta->word552 = 0;
        ret = ieee80211_phy_init(sta, WIFI_BAND_2G, g_ic.sta_phymode);
        if (ret)
            return ret;
    }

    if (ap) {
        ap->word324 = 0;
        /* The vendor clears this field in the station's interface. */
        sta->word552 = 0;
        ret = ieee80211_phy_init(ap, WIFI_BAND_2G, g_ic.ap_phymode);
        if (ret)
            return ret;
    }

    g_ic.half32 = 100;
    ieee80211_crypto_attach(&g_ic);
    ieee80211_proto_attach(&g_ic);
    if (sta && g_ic.sta_phymode == IEEE80211_PHYMODE_11BGN)
        ieee80211_ht_attach(sta);
    if (ap && g_ic.ap_phymode == IEEE80211_PHYMODE_11BGN)
        ieee80211_ht_attach(ap);
    if (sta && g_ic.sta_phymode == IEEE80211_PHYMODE_11AX) {
        ieee80211_ht_attach(sta);
        ieee80211_he_attach(sta);
    }
    if (ap && g_ic.ap_phymode == IEEE80211_PHYMODE_11AX) {
        ieee80211_ht_attach(ap);
        ieee80211_he_attach(ap);
    }

    ieee80211_rate_ref_init();
    ieee80211_scan_attach(&g_ic);
    ieee80211_action_vendor_spec_attach();
    ieee80211_ftm_attach();
    g_ic.ic_mesh = NULL;
    g_ic.ic_lora_ie[0] = NULL;
    g_ic.ic_lora_ie[1] = NULL;
    ieee80211_user_ie_init();
    ieee80211_freedom_init();
    ieee80211_rfid_locp_recv_reset();

    return 0;
}

int ieee80211_ifdetach(void)
{
    ieee80211_freedom_deinit();
    ieee80211_ftm_detach();
    ieee80211_scan_deattach();
    ieee80211_phy_deinit();

    return 0;
}

void wifi_destroy_softap(void)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_AP];

    if (vap) {
        if (vap->iv_phymode == IEEE80211_PHYMODE_11BGN || vap->iv_phymode == IEEE80211_PHYMODE_11AX)
            ieee80211_ht_deattach(vap);

        g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
        g_ic.ic_vap[NET80211_IF_AP] = NULL;
        g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);

        g_osi_funcs_p->_free(vap->iv_aid_node[0]);
        g_osi_funcs_p->_free(vap);
        ic_register_rx_cb(NULL, NET80211_IF_AP);
    }

    ic_set_interface(NET80211_IF_AP, g_ic.ic_vap[NET80211_IF_AP]);
    ieee80211_free_beacon_eb();
}

void wifi_destroy_sta(void)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_STA];

    if (vap) {
        if (vap->iv_phymode == IEEE80211_PHYMODE_11BGN || vap->iv_phymode == IEEE80211_PHYMODE_11AX)
            ieee80211_ht_deattach(vap);

        g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
        g_ic.ic_vap[NET80211_IF_STA] = NULL;
        g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);

        g_osi_funcs_p->_free(vap->node232);
        g_osi_funcs_p->_free(vap);
        cnx_clear_blacklist();
        cnx_remove_all_rc();
        ic_register_rx_cb(NULL, NET80211_IF_STA);
    }

    ic_set_interface(NET80211_IF_STA, g_ic.ic_vap[NET80211_IF_STA]);
}

void wifi_recycle_rx_pkt(void *pkt)
{
    ic_ebuf_recycle_rx(pkt);
}

const struct element *ieee80211_find_elem_match(uint8_t eid, const uint8_t *ies, int len, const uint8_t *match,
                                                int match_len, int match_offset)
{
    const struct element *elem;

    for (elem = (const struct element *)ies;
         ies + len - (const uint8_t *)elem >= (int)sizeof(*elem) &&
         ies + len - (const uint8_t *)elem >= (int)sizeof(*elem) + elem->datalen;
         elem = (const struct element *)(elem->data + elem->datalen)) {
        if (elem->id == eid && elem->datalen >= match_offset + match_len &&
            !memcmp(elem->data + match_offset, match, match_len))
            return elem;
    }

    return NULL;
}

const uint8_t *ieee80211_find_ie_match(uint8_t eid, const uint8_t *ies, int len, const uint8_t *match, int match_len,
                                       int match_offset)
{
    return (const uint8_t *)ieee80211_find_elem_match(eid, ies, len, match, match_len,
                                                      match_offset ? match_offset - 2 : 0);
}

const struct element *ieee80211_find_elem(uint8_t eid, const uint8_t *ies, int len)
{
    return ieee80211_find_elem_match(eid, ies, len, NULL, 0, 0);
}

const struct element *ieee80211_find_ext_elem(uint8_t ext_eid, const uint8_t *ies, int len)
{
    return ieee80211_find_elem_match(255, ies, len, &ext_eid, 1, 0);
}

const uint8_t *ieee80211_find_ie(uint8_t eid, const uint8_t *ies, int len)
{
    return (const uint8_t *)ieee80211_find_elem(eid, ies, len);
}

const uint8_t *ieee80211_find_ext_ie(uint8_t ext_eid, const uint8_t *ies, int len)
{
    return (const uint8_t *)ieee80211_find_ext_elem(ext_eid, ies, len);
}

void ieee80211_setup_pmf(void)
{
    ieee80211_recv_action_register(IEEE80211_ACTION_CAT_SA_QUERY, IEEE80211_ACTION_SA_QUERY_REQ,
                                   ieee80211_recv_sa_query_req);
    ieee80211_recv_action_register(IEEE80211_ACTION_CAT_SA_QUERY, IEEE80211_ACTION_SA_QUERY_RESP,
                                   ieee80211_recv_sa_query_resp);
    ieee80211_send_action_register(IEEE80211_ACTION_CAT_SA_QUERY, IEEE80211_ACTION_SA_QUERY_REQ,
                                   ieee80211_send_sa_query_req);
    ieee80211_send_action_register(IEEE80211_ACTION_CAT_SA_QUERY, IEEE80211_ACTION_SA_QUERY_RESP,
                                   ieee80211_send_sa_query_resp);
}

int wifi_create_softap(void)
{
    struct ieee80211vap *vap;
    uint8_t phymode;
    int band;

    if (!g_ic.ic_vap[NET80211_IF_AP]) {
        vap = g_osi_funcs_p->_wifi_zalloc(sizeof(*vap));
        if (!vap)
            return ESP_ERR_NO_MEM;

        vap->iv_ifidx = NET80211_IF_AP;
        g_ic.ap_phymode = g_wifi_nvs->ap_phymode;
        g_ic.ic_vap[NET80211_IF_AP] = vap;
        vap->iv_phymode = g_ic.ap_phymode;
        vap->iv_inactive_time = g_wifi_nvs->ap_inactive_time;
        vap->iv_aid_node[0] = g_osi_funcs_p->_wifi_zalloc(sizeof(struct ieee80211_node));
        band = chm_get_current_band();
        g_ic.ap_bandwidth = g_wifi_nvs->ap_bandwidth;
        phymode = band == WIFI_BAND_2G ? g_ic.ap_phymode : g_ic.ap_phymode_5g;
        if (vap->iv_aid_node[0]) {
            memcpy(vap->iv_aid_node[0]->ni_macaddr, "\xff\xff\xff\xff\xff\xff", IEEE80211_ADDR_LEN);
            vap->iv_aid_node[0]->ni_vap = vap;
            ieee80211_phy_init(vap, band, phymode);
            if (phymode == IEEE80211_PHYMODE_11BGN) {
                ieee80211_ht_attach(vap);
                ieee80211_he_deattach(vap);
            } else if (phymode == IEEE80211_PHYMODE_11AX) {
                ieee80211_ht_attach(vap);
                ieee80211_he_attach(vap);
            }

            ic_register_rx_cb(ap_rx_cb, NET80211_IF_AP);
            ieee80211_setup_pmf();
        } else {
            g_osi_funcs_p->_free(vap);
            g_ic.ic_vap[NET80211_IF_AP] = NULL;
            return ESP_ERR_NO_MEM;
        }
    }

    ic_set_interface(NET80211_IF_AP, g_ic.ic_vap[NET80211_IF_AP]);

    return ESP_OK;
}

int wifi_create_sta(void)
{
    struct ieee80211vap *vap;
    uint8_t phymode;
    int band;

    if (!g_ic.ic_vap[NET80211_IF_STA]) {
        vap = g_osi_funcs_p->_wifi_zalloc(sizeof(*vap));
        if (!vap)
            return ESP_ERR_NO_MEM;

        vap->iv_ifidx = NET80211_IF_STA;
        vap->iv_state = IEEE80211_S_INIT;
        g_ic.sta_phymode = g_wifi_nvs->sta_phymode;
        g_ic.ic_vap[NET80211_IF_STA] = vap;
        vap->iv_phymode = g_ic.sta_phymode;
        vap->iv_inactive_time = g_wifi_nvs->sta_inactive_time;
        vap->node232 = g_osi_funcs_p->_wifi_zalloc(sizeof(struct ieee80211_node));
        band = chm_get_current_band();
        g_ic.sta_bandwidth = g_wifi_nvs->sta_bandwidth;
        phymode = band == WIFI_BAND_2G ? g_ic.sta_phymode : g_ic.sta_phymode_5g;
        if (vap->node232) {
            memcpy(vap->node232->ni_macaddr, "\xff\xff\xff\xff\xff\xff", IEEE80211_ADDR_LEN);
            ieee80211_phy_init(vap, band, phymode);
            vap->node232->ni_vap = vap;
            if (phymode == IEEE80211_PHYMODE_11BGN) {
                ieee80211_ht_attach(vap);
            } else if (phymode == IEEE80211_PHYMODE_11AX) {
                ieee80211_ht_attach(vap);
                ieee80211_he_attach(vap);
            }

            ic_register_rx_cb(sta_rx_cb, NET80211_IF_STA);
            ic_register_michael_mic_failure_cb(sta_michael_mic_failure);
            ieee80211_setup_pmf();
        } else {
            g_osi_funcs_p->_free(vap);
            g_ic.ic_vap[NET80211_IF_STA] = NULL;
            return ESP_ERR_NO_MEM;
        }
    }

    ic_set_interface(NET80211_IF_STA, g_ic.ic_vap[NET80211_IF_STA]);

    return ESP_OK;
}

int wifi_mode_set(wifi_mode_t mode)
{
    int ret;

    switch (mode) {
    case WIFI_MODE_NULL:
        MODE_LOGI(3, "mode : null");
        wifi_destroy_sta();
        if (net80211_funcs->_wifi_destroy_softap)
            net80211_funcs->_wifi_destroy_softap();
        break;
    case WIFI_MODE_STA:
    case WIFI_MODE_APSTA:
        ret = wifi_create_sta();
        if (ret)
            return ret;

        if (mode == WIFI_MODE_STA) {
            if (net80211_funcs->_wifi_destroy_softap)
                net80211_funcs->_wifi_destroy_softap();
            break;
        }
        /* fall through */
    case WIFI_MODE_AP:
        if (!net80211_funcs->_wifi_create_softap)
            return ESP_ERR_INVALID_ARG;

        ret = net80211_funcs->_wifi_create_softap();
        if (ret)
            return ret;

        if (mode == WIFI_MODE_AP)
            wifi_destroy_sta();
        break;
    default:
        return ESP_ERR_INVALID_ARG;
    }

    switch (mode) {
    case WIFI_MODE_STA:
        MODE_LOGI(4, "mode : sta (%02x:%02x:%02x:%02x:%02x:%02x)", g_ic.sta_macaddr[0], g_ic.sta_macaddr[1],
                  g_ic.sta_macaddr[2], g_ic.sta_macaddr[3], g_ic.sta_macaddr[4], g_ic.sta_macaddr[5]);
        break;
    case WIFI_MODE_AP:
        MODE_LOGI(5, "mode : softAP (%02x:%02x:%02x:%02x:%02x:%02x)", g_ic.ap_macaddr[0], g_ic.ap_macaddr[1],
                  g_ic.ap_macaddr[2], g_ic.ap_macaddr[3], g_ic.ap_macaddr[4], g_ic.ap_macaddr[5]);
        break;
    case WIFI_MODE_APSTA:
        MODE_LOGI(6, "mode : sta (%02x:%02x:%02x:%02x:%02x:%02x) + softAP (%02x:%02x:%02x:%02x:%02x:%02x)",
                  g_ic.sta_macaddr[0], g_ic.sta_macaddr[1], g_ic.sta_macaddr[2], g_ic.sta_macaddr[3],
                  g_ic.sta_macaddr[4], g_ic.sta_macaddr[5], g_ic.ap_macaddr[0], g_ic.ap_macaddr[1],
                  g_ic.ap_macaddr[2], g_ic.ap_macaddr[3], g_ic.ap_macaddr[4], g_ic.ap_macaddr[5]);
        break;
    default:
        break;
    }

    return ESP_OK;
}

int ieee80211_is_robust_mgmt_frm(int subtype, int category)
{
    if (subtype == IEEE80211_FC0_SUBTYPE_DISASSOC || subtype == IEEE80211_FC0_SUBTYPE_DEAUTH)
        return true;

    if (subtype != IEEE80211_FC0_SUBTYPE_ACTION)
        return false;

    switch (category) {
    case IEEE80211_ACTION_CAT_PUBLIC:
    case IEEE80211_ACTION_CAT_HT:
    case IEEE80211_ACTION_CAT_UNPROT_WNM:
    case IEEE80211_ACTION_CAT_SELF_PROT:
    case IEEE80211_ACTION_CAT_UNPROT_DMG:
    case IEEE80211_ACTION_CAT_VHT:
    case IEEE80211_ACTION_CAT_UNPROT_S1G:
    case IEEE80211_ACTION_CAT_VENDOR:
        return false;
    default:
        return true;
    }
}
