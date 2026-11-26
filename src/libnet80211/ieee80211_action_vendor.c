#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "esp_now.h"

#include "ieee80211.h"
#include "net80211_api.h"
#include "net80211_types.h"
#include "pp_types.h"
#include "wdev_types.h"
#include "wifi_osi.h"

#define IEEE80211_ACTION_CAT_VENDOR 127
#define IEEE80211_FC1_PROTECTED 0x40
#define IEEE80211_WEP_EXTIV 0x20

#define ESPNOW_IE_MAX_LEN 250
#define ESPNOW_IE_HDR_LEN 7
#define ESP_ACTION_VENDOR_SPEC_LEN 8
#define ESP_VENDOR_TYPE_ESP_NOW 4

typedef struct ieee80211_key *(*action_vendor_get_key_cb_t)(const uint8_t *addr);

struct esf_buf *ieee80211_alloc_tx_buf(void *arg0, uint32_t len, uint32_t arg2);
uint8_t *ieee80211_add_ie_vendor_esp_now(uint8_t *frm, const uint8_t *data, uint16_t len);
int ieee80211_recv_action_vendor_spec(struct ieee80211_node *ni, const struct ieee80211_frame *wh, const uint8_t *frm,
                                      const uint8_t *efrm);
int ieee80211_recv_action_register(uint8_t category, uint8_t action, void *recv);
int ieee80211_post_hmac_tx(struct esf_buf *eb);
uint8_t chm_get_current_band(void);
int wifi_get_macaddr(wifi_interface_t ifx, uint8_t *mac);
void ieee80211_set_tx_pti(struct esf_buf *eb, uint32_t event);
bool ieee80211_espnow_get_init_flag(void);
int ieee80211_construct_action_vendor_spec(wifi_interface_t ifx, const uint8_t *da, const uint8_t *data, uint16_t len,
                                           int send_cb, const esp_now_rate_config_t *rate_config,
                                           struct esf_buf **result);

extern uint8_t g_espnow_user_oui[3];
extern void *g_wifi_global_lock;
extern const uint8_t ieee80211_ethbroadcast[IEEE80211_ADDR_LEN];

static action_vendor_get_key_cb_t get_key_cb;
static uint32_t avs_tx_content;
static uint8_t s_random_seq_num_set;
static uint16_t s_global_vendor_seq = 1;
static uint32_t avs_rx_content;
static esp_now_recv_cb_t avs_cb;

struct ieee80211_key *get_iav_key(const uint8_t *addr)
{
    if (addr && get_key_cb)
        return get_key_cb(addr);

    return NULL;
}

int register_ieee80211_action_vendor_get_key_cb(action_vendor_get_key_cb_t cb)
{
    if (!cb)
        return ESP_FAIL;

    get_key_cb = cb;

    return ESP_OK;
}

void unregister_ieee80211_action_vendor_get_key_cb(void)
{
    get_key_cb = NULL;
}

uint8_t *ieee80211_add_action_vendor_spec_esp(uint8_t *frm, uint8_t protected)
{
    uint32_t content;

    frm[0] = IEEE80211_ACTION_CAT_VENDOR - protected;
    memcpy(&frm[1], "\x18\xfe\x34", 3);

    do {
        content = ic_get_random();
    } while (avs_tx_content == content);

    avs_tx_content = content;
    memcpy(&frm[4], &avs_tx_content, sizeof(avs_tx_content));

    return frm + ESP_ACTION_VENDOR_SPEC_LEN;
}

struct esf_buf *ieee80211_alloc_action_vendor_spec(struct ieee80211vap *vap, const uint8_t *da, const uint8_t *data,
                                                   uint16_t len, struct ieee80211_key *k)
{
    uint8_t ies = 1;
    int hdrlen = ESP_ACTION_VENDOR_SPEC_LEN;
    int pktlen;
    struct esf_buf *eb;
    uint8_t *frm;

    if (len > ESPNOW_IE_MAX_LEN)
        ies = (len + ESPNOW_IE_MAX_LEN - 1) / ESPNOW_IE_MAX_LEN;

    if (k && k->wk_cipher)
        hdrlen = k->wk_cipher->ic_header + ESP_ACTION_VENDOR_SPEC_LEN;

    pktlen = ies * ESPNOW_IE_HDR_LEN + len + hdrlen;
    eb = ieee80211_alloc_tx_buf(NULL, roundup2(pktlen + sizeof(struct ieee80211_frame), 4), 0);
    if (!eb)
        return NULL;

    uint8_t *ivp = (uint8_t *)eb->desc->buf + sizeof(struct ieee80211_frame);

    eb->payload_len = pktlen;
    frm = ivp;
    if (k && k->wk_cipher) {
        k->wk_keytsc++;
        ivp[0] = k->wk_keytsc;
        ivp[1] = k->wk_keytsc >> 8;
        ivp[2] = 0;
        ivp[3] = k->wk_keyid << 6 | IEEE80211_WEP_EXTIV;
        ivp[4] = k->wk_keytsc >> 16;
        ivp[5] = k->wk_keytsc >> 24;
        ivp[6] = k->wk_keytsc >> 32;
        ivp[7] = k->wk_keytsc >> 40;
        frm += k->wk_cipher->ic_header;
    }

    frm = ieee80211_add_action_vendor_spec_esp(frm, 0);
    frm = ieee80211_add_ie_vendor_esp_now(frm, data, len);
    eb->prefix_len = sizeof(struct ieee80211_frame);
    eb->payload_len = frm - ((uint8_t *)eb->desc->buf + sizeof(struct ieee80211_frame));

    return eb;
}

int ieee80211_construct_action_vendor_spec(wifi_interface_t ifx, const uint8_t *da, const uint8_t *data, uint16_t len,
                                           int send_cb, const esp_now_rate_config_t *rate_config,
                                           struct esf_buf **result)
{
    uint8_t band = chm_get_current_band();
    uint8_t sa[IEEE80211_ADDR_LEN];
    struct ieee80211_key *k;
    struct ieee80211vap *vap;
    struct ieee80211_node *ni;
    struct esf_buf *eb;
    struct esf_tx_info *info;
    struct esf_dma_desc *desc;
    struct ieee80211_frame *wh;
    uint16_t frame_len;
    uint16_t seq;
    uint16_t half36;
    uint8_t keyslot;
    uint8_t bandwidth;
    bool ht40;
    uint32_t rate;
    uint8_t *flags;

    wifi_get_macaddr(ifx, sa);
    k = get_iav_key(da);

    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    if (ifx == WIFI_IF_STA) {
        vap = g_ic.ic_vap[WIFI_IF_STA];
        if (vap) {
            ni = vap->iv_bss;
            if (!ni || memcmp(ni->ni_macaddr, da, IEEE80211_ADDR_LEN))
                ni = vap->node232;
        } else {
            g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
            return ESP_ERR_WIFI_IF;
        }
    } else if (ifx == WIFI_IF_AP) {
        vap = g_ic.ic_vap[WIFI_IF_AP];
        if (vap) {
            ni = cnx_node_search(da);
            if (!ni)
                ni = g_ic.ic_vap[WIFI_IF_AP]->iv_aid_node[0];
        } else {
            g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
            return ESP_ERR_WIFI_IF;
        }
    } else {
        g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
        return ESP_ERR_WIFI_IF;
    }

    eb = ieee80211_alloc_action_vendor_spec(vap, da, data, len, k);
    if (!eb) {
        g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
        return ESP_ERR_NO_MEM;
    }

    info = eb->txinfo;
    flags = &info->he_flags.byte50;
    *flags |= BIT(2);

    desc = eb->desc;
    frame_len = eb->payload_len + eb->prefix_len;
    wh = (struct ieee80211_frame *)desc->buf;
    desc->owner = 1;
    desc->eof = 1;
    desc->sosf = 0;
    desc->length = frame_len;
    half36 = eb->half36;
    info->flags &= ~PP_TXINFO_FLAG_BIT13;
    if (half36 & BIT(13))
        wh = (struct ieee80211_frame *)((uint8_t *)wh + 8);

    wh->i_fc[0] = IEEE80211_FC0_TYPE_MGT | IEEE80211_FC0_SUBTYPE_ACTION;
    wh->i_fc[1] = 0;
    wh->i_dur = 0;
    memcpy(wh->i_addr1, da, IEEE80211_ADDR_LEN);
    memcpy(wh->i_addr2, sa, IEEE80211_ADDR_LEN);
    memcpy(wh->i_addr3, ieee80211_ethbroadcast, IEEE80211_ADDR_LEN);

    if (k) {
        wh->i_fc[1] = IEEE80211_FC1_PROTECTED;
        info = eb->txinfo;
        info->flags |= PP_TXINFO_FLAG_BIT0;
        keyslot = k->wk_keyix;
        if (vap == g_ic.ic_vap[WIFI_IF_AP])
            keyslot |= 0x40;
        info->keyslot = keyslot;
        info->key_type = k->wk_cipher->ic_cipher;
    }

    info = eb->txinfo;
    if (da[0] & 1)
        info->flags |= PP_TXINFO_FLAG_BIT1 | PP_TXINFO_FLAG_BIT10;
    info->flags |= PP_TXINFO_FLAG_BIT4 | PP_TXINFO_FLAG_BIT14;
    info->tid = 7;
    info->lmac_ac = 0;
    info->timestamp = hal_now();

    info = eb->txinfo;
    info->ifidx = ifx;
    if (send_cb)
        info->tx_cb_bitmap = 0x80;
    info->sched = ic_get_default_sched();
    rate = ic_get_espnow_rate(ifx);

    info = eb->txinfo;
    info->rate = rate;
    if (band == WIFI_BAND_2G)
        ht40 = (ifx == WIFI_IF_AP ? g_ic.ap_bandwidth : g_ic.sta_bandwidth) == WIFI_BW40;
    else
        ht40 = (ifx == WIFI_IF_AP ? g_ic.ap_bandwidth_5g : g_ic.sta_bandwidth_5g) == WIFI_BW40;
    info->bit18 = ht40;
    if (ifx == WIFI_IF_STA)
        if (vap->iv_phymode == IEEE80211_PHYMODE_LR)
            info->word16_bit16 = 1;
        else
            info->word16_bit16 = 0;

    if (rate_config) {
        info->rate = rate_config->rate;
        if (rate_config->phymode == WIFI_PHY_MODE_HE20) {
            info->flags |= PP_TXINFO_FLAG_HE;
            info->tx_format = rate_config->ersu + 6;
            if (rate_config->dcm)
                info->he_dcm.dcm = 1;
        }

        if (ht40) {
            if (rate_config->phymode == WIFI_PHY_MODE_HT40)
                info->bit18 = 1;
            else
                info->bit18 = 0;
        }
    }

    ieee80211_set_tx_pti(eb, 8);

    if (g_wifi_menuconfig.privacy_enhancements && !g_ic.ic_mesh && vap->iv_ifidx == WIFI_IF_STA &&
        !ieee80211_espnow_get_init_flag() && !s_random_seq_num_set) {
        s_global_vendor_seq = g_osi_funcs_p->_rand();
        s_random_seq_num_set = 1;
    }

    if (ni)
        seq = ni->ni_txseqs[16]++;
    else
        seq = s_global_vendor_seq++;
    wh->i_seq = seq << 4;

    *result = eb;
    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);

    return ESP_OK;
}






int ieee80211_send_action_vendor_spec(wifi_interface_t ifx, const uint8_t *da, const uint8_t *data, uint16_t len,
                                      int send_cb, const esp_now_rate_config_t *rate_config)
{
    struct esf_buf *frame;

    {
        struct esf_buf *eb = NULL;
        int ret = ieee80211_construct_action_vendor_spec(ifx, da, data, len, send_cb, rate_config, &eb);

        if (ret != ESP_OK)
            return ret;

        frame = eb;
    }

    return ieee80211_post_hmac_tx(frame);
}

int ieee80211_recv_action_vendor_esp_now(struct ieee80211_node *ni, const struct ieee80211_frame *wh, const uint8_t *frm,
                                         const uint8_t *efrm)
{
    const uint8_t *start;
    const uint8_t *ie;
    uint16_t data_len = 0;
    uint8_t count = 0;
    uint16_t ies_len;
    uint8_t *data;
    uint8_t *out;
    esp_now_recv_info_t info;
    uint32_t len = efrm - frm;

    if (len < 15 || memcmp(frm + 1, "\x18\xfe\x34", 3))
        return ESP_ERR_ESPNOW_INTERNAL;

    if ((wh->i_fc[1] & IEEE80211_FC1_RETRY) && !memcmp(&avs_rx_content, frm + 4, sizeof(avs_rx_content)))
        return ESP_ERR_ESPNOW_INTERNAL;

    memcpy(&avs_rx_content, frm + 4, sizeof(avs_rx_content));

    start = frm + ESP_ACTION_VENDOR_SPEC_LEN;
    ie = start;
    do {
        if (ie[0] != IEEE80211_ELEMID_VENDOR || ie[1] + 1 >= efrm - ie || ie[1] <= 4 ||
            memcmp(ie + 2, g_espnow_user_oui, 3) || ie[5] != ESP_VENDOR_TYPE_ESP_NOW)
            return ESP_ERR_ESPNOW_INTERNAL;

        data_len += ie[1] - 5;
        count++;
        ie += ie[1] + 2;
    } while (efrm - ie > 0);

    ies_len = efrm - start;
    ie = efrm - ies_len;
    data = g_osi_funcs_p->_wifi_malloc(data_len);
    if (!data)
        return ESP_ERR_ESPNOW_INTERNAL;

    out = data;
    do {
        memcpy(out, ie + ESPNOW_IE_HDR_LEN, ie[1] - 5);
        out += ie[1] - 5;
        ie += ie[1] + 2;
    } while (--count);

    data = out - data_len;
    info.des_addr = (uint8_t *)wh->i_addr1;
    info.src_addr = (uint8_t *)wh->i_addr2;
    info.rx_ctrl = (wifi_pkt_rx_ctrl_t *)((uint8_t *)wh - WDEV_RX_CTRL_LEN);
    if (avs_cb)
        avs_cb(&info, data, data_len);

    g_osi_funcs_p->_free(data);

    return ESP_OK;
}

int ieee80211_recv_action_vendor_spec(struct ieee80211_node *ni, const struct ieee80211_frame *wh, const uint8_t *frm,
                                      const uint8_t *efrm)
{
    uint8_t addr[IEEE80211_ADDR_LEN];
    struct ieee80211_key *k;
    uint8_t *ivp;

    if (!avs_cb)
        return ESP_OK;

    memcpy(addr, wh->i_addr2, IEEE80211_ADDR_LEN);
    if (wh->i_fc[1] & IEEE80211_FC1_PROTECTED) {
        k = get_iav_key(addr);
        if (k && k->wk_cipher) {
            ivp = (uint8_t *)(wh + 1);
            if (!(ivp[3] & IEEE80211_WEP_EXTIV))
                return ESP_ERR_ESPNOW_INTERNAL;

            k->wk_keyrsc[0] = (uint64_t)(ivp[0] | ivp[1] << 8 | ivp[4] << 16 | (uint32_t)ivp[5] << 24) |
                              (uint64_t)(ivp[6] | ivp[7] << 8) << 32;
        }
    }

    if (frm[13] == ESP_VENDOR_TYPE_ESP_NOW)
        return ieee80211_recv_action_vendor_esp_now(ni, wh, frm, efrm);

    return ESP_OK;
}

void ieee80211_action_vendor_spec_attach(void)
{
    ieee80211_recv_action_register(IEEE80211_ACTION_CAT_VENDOR, 0, ieee80211_recv_action_vendor_spec);
    g_ic.ic_mt_key_mask[0] = 0;
    g_ic.ic_mt_key_mask[1] = 0;
    g_ic.espnow_init_flag = 0;
}

int register_ieee80211_action_vendor_spec_cb(esp_now_recv_cb_t cb)
{
    if (!cb)
        return ESP_FAIL;

    avs_cb = cb;

    return ESP_OK;
}

void unregister_ieee80211_action_vendor_spec_cb(void)
{
    avs_cb = NULL;
}

void ieee80211_action_vendor_reset_seq_state(void)
{
    s_random_seq_num_set = 0;
    s_global_vendor_seq = 1;
}
