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

#include "esp_wifi.h"
#include "esp_mesh_decls.h"
#include "rom/ets_sys.h"

#include "ieee80211.h"
#include "misc_nvs.h"
#include "net80211_api.h"
#include "net80211_types.h"
#include "pp_types.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"
#include "wifi_osi.h"

#define LE_READ_2(p) ((p)[0] | ((p)[1] << 8))
#define LE_READ_4(p) ((uint32_t)((p)[0] | ((p)[1] << 8) | ((p)[2] << 16) | ((p)[3] << 24)))

#define ESP_OUI 0x34fe18
/* The Espressif OUI followed by the manufacturer IE type. */
#define ESP_MANUFACTURER_OUI_TYPE 0xdd34fe18

/* Action categories, IEEE 802.11-2020 table 9-51. */
#define IEEE80211_ACTION_CAT_PUBLIC 4
#define IEEE80211_ACTION_CAT_HT 7
#define IEEE80211_ACTION_CAT_UNPROT_WNM 11
#define IEEE80211_ACTION_CAT_SELF_PROT 15
#define IEEE80211_ACTION_CAT_VHT 21
#define IEEE80211_ACTION_CAT_UNPROT_S1G 22
#define IEEE80211_ACTION_CAT_VENDOR 127

/* The cipher values of libnet80211. */
#define IEEE80211_CIPHER_NONE 0
#define IEEE80211_CIPHER_TKIP 1
#define IEEE80211_CIPHER_AES_CCM 3
#define IEEE80211_CIPHER_WEP40 7
#define IEEE80211_CIPHER_WEP104 8
#define IEEE80211_CIPHER_AES_CMAC 9
#define IEEE80211_CIPHER_SMS4 10
#define IEEE80211_CIPHER_GCMP 11
#define IEEE80211_CIPHER_GCMP_256 12
#define IEEE80211_CIPHER_AES_GMAC 13
#define IEEE80211_CIPHER_AES_GMAC_256 14
#define IEEE80211_CIPHER_INVALID 32

#define IEEE80211_NONQOS_TID 16
#define IEEE80211_SEQ_SEQ_SHIFT 4
#define IEEE80211_ELEMID_DSPARMS 3
#define IEEE80211_FC0_VERSION_MASK 0x03
#define IEEE80211_FC0_SUBTYPE_PS_POLL 0xa0
#define IEEE80211_QOS_AMSDU 0x80
#define IEEE80211_CRC_LEN 4
#define IEEE80211_MGMT_TID 17
#define IEEE80211_HAS_SEQ(type) (((type) & 0x4) == 0)
#define IEEE80211_ADDR_EQ(a1, a2) (memcmp(a1, a2, 6) == 0)
#define IEEE80211_QOS_HAS_SEQ(wh)                                                     \
    (((wh)->i_fc[0] & (IEEE80211_FC0_TYPE_MASK | IEEE80211_FC0_SUBTYPE_QOS)) == \
     (IEEE80211_FC0_TYPE_DATA | IEEE80211_FC0_SUBTYPE_QOS))
#define IEEE80211_ACTION_CAT_BA 3
#define IEEE80211_ACTION_CAT_VENDOR_PROT 126
#define IEEE80211_NODE_AUTH 0x0001
#define IEEE80211_REASON_NOT_AUTHED 6
#define ESF_RX_INFO_AMPDU_MPDU 0x020
#define RX_STATE_TKIP_ERROR 0xf5
#define IEEE80211_S_RUN 5
#define IEEE80211_NWID_LEN 32
#define IEEE80211_RATE_MAXSIZE 15
#define IEEE80211_RATE_BASIC 0x80
#define IEEE80211_RATE_VAL 0x7f
#define IEEE80211_HTCAP_40INTOLERANT 0x4000
#define IEEE80211_NODE_QOS 0x0002
#define IEEE80211_NODE_HT 0x0040
#define IEEE80211_ELEMID_SSID 0
#define IEEE80211_ELEMID_RATES 1
#define IEEE80211_ELEMID_HTCAP 45
#define IEEE80211_ELEMID_RSN 48
#define IEEE80211_ELEMID_XRATES 50
#define IEEE80211_ELEMID_BSS_MAX_IDLE 90
#define IEEE80211_ELEMID_EXTCAP 127
#define IEEE80211_ELEMID_RSNXE 244
#define IEEE80211_ELEMID_EXTENSION 255
#define IEEE80211_ELEMID_EXT_OWE_DH 32
#define IEEE80211_ELEMID_EXT_HECAP 35
#define IEEE80211_ELEMID_EXT_HEOPR 36
#define IEEE80211_ELEMID_EXT_MU_EDCA 38
#define WPA_OUI 0xf25000
#define WPA_SEL(x) (((x) << 24) | WPA_OUI)

/* The head of a vendor specific element. */
struct vendor_ie_head {
    uint8_t eid;
    uint8_t len;
    uint32_t oui : 24;
} __attribute__((packed));

int ieee80211_timer_process(uint32_t sig, uint8_t type, void *arg);
int wifi_get_macaddr(uint8_t ifidx, uint8_t *mac);
int ieee80211_parse_htc(struct ieee80211_node *ni, struct esf_buf *eb);
int ieee80211_gettid(const void *wh);
int ieee80211_ampdu_reorder(struct ieee80211_node *ni, struct esf_buf *eb);
struct ieee80211_key *ieee80211_crypto_decap(struct ieee80211_node *ni, struct esf_buf *eb, int hdrlen);
struct esf_buf *ieee80211_decap(struct esf_buf *eb, const struct ieee80211_frame *frame, unsigned int len,
                                size_t hdrlen);
struct esf_buf *ieee80211_decap_amsdu(struct ieee80211vap *vap, struct esf_buf *eb);
void ieee80211_rfid_locp_recv(void *frame, uint32_t arg1, uint32_t arg2);
void cnx_rc_update_rssi(struct ieee80211_node *ni, int rssi, int smooth);
void ieee80211_node_pwrsave(struct ieee80211_node *ni, int enable);
void hostap_recv_mgmt(struct ieee80211_node *ni, struct esf_buf *eb, int subtype, int rssi, int nf);
void hostap_recv_ctl(struct ieee80211_node *ni, struct esf_buf *eb, int subtype);
void hostap_deliver_data(struct ieee80211vap *vap, struct esf_buf *eb);
void ieee80211_hostapd_ps_txcb(struct esf_buf *eb);
void ic_ebuf_recycle_rx(void *pkt);
extern const uint8_t ieee80211_ethbroadcast[IEEE80211_ADDR_LEN];
extern uint8_t esp_test_dump_htc;

struct hostap_mac_info {
    struct hostap_mac_info *next;
    uint8_t mac[6];
};

struct hostap_mac_queue {
    struct hostap_mac_info *volatile first;
    struct hostap_mac_info *volatile *last;
    int count;
};

uint32_t APRecvBcnStartTick;
ETSTimer ApFreqCalTimer;
static uint32_t BcnIntvl;
void *ap_rxcb;
static uint8_t beacon_send_start_flag;
static ETSTimer beacon_timer;
static uint8_t g_beacon_dtim_send_mc;
struct esf_buf *g_beacon_eb[2];
static uint8_t g_beacon_eb_allocated;
uint8_t g_beacon_idx;
struct hostap_mac_queue g_deauth_mac_list;
struct hostap_mac_queue g_sa_query_mac_list;
static uint8_t tim_offset;
uint8_t TmpSTAAPCloseAP = 1;

extern void *mac_list_lock;

extern int g_mesh_init_ps_type;
extern volatile uint8_t g_mesh_is_root;
uint32_t ic_get_next_tbtt(void);
bool ieee80211_sta_is_connected(void);
int pm_is_open(void);
void pwrsave_flushq(struct ieee80211_node *ni, uint32_t age);
bool cnx_node_is_existing(struct ieee80211_node *ni);
struct ieee80211_node *cnx_node_alloc(const uint8_t *mac);
void cnx_node_leave(struct ieee80211_node *ni);
int ieee80211_send_action(struct ieee80211_node *ni, int category, int action, void *arg);
int wifi_event_post(int32_t event_id, void *event_data, size_t event_data_size);
uint8_t chm_get_current_band(void);
int ieee80211_set_phy_bw(uint8_t ifx, wifi_bandwidth_t bw, int band);
void hostap_auth_open(struct ieee80211_node *ni, const uint8_t *frame, int algorithm,
                      int arg, int sequence, int status);
void cnx_node_join(struct ieee80211_node *ni, int resp);
struct ieee80211_key *get_iav_key(const uint8_t *addr);
int hostap_ht_operation_update(struct ieee80211vap *vap);
bool ic_is_mgmt_hwdecr_enabled(uint8_t ifidx);
int ieee80211_ccmp_decrypt(struct esf_buf *eb, struct ieee80211_key *k);
int ieee80211_decrypt_espnow_pkt(struct esf_buf *eb);
const uint8_t *ieee80211_find_ie(uint8_t eid, const uint8_t *ies, int len);
void ieee80211_he_node_cleanup(struct ieee80211_node *ni);
void ieee80211_he_node_init(struct ieee80211_node *ni);
void ieee80211_he_updatecaps(struct ieee80211_node *ni, const uint8_t *hecap, const uint8_t *heopr,
                             const uint8_t *mu_edca);
void ieee80211_ht_node_cleanup(struct ieee80211_node *ni);
void ieee80211_ht_node_init(struct ieee80211_node *ni);
void ieee80211_ht_updatehtcap(struct ieee80211_node *ni, const uint8_t *htcapie);
bool ieee80211_is_lr_only(struct ieee80211_node *ni);
int ieee80211_parse_extcap(struct ieee80211_node *ni, const uint8_t *ie, uint8_t subtype, const uint8_t *sender);
void ieee80211_pwrsave_node_cleanup(struct ieee80211_node *ni);
int ieee80211_send_proberesp(struct ieee80211_node *ni, const uint8_t *destination, int legacy);
int ieee80211_setup_rates(struct ieee80211_node *ni, const uint8_t *rates, const uint8_t *xrates, int flags);
int is_esp_mesh_assoc(const uint8_t *ie);

extern void *mesh_rxcb;
int ieee80211_output(int ifidx, void *buffer, int length);

void wifi_set_default_ssid(void);
void chm_set_snd_chan(struct chm_chan *chan);
void chm_set_home_channel(struct chm_chan *chan);
void chm_set_current_channel(const struct chm_chan *chan);
int ieee80211_adjust_2nd_chan(void);
void ieee80211_ht_deattach(struct ieee80211vap *vap);
bool ieee80211_is_40mhz_valid_bw(uint8_t chan);
uint8_t softap_choose_bss_color_without_conflict(uint64_t bitmap);
void wifi_init_bss_color(bool enabled, uint8_t color);
void hal_he_set_bss_color(uint8_t idx, bool enable, uint8_t color, bool bit28);
void ieee80211_update_bandwidth(struct ieee80211vap *vap);
void ieee80211_hostap_attach(struct ieee80211com *ic);
void ieee80211_recv_bar(struct ieee80211_node *ni, struct esf_buf *eb);
int ieee80211_send_nulldata(struct ieee80211_node *ni);
bool ieee80211_set_tim(struct ieee80211_node *ni, int set);
bool chm_is_at_home_channel(void);

struct chm_chan *chm_get_home_channel(void);
void wifi_gpio_debug(int gpio, int level);
uint8_t hal_he_get_bss_color(uint32_t ifidx);
struct bss_color_opr *wifi_get_bss_color(void);
int wifi_mesh_event_post(int32_t event_id, void *event_data, size_t event_data_size);

void ieee80211_gpsq_init(struct ieee80211_gpsq *queue);

static const uint32_t hostap_private_token;

void ftm_responder_cleanup(void);
void ieee80211_empty_txq(int ifidx);
static void clear_mac_queue(int type);
void hal_disable_softap_tsf(void);
void clear_ic_key(int index);
void hal_mac_color_clr_bitmap(void);

static __attribute__((noinline)) bool is_non_esp_oui(const uint8_t *ie)
{
    if (ie[1] < 4)
        return false;

    return ((const struct vendor_ie_head *)ie)->oui != ESP_OUI;
}

static bool is_esp_manufacturer_oui(const uint8_t *ie)
{
    return ie[1] > 3 && LE_READ_4(ie + 2) == ESP_MANUFACTURER_OUI_TYPE;
}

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

void ieee80211_hostapd_beacon_txcb(struct esf_buf *eb)
{
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_AP];

    beacon_send_start_flag &= ~1;
    if (!TmpSTAAPCloseAP) {
        if (!g_ic.ic_mesh || !g_mesh_init_ps_type || !ieee80211_sta_is_connected() ||
            g_mesh_is_root || !pm_is_open()) {
            BcnIntvl = ic_get_next_tbtt();
            g_osi_funcs_p->_timer_disarm(&beacon_timer);
            g_osi_funcs_p->_timer_arm(&beacon_timer, BcnIntvl, false);
        }
    } else if (beacon_send_start_flag & 2) {
        beacon_send_start_flag &= ~2;
        if (net80211_funcs->_wifi_softap_start)
            ((void (*)(void))net80211_funcs->_wifi_softap_start)();
    }
    if (vap && vap->iv_aid_node[0] && g_beacon_dtim_send_mc)
        pwrsave_flushq(vap->iv_aid_node[0], 0);
}

static int ieee80211_hostap_send_beacon(void *arg)
{
    return ieee80211_timer_process(7, 9, arg);
}

static int ap_try_sa_query(void *arg)
{
    return ieee80211_timer_process(7, 23, arg);
}

static int ap_sa_query_timeout(void *arg)
{
    return ieee80211_timer_process(7, 24, arg);
}

static void free_mac_info(void *mac)
{
    if (!mac) {
        WIFI_LOGD(19, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "freed mac is NULL");
        return;
    }

    g_osi_funcs_p->_free(mac);
}

static void clear_mac_queue(int type)
{
    struct hostap_mac_queue *queue;
    struct hostap_mac_info *entry;

    WIFI_LOGD(22, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "clear deauth mac list");
    if (!mac_list_lock)
        return;

    if (type != 1)
        queue = &g_deauth_mac_list;
    else
        queue = &g_sa_query_mac_list;
    g_osi_funcs_p->_mutex_lock(mac_list_lock);
    while ((entry = queue->first)) {
        if (!(queue->first = queue->first->next))
            queue->last = &queue->first;
        free_mac_info(entry);
    }
    queue->count = 0;
    g_osi_funcs_p->_mutex_unlock(mac_list_lock);
}

uint8_t cipher_type_map_public_to_internal(wifi_cipher_type_t cipher)
{
    switch (cipher) {
    case WIFI_CIPHER_TYPE_NONE:
        return IEEE80211_CIPHER_NONE;
    case WIFI_CIPHER_TYPE_WEP40:
        return IEEE80211_CIPHER_WEP40;
    case WIFI_CIPHER_TYPE_WEP104:
        return IEEE80211_CIPHER_WEP104;
    case WIFI_CIPHER_TYPE_TKIP:
        return IEEE80211_CIPHER_TKIP;
    case WIFI_CIPHER_TYPE_CCMP:
        return IEEE80211_CIPHER_AES_CCM;
    case WIFI_CIPHER_TYPE_AES_CMAC128:
        return IEEE80211_CIPHER_AES_CMAC;
    case WIFI_CIPHER_TYPE_SMS4:
        return IEEE80211_CIPHER_SMS4;
    case WIFI_CIPHER_TYPE_GCMP:
        return IEEE80211_CIPHER_GCMP;
    case WIFI_CIPHER_TYPE_GCMP256:
        return IEEE80211_CIPHER_GCMP_256;
    case WIFI_CIPHER_TYPE_AES_GMAC128:
        return IEEE80211_CIPHER_AES_GMAC;
    case WIFI_CIPHER_TYPE_AES_GMAC256:
        return IEEE80211_CIPHER_AES_GMAC_256;
    default:
        return IEEE80211_CIPHER_INVALID;
    }
}

__attribute__((weak)) void ieee80211_free_beacon_eb(void)
{
    if (!g_beacon_eb_allocated)
        return;
    if (g_beacon_eb[0]) {
        if (!(g_beacon_eb[0]->txinfo->flags & BIT(23)))
            ic_ebuf_recycle_tx(g_beacon_eb[0]);
        else
            g_beacon_eb[0]->txinfo->flags &= ~BIT(23);
        g_beacon_eb[0] = NULL;
    }
    if (g_beacon_eb[1]) {
        if (g_beacon_eb[1]->txinfo->flags & BIT(23))
            g_beacon_eb[1]->txinfo->flags &= ~BIT(23);
        else
            ic_ebuf_recycle_tx(g_beacon_eb[1]);
        g_beacon_eb[1] = NULL;
    }
    g_beacon_eb_allocated = 0;
}

void ieee80211_hostap_send_beacon_process(void)
{
    struct wifi_nvs *nvs;
    struct ieee80211_node *ni;
    struct ieee80211_frame *wh;
    struct chm_chan *chan;
    uint8_t *frame;
    uint8_t *frm;
    struct ieee80211_beacon_body *body;
    uint8_t *tim;
    uint16_t *seq;
    uint8_t offset;
    uint8_t period;
    uint8_t dtim_count;
    uint8_t bitctl;
    bool updated = false;

    if (!ic_interface_enabled(WIFI_IF_AP)) {
        WIFI_LOGW(2, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(17), "softap interface disabled. stop beacon tx");
        return;
    }

    nvs = g_wifi_nvs;
    if (g_ic.ic_mesh) {
        if (!g_mesh_init_ps_type) {
            if (esp_mesh_quick_funcs.callback16() == 1)
                return;
        } else if (ieee80211_sta_is_connected()) {
            struct {
                uint8_t byte0;
                uint8_t byte1;
                uint8_t duty;
                uint16_t beacon_interval;
            } event = { .byte1 = 1 };

            event.duty = esp_mesh_get_running_active_duty_cycle();
            event.beacon_interval = g_wifi_nvs->beacon_interval;
            wifi_mesh_event_post(65, &event, sizeof(event));
        }
    }

    if (g_ic.byte540 == 1 || (g_ic.byte495 == 1 && g_ic.ic_csa_count) || wifi_get_bss_color()->countdown) {
        struct ieee80211_beacon_offsets offsets;
        struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_AP];

        if (!vap)
            return;
        ni = vap->iv_aid_node[0];
        g_beacon_idx = (g_beacon_idx + 1) & 1;
        g_ic.byte540 = 0;
        g_beacon_eb[g_beacon_idx] = ieee80211_beacon_alloc(ni, &offsets);
        if (!g_beacon_eb[g_beacon_idx]) {
            WIFI_LOGW(3, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6) | WIFI_LOG_SUBMODULE(17), "bcn a f\n");
            goto rearm;
        }
        tim = offsets.bo_tim;
        if (g_beacon_eb[g_beacon_idx]->bit13)
            frame = (uint8_t *)g_beacon_eb[g_beacon_idx]->desc->buf + 32;
        else
            frame = (uint8_t *)g_beacon_eb[g_beacon_idx]->desc->buf + 24;
        tim_offset = tim - frame - nvs->ap_ssid.len;
        updated = true;
    }

    if (!g_beacon_eb[g_beacon_idx]) {
        WIFI_LOGW(5, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6) | WIFI_LOG_SUBMODULE(17), "bcn a f\n");
        goto rearm;
    }
    if (g_beacon_eb[g_beacon_idx]->txinfo->flags & BIT(23)) {
        WIFI_LOGW(6, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6) | WIFI_LOG_SUBMODULE(17),
                  "The previous beacon was not Tx done");
        goto rearm;
    }

    if (wifi_get_bss_color()->countdown) {
        wifi_get_bss_color()->countdown--;
        if (!wifi_get_bss_color()->countdown) {
            wifi_get_bss_color()->enabled = true;
            if (!wifi_get_bss_color()->color || wifi_get_bss_color()->color == hal_he_get_bss_color(1))
                wifi_get_bss_color()->color = softap_choose_bss_color_without_conflict(hal_mac_color_get_bitmap());
            g_ic.byte540 = 1;
            hal_he_set_bss_color(1, true, wifi_get_bss_color()->color, false);
        }
    }

    ni = g_ic.ic_vap[WIFI_IF_AP]->iv_aid_node[0];
    frame = (uint8_t *)g_beacon_eb[g_beacon_idx]->desc->buf;
    if (g_beacon_eb[g_beacon_idx]->bit13)
        frame += 8;
    wh = (struct ieee80211_frame *)frame;
    frm = (uint8_t *)(wh + 1);
    body = (struct ieee80211_beacon_body *)frm;
    chan = chm_get_home_channel();
    g_beacon_eb[g_beacon_idx]->seqno = ni->ni_txseqs[IEEE80211_NONQOS_TID];
    offset = tim_offset;
    tim = frm + nvs->ap_ssid.len + offset;
    seq = &wh->i_seq;
    *seq = ni->ni_txseqs[IEEE80211_NONQOS_TID] << IEEE80211_SEQ_SEQ_SHIFT;
    if (!g_ic.ic_mesh || !updated)
        ni->ni_txseqs[IEEE80211_NONQOS_TID]++;
    if (g_ic.byte544 == 1)
        g_ic.ic_sta_connect_led = (~g_ic.ic_sta_connect_led) & 1;

    int64_t tsf = hal_get_tsf_time(1);

    period = g_wifi_nvs->ap_dtim_period;
    dtim_count = period - 1 - tsf / (g_wifi_nvs->beacon_interval / 100 * 102400) % period;
    tim[2] = dtim_count;
    bitctl = g_ic.ic_tim_bitctl;
    tim[4] = bitctl;
    memcpy(tim + 5, g_ic.ic_tim_bitmap, 3);
    if (!dtim_count) {
        g_beacon_dtim_send_mc = bitctl & 1;
    } else {
        tim[4] = bitctl & ~1;
        g_beacon_dtim_send_mc = 0;
    }

    if (chm_get_band_from_chan(chan->chan) == WIFI_BAND_2G) {
        uint8_t *ds = frm + nvs->ap_ssid.len + offset - 1;

        if (ds - 2 >= frm && ds[-2] == IEEE80211_ELEMID_DSPARMS && ds[-1] == 1)
            *ds = chan->chan;
    }

    uint32_t now = hal_now();

    g_beacon_eb[g_beacon_idx]->txinfo->timestamp = now;
    body->timestamp = now;
    if (!chm_is_at_home_channel())
        goto rearm;

    beacon_send_start_flag |= 1;
    g_beacon_eb[g_beacon_idx]->txinfo->flags |= BIT(23);
    wifi_gpio_debug(13, 2);
    if (ic_tx_pkt(g_beacon_eb[g_beacon_idx]) == 1) {
        g_beacon_eb[g_beacon_idx]->txinfo->flags &= ~BIT(23);
        WIFI_LOGW(7, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10), "(error)ic_tx_pkt beacon, failed");
        goto rearm;
    }
    if (g_ic.byte495 == 1 && g_ic.ic_csa_count && !--g_ic.ic_csa_count)
        g_ic.byte540 = 1;
    return;

rearm:
    g_osi_funcs_p->_timer_disarm(&beacon_timer);
    BcnIntvl = ic_get_next_tbtt();
    g_osi_funcs_p->_timer_arm(&beacon_timer, BcnIntvl, false);
}

void hostap_delete_ptk(void)
{
    int max_sta = g_wifi_nvs->ap_max_connection;

    if (max_sta > wifi_softap_max_support_num())
        max_sta = wifi_softap_max_support_num();

    for (int i = 0; i < max_sta; i++)
        ic_del_key(i + 8);
}

void ieee80211_hostap_attach(struct ieee80211com *ic)
{
    struct ieee80211vap *vap = ic->ic_vap[WIFI_IF_AP];
    struct wifi_nvs *nvs = g_wifi_nvs;
    struct ieee80211_node *ni = vap->iv_aid_node[0];
    uint8_t mac[6];
    struct ieee80211_beacon_offsets offsets;
    uint8_t *frame;

    hostap_delete_ptk();
    switch (g_wifi_nvs->ap_authmode) {
    case 2:
    case 3:
    case 4:
    case 6:
    case 7:
    case 9: {
        struct ieee80211vap *ap = g_ic.ic_vap[WIFI_IF_AP];

        if (ap) {
            ap->iv_flags |= 16;
            ap->byte168 = 3;
            ap->iv_aid_node[0]->ni_flags |= 1;
        }
        NET80211_ASSERT(8, g_ic.wpa_cb, "ieee80211_hostap.c", 468);
        NET80211_ASSERT(9, !ap->iv_hostap_private, "ieee80211_hostap.c", 469);
        if (!g_ic.wpa_cb->wpa_ap_init())
            ap->iv_hostap_private = (void *)&hostap_private_token;
        break;
    }
    }
    wifi_get_macaddr(1, mac);
    ieee80211_gpsq_init(&vap->iv_gpsq);
    ic->half436 = 0;
    vap->iv_state = IEEE80211_S_RUN;
    ic_register_tx_cb(ieee80211_hostapd_beacon_txcb, 4, false);
    ic_register_tx_cb(ieee80211_hostapd_ps_txcb, 12, false);
    if (!g_beacon_eb_allocated) {
        struct esf_buf *beacon;
        uint8_t *tim;

        g_beacon_idx = 0;
        g_beacon_eb[0] = ieee80211_beacon_alloc(ni, &offsets);
        g_beacon_idx = 1;
        g_beacon_eb[1] = ieee80211_beacon_alloc(ni, &offsets);
        g_beacon_eb_allocated = 1;
        beacon = g_beacon_eb[g_beacon_idx];
        tim = offsets.bo_tim;
        if (beacon->bit13)
            frame = (uint8_t *)beacon->desc->buf + 32;
        else
            frame = (uint8_t *)beacon->desc->buf + 24;
        tim_offset = tim - frame - nvs->ap_ssid.len;
    }
    if (!g_beacon_eb[0] || !g_beacon_eb[1])
        WIFI_LOGW(11, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6) | WIFI_LOG_SUBMODULE(17), "b a f\n");
    g_osi_funcs_p->_timer_disarm(&beacon_timer);
    g_osi_funcs_p->_timer_done(&beacon_timer);
    g_osi_funcs_p->_timer_setfn(&beacon_timer, (void (*)(void *))ieee80211_hostap_send_beacon, NULL);
    ic_reset_tbtt();
    BcnIntvl = ic_get_next_tbtt();
    g_osi_funcs_p->_timer_arm(&beacon_timer, BcnIntvl, false);
}

void hostap_deliver_data(struct ieee80211vap *vap, struct esf_buf *eb)
{
    uint8_t *buffer;
    uint8_t *frame;
    uint8_t *rx_ctrl;
    int rate;

    if (g_ic.ic_mesh && eb && eb->word28_bit16) {
        buffer = (uint8_t *)eb->desc->buf;
        frame = buffer;
        if (eb->bit13)
            frame += 8;
        rx_ctrl = eb->buf;
        rate = rx_ctrl[1] & 31;
        if ((rx_ctrl[39] & 15) == 2) {
            int mcs = *(int *)(rx_ctrl + 4);
            rate = (mcs & 127) + ((mcs < 0) ? 26 : 16);
        }
        if (mesh_rxcb)
            ((void (*)(int, uint8_t *, int, uint8_t *, uint16_t, int))mesh_rxcb)(
                1, buffer, eb->payload_len, frame + 6, eb->half28, rate);
    } else if (eb) {
        if (ap_rxcb) {
            buffer = (uint8_t *)eb->desc->buf;
            frame = buffer;
            if (eb->bit13)
                frame += 8;
            if ((frame[0] & 1) || memcmp(frame, g_ic.ap_macaddr, 6))
                ieee80211_output(1, buffer, eb->payload_len);
            ((void (*)(void *, int, struct esf_buf *))ap_rxcb)(eb->desc->buf, eb->payload_len, eb);
            return;
        }
    } else {
        return;
    }
    ic_ebuf_recycle_rx(eb);
}

int hostap_handle_timer(void *arg)
{
    return ieee80211_timer_process(7, 12, arg);
}

void hostap_handle_timer_process(struct ieee80211_node *ni)
{
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_AP];
    uint32_t now;
    uint32_t elapsed;
    uint32_t elapsed_ms;
    uint32_t timeout;
    int disassoc_result;
    int deauth_result;

    NET80211_ASSERT(12, ni, "ieee80211_hostap.c", 698);
    if (!cnx_node_is_existing(ni)) {
        WIFI_LOGW(13, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2) | WIFI_LOG_SUBMODULE(16),
                  "inactive timer, bss(%p) is removed", ni);
        return;
    }
    if (ni->byte766) {
        pwrsave_flushq(ni, 0);
        return;
    }
    now = hal_now();
    elapsed = now - ni->word336;
    elapsed_ms = elapsed / 1000;
    timeout = vap->iv_inactive_time;
    if (ni->ni_bss_max_idle_period && vap->byte568)
        timeout = (ni->ni_bss_max_idle_period << 10) / 1000;
    if (g_ic.ic_mesh)
        timeout = esp_mesh_quick_funcs.callback40() * 1000;
    else
        timeout *= 1000;
    if (elapsed_ms >= timeout) {
        WIFI_LOGW(14, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2) | WIFI_LOG_SUBMODULE(16),
                  "inactive timer: now=%x last_rx_time=%x diff=%x, aid[%d]%02x:%02x:%02x:%02x:%02x:%02x leave",
                  now, ni->word336, elapsed_ms, ni->ni_associd & 0x3fff,
                  ni->ni_macaddr[0], ni->ni_macaddr[1], ni->ni_macaddr[2],
                  ni->ni_macaddr[3], ni->ni_macaddr[4], ni->ni_macaddr[5]);
        pwrsave_flushq(ni, 1);
        disassoc_result = ieee80211_send_mgmt(ni, IEEE80211_FC0_SUBTYPE_DISASSOC, 4);
        deauth_result = ieee80211_send_mgmt(ni, IEEE80211_FC0_SUBTYPE_DEAUTH, 2);
        ni->half1260 = 4;
        if (disassoc_result && deauth_result)
            cnx_node_leave(ni);
        pwrsave_flushq(ni, 0);
    } else if (g_ic.ic_mesh) {
        pwrsave_flushq(ni, 5120000);
    } else if (!(ni->ni_flags & 1) && elapsed >= 15000000) {
        pwrsave_flushq(ni, 1);
        deauth_result = ieee80211_send_mgmt(ni, IEEE80211_FC0_SUBTYPE_DEAUTH, 2);
        ni->half1260 = 2;
        if (deauth_result)
            cnx_node_leave(ni);
        pwrsave_flushq(ni, 0);
    } else {
        pwrsave_flushq(ni, 1024000);
    }
}

void ieee80211_hostapd_ps_txcb(struct esf_buf *eb)
{
    struct ieee80211_node *ni;
    uint8_t *frame;

    if (!g_ic.ic_vap[WIFI_IF_AP] || !eb)
        return;

    frame = (uint8_t *)eb->desc->buf;
    if (eb->bit13)
        frame += 8;

    ni = cnx_node_search(((struct ieee80211_frame *)frame)->i_addr1);
    if (ni)
        ieee80211_pwrsave_txcb(ni, eb);
}

void ieee80211_hostapd_data_txcb(struct esf_buf *eb)
{
    struct ieee80211_node *ni;
    uint8_t *frame;

    if (!g_ic.ic_vap[WIFI_IF_AP] || !g_ic.ic_mesh || !eb)
        return;

    frame = (uint8_t *)eb->desc->buf;
    if (eb->bit13)
        frame += 8;

    ni = cnx_node_search(((struct ieee80211_frame *)frame)->i_addr1);
    if (!ni || (!ni->ni_associd && (ni->ni_flags & BIT(17))))
        return;

    if (eb->txinfo->byte19 == 1)
        ni->word336 = hal_now();
}

void wifi_ap_reg_rxcb(void *cb)
{
    ap_rxcb = cb;
}

__attribute__((weak)) bool hostap_query_mac_in_list(const uint8_t *mac, int type)
{
    struct hostap_mac_queue *queue;
    struct hostap_mac_info *entry;

    if (!mac) {
        WIFI_LOGE(15, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1), "arg is NULL");
        return false;
    }
    if (!mac_list_lock)
        return false;
    if (type == 0)
        queue = &g_deauth_mac_list;
    else if (type == 1)
        queue = &g_sa_query_mac_list;
    else
        return false;
    g_osi_funcs_p->_mutex_lock(mac_list_lock);
    for (entry = queue->first; entry; entry = entry->next) {
        if (!memcmp(entry->mac, mac, 6)) {
            g_osi_funcs_p->_mutex_unlock(mac_list_lock);
            return true;
        }
    }
    g_osi_funcs_p->_mutex_unlock(mac_list_lock);
    return false;
}

__attribute__((weak)) int hostap_add_in_mac_list(const uint8_t *mac, int type)
{
    struct hostap_mac_queue *queue;
    struct hostap_mac_info *entry;

    if (!mac) {
        WIFI_LOGE(16, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1), "addr is NULL");
        return 258;
    }
    if (type == 0 && g_deauth_mac_list.count > 31)
        return 257;
    if (hostap_query_mac_in_list(mac, type)) {
        WIFI_LOGE(17, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1), "Mac exists");
        return -1;
    }
    if (!mac_list_lock)
        return -1;
    entry = g_osi_funcs_p->_wifi_zalloc(sizeof(*entry));
    if (!entry) {
        WIFI_LOGE(18, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1), "malloc  fail");
        return 257;
    }
    memcpy(entry->mac, mac, 6);
    if (type == 0)
        queue = &g_deauth_mac_list;
    else if (type == 1)
        queue = &g_sa_query_mac_list;
    else
        return 258;
    g_osi_funcs_p->_mutex_lock(mac_list_lock);
    entry->next = NULL;
    *queue->last = entry;
    queue->last = &entry->next;
    queue->count++;
    g_osi_funcs_p->_mutex_unlock(mac_list_lock);
    return 0;
}

__attribute__((weak)) int hostap_del_mac_info_from_list(const uint8_t *mac, int type)
{
    struct hostap_mac_queue *queue;
    struct hostap_mac_info *entry;
    struct hostap_mac_info *head;
    uint8_t index = 0;
    uint8_t count;

    if (!mac) {
        WIFI_LOGE(20, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1), "arg is NULL");
        return 258;
    }
    if (!mac_list_lock)
        return -1;
    if (type == 0)
        queue = &g_deauth_mac_list;
    else if (type == 1)
        queue = &g_sa_query_mac_list;
    else
        return 258;
    g_osi_funcs_p->_mutex_lock(mac_list_lock);
    count = queue->count;
    head = queue->first;
    for (entry = head; entry; entry = entry->next, index++) {
        if (!memcmp(entry->mac, mac, 6)) {
            if (entry == head) {
                if (!(queue->first = head->next))
                    queue->last = &queue->first;
            } else {
                struct hostap_mac_info *previous = head;
                while (previous->next != entry)
                    previous = previous->next;
                if (!(previous->next = entry->next))
                    queue->last = &previous->next;
            }
            queue->count--;
            free_mac_info(entry);
            break;
        }
    }
    g_osi_funcs_p->_mutex_unlock(mac_list_lock);
    if (index == count) {
        WIFI_LOGE(21, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1), "addr is not exist");
        return 261;
    }
    return 0;
}

int ap_rx_cb(struct esf_buf *eb, int rssi, int noise)
{
    return ((int (*)(struct ieee80211vap *, struct esf_buf *, int, int, struct ieee80211_node *))
            net80211_funcs->_hostap_input)(g_ic.ic_vap[WIFI_IF_AP], eb, rssi, noise, NULL);
}

void hostap_auth_open(struct ieee80211_node *ni, const uint8_t *frame, int algorithm,
                      int arg, int sequence, int status)
{
    struct ieee80211vap *vap;
    struct ieee80211_node *station;
    const uint8_t *mac;
    bool flag;
    struct {
        uint8_t mac[6];
        uint8_t aid;
        uint8_t pad;
        uint16_t reason;
    } event;

    NET80211_ASSERT(28, ni && ni->ni_vap, "ieee80211_hostap.c", 1670);
    vap = ni->ni_vap;
    flag = ni->byte762;
    if (vap->byte168 == 2) {
        if (vap->iv_challenge) {
            g_osi_funcs_p->_free(vap->iv_challenge);
            vap->iv_challenge = NULL;
        }
        return;
    }
    if (sequence != 1)
        return;
    mac = frame + 10;
    station = cnx_node_search((uint8_t *)mac);
    if (!station) {
        station = cnx_node_alloc(mac);
        if (!station) {
            WIFI_LOGI(29, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "max connection, deauth!");
            ieee80211_send_deauth_no_bss(vap->iv_aid_node[0], mac, 5);
            return;
        }
    } else {
        if (station->ni_flags & 1) {
            memcpy(event.mac, station->ni_macaddr, 6);
            event.aid = station->ni_associd;
            event.reason = 2;
            wifi_event_post(15, &event, sizeof(event));
        }
        station->ni_flags &= 0xfdffffff;
    }
    station->byte762 = flag;
    ieee80211_send_mgmt(station, IEEE80211_FC0_SUBTYPE_AUTH, 2);
    station->byte310 = 1;
    station->word336 = hal_now();
    memcpy(station->ni_macaddr, mac, 6);
    pwrsave_flushq(station, 1);
    ieee80211_psq_init(&station->ni_psq, NULL);
    g_osi_funcs_p->_timer_disarm(station->timer316);
    g_osi_funcs_p->_timer_done(station->timer316);
    g_osi_funcs_p->_timer_setfn(station->timer316, (void (*)(void *))hostap_handle_timer, station);
    g_osi_funcs_p->_timer_arm(station->timer316, 2000, true);
    station->ni_flags |= 0x20020;
}

void hostap_recv_ctl(struct ieee80211_node *ni, struct esf_buf *eb, int subtype)
{
    struct ieee80211vap *vap;
    uint8_t *frame;
    uint16_t aid;
    uint16_t poll_aid;
    struct esf_buf *pkt;
    int length;

    switch (subtype) {
    case 0xa0:
        vap = g_ic.ic_vap[WIFI_IF_AP];
        NET80211_ASSERT(54, ni, "ieee80211_hostap.c", 3477);
        frame = (uint8_t *)eb->desc->buf;
        if (eb->bit13)
            frame += 8;
        aid = ni->ni_associd << 2;
        aid >>= 2;
        if (!aid) {
            struct ieee80211_node *bss = vap->iv_aid_node[0];

            if (ni == bss)
                ieee80211_send_deauth_no_bss(bss, frame + 10, 7);
            else if (ieee80211_send_mgmt(ni, IEEE80211_FC0_SUBTYPE_DISASSOC, 7))
                cnx_node_leave(ni);
            return;
        }
        poll_aid = *(uint16_t *)(frame + 2) << 2;
        poll_aid >>= 2;
        if (aid != poll_aid)
            return;
        pkt = ni->ni_psq.psq_head[0].head;
        if (!pkt) {
            if (!ni->ni_psq.psq_sent) {
                ieee80211_send_nulldata(ni);
                ieee80211_set_tim(ni, 0);
            }
            return;
        }
        length = --ni->ni_psq.psq_len;
        vap->iv_gpsq.len--;
        if (!length) {
            ni->ni_psq.psq_head[0].tail = NULL;
            ni->ni_psq.psq_head[0].head = NULL;
        } else {
            ni->ni_psq.psq_head[0].head = pkt->next;
        }
        ni->ni_psq.psq_head[0].len--;
        frame = (uint8_t *)pkt->desc->buf;
        if (pkt->bit13)
            frame += 8;
        if (length)
            frame[1] |= IEEE80211_FC1_MORE_DATA;
        if (chm_is_at_home_channel()) {
            ic_tx_pkt(pkt);
        } else {
            eb->next = NULL;
            *g_ic.ic_pending_ebq.stqh_last = eb;
            g_ic.ic_pending_ebq.stqh_last = &eb->next;
        }
        ni->ni_psq.psq_sent++;
        vap->iv_gpsq.sent++;
        return;
    case 0x80:
        ieee80211_recv_bar(ni, eb);
        return;
    default:
        return;
    }
}

int wifi_softap_start(void)
{
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_AP];
    struct ieee80211vap *sta;
    int flags;
    int sta_idle;
    uint8_t band;
    uint8_t chan;
    int ret;

    if (!vap)
        return ESP_ERR_WIFI_CONN;
    if (vap->byte321 & 1)
        return 0;
    sta = g_ic.ic_vap[WIFI_IF_STA];
    flags = g_ic.byte476;
    if (beacon_send_start_flag & 1) {
        beacon_send_start_flag |= 2;
        return 0;
    }

    if (g_wifi_nvs->ap_ssid.len == 0 || g_wifi_nvs->ap_ssid.len == -1)
        wifi_set_default_ssid();
    ic_set_beacon_int(g_wifi_nvs->beacon_interval / 100 * 102400);
    ic_set_vif(1, 0, g_ic.ap_macaddr, 1, (flags >> 5) & 1, g_ic.espnow_init_flag);
    if (g_wifi_nvs->ap_pmf_capable || g_wifi_nvs->ap_pmf_required)
        vap->iv_aid_node[0]->byte764 = true;
    else
        vap->iv_aid_node[0]->byte764 = false;

    sta_idle = 1;
    if (sta)
        sta_idle = sta->iv_state < 2;
    band = chm_get_current_band();
    if (sta_idle == 1) {
        chan = band == WIFI_BAND_2G ? g_wifi_nvs->ap_channel : g_wifi_nvs->ap_channel_5g;
        vap->iv_channel.chan = chan;
        if ((band == WIFI_BAND_2G ? g_ic.ap_phymode : g_ic.ap_phymode_5g) == IEEE80211_PHYMODE_11BGN &&
            (band == WIFI_BAND_2G ? g_ic.ap_bandwidth : g_ic.ap_bandwidth_5g) == WIFI_BW40) {
            if (g_ic.ic_mesh) {
                uint8_t second = band == WIFI_BAND_2G ? g_wifi_nvs->ap_second_chan : g_wifi_nvs->ap_second_chan_5g;

                vap->iv_channel.second = second;
                if (!(second == WIFI_SECOND_CHAN_ABOVE && chan >= 1 && chan <= 9) &&
                    !(second == WIFI_SECOND_CHAN_BELOW && chan >= 5 && chan <= 13))
                    chm_set_snd_chan(&vap->iv_channel);
                wifi_nvs_get()->ap_channel = vap->iv_channel.chan;
                ret = wifi_nvs_set(26, vap->iv_channel.chan, g_ic.ic_storage == WIFI_STORAGE_FLASH);
                if (ret)
                    return ret;
                ieee80211_adjust_2nd_chan();
                g_ic.byte540 = 1;
                ret = wifi_nvs_commit();
                if (ret)
                    return ret;
                WIFI_LOGW(55, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0) | WIFI_LOG_SUBMODULE(14),
                          "<MESH AP>adjust channel:%d, secondary channel offset:%d(%s)", vap->iv_channel.chan,
                          vap->iv_channel.second,
                          (band == WIFI_BAND_2G ? g_wifi_nvs->ap_second_chan : g_wifi_nvs->ap_second_chan_5g) ==
                                  WIFI_SECOND_CHAN_ABOVE ? "40U" : "40D");
            } else {
                if ((band == WIFI_BAND_2G ? g_wifi_nvs->ap_second_chan : g_wifi_nvs->ap_second_chan_5g) ==
                    WIFI_SECOND_CHAN_ABOVE)
                    vap->iv_channel.second = WIFI_SECOND_CHAN_ABOVE;
                else
                    vap->iv_channel.second = WIFI_SECOND_CHAN_BELOW;
            }
        } else {
            vap->iv_channel.second = WIFI_SECOND_CHAN_NONE;
        }

        if (vap->iv_channel.chan == 14) {
            vap->iv_phymode = IEEE80211_PHYMODE_11B;
            vap->iv_channel.second = WIFI_SECOND_CHAN_NONE;
            ieee80211_phy_init(vap, WIFI_BAND_2G, IEEE80211_PHYMODE_11B);
            ieee80211_ht_deattach(vap);
            ieee80211_set_phy_bw(1, WIFI_BW20, WIFI_BAND_2G);
        }
        if (vap->iv_channel.second && !ieee80211_is_40mhz_valid_bw(vap->iv_channel.chan)) {
            vap->iv_channel.second = WIFI_SECOND_CHAN_NONE;
            WIFI_LOGW(56, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0) | WIFI_LOG_SUBMODULE(14),
                      "softAP updated bw to 20Mhz");
        }
        chm_set_home_channel(&vap->iv_channel);
        chm_set_current_channel(&vap->iv_channel);
    } else {
        chan = sta->iv_channel.chan;
        vap->iv_channel.second = WIFI_SECOND_CHAN_NONE;
        vap->iv_channel.chan = chan;
        if ((band == WIFI_BAND_2G ? g_ic.ap_phymode : g_ic.ap_phymode_5g) == IEEE80211_PHYMODE_11BGN &&
            (band == WIFI_BAND_2G ? g_ic.ap_bandwidth : g_ic.ap_bandwidth_5g) == WIFI_BW40) {
            if (sta->iv_channel.second) {
                vap->iv_channel.second = sta->iv_channel.second;
            } else if (g_ic.ic_mesh) {
                uint8_t second = band == WIFI_BAND_2G ? g_wifi_nvs->ap_second_chan : g_wifi_nvs->ap_second_chan_5g;

                vap->iv_channel.second = second;
                if (!(second == WIFI_SECOND_CHAN_ABOVE && chan >= 1 && chan <= 9) &&
                    !(second == WIFI_SECOND_CHAN_BELOW && chan >= 5 && chan <= 13))
                    chm_set_snd_chan(&vap->iv_channel);
                ieee80211_update_channel(&vap->iv_channel);
                wifi_nvs_get()->ap_channel = vap->iv_channel.chan;
                ret = wifi_nvs_set(26, vap->iv_channel.chan, g_ic.ic_storage == WIFI_STORAGE_FLASH);
                if (ret)
                    return ret;
                ieee80211_adjust_2nd_chan();
                g_ic.byte540 = 1;
                ret = wifi_nvs_commit();
                if (ret)
                    return ret;
                WIFI_LOGW(57, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0) | WIFI_LOG_SUBMODULE(14),
                          "<MESH STA>adjust channel:%d, secondary channel offset:%d(%s)", vap->iv_channel.chan,
                          vap->iv_channel.second,
                          (band == WIFI_BAND_2G ? g_wifi_nvs->ap_second_chan : g_wifi_nvs->ap_second_chan_5g) ==
                                  WIFI_SECOND_CHAN_ABOVE ? "40U" : "40D");
            } else {
                chm_set_snd_chan(&vap->iv_channel);
            }
        }
    }

    uint8_t color = softap_choose_bss_color_without_conflict(hal_mac_color_get_bitmap());

    if (color) {
        wifi_init_bss_color(true, color);
        hal_he_set_bss_color(1, true, color, false);
    }
    if (sta)
        ieee80211_update_bandwidth(sta);
    if (g_wifi_menuconfig.feature_caps & CONFIG_FEATURE_BSS_MAX_IDLE_BIT) {
        struct wifi_nvs *nvs = g_wifi_nvs;

        vap->byte568 = nvs->ap_bss_max_idle != 0;
        vap->iv_bss_max_idle_period = nvs->ap_bss_max_idle;
        vap->iv_bss_max_idle_protected = nvs->ap_protected_keep_alive && nvs->ap_bss_max_idle && nvs->ap_authmode;
    }

    ieee80211_hostap_attach(&g_ic);
    TmpSTAAPCloseAP = 0;
    vap->byte321 |= 1;
    memset(&g_deauth_mac_list, 0, sizeof(g_deauth_mac_list));
    g_deauth_mac_list.last = &g_deauth_mac_list.first;
    memset(&g_sa_query_mac_list, 0, sizeof(g_sa_query_mac_list));
    g_sa_query_mac_list.last = &g_sa_query_mac_list.first;
    wifi_event_post(WIFI_EVENT_AP_START, NULL, 0);

    return 0;
}

static void softap_stop_free(void)
{
    struct ieee80211vap *ap = g_ic.ic_vap[WIFI_IF_AP];

    ap->iv_flags &= ~16;
    uint8_t *state = &ap->byte168;
    *state = 0;
    ap->iv_aid_node[0]->ni_flags = 0;
    if (ap->iv_hostap_private) {
        NET80211_ASSERT(10, g_ic.wpa_cb, "ieee80211_hostap.c", 489);
        g_ic.wpa_cb->wpa_ap_deinit(ap->iv_hostap_private);
        ap->iv_hostap_private = NULL;
    }
}

int wifi_softap_stop(void)
{
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_AP];
    int flags = g_ic.byte476;
    uint8_t aid;

    if (!vap || !(aid = vap->byte321 & 1))
        return 0;
    ftm_responder_cleanup();
    for (; aid <= g_wifi_nvs->ap_max_connection; aid++) {
        struct ieee80211_node *ni;

        if (aid <= IEEE80211_AID_NODE_MAX)
            ni = vap->iv_aid_node[aid];
        else
            ni = vap->iv_aid_node_ext[aid - 11];
        if (ni) {
            pwrsave_flushq(ni, 1);
            ieee80211_send_mgmt(ni, IEEE80211_FC0_SUBTYPE_DISASSOC, 2);
            ieee80211_send_mgmt(ni, IEEE80211_FC0_SUBTYPE_DEAUTH, 2);
            ni->half1260 = 2;
            pwrsave_flushq(ni, 0);
            cnx_node_leave(ni);
        }
    }
    ieee80211_empty_txq(1);
    clear_mac_queue(0);
    clear_mac_queue(1);
    TmpSTAAPCloseAP = 1;
    g_osi_funcs_p->_timer_disarm(&beacon_timer);
    g_osi_funcs_p->_timer_done(&beacon_timer);
    hal_disable_softap_tsf();
    ic_disable_crypto(1, g_ic.espnow_init_flag);
    ic_del_key_all(1, g_ic.ic_mt_key_mask[1]);
    clear_ic_key(2);
    clear_ic_key(3);
    ic_set_vif(1, 1, NULL, 1, (flags >> 5) & 1, g_ic.espnow_init_flag);
    softap_stop_free();
    vap->byte321 &= ~1;
    wifi_event_post(13, NULL, 0);
    hal_mac_color_clr_bitmap();
    return 0;
}

WIFI_IRAM_SECTION(58) int wifi_softap_cur_max_ap_bss_num(void)
{
    return g_wifi_nvs->ap_max_connection + 1;
}

__attribute__((weak)) void create_new_bss_for_sa_query_failed_sta(const uint8_t *mac)
{
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_AP];
    struct ieee80211_node *ni = cnx_node_alloc(mac);

    if (!ni) {
        WIFI_LOGE(59, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "max connection, deauth!");
        ieee80211_send_deauth_no_bss(vap->iv_aid_node[0], mac, 5);
        return;
    }
    ni->byte310 = 1;
    ni->byte762 = false;
    ni->word336 = hal_now();
    memcpy(ni->ni_macaddr, mac, 6);
    ieee80211_psq_init(&ni->ni_psq, NULL);
    g_osi_funcs_p->_timer_disarm(ni->timer316);
    g_osi_funcs_p->_timer_done(ni->timer316);
    g_osi_funcs_p->_timer_setfn(ni->timer316, (void (*)(void *))hostap_handle_timer, ni);
    g_osi_funcs_p->_timer_arm(ni->timer316, 2000, true);
    ni->ni_flags |= 0x20020;
}

void ap_sa_query_timeout_process(struct ieee80211_node *ni)
{
    int result;
    uint8_t mac[6];

    if (!cnx_node_is_existing(ni)) {
        WIFI_LOGW(60, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2) | WIFI_LOG_SUBMODULE(16),
                  "BSS already removed, simply leave...");
        return;
    }
    g_osi_funcs_p->_timer_disarm(ni->timer776);
    g_osi_funcs_p->_timer_done(ni->timer776);
    WIFI_LOGI(61, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6),
              "STA not responded to %d SA Query attempts, Reset connection sending disassoc",
              ni->ni_sa_query_count);
    ni->ni_sa_query_count = 0;
    ni->ni_sa_query_pending = false;
    result = ieee80211_send_mgmt(ni, IEEE80211_FC0_SUBTYPE_DISASSOC, 2);
    ni->half1260 = 209;
    pwrsave_flushq(ni, 0);
    if (result) {
        memcpy(mac, ni->ni_macaddr, 6);
        cnx_node_leave(ni);
        if (hostap_query_mac_in_list(mac, 1)) {
            create_new_bss_for_sa_query_failed_sta(mac);
            hostap_del_mac_info_from_list(mac, 1);
        }
    }
}

void ap_try_sa_query_process(struct ieee80211_node *ni)
{
    if (!cnx_node_is_existing(ni)) {
        WIFI_LOGW(62, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2) | WIFI_LOG_SUBMODULE(16),
                  "BSS already removed, simply leave...");
        return;
    }
    if (!ni->ni_sa_query_count) {
        WIFI_LOGI(63, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6),
                  "starting SA query procedure with STA(%02x:%02x:%02x:%02x:%02x:%02x)",
                  ni->ni_macaddr[0], ni->ni_macaddr[1], ni->ni_macaddr[2],
                  ni->ni_macaddr[3], ni->ni_macaddr[4], ni->ni_macaddr[5]);
        ni->ni_sa_query_pending = true;
        g_osi_funcs_p->_timer_disarm(ni->timer796);
        g_osi_funcs_p->_timer_done(ni->timer796);
        g_osi_funcs_p->_timer_setfn(ni->timer796, (void (*)(void *))ap_sa_query_timeout, ni);
        g_osi_funcs_p->_timer_arm(ni->timer796, 1024, false);
        g_osi_funcs_p->_timer_disarm(ni->timer776);
        g_osi_funcs_p->_timer_done(ni->timer776);
        g_osi_funcs_p->_timer_setfn(ni->timer776, (void (*)(void *))ap_try_sa_query, ni);
        g_osi_funcs_p->_timer_arm(ni->timer776, 200, true);
    }
    if (!ni->ni_sa_query_count) {
        g_osi_funcs_p->_get_random((uint8_t *)&ni->ni_sa_query_trans_id, 2);
        ni->ni_sa_query_trans_id %= 65525;
    } else if (ni->ni_sa_query_count == 10) {
        g_osi_funcs_p->_timer_disarm(ni->timer796);
        g_osi_funcs_p->_timer_done(ni->timer796);
        ap_sa_query_timeout_process(ni);
        return;
    } else {
        ni->ni_sa_query_trans_id++;
    }
    ieee80211_send_action(ni, 8, 0, &ni->ni_sa_query_trans_id);
    ni->ni_sa_query_count++;
}

static __inline int iswpaoui(const uint8_t *frm)
{
    return frm[1] > 3 && LE_READ_4(frm + 2) == WPA_SEL(1);
}

static __inline int iswmeinfo(const uint8_t *frm)
{
    return frm[1] > 5 && LE_READ_4(frm + 2) == WPA_SEL(2) && frm[6] == 0;
}

static __inline int iswpsoui(const uint8_t *frm)
{
    return frm[1] > 3 && LE_READ_4(frm + 2) == WPA_SEL(4);
}

static __inline int isoweoui(const uint8_t *frm)
{
    return frm[1] > 3 && LE_READ_4(frm + 2) == 0x2c9a6f50;
}

static int is11bclient(const uint8_t *rates, const uint8_t *xrates)
{
    static const uint32_t brates = (1 << 2 * 1) | (1 << 2 * 2) | (1 << 11) | (1 << 2 * 11);
    int i;

    if (xrates != NULL || rates == NULL)
        return 0;
    for (i = 0; i < rates[1]; i++) {
        int r = rates[2 + i] & IEEE80211_RATE_VAL;

        if (r > 2 * 11 || ((1 << r) & brates) == 0)
            return 0;
    }

    return 1;
}

static void hostap_auth_sae(struct ieee80211_node *ni, uint8_t *frame, uint8_t *efrm, int sequence, int status)
{
    struct ieee80211vap *vap;
    struct ieee80211_node *station;
    const uint8_t *mac;
    uint8_t *body;
    size_t len;
    int ret;
    struct {
        uint8_t mac[6];
        uint8_t aid;
        uint8_t pad;
        uint16_t reason;
    } event;

    NET80211_ASSERT(30, ni && ni->ni_vap, "ieee80211_hostap.c", 1760);
    vap = ni->ni_vap;
    if (vap->byte168 == 1 || vap->byte168 == 2) {
        if (vap->iv_challenge) {
            g_osi_funcs_p->_free(vap->iv_challenge);
            vap->iv_challenge = NULL;
        }
        return;
    }

    if (g_wifi_nvs->ap_authmode != WIFI_AUTH_WPA3_PSK && g_wifi_nvs->ap_authmode != WIFI_AUTH_WPA2_WPA3_PSK &&
        !g_wifi_nvs->ap_wpa3_com) {
        WIFI_LOGD(31, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "Wrong authmode and wpa3 compatible mode disabled");
        return;
    }

    mac = frame + 10;
    station = cnx_node_search(mac);
    if (!station) {
        if (sequence == 2)
            return;
        station = cnx_node_alloc(mac);
        if (!station) {
            WIFI_LOGI(32, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "max connection, deauth!");
            ieee80211_send_deauth_no_bss(vap->iv_aid_node[0], mac, 5);
            return;
        }
        g_osi_funcs_p->_timer_disarm(station->timer316);
        g_osi_funcs_p->_timer_done(station->timer316);
        g_osi_funcs_p->_timer_setfn(station->timer316, (void (*)(void *))hostap_handle_timer, station);
        g_osi_funcs_p->_timer_arm(station->timer316, 2000, true);
    } else if (sequence == 1) {
        if (station->ni_flags & 1) {
            WIFI_LOGI(33, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                      "WPA3 SAE %02x:%02x:%02x:%02x:%02x:%02x start reauthentication", station->ni_macaddr[0],
                      station->ni_macaddr[1], station->ni_macaddr[2], station->ni_macaddr[3], station->ni_macaddr[4],
                      station->ni_macaddr[5]);
            memcpy(event.mac, station->ni_macaddr, 6);
            event.aid = station->ni_associd;
            event.reason = 2;
            wifi_event_post(15, &event, sizeof(event));
            station->byte764 = false;
        } else {
            station->ni_flags &= 0xfdffffff;
        }
    }

    station->ni_sae_sequence = sequence;
    body = frame + 30;
    len = efrm - body;
    station->word336 = hal_now();
    switch (sequence) {
    case 1:
        if (g_ic.wpa_cb->wpa3_hostap_handle_auth) {
            ret = g_ic.wpa_cb->wpa3_hostap_handle_auth(body, len, 1, status, station->ni_macaddr);
        } else {
            WIFI_LOGE(34, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "null wpa3_hostap_handle_auth");
            return;
        }
        break;
    case 2:
        if (g_ic.wpa_cb->wpa3_hostap_handle_auth) {
            ret = g_ic.wpa_cb->wpa3_hostap_handle_auth(body, len, 2, status, station->ni_macaddr);
        } else {
            WIFI_LOGE(35, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "null wpa3_hostap_handle_auth");
            return;
        }
        break;
    default:
        return;
    }

    if (ret) {
        WIFI_LOGI(36, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "Removing the station %02x:%02x:%02x:%02x:%02x:%02x",
                  station->ni_macaddr[0], station->ni_macaddr[1], station->ni_macaddr[2], station->ni_macaddr[3],
                  station->ni_macaddr[4], station->ni_macaddr[5]);
        cnx_node_leave(station);
    }
}

void hostap_recv_mgmt(struct ieee80211_node *ni, struct esf_buf *eb, int subtype, int rssi, int nf)
{
    struct ieee80211vap *vap;
    struct ieee80211_frame *wh;
    uint8_t mac[IEEE80211_ADDR_LEN];
    uint8_t *frm;
    uint8_t *efrm;
    uint32_t event_mask;
    wifi_event_ap_probe_req_rx_t event;
    int isprobe = 0;

    NET80211_ASSERT(37, ni && ni->ni_vap, "ieee80211_hostap.c", 2598);
    vap = ni->ni_vap;
    wifi_get_macaddr(vap != g_ic.ic_vap[WIFI_IF_STA], mac);
    ni->ni_last_rx_time = eb->rxinfo->timestamp;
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

        if (!(g_ic.ic_flags & BIT(7)) && subtype == IEEE80211_FC0_SUBTYPE_PROBE_RESP)
            return;
        ieee80211_parse_beacon(ni, eb, &scan, isprobe, rssi);
        return;
    }
    case IEEE80211_FC0_SUBTYPE_PROBE_REQ: {
        uint8_t *ssid = NULL;
        uint8_t *rates = NULL;
        uint8_t *xrates = NULL;
        uint8_t *mesh = NULL;
        uint8_t chan = 0;
        int vnd_ret = 0;

        g_hmac_cnt.ap_rx.bcn_probe++;
        if (vap->iv_state != IEEE80211_S_RUN)
            return;

        while (efrm - frm > 1) {
            if (efrm - frm < frm[1] + 2)
                return;
            switch (*frm) {
            case IEEE80211_ELEMID_SSID:
                ssid = frm;
                break;
            case IEEE80211_ELEMID_RATES:
                rates = frm;
                break;
            case IEEE80211_ELEMID_DSPARMS:
                chan = frm[2];
                break;
            case IEEE80211_ELEMID_XRATES:
                xrates = frm;
                break;
            case IEEE80211_ELEMID_VENDOR:
                if (g_ic.ic_mesh && esp_mesh_quick_funcs.callback76(frm)) {
                    if (!esp_mesh_quick_funcs.callback8(frm, wh->i_addr2))
                        mesh = frm;
                } else if (is_esp_manufacturer_oui(frm)) {
                    if (g_ic.ic_user_ie_manufacturer_recv_cb)
                        ((void (*)(int, const uint8_t *, const uint8_t *, const uint8_t *, uint8_t, int))
                         g_ic.ic_user_ie_manufacturer_recv_cb)(WIFI_VND_IE_TYPE_PROBE_REQ, wh->i_addr2, frm + 7,
                                                               frm + 10, frm[1] - 8, rssi);
                } else if (is_non_esp_oui(frm)) {
                    if (g_ic.vnd_ie_cb)
                        ((void (*)(void *, int, const uint8_t *, const uint8_t *, int))g_ic.vnd_ie_cb)(
                            g_ic.vnd_ie_cb_ctx, WIFI_VND_IE_TYPE_PROBE_REQ, wh->i_addr2, frm, rssi);
                    if (g_ic.vnd_ie_cb_with_ret)
                        vnd_ret = ((int (*)(void *, int, const uint8_t *, const uint8_t *, int))
                                   g_ic.vnd_ie_cb_with_ret)(g_ic.vnd_ie_cb_with_ret_ctx, WIFI_VND_IE_TYPE_PROBE_REQ,
                                                            wh->i_addr2, frm, rssi);
                }
                break;
            }
            frm += frm[1] + 2;
        }

        if (g_ic.vnd_ie_cb_with_ret && vnd_ret)
            return;
        if (!rates || rates[1] > IEEE80211_RATE_MAXSIZE)
            return;
        if (xrates && xrates[1] > IEEE80211_RATE_MAXSIZE - rates[1])
            return;
        if (!ssid || ssid[1] > IEEE80211_NWID_LEN)
            return;
        if (chan && vap->iv_channel.chan != chan)
            return;
        if ((!g_ic.ic_mesh || !mesh) && g_wifi_nvs->ap_hidden == 1 && ssid[1] == 0)
            return;
        if (ssid[1] && (ssid[1] != g_wifi_nvs->ap_ssid.len || memcmp(ssid + 2, g_wifi_nvs->ap_ssid.ssid, ssid[1])))
            return;
        if ((g_ic.ic_flags & BIT(27)) && ssid[1] == 0)
            return;

        event_mask = 0;
        esp_wifi_get_event_mask(&event_mask);
        if (!(event_mask & WIFI_EVENT_MASK_AP_PROBEREQRECVED)) {
            event.rssi = rssi;
            memcpy(event.mac, wh->i_addr2, 6);
            WIFI_LOGD(38, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "ap send AP_PROBEREQRECVED event");
            wifi_event_post(WIFI_EVENT_AP_PROBEREQRECVED, &event, sizeof(event));
        }

        if (g_ic.ic_mesh && mesh) {
            if (esp_mesh_quick_funcs.callback36(mesh, wh->i_addr2))
                return;
            if (IEEE80211_ADDR_EQ(wh->i_addr3, ieee80211_ethbroadcast))
                return;
        }

        ieee80211_send_proberesp(vap->iv_aid_node[0], wh->i_addr2, is11bclient(rates, xrates));
        return;
    }
    case IEEE80211_FC0_SUBTYPE_AUTH: {
        struct ieee80211_auth_frame *auth = (struct ieee80211_auth_frame *)wh;
        uint16_t algo;
        uint16_t seq;
        uint16_t status;
        uint8_t *ies;
        bool is_mesh;

        g_hmac_cnt.ap_rx.auth++;
        if (vap->iv_state != IEEE80211_S_RUN)
            return;
        if (!IEEE80211_ADDR_EQ(wh->i_addr3, mac))
            return;
        if (efrm - frm < 6)
            return;

        algo = auth->algorithm;
        seq = auth->sequence;
        status = auth->status;
        if (g_ic.ic_flags & BIT(26))
            return;

        if (algo == IEEE80211_AUTH_ALG_OPEN) {
            ies = auth->ies;
            is_mesh = false;
            if (efrm - frm > 7 && ies[0] == IEEE80211_ELEMID_VENDOR && is_esp_mesh_assoc(ies))
                is_mesh = true;
            vap->iv_aid_node[0]->byte762 = is_mesh;
            if (g_ic.ic_mesh) {
                if (!is_mesh) {
                    if (vap->iv_aid_node[0]->ni_non_mesh_connections) {
                        hostap_auth_open(vap->iv_aid_node[0], (uint8_t *)wh, rssi, nf, seq, status);
                        return;
                    }
                    ieee80211_send_deauth_no_bss(vap->iv_aid_node[0], wh->i_addr2, 5);
                    return;
                }
                {
                    uint8_t addr[IEEE80211_ADDR_LEN];
                    int reason;

                    memcpy(addr, wh->i_addr2, 6);
                    addr[5]++;
                    if (esp_mesh_quick_funcs.callback8(ies, addr))
                        reason = 107;
                    else
                        reason = esp_mesh_quick_funcs.callback32(ies, wh->i_addr2);
                    if (reason) {
                        ieee80211_send_deauth_no_bss(vap->iv_aid_node[0], wh->i_addr2, reason);
                        return;
                    }
                }
            } else if (is_mesh) {
                ieee80211_send_deauth_no_bss(vap->iv_aid_node[0], wh->i_addr2, 105);
                return;
            }
            hostap_auth_open(vap->iv_aid_node[0], (uint8_t *)wh, rssi, nf, seq, status);
            vap->iv_aid_node[0]->byte762 = false;
        } else if (algo == IEEE80211_AUTH_ALG_SAE) {
            if (wh->i_fc[1] & IEEE80211_FC1_RETRY) {
                struct ieee80211_node *station = cnx_node_search(wh->i_addr2);

                if (station && station->ni_sae_sequence == seq) {
                    WIFI_LOGD(39, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "Drop duplicate SAE auth: seq=%d bss%p",
                              seq, station);
                    return;
                }
            }
            hostap_auth_sae(vap->iv_aid_node[0], (uint8_t *)wh, efrm, seq, status);
        }
        return;
    }
    case IEEE80211_FC0_SUBTYPE_ASSOC_REQ:
    case IEEE80211_FC0_SUBTYPE_REASSOC_REQ: {
        const uint8_t *ssid;
        uint8_t *rates = NULL;
        uint8_t *xrates = NULL;
        uint8_t *rsn = NULL;
        uint8_t *wme = NULL;
        uint8_t *htcap = NULL;
        uint8_t *hecap = NULL;
        uint8_t *heopr = NULL;
        uint8_t *mu_edca = NULL;
        uint8_t *mesh = NULL;
        uint8_t *mesh_group = NULL;
        int vnd_ret = 0;
        uint8_t *ies;
        int resp;
        int reassoc;
        int reason;
        bool ht;
        bool he;
        uint8_t rate;

        g_hmac_cnt.ap_rx.assoc++;
        WIFI_LOGD(40, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "ap recv assoc/reassoc request");
        if (vap->iv_state != IEEE80211_S_RUN)
            return;
        vnd_ret = memcmp(wh->i_addr3, mac, 6);
        if (vnd_ret)
            return;

        if (subtype == IEEE80211_FC0_SUBTYPE_REASSOC_REQ) {
            reassoc = 1;
            resp = IEEE80211_FC0_SUBTYPE_REASSOC_RESP;
        } else {
            reassoc = 0;
            resp = IEEE80211_FC0_SUBTYPE_ASSOC_RESP;
        }
        if (efrm - frm < (reassoc ? 10 : 4))
            return;
        ies = frm + (reassoc ? 10 : 4);
        ssid = ieee80211_find_ie(IEEE80211_ELEMID_SSID, ies, efrm - ies);
        if (!ssid || ssid[1] > IEEE80211_NWID_LEN)
            return;
        if (ssid[1] && (ssid[1] != g_wifi_nvs->ap_ssid.len || memcmp(ssid + 2, g_wifi_nvs->ap_ssid.ssid, ssid[1])))
            return;
        if (!cnx_node_search(wh->i_addr2) && !reassoc) {
            ieee80211_send_deauth_no_bss(vap->iv_aid_node[0], wh->i_addr2, 9);
            return;
        }

        if (ni->ni_flags & BIT(25)) {
            WIFI_LOGD(41, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                      "Ignore immediate assoc req as processing other assoc req for %02x:%02x:%02x:%02x:%02x:%02x",
                      ni->ni_macaddr[0], ni->ni_macaddr[1], ni->ni_macaddr[2], ni->ni_macaddr[3], ni->ni_macaddr[4],
                      ni->ni_macaddr[5]);
            return;
        }
        ni->ni_flags |= BIT(25);

        if (ni != vap->iv_aid_node[0] && ni->byte764 && ni->ni_associd) {
            if ((ni->ni_flags & (BIT(24) | BIT(0))) == BIT(0)) {
                WIFI_LOGD(42, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                          "Assoc req from a client already connected with PMF. Check if it is an attack.");
                if (!ni->ni_sa_query_pending) {
                    ni->ni_sa_query_count = 0;
                    ni->ni_sa_query_start = hal_now();
                    hostap_add_in_mac_list(wh->i_addr2, 1);
                    ieee80211_send_mgmt(ni, resp, 30);
                    ap_try_sa_query_process(ni);
                    return;
                }
                WIFI_LOGD(43, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                          "Assoc req received before comeback time interval is expired");
                ieee80211_send_mgmt(ni, resp, 30);
                return;
            }
            if ((ni->ni_flags & (BIT(24) | BIT(0))) == (BIT(24) | BIT(0))) {
                g_osi_funcs_p->_timer_disarm(ni->timer776);
                g_osi_funcs_p->_timer_done(ni->timer776);
                g_osi_funcs_p->_timer_disarm(ni->timer796);
                g_osi_funcs_p->_timer_done(ni->timer796);
                g_osi_funcs_p->_timer_disarm(ni->timer316);
                g_osi_funcs_p->_timer_done(ni->timer316);
                g_osi_funcs_p->_timer_setfn(ni->timer316, (void (*)(void *))hostap_handle_timer, ni);
                g_osi_funcs_p->_timer_arm(ni->timer316, 2000, true);
                ic_del_key(ni->ni_ucastkey_idx);
                g_osi_funcs_p->_free(g_ic.ic_keys[ni->ni_ucastkey_idx]);
                g_ic.ic_keys[ni->ni_ucastkey_idx] = NULL;
                ieee80211_pwrsave_node_cleanup(ni);
                if (ni->ni_htcap & IEEE80211_HTCAP_40INTOLERANT) {
                    if (--vap->byte578 == 0 && (vap->iv_flags_ht & BIT(24))) {
                        ieee80211_set_phy_bw(WIFI_IF_AP, WIFI_BW40, chm_get_current_band());
                        ieee80211_update_channel(&vap->iv_channel);
                    }
                }
                if (ni->ni_flags & IEEE80211_NODE_HT) {
                    ieee80211_ht_node_cleanup(ni);
                } else if (ni->ni_nonht) {
                    ni->ni_nonht = 0;
                    if (vap->byte573)
                        vap->byte573--;
                }
                if (hostap_ht_operation_update(vap) > 0)
                    g_ic.byte540 = 1;
                g_ic.half436 &= ~(1 << ni->ni_associd);
                ni->byte310 = 1;
                ni->ni_associd = 0;
                ni->word336 = hal_now();
                ieee80211_psq_init(&ni->ni_psq, NULL);
                ni->ni_flags = 0x3820020;
            }
        }

        if (reassoc)
            frm += 10;
        else
            frm += 4;
        while (efrm - frm > 1) {
            if (efrm - frm < frm[1] + 2)
                return;
            switch (*frm) {
            case IEEE80211_ELEMID_RATES:
                rates = frm;
                break;
            case IEEE80211_ELEMID_XRATES:
                xrates = frm;
                break;
            case IEEE80211_ELEMID_HTCAP:
                htcap = frm;
                break;
            case IEEE80211_ELEMID_EXTCAP:
                ieee80211_parse_extcap(ni, frm, subtype, wh->i_addr2);
                break;
            case IEEE80211_ELEMID_RSN:
                if (frm[1] + 2 <= sizeof(ni->ni_rsn_ie)) {
                    ni->ni_rsn_ie_len = frm[1] + 2;
                    memcpy(ni->ni_rsn_ie, frm, ni->ni_rsn_ie_len);
                } else {
                    ni->ni_rsn_ie_len = 0;
                    WIFI_LOGW(44, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "IEEE80211 ELEMID RSN too big!");
                }
                rsn = frm;
                break;
            case IEEE80211_ELEMID_RSNXE:
                ni->ni_rsnxe_len = frm[1] + 2;
                ni->ni_rsnxe = frm;
                break;
            case IEEE80211_ELEMID_EXTENSION:
                if (frm[1] == 0)
                    break;
                switch (frm[2]) {
                case IEEE80211_ELEMID_EXT_OWE_DH:
                    if (frm[1] > 34) {
                        ni->ni_owe_dh_len = frm[1];
                        ni->ni_owe_dh = frm;
                    }
                    break;
                case IEEE80211_ELEMID_EXT_HECAP:
                    hecap = frm;
                    break;
                case IEEE80211_ELEMID_EXT_HEOPR:
                    heopr = frm;
                    break;
                case IEEE80211_ELEMID_EXT_MU_EDCA:
                    mu_edca = frm;
                    break;
                default:
                    WIFI_LOGD(45, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "Unknown extension ID: %d", frm[2]);
                    break;
                }
                break;
            case IEEE80211_ELEMID_BSS_MAX_IDLE:
                if (frm[1] > 2)
                    ni->ni_bss_max_idle_period = LE_READ_2(frm + 2);
                break;
            case IEEE80211_ELEMID_VENDOR:
                if (iswpaoui(frm)) {
                    if (frm[1] + 2 <= sizeof(ni->ni_rsn_ie)) {
                        ni->ni_rsn_ie_len = frm[1] + 2;
                        memcpy(ni->ni_rsn_ie, frm, ni->ni_rsn_ie_len);
                    } else {
                        WIFI_LOGW(46, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "IEEE80211 ELEMID VENDOR too big!");
                    }
                } else if (isoweoui(frm)) {
                    ni->ni_owe_transition = frm;
                } else if (iswmeinfo(frm)) {
                    wme = frm;
                } else if (g_misc_nvs->wps_status == 2 && iswpsoui(frm)) {
                    if (frm[1] + 2 <= sizeof(ni->ni_rsn_ie)) {
                        ni->ni_rsn_ie_len = frm[1] + 2;
                        memcpy(ni->ni_rsn_ie, frm, ni->ni_rsn_ie_len);
                    } else {
                        WIFI_LOGW(47, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "IEEE80211 ELEMID VENDOR too big!");
                    }
                } else if (g_ic.ic_lora_ie[1] && frm[1] > 3 && LE_READ_4(frm + 2) == 0x0734fe18) {
                    ieee80211_setup_lr_rates(ni, frm + 7, 0);
                    ni->ni_lr = true;
                } else if (g_ic.ic_mesh) {
                    uint8_t addr[IEEE80211_ADDR_LEN];

                    memcpy(addr, wh->i_addr2, 6);
                    addr[5]++;
                    if (!esp_mesh_quick_funcs.callback8(frm, addr)) {
                        if (esp_mesh_quick_funcs.callback76(frm)) {
                            ni->byte762 = true;
                            mesh = frm;
                        } else if (esp_mesh_quick_funcs.callback104(frm)) {
                            mesh_group = frm;
                        }
                    }
                } else if (is_esp_manufacturer_oui(frm)) {
                    if (g_ic.ic_user_ie_manufacturer_recv_cb)
                        ((void (*)(int, const uint8_t *, const uint8_t *, const uint8_t *, uint8_t, int))
                         g_ic.ic_user_ie_manufacturer_recv_cb)(WIFI_VND_IE_TYPE_ASSOC_REQ, wh->i_addr2, frm + 7,
                                                               frm + 10, frm[1] - 8, rssi);
                } else if (is_non_esp_oui(frm)) {
                    if (g_ic.vnd_ie_cb)
                        ((void (*)(void *, int, const uint8_t *, const uint8_t *, int))g_ic.vnd_ie_cb)(
                            g_ic.vnd_ie_cb_ctx, WIFI_VND_IE_TYPE_ASSOC_REQ, wh->i_addr2, frm, rssi);
                    if (g_ic.vnd_ie_cb_with_ret)
                        vnd_ret = ((int (*)(void *, int, const uint8_t *, const uint8_t *, int))
                                   g_ic.vnd_ie_cb_with_ret)(g_ic.vnd_ie_cb_with_ret_ctx, WIFI_VND_IE_TYPE_ASSOC_REQ,
                                                            wh->i_addr2, frm, rssi);
                }
                break;
            }
            frm += frm[1] + 2;
        }

        if (g_ic.vnd_ie_cb_with_ret && vnd_ret)
            return;

        if (g_ic.ic_mesh) {
            reason = esp_mesh_quick_funcs.callback32(mesh, wh->i_addr2);
            if (reason) {
                if (ieee80211_send_mgmt(ni, IEEE80211_FC0_SUBTYPE_DEAUTH, reason))
                    cnx_node_leave(ni);
                return;
            }

            struct esp_mesh_mgmt_flags flags;

            flags.word = 0;
            flags.byte757 = &ni->byte757;
            flags.byte758 = &ni->byte758;
            esp_mesh_quick_funcs.callback24(0, wh->i_addr2, mesh_group, &flags);
        }

        ni->ni_bss_max_idle_protected = g_wifi_nvs->ap_authmode ? vap->iv_bss_max_idle_protected : 0;
        if (!rates || rates[1] > IEEE80211_RATE_MAXSIZE)
            return;
        if (xrates && xrates[1] > IEEE80211_RATE_MAXSIZE - rates[1])
            return;

        ni->ni_channel.chan = vap->iv_channel.chan;
        ni->ni_channel.second = 0;
        if (hecap) {
            ieee80211_he_node_init(ni);
            ieee80211_he_updatecaps(ni, hecap, heopr, mu_edca);
            he = true;
        } else {
            ieee80211_he_node_cleanup(ni);
            he = false;
        }

        if (htcap) {
            if (htcap[1] < (htcap[0] == IEEE80211_ELEMID_VENDOR ? 30u : 26u))
                return;
            ni->ni_flags |= IEEE80211_NODE_HT;
            ieee80211_ht_node_init(ni);
            ieee80211_ht_updatehtcap(ni, htcap);
            ht = true;
        } else {
            if (!ni->ni_nonht) {
                ni->ni_nonht = 1;
                vap->byte573++;
            }
            ieee80211_update_channel(&ni->ni_channel);
            ht = false;
        }
        if (hostap_ht_operation_update(vap) > 0)
            g_ic.byte540 = 1;

        rate = ieee80211_setup_rates(ni, rates, xrates, 15);
        if (rate & IEEE80211_RATE_BASIC)
            return;
        if (ieee80211_is_lr_only(ni))
            ieee80211_setup_phy_mode(ni, false, 0, false);
        else
            ieee80211_setup_phy_mode(ni, ht, 0, he);
        if ((g_ic.ic_flags & BIT(5)) && rate < 48)
            return;

        if (ni != vap->iv_aid_node[0]) {
            if ((vap->iv_flags & BIT(13)) && wme)
                ni->ni_flags |= IEEE80211_NODE_QOS;
            else
                ni->ni_flags &= ~IEEE80211_NODE_QOS;
        }
        cnx_rc_update_rssi(ni, rssi, 2);
        if (g_wifi_nvs->ap_authmode == WIFI_AUTH_OWE && g_wifi_nvs->ap_owe) {
            if (!rsn) {
                WIFI_LOGE(48, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "No rsn ie in assoc request");
                return;
            }
            if (ni->ni_owe_dh && ni->ni_owe_dh_len)
                WIFI_LOGD(49, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "Found DHIE of len %d", ni->ni_owe_dh_len);
            else
                WIFI_LOGE(50, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                          "No Diffie-Hellman param found in assoc request");
        }
        cnx_node_join(ni, resp);
        return;
    }
    case IEEE80211_FC0_SUBTYPE_DEAUTH:
    case IEEE80211_FC0_SUBTYPE_DISASSOC: {
        const struct ieee80211_reason_body *body;
        bool pmf;
        uint16_t reason;

        g_hmac_cnt.ap_rx.deauth++;
        if (vap->iv_state != IEEE80211_S_RUN)
            return;
        if (!IEEE80211_ADDR_EQ(wh->i_addr1, mac))
            return;

        pmf = false;
        if (vap == g_ic.ic_vap[WIFI_IF_AP])
            pmf = ni->byte764 && (ni->ni_flags & IEEE80211_NODE_AUTH);
        if (pmf) {
            if (wh->i_fc[1] & IEEE80211_FC1_PROTECTED) {
                if (ieee80211_ccmp_decrypt(eb, g_ic.ic_keys[ni->ni_ucastkey_idx]))
                    return;
                frm = (uint8_t *)eb->desc->buf;
                efrm = frm + eb->payload_len;
            } else {
                WIFI_LOGD(51, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                          "ap recv unprotected deauth/disassoc from :%02x:%02x:%02x:%02x:%02x:%02x. dropping",
                          ni->ni_macaddr[0], ni->ni_macaddr[1], ni->ni_macaddr[2], ni->ni_macaddr[3],
                          ni->ni_macaddr[4], ni->ni_macaddr[5]);
                return;
            }
        }

        if (efrm - frm < 2)
            return;
        body = (const struct ieee80211_reason_body *)frm;
        reason = body->reason;
        WIFI_LOGD(52, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                  "ap recv deauth/disassoc from sta %02x:%02x:%02x:%02x:%02x:%02x, reason:%d", ni->ni_macaddr[0],
                  ni->ni_macaddr[1], ni->ni_macaddr[2], ni->ni_macaddr[3], ni->ni_macaddr[4], ni->ni_macaddr[5],
                  reason);
        ni->half1260 = reason;
        cnx_node_leave(ni);
        if (pmf && g_ic.byte680)
            ieee80211_send_deauth_no_bss(cnx_node_search(ieee80211_ethbroadcast), wh->i_addr2, 6);
        return;
    }
    case IEEE80211_FC0_SUBTYPE_ACTION: {
        struct ieee80211_key *key;

        g_hmac_cnt.ap_rx.action++;
        if (wh->i_fc[1] & IEEE80211_FC1_PROTECTED) {
            key = get_iav_key(wh->i_addr2);
            if ((wh->i_fc[1] & IEEE80211_FC1_DIR_MASK) == IEEE80211_FC1_DIR_NODS && key &&
                key->wk_keyid == frm[3] >> 6) {
                if (ic_is_mgmt_hwdecr_enabled(vap != g_ic.ic_vap[WIFI_IF_STA])) {
                    eb->desc->buf = (union esf_buf_head *)(frm + ccmp.ic_header);
                    eb->payload_len -= ccmp.ic_header + ccmp.ic_trailer;
                } else if (ieee80211_decrypt_espnow_pkt(eb)) {
                    return;
                }
            } else {
                if (!ni->byte764)
                    return;
                if (!(ni->ni_flags & 1))
                    return;
                if (ieee80211_ccmp_decrypt(eb, g_ic.ic_keys[ni->ni_ucastkey_idx]))
                    return;
            }
            frm = (uint8_t *)eb->desc->buf;
            efrm = frm + eb->payload_len;
        } else if (ieee80211_is_action_category_robust(frm[0])) {
            if (vap->iv_aid_node[0] == ni)
                return;
            if (ni->byte764)
                return;
        }
        ieee80211_recv_action(ni, wh, frm, efrm);
        return;
    }
    }
}

int hostap_input(struct ieee80211vap *vap, struct esf_buf *eb, int rssi, int nf, struct ieee80211_node *ni)
{
    struct wdev_rx_ctrl *rx_ctrl = eb->buf;
    int len = rx_ctrl->sig_len;
    struct ieee80211_node *bss;
    struct ieee80211_frame *wh;
    struct ieee80211_key *key;
    uint8_t mac[IEEE80211_ADDR_LEN];
    const uint8_t *bssid;
    uint8_t *frm;
    uint8_t *data;
    uint8_t dir;
    uint8_t type = 0xff;
    uint8_t subtype;
    uint8_t qos;
    uint16_t rxseq;
    bool check_dup;
    bool protected;
    bool check_seq = true;
    uint32_t now;
    int hdrspace;
    int tid;

    g_hmac_cnt.ap_rx.all++;
    if (!vap)
        goto out;

    wifi_get_macaddr(vap != g_ic.ic_vap[WIFI_IF_STA], mac);
    if (esp_test_dump_htc)
        ieee80211_parse_htc(NULL, eb);

    if (eb->rxinfo->flags & ESF_RX_INFO_AMPDU_MPDU) {
        wh = (struct ieee80211_frame *)eb->desc->buf;
        if (eb->bit13)
            wh = (struct ieee80211_frame *)((uint8_t *)wh + 8);
        type = IEEE80211_FC0_TYPE_DATA;
        dir = wh->i_fc[1] & IEEE80211_FC1_DIR_MASK;
        hdrspace = sizeof(struct ieee80211_frame);
        if ((wh->i_fc[1] & IEEE80211_FC1_DIR_MASK) == IEEE80211_FC1_DIR_DSTODS)
            hdrspace += IEEE80211_ADDR_LEN;
        if (IEEE80211_QOS_HAS_SEQ(wh))
            hdrspace += sizeof(uint16_t);
        if (wh->i_fc[1] & IEEE80211_FC1_ORDER)
            hdrspace += 4;
        subtype = IEEE80211_FC0_SUBTYPE_QOS;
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
        }

        if (type == IEEE80211_FC0_TYPE_DATA && (wh->i_fc[0] & 0x70) == IEEE80211_FC0_SUBTYPE_NODATA)
            wh->i_fc[1] &= ~IEEE80211_FC1_PROTECTED;

        if (type == IEEE80211_FC0_TYPE_CTL)
            wh->i_fc[1] &= ~IEEE80211_FC1_PROTECTED;
    }

    if (type == IEEE80211_FC0_TYPE_DATA && dir == IEEE80211_FC1_DIR_DSTODS && IEEE80211_IS_MULTICAST(wh->i_addr1)) {
        ieee80211_rfid_locp_recv(wh, len - IEEE80211_CRC_LEN, rssi);
        goto out;
    }

    if (dir != IEEE80211_FC1_DIR_NODS) {
        bssid = wh->i_addr1;
    } else if (type == IEEE80211_FC0_TYPE_CTL) {
        bssid = wh->i_addr1;
    } else {
        if (len < sizeof(struct ieee80211_frame))
            goto out;

        bssid = wh->i_addr3;
    }

    ni = cnx_node_search(wh->i_addr2);
    if (!ni) {
        if (type == IEEE80211_FC0_TYPE_DATA) {
            bss = cnx_node_search(ieee80211_ethbroadcast);
            if (!bss)
                goto out;

            WIFI_LOGD(23, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                      "use bcast bss, send deauth: reason not authed(%d)", IEEE80211_REASON_NOT_AUTHED);
            ieee80211_send_deauth_no_bss(bss, wh->i_addr2, IEEE80211_REASON_NOT_AUTHED);
            goto out;
        }

        if (type == IEEE80211_FC0_TYPE_CTL &&
            (subtype == IEEE80211_FC0_SUBTYPE_BAR || subtype == IEEE80211_FC0_SUBTYPE_BA ||
             subtype == IEEE80211_FC0_SUBTYPE_PS_POLL)) {
            WIFI_LOGV(24, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5),
                      "rx BAR, BA or PS_POLL  from null bss, discard and send deauth\n");
            bss = cnx_node_search(ieee80211_ethbroadcast);
            if (!bss)
                goto out;

            WIFI_LOGD(25, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                      "not bcast bss, send deauth: reason not authed(%d)", IEEE80211_REASON_NOT_AUTHED);
            ieee80211_send_deauth_no_bss(bss, wh->i_addr2, IEEE80211_REASON_NOT_AUTHED);
            goto out;
        }

        if (rx_ctrl->rx_state && rx_ctrl->rx_state != RX_STATE_TKIP_ERROR)
            goto out;

        if (!IEEE80211_ADDR_EQ(bssid, ieee80211_ethbroadcast) && !IEEE80211_ADDR_EQ(bssid, mac))
            goto out;

        ni = cnx_node_search(ieee80211_ethbroadcast);
        if (!ni)
            goto out;

        check_dup = false;
    } else {
        if (rx_ctrl->rx_state && rx_ctrl->rx_state != RX_STATE_TKIP_ERROR)
            goto out;

        protected = wh->i_fc[1] & IEEE80211_FC1_PROTECTED;
        if (!IEEE80211_IS_MULTICAST(wh->i_addr1) &&
            (!ni->ni_bss_max_idle_period ||
             ((protected || !ni->ni_bss_max_idle_protected) &&
              (type != IEEE80211_FC0_TYPE_CTL || subtype == IEEE80211_FC0_SUBTYPE_PS_POLL)))) {
            now = hal_now();
            ni->word336 = now;
            if (now - ni->ni_rc_rssi_time > 100000) {
                cnx_rc_update_rssi(ni, rssi, 2);
                ni->ni_rc_rssi_time = hal_now();
            }
        }

        if (type != IEEE80211_FC0_TYPE_MGT || subtype != IEEE80211_FC0_SUBTYPE_AUTH)
            ni->byte310 = 0;
        check_dup = true;
    }

    ni->ni_ant = rx_ctrl->ant;
    if ((type != IEEE80211_FC0_TYPE_MGT || subtype != IEEE80211_FC0_SUBTYPE_PROBE_REQ) &&
        !IEEE80211_ADDR_EQ(bssid, mac) && !IEEE80211_ADDR_EQ(bssid, ieee80211_ethbroadcast))
        goto out;

    vap->iv_noise = nf;
    if (IEEE80211_HAS_SEQ(type) && subtype != IEEE80211_FC0_SUBTYPE_PROBE_REQ) {
        tid = ieee80211_gettid(wh);
        rxseq = wh->i_seq;
        if (g_ic.ic_mesh)
            eb->half28 = rxseq >> IEEE80211_SEQ_SEQ_SHIFT;
        if (type == IEEE80211_FC0_TYPE_MGT) {
            tid = IEEE80211_MGMT_TID;
            if (subtype == IEEE80211_FC0_SUBTYPE_ACTION) {
                frm = (uint8_t *)&wh[1];
                if (wh->i_fc[1] & IEEE80211_FC1_PROTECTED)
                    frm = (uint8_t *)wh + sizeof(struct ieee80211_frame) + ccmp.ic_header;
                if (frm[0] == IEEE80211_ACTION_CAT_VENDOR_PROT || frm[0] == IEEE80211_ACTION_CAT_VENDOR) {
                    if (len < frm + 8 - (uint8_t *)wh)
                        goto out;

                    if (frm[0] == IEEE80211_ACTION_CAT_VENDOR && !memcmp(frm + 1, "\x18\xfe\x34", 3))
                        check_seq = false;
                }
            } else if (subtype == IEEE80211_FC0_SUBTYPE_AUTH && vap->iv_aid_node[0] != ni && !ni->byte310) {
                check_dup = false;
            }
        } else if (type == IEEE80211_FC0_TYPE_DATA &&
                   (subtype & IEEE80211_FC0_SUBTYPE_QOS_NULL) == IEEE80211_FC0_SUBTYPE_QOS_NULL) {
            check_seq = false;
        }

        if (check_seq) {
            if (__predict_false(ni->ni_rxseq_reset[tid]))
                ni->ni_rxseq_reset[tid] = 0;
            else if (check_dup && (wh->i_fc[1] & IEEE80211_FC1_RETRY) && ni->ni_rxseqs[tid] == rxseq)
                goto out;
            ni->ni_rxseqs[tid] = rxseq;
        }
    }

    memcpy(vap->iv_bssid, wh->i_addr2, IEEE80211_ADDR_LEN);
    switch (type) {
    case IEEE80211_FC0_TYPE_DATA:
        g_hmac_cnt.ap_rx.data++;
        hdrspace = sizeof(struct ieee80211_frame);
        if ((wh->i_fc[1] & IEEE80211_FC1_DIR_MASK) == IEEE80211_FC1_DIR_DSTODS)
            hdrspace += IEEE80211_ADDR_LEN;
        if (IEEE80211_QOS_HAS_SEQ(wh))
            hdrspace += sizeof(uint16_t);
        if (wh->i_fc[1] & IEEE80211_FC1_ORDER)
            hdrspace += 4;
        eb->prefix_len = hdrspace;
        eb->payload_len = len - IEEE80211_CRC_LEN - hdrspace;
        if (len < hdrspace || dir != IEEE80211_FC1_DIR_TODS || !ni->ni_associd)
            goto out;

        if ((ni->ni_flags ^ wh->i_fc[1]) & IEEE80211_NODE_PWR_MGT)
            ieee80211_node_pwrsave(ni, wh->i_fc[1] & IEEE80211_FC1_PWR_MGT);
        if (ieee80211_ampdu_reorder(ni, eb)) {
            eb = NULL;
            goto out;
        }
resubmit_ampdu:
        if (wh->i_fc[1] & IEEE80211_FC1_PROTECTED) {
            if (!(vap->iv_flags & IEEE80211_F_PRIVACY))
                goto drop;

            NET80211_ASSERT(26, ni, "ieee80211_hostap.c", 1407);
            key = ieee80211_crypto_decap(ni, eb, hdrspace);
            if (!key)
                goto drop;

            wh->i_fc[1] &= ~IEEE80211_FC1_PROTECTED;
        } else {
            key = NULL;
            eb->desc->buf = (union esf_buf_head *)((uint8_t *)eb->desc->buf + eb->prefix_len);
        }

        qos = 0;
        if (subtype == IEEE80211_FC0_SUBTYPE_QOS) {
            if (dir == IEEE80211_FC1_DIR_DSTODS)
                qos = ((struct ieee80211_qosframe_addr4 *)wh)->i_qos[0];
            else
                qos = ((struct ieee80211_qosframe *)wh)->i_qos[0];
        }

        eb = ieee80211_decap(eb, wh, len, hdrspace);
        if (!eb)
            goto out;

        data = (uint8_t *)eb->desc->buf;
        frm = data;
        if (eb->bit13)
            frm += 8;
        if (!(ni->ni_flags & IEEE80211_NODE_AUTH)) {
            if (ni->byte36 == 1) {
                type = IEEE80211_FC0_TYPE_DATA;
                if (((struct ether_header *)frm)->ether_type != __builtin_bswap16(ETHERTYPE_PAE) || !g_ic.wpa_cb)
                    goto out;

                g_ic.wpa_cb->wpa_ap_rx_eapol(ni->ni_macaddr, data, eb->payload_len);
                goto out;
            }
        } else if (((struct ether_header *)frm)->ether_type == __builtin_bswap16(ETHERTYPE_PAE) &&
                   vap->iv_hostap_private) {
            type = IEEE80211_FC0_TYPE_DATA;
            if (g_ic.wpa_cb)
                g_ic.wpa_cb->wpa_ap_rx_eapol(ni->ni_macaddr, data + sizeof(struct ether_header),
                                             eb->payload_len - sizeof(struct ether_header));
            goto out;
        }

        if (!key && g_wifi_nvs->ap_authmode != WIFI_AUTH_OPEN)
            goto drop;

        if (qos & IEEE80211_QOS_AMSDU) {
            g_hmac_cnt.ap_rx.amsdu++;
            eb = ieee80211_decap_amsdu(vap, eb);
            if (!eb)
                return IEEE80211_FC0_TYPE_DATA;
        }

        hostap_deliver_data(vap, eb);
        return IEEE80211_FC0_TYPE_DATA;
    case IEEE80211_FC0_TYPE_MGT:
        g_hmac_cnt.ap_rx.mgmt++;
        hdrspace = sizeof(struct ieee80211_frame);
        if ((wh->i_fc[1] & IEEE80211_FC1_DIR_MASK) == IEEE80211_FC1_DIR_DSTODS)
            hdrspace += IEEE80211_ADDR_LEN;
        if (IEEE80211_QOS_HAS_SEQ(wh))
            hdrspace += sizeof(uint16_t);
        if (wh->i_fc[1] & IEEE80211_FC1_ORDER)
            hdrspace += 4;
        eb->prefix_len = hdrspace;
        eb->payload_len = len - IEEE80211_CRC_LEN - hdrspace;
        if (dir != IEEE80211_FC1_DIR_NODS || len < sizeof(struct ieee80211_frame) ||
            IEEE80211_IS_MULTICAST(wh->i_addr2))
            goto out;

        if (!ni->byte764 && (wh->i_fc[1] & IEEE80211_FC1_PROTECTED) && subtype != IEEE80211_FC0_SUBTYPE_ACTION) {
            if (subtype != IEEE80211_FC0_SUBTYPE_AUTH || !(vap->iv_flags & IEEE80211_F_PRIVACY) ||
                !ieee80211_crypto_decap(ni, eb, hdrspace))
                goto out;

            wh = (struct ieee80211_frame *)eb->desc->buf;
            if (eb->bit13)
                wh = (struct ieee80211_frame *)((uint8_t *)wh + 8);
            wh->i_fc[1] &= ~IEEE80211_FC1_PROTECTED;
        }

        if (g_ic.wpa_cb->wpa_ap_rx_mgmt && subtype != IEEE80211_FC0_SUBTYPE_PROBE_REQ &&
            (subtype != IEEE80211_FC0_SUBTYPE_ACTION || eb->payload_len <= 1 ||
             ((uint8_t *)&wh[1])[0] != IEEE80211_ACTION_CAT_BA))
            g_ic.wpa_cb->wpa_ap_rx_mgmt((uint8_t *)eb->desc->buf, eb->payload_len, eb->rxinfo->channel, rssi, nf);
        else
            hostap_recv_mgmt(ni, eb, subtype, rssi, nf);
        goto out;
    case IEEE80211_FC0_TYPE_CTL:
        g_hmac_cnt.ap_rx.ctl++;
        hostap_recv_ctl(ni, eb, subtype);
        goto out;
    default:
        goto out;
    }

drop:
    type = IEEE80211_FC0_TYPE_DATA;
out:
    if (eb)
        ic_ebuf_recycle_rx(eb);
    return type;
}

__attribute__((weak)) int add_mic_ie_bip(struct esf_buf *eb)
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
        if (ieee80211w_get_active_igtk_key_id(WIFI_IF_AP) != 0xffff)
            return ieee80211_crypto_bip_encrypt(WIFI_IF_AP, eb, g_ic.ap_group_mgmt_cipher);
        break;
    }

    return 0;
}
