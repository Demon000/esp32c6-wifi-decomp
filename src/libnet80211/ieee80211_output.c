/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2001 Atsushi Onoe
 * Copyright (c) 2002-2009 Sam Leffler, Errno Consulting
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
#include "esp_wifi.h"

#include "ieee80211.h"
#include "misc_nvs.h"
#include "net80211_api.h"
#include "net80211_types.h"
#include "pp_types.h"
#include "wdev_types.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"
#include "wifi_osi.h"

#define IEEE80211_ELEMID_RATES 1
#define IEEE80211_ELEMID_XRATES 50
#define IEEE80211_ELEMID_DSPARMS 3
#define IEEE80211_ELEMID_BSS_MAX_IDLE_PERIOD 90
#define IEEE80211_ELEMID_SUPPCHAN 36
#define IEEE80211_ELEMID_CSA 37
#define IEEE80211_ELEMID_RRM_ENACAP 70
#define IEEE80211_ELEMID_TIMEOUT_INTERVAL 56

/* The Association Comeback time type of the Timeout Interval element. */
#define IEEE80211_TIE_ASSOC_COMEBACK 3
#define IEEE80211_ASSOC_COMEBACK_TIME 1500

/* The parts of the Management MIC element besides the MIC itself. */
#define IEEE80211_MMIE_HDR_LEN 10
#define IEEE80211_CCMP_HDR_LEN 8

#define IEEE80211_S_RUN 5

#define IEEE80211_F_WME 0x00002000
#define IEEE80211_REASON_ASSOC_TOOMANY 5

#define IEEE80211_RATE_SIZE 8

/* The IANA group of the OWE Diffie-Hellman Parameter element, NIST P-256. */
#define OWE_DH_GROUP 19

/* BSD's IEEE80211_CHAN_2GHZ. */
#define IEEE80211_CHAN_2GHZ 0x00000080

/* RM Enabled Capabilities: beacon passive, active and table measurement. */
#define IEEE80211_RRM_CAPS_BEACON_REPORT 0x70

#define IEEE80211_MAX_AMSDU_LEN 1547

#define IEEE80211_FC0_SUBTYPE_QOS_NULL 0xc0

#define ETHERTYPE_IP 0x0800
#define ETHERTYPE_ARP 0x0806
#define ETHERTYPE_IPV6 0x86dd
#define IPPROTO_UDP 17

#define IEEE80211_NODE_QOS 0x000002
#define IEEE80211_NODE_HT 0x000040
#define IEEE80211_NODE_AMPDU_TX 0x000800
#define IEEE80211_NODE_AMSDU_TX 0x080000
#define IEEE80211_AGGR_AMSDU 0x0080
#define IEEE80211_NONQOS_TID 15
#define IEEE80211_AGGR_XCHGPEND 0x0002
#define IEEE80211_AGGR_NAK 0x0010
#define IEEE80211_AMPDU_RUNNING(tap) (((tap)->txa_flags & IEEE80211_AGGR_RUNNING) != 0)
#define IEEE80211_AMPDU_REQUESTED(tap) \
    (((tap)->txa_flags & (IEEE80211_AGGR_RUNNING | IEEE80211_AGGR_XCHGPEND | IEEE80211_AGGR_NAK)) != 0)
#define IEEE80211_NODE_AUTH 0x000001
#define IEEE80211_FHT_AMPDU_TX 0x00100000
#define IEEE80211_QOS_ACKPOLICY_NOACK 0x20
#define IEEE80211_QOS_AMSDU 0x80

/* Bit 4 of the QoS Control field of a frame from a station, which marks the
 * high byte as the queue size. */
#define IEEE80211_QOS_QUEUE_SIZE 0x10

/* Internal AC numbers of ic_set_ac_param(). */
#define WME_AC_VO 0
#define WME_AC_VI 1
#define WME_AC_BE 2
#define WME_AC_BK 3
#define TID_TO_WME_AC(tid)                                                                           \
    (((tid) == 0 || (tid) == 3) ? WME_AC_BE : ((tid) < 3) ? WME_AC_BK : ((tid) < 6) ? WME_AC_VI : WME_AC_VO)

/* The ESP-MESH header that follows the LLC header of a mesh data frame. */
struct mesh_hdr {
    uint8_t byte0;
    uint8_t len;
    uint8_t pad2[2];
    uint32_t flags;
    uint8_t dst[6];
};

#define LLC_SNAP_LSAP 0xaa
#define LLC_UI 0x03

struct llc {
    uint8_t llc_dsap;
    uint8_t llc_ssap;
    uint8_t llc_control;
    uint8_t llc_org_code[3];
    uint16_t llc_ether_type;
} __attribute__((packed));

struct ip6_hdr {
    uint32_t ip6_flow;
    uint16_t ip6_plen;
    uint8_t ip6_nxt;
    uint8_t ip6_hlim;
    uint8_t ip6_src[16];
    uint8_t ip6_dst[16];
};

/* The esf_buf type ieee80211_wapi_alloc_tx_buf() takes. */
#define WIFI_EB_TYPE_TX 1
#define WIFI_CIPHER_SMS4 4
#define WIFI_CIPHER_GCMP 9
#define MGMT_GROUP_CIPHER_BIP_CMAC_128 9
#define IEEE80211_SEQ_SEQ_SHIFT 4

#define IEEE80211_AUTH_SHARED_REQUEST 1
#define IEEE80211_AUTH_SHARED_CHALLENGE 2
#define IEEE80211_AUTH_SHARED_RESPONSE 3
#define IEEE80211_STATUS_SUCCESS 0
#define IEEE80211_STATUS_SAE_HASH_TO_ELEMENT 126
#define IEEE80211_STATUS_SAE_PK 127
#define IEEE80211_ELEMID_CHALLENGE 16
#define IEEE80211_CHALLENGE_LEN 128
#define IEEE80211_STATUS_ASSOC_REJECTED_TEMPORARILY 30
#define IEEE80211_ELEMID_ERP 42
#define IEEE80211_ERP_USE_PROTECTION 0x02
#define IEEE80211_ERP_LONG_PREAMBLE 0x04
#define IEEE80211_F_USEBARKER 0x00200000
#define IEEE80211_NODE_HTCOMPAT 0x000080
#define IEEE80211_NODE_HE 0x200000
#define IEEE80211_FHT_HT 0x00080000
#define IEEE80211_FHT_HTCOMPAT 0x10000000
#define IEEE80211_ELEMID_SSID 0
#define IEEE80211_NWID_LEN 32
#define IEEE80211_BSS_MEMBERSHIP_SELECTOR_SAE_H2E 0xfb

/* The signal pp_post() takes to send the cached frames. */
#define PP_SIG_NET80211_TX 5

/* A channel as BSD's ieee80211_channel; only the number and the flags are
 * known. */
struct ieee80211_channel {
    uint8_t ic_ieee;
    uint8_t pad1[7];
    uint32_t ic_flags;
};

struct esf_buf *ieee80211_getmgtframe(uint8_t **frm, int headroom, int pktlen);
int chm_get_current_band(void);
bool chm_is_at_home_channel(void);
int ppTxPkt(struct esf_buf *eb, int post);
uint8_t ieee80211_get_cipher_mic_len(uint8_t cipher);
struct esf_buf *ieee80211_alloc_proberesp(struct ieee80211_node *ni, int legacy);
struct ieee80211_key *ieee80211_crypto_encap(struct ieee80211_node *ni, struct esf_buf *eb);
void ieee80211_align_eb(struct esf_buf *eb, uint32_t headroom);
int ieee80211_output_do(uint8_t ifx, void *buffer, uint16_t len, int type, void *netstack_buf);
void wifi_gpio_debug(int gpio, int level);
bool pp_post(uint32_t sig, uint32_t par);
int ieee80211_output_process(void);
int ieee80211_output_raw_process(uint8_t ifx, struct esf_buf *eb);
int ieee80211_pwrsave(struct ieee80211_node *ni, struct esf_buf *eb);
void ieee80211_encap_amsdu(struct esf_buf **ebp);
bool ieee80211_amsdu_send_check(struct esf_buf *eb);
struct esf_buf *ieee80211_encap_keep_alive_data(bool sleep);
struct esf_buf *ieee80211_encap_null_data(bool sleep, bool qos_req, uint32_t arg2, int htc_req);
bool ftm_is_initiator_supported(void);
bool ftm_is_responder_supported(void);
bool ieee80211_is_he_cipher(void);
struct ieee80211_node *cnx_node_alloc(const uint8_t *mac);
void ieee80211_ht_node_init(struct ieee80211_node *ni);
void ieee80211_ht_updatehtcap(struct ieee80211_node *ni, const uint8_t *htcapie);
int ieee80211_setup_rates(struct ieee80211_node *ni, const uint8_t *rates, const uint8_t *xrates, int flags);
void ic_set_sta(unsigned int enable, struct ieee80211_node *ni);
int hostap_handle_timer(void *arg);
struct esf_buf *ieee80211_auth_construct(struct ieee80211_node *ni, int arg);
int ieee80211_mgmt_output(struct ieee80211_node *ni, struct esf_buf *eb, int type);
struct esf_buf *ieee80211_assoc_req_construct(struct ieee80211_node *ni, int type);
struct esf_buf *ieee80211_assoc_resp_construct(struct ieee80211_node *ni, int arg);
struct esf_buf *ieee80211_encap_esfbuf(struct ieee80211_node *ni, struct esf_buf *eb, int tid);
uint32_t ieee80211_classify(struct ieee80211_node *ni, struct esf_buf *eb);
struct chm_chan *chm_get_current_channel(void);
const struct ieee80211_channel *chm_get_chan_info(uint8_t channel);
int ieee80211_vnd_ie_size(wifi_vendor_ie_type_t type);
uint8_t wifi_he_get_hetb_tid_bitmap(void);
static void ieee80211_check_beacon_probe_head(struct ieee80211com *ic);
esp_err_t ieee80211_raw_frame_sanity_check(wifi_interface_t ifx, const void *buffer, int len, bool en_sys_seq);
struct esf_buf *ieee80211_getbcnframe(uint8_t **frm, int headroom, int pktlen);

int wifi_get_macaddr(uint8_t ifx, uint8_t *mac);
bool sta_is_wpa3_enabled(void);
bool ieee80211_set_appie(uint8_t type, void *ie, uint16_t len, uint8_t flag);
uint8_t *ieee80211_add_htcap(uint8_t *frm, struct ieee80211_node *ni);
uint8_t *ieee80211_add_htinfo(uint8_t *frm, struct ieee80211_node *ni);
uint8_t *ieee80211_add_htcap_vendor(uint8_t *frm, struct ieee80211_node *ni);
uint8_t *ieee80211_add_htinfo_vendor(uint8_t *frm, struct ieee80211_node *ni);
uint8_t *ieee80211_add_hecap(uint8_t *frm, struct ieee80211_node *ni);
uint8_t *ieee80211_add_heopr(uint8_t *frm, struct ieee80211_node *ni);
uint8_t *ieee80211_add_he_mu_edca_parameter_set(uint8_t *frm, struct ieee80211_node *ni);
uint8_t *ieee80211_softap_add_bss_color_change_announcement(uint8_t *frm, struct ieee80211_node *ni);
uint8_t *ieee80211_add_bss_max_idle(uint8_t *frm, struct ieee80211_node *ni);
uint8_t *ieee80211_add_power_cap(uint8_t *frm, struct ieee80211_node *ni);
uint8_t *ieee80211_add_ulmu_pwrcap(uint8_t *frm, struct ieee80211_node *ni);
bool ieee80211_is_ht_cipher(void);
bool sta_is_bss_max_idle_enabled(void);
bool esp_wifi_sta_prof_is_wpa_internal(void);
int add_mic_ie_bip(struct esf_buf *eb);
uint8_t *ieee80211_add_ie_vendor_esp_manufacturer(uint8_t *frm, const uint8_t *oui, const uint8_t *data, uint8_t len);

extern void *g_wifi_global_lock;
extern void (*s_netstack_free)(void *netstack_buf);
extern void (*s_encap_amsdu_func)(struct esf_buf **ebp);
extern uint8_t g_itwt_fid;
extern volatile uint8_t g_mesh_is_root;
extern esp_mesh_topology_t g_mesh_topology;
extern const uint8_t ieee80211_ethbroadcast[IEEE80211_ADDR_LEN];
extern uint8_t esp_test_tx_addba_request;
extern uint32_t g_mesh_init_ps_type;
uint8_t hal_he_get_bss_color(uint32_t ifidx);
void ieee80211_encap_esfbuf_htc(struct ieee80211_node *ni, struct esf_buf *eb, uint8_t *qos);

uint8_t he_dcm_max_constellation_tx;
uint8_t len_dh_ie;
void (*s_netstack_ref)(void *netstack_buf);
struct ieee80211_tx_cacheq {
    struct esf_buf *stqh_first;
    struct esf_buf **volatile stqh_last;
} s_tx_cacheq;

bool esp_wifi_internal_tx_is_stop(void)
{
    return false;
}

void ieee80211_reg_encap_amsdu_cb(void *cb)
{
    s_encap_amsdu_func = cb;
}

void ieee80211_reg_netstack_buf_cb(void *ref, void (*free)(void *netstack_buf))
{
    s_netstack_ref = ref;
    s_netstack_free = free;
}

void ieee80211_set_hmac_stop(bool stop)
{
    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    g_ic.ic_hmac_stop = stop;
    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
}

bool wifi_is_started(void)
{
    return !g_ic.ic_hmac_stop;
}

WIFI_EXTRA_IRAM_SECTION(3) struct esf_buf *ieee80211_alloc_tx_buf(void *data, uint32_t len, void *netstack_buf)
{
    struct esf_buf *eb;

    if (config_is_cache_tx_buf_enabled()) {
        if (netstack_buf) {
            eb = ic_ebuf_alloc(NULL, 9, len);
            if (eb) {
                eb->word0 = (uintptr_t)netstack_buf;
                eb->desc->buf = data;
                if (s_netstack_ref)
                    s_netstack_ref(netstack_buf);
            }
        } else {
            eb = ic_ebuf_alloc(data, 9, len);
            if (eb)
                eb->word0 = 0;
        }

        return eb;
    }

    return ic_ebuf_alloc(data, WIFI_EB_TYPE_TX, len);
}

void ieee80211_recycle_cache_eb(struct esf_buf *eb)
{
    if (eb->word0) {
        eb->desc->buf = (union esf_buf_head *)((uint8_t *)eb->buf + 40);
        if (s_netstack_free)
            s_netstack_free((void *)eb->word0);
    }

    ic_ebuf_recycle_tx(eb);
}

int ieee80211_empty_txq(uint32_t ifidx)
{
    struct ieee80211_tx_cacheq keepq = { NULL, &keepq.stqh_first };
    struct esf_buf *eb, *next;

    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    while ((eb = s_tx_cacheq.stqh_first)) {
        s_tx_cacheq.stqh_first = eb->next;
        if (!s_tx_cacheq.stqh_first)
            s_tx_cacheq.stqh_last = &s_tx_cacheq.stqh_first;

        if (eb->txinfo->ifidx == ifidx) {
            ieee80211_recycle_cache_eb(eb);
        } else {
            eb->next = NULL;
            *keepq.stqh_last = eb;
            keepq.stqh_last = &eb->next;
        }
    }

    eb = keepq.stqh_first;
    if (eb) {
        do {
            next = eb->next;
            eb->next = NULL;
            *s_tx_cacheq.stqh_last = eb;
            s_tx_cacheq.stqh_last = &eb->next;
            eb = next;
        } while (eb);
    }
    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);

    return 0;
}

WIFI_EXTRA_IRAM_SECTION(2) int ieee80211_post_hmac_tx(struct esf_buf *eb)
{
    int ret;

    if (g_ic.ic_hmac_stop) {
        ieee80211_recycle_cache_eb(eb);
        ret = ESP_ERR_WIFI_NOT_STARTED;
    } else {
        eb->next = NULL;
        *s_tx_cacheq.stqh_last = eb;
        s_tx_cacheq.stqh_last = &eb->next;
        ret = ESP_OK;
        if (pp_post(PP_SIG_NET80211_TX, 0))
            ret = ESP_ERR_WIFI_POST;
    }

    return ret;
}

bool is_wapi_alloc_tx_buf(struct ieee80211_node *ni)
{
    struct ieee80211_key *key;

    if (!(ni->ni_flags & 1))
        return false;

    key = g_ic.ic_keys[ni->ni_ucastkey_idx];
    if (!key)
        return false;

    return key->wk_cipher->ic_cipher == WIFI_CIPHER_SMS4;
}

struct esf_buf *ieee80211_wapi_alloc_tx_buf(uint8_t *data, uint32_t len)
{
    struct esf_buf *eb = ic_ebuf_alloc(data - 18, WIFI_EB_TYPE_TX, len + 18);

    if (eb) {
        eb->desc->buf = (union esf_buf_head *)((uint8_t *)eb->desc->buf + 18);
        eb->payload_len -= 18;
        eb->desc->size -= 18;
    }

    return eb;
}

int get_wifi_internal_state(int ifidx)
{
    struct ieee80211vap *vap;
    int state = 86;

    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    if (ifidx == WIFI_IF_STA)
        vap = g_ic.ic_vap[WIFI_IF_STA];
    else if (ifidx == WIFI_IF_AP)
        vap = g_ic.ic_vap[WIFI_IF_AP];
    else
        vap = NULL;

    if (vap && vap->iv_state != IEEE80211_S_RUN)
        state = vap->iv_state + 90;
    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);

    return state;
}

int ieee80211_output_pending_eb(void)
{
    struct esf_buf *eb;

    if (!g_ic.ic_pending_ebq.stqh_first)
        return 0;

    while (1) {
        if (!chm_is_at_home_channel())
            break;

        eb = g_ic.ic_pending_ebq.stqh_first;
        if (!eb)
            break;

        g_ic.ic_pending_ebq.stqh_first = eb->next;
        if (!g_ic.ic_pending_ebq.stqh_first)
            g_ic.ic_pending_ebq.stqh_last = &g_ic.ic_pending_ebq.stqh_first;
        eb->next = NULL;
        ppTxPkt(eb, 1);
    }

    return 0;
}

void ieee80211_copy_eb_header(struct esf_buf *dst, struct esf_buf *src)
{
    dst->txinfo->ifidx = src->txinfo->ifidx;
    dst->word28_bit16 = src->word28_bit16;
    if (src->txinfo->flags & BIT(14)) {
        memcpy(dst->desc, src->desc, 4);
        memcpy(dst->txinfo, src->txinfo, sizeof(*dst->txinfo));
        dst->prefix_len = src->prefix_len;
        dst->payload_len = src->payload_len;
        dst->trc = src->trc;
    }
}

void ieee80211_amsdu_adjust_head(uint8_t *frm, struct esf_buf *eb)
{
    struct ether_header *eh = (struct ether_header *)frm;
    struct llc *llc = (struct llc *)(eh + 1);
    const uint8_t *data = (const uint8_t *)eb->desc->buf;
    uint16_t len = eb->payload_len;
    struct ether_header src;
    uint16_t type;

    memcpy(&src, data, sizeof(src));
    type = ((const struct ether_header *)data)->ether_type;
    llc->llc_dsap = llc->llc_ssap = LLC_SNAP_LSAP;
    llc->llc_control = LLC_UI;
    if (g_ic.ic_mesh && eb->word28_bit16) {
        llc->llc_org_code[0] = 0x18;
        llc->llc_org_code[1] = 0xfe;
        llc->llc_org_code[2] = 0x34;
    } else {
        llc->llc_org_code[0] = 0;
        llc->llc_org_code[1] = 0;
        llc->llc_org_code[2] = 0;
    }
    llc->llc_ether_type = type;
    memcpy(eh->ether_dhost, src.ether_dhost, sizeof(eh->ether_dhost));
    memcpy(eh->ether_shost, src.ether_shost, sizeof(eh->ether_shost));
    eh->ether_type = __builtin_bswap16(len - 6);
    eb->desc->buf = (void *)((uint8_t *)eb->desc->buf - sizeof(struct llc));
    eb->payload_len += sizeof(struct llc);
    eb->payload_len = roundup2(eb->payload_len, 4);
}

uint16_t ieee80211_amsdu_adjust_last_length(struct esf_buf *eb, uint32_t len, uint16_t total)
{
    uint8_t pad = roundup2(len, 4) - len;

    eb->payload_len -= pad;

    return total - pad;
}

bool ieee80211_amsdu_length_check(struct esf_buf *eb, uint16_t len)
{
    return (uint16_t)(roundup2(eb->payload_len + 8, 4) + len) < IEEE80211_MAX_AMSDU_LEN;
}

int ieee80211_output_init(void)
{
    s_tx_cacheq.stqh_first = NULL;
    s_tx_cacheq.stqh_last = &s_tx_cacheq.stqh_first;
    ic_register_net80211_tx_cb(ieee80211_output_process);
    s_encap_amsdu_func = ieee80211_encap_amsdu;

    return 0;
}

WIFI_EXTRA_IRAM_SECTION(19) void ieee80211_set_tx_pti(struct esf_buf *eb, uint32_t event)
{
    uint8_t pti = 0;

    g_osi_funcs_p->_coex_pti_get(event, &pti);
    eb->txinfo->pti = pti;
    eb->txinfo->half34 = 1;
}

uint32_t ieee80211_classify(struct ieee80211_node *ni, struct esf_buf *eb)
{
    uint8_t *buf = (uint8_t *)eb->desc->buf;
    const struct ether_header *eh;
    const uint8_t *ip;
    uint16_t type;
    bool llc;
    int tid;

    if (eb->bit13)
        eh = (const void *)(buf + 8);
    else
        eh = (const void *)buf;
    llc = eb->txinfo->flags & BIT(15);
    if (llc)
        type = ((const struct llc *)(buf + sizeof(struct ether_header)))->llc_ether_type;
    else
        type = eh->ether_type;

    if (type == __builtin_bswap16(ETHERTYPE_PAE) || type == __builtin_bswap16(ETHERTYPE_WAI)) {
control:
        ic_trc_set_per_pkt_rate(eb, 1);
        tid = 7;
    } else if (!ni->ni_rate_sig && ni->ni_vap == g_ic.ic_vap[WIFI_IF_STA] && type == __builtin_bswap16(ETHERTYPE_ARP)) {
        goto control;
    } else {
        if (type == __builtin_bswap16(ETHERTYPE_IP)) {
            if (llc) {
                ip = buf + sizeof(struct ether_header) + sizeof(struct llc);
            } else {
                ip = buf + sizeof(struct ether_header);
                if (ip[9] == IPPROTO_UDP && !ni->ni_rate_sig) {
                    const uint16_t *udp = (const uint16_t *)(ip + 20);
                    uint32_t sport = __builtin_bswap16(udp[0]);
                    uint32_t dport = __builtin_bswap16(udp[1]);

                    if (sport == 67 || sport == 68 || sport == 53 || dport == 53) {
                        WIFI_LOGD(22, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6),
                                  "eb is dhcp or dns sport = %lu, dport = %lu", sport, dport);
                        ic_trc_set_per_pkt_rate(eb, 1);
                        tid = 7;
                        goto map;
                    }
                }
            }
            tid = ip[1] >> 5;
        } else if (type == __builtin_bswap16(ETHERTYPE_IPV6)) {
            const struct ip6_hdr *ip6;
            uint8_t tos;

            if (llc)
                ip6 = (const void *)(buf + sizeof(struct ether_header) + sizeof(struct llc));
            else
                ip6 = (const void *)(buf + sizeof(struct ether_header));
            tos = __builtin_bswap32(ip6->ip6_flow) >> 20;
            tid = tos >> 5;
        } else if (type == 0xeeee) {
            tid = 5;
        } else {
            tid = 0;
        }

        if ((eh->ether_dhost[0] & 1) || !(ni->ni_flags & IEEE80211_NODE_QOS))
            tid = 7;
    }

map:;
    const uint8_t acmap[4][2] = { { 1, 5 }, { 2, 0 }, { 3, 1 }, { 3, 1 } };
    int ac;

    ac = (tid == 0 || tid == 3) ? 2 : tid < 3 ? 3 : tid < 6 ? 1 : 0;
    while (ac != 3 && ni->ni_wme_ac[ac].acm) {
        tid = acmap[ac][1];
        ac = acmap[ac][0];
    }

    return tid;
}

uint8_t *ieee80211_add_rates(uint8_t *frm, const struct ieee80211_rateset *rs)
{
    uint8_t nrates = rs->rs_nrates;

    if (nrates > IEEE80211_RATE_SIZE)
        nrates = IEEE80211_RATE_SIZE;

    if (nrates) {
        *frm++ = IEEE80211_ELEMID_RATES;
        *frm++ = nrates;
        memcpy(frm, rs->rs_rates, nrates);
        frm += nrates;
    }

    return frm;
}

static uint8_t *add_appie(uint8_t *frm, const struct wifi_appie *ie)
{
    memcpy(frm, ie->ie_data, ie->ie_len);

    return frm + ie->ie_len;
}

static uint8_t *ieee80211_add_ssid(uint8_t *frm, const uint8_t *ssid, unsigned int len)
{
    *frm++ = IEEE80211_ELEMID_SSID;
    *frm++ = len;
    if (len)
        memcpy(frm, ssid, len);

    return frm + len;
}

uint8_t *ieee80211_add_dsparams(uint8_t *frm, const struct ieee80211_channel *chan)
{
    if (chan && (chan->ic_flags & IEEE80211_CHAN_2GHZ)) {
        *frm++ = IEEE80211_ELEMID_DSPARMS;
        *frm++ = 1;
        *frm++ = chan->ic_ieee;
    }

    return frm;
}

uint8_t *ieee80211_add_xrates(uint8_t *frm, const struct ieee80211_rateset *rs)
{
    if (rs->rs_nrates > IEEE80211_RATE_SIZE) {
        int nrates = rs->rs_nrates - IEEE80211_RATE_SIZE;

        *frm++ = IEEE80211_ELEMID_XRATES;
        if (g_wifi_nvs->ap_sae_h2e == 1) {
            *frm++ = nrates + 1;
            *frm++ = IEEE80211_BSS_MEMBERSHIP_SELECTOR_SAE_H2E;
        } else {
            *frm++ = nrates;
        }
        memcpy(frm, rs->rs_rates + IEEE80211_RATE_SIZE, nrates);
        frm += nrates;
    }

    return frm;
}

uint8_t *ieee80211_add_probe_resp_app_ies(uint8_t *frm, struct ieee80211com *ic)
{
    if (ic->ic_appie_probe_resp) {
        memcpy(frm, ic->ic_appie_probe_resp->ie_data, ic->ic_appie_probe_resp->ie_len);
        frm += ic->ic_appie_probe_resp->ie_len;
    }

    return frm;
}

uint8_t *ieee80211_add_beacon_app_ies(uint8_t *frm, struct ieee80211com *ic)
{
    if (ic->ic_appie_beacon) {
        memcpy(frm, ic->ic_appie_beacon->ie_data, ic->ic_appie_beacon->ie_len);
        frm += ic->ic_appie_beacon->ie_len;
    }

    return frm;
}

uint8_t *ieee80211_add_beacon_probe_head_app_ies(uint8_t *frm, struct ieee80211com *ic)
{
    if (ic->ic_appie_beacon_probe_head) {
        memcpy(frm, ic->ic_appie_beacon_probe_head->ie_data, ic->ic_appie_beacon_probe_head->ie_len);
        frm += ic->ic_appie_beacon_probe_head->ie_len;
    }

    return frm;
}

uint8_t *ieee80211_add_beacon_probe_tail_app_ies(uint8_t *frm, struct ieee80211com *ic)
{
    if (ic->ic_appie_beacon_probe_tail) {
        memcpy(frm, ic->ic_appie_beacon_probe_tail->ie_data, ic->ic_appie_beacon_probe_tail->ie_len);
        frm += ic->ic_appie_beacon_probe_tail->ie_len;
    }

    return frm;
}

uint8_t *ieee80211_add_assoc_resp_ies(uint8_t *frm, struct ieee80211com *ic)
{
    if (ic->ic_appie[2]) {
        memcpy(frm, ic->ic_appie[2]->ie_data, ic->ic_appie[2]->ie_len);
        frm += ic->ic_appie[2]->ie_len;
    }

    return frm;
}

uint8_t *ieee80211_add_assoc_req_ies(uint8_t *frm, struct ieee80211com *ic)
{
    if (ic->ic_appie[1]) {
        memcpy(frm, ic->ic_appie[1]->ie_data, ic->ic_appie[1]->ie_len);
        frm += ic->ic_appie[1]->ie_len;
    }

    return frm;
}

uint8_t *ieee80211_add_probe_req_ies(uint8_t *frm, struct ieee80211com *ic)
{
    if (ic->ic_appie[0]) {
        memcpy(frm, ic->ic_appie[0]->ie_data, ic->ic_appie[0]->ie_len);
        frm += ic->ic_appie[0]->ie_len;
    }

    return frm;
}

uint8_t *ieee80211_add_wme_param(uint8_t *frm, struct ieee80211_wme_state *wme)
{
    struct wme_info {
        uint8_t id;
        uint8_t len;
        uint8_t oui[3];
        uint8_t type;
        uint8_t subtype;
        uint8_t version;
        uint8_t qos_info;
    };
    struct wme_ac_params {
        uint8_t byte0;
        uint8_t acm;
        uint8_t aifsn;
        uint8_t logcwmin;
        uint8_t logcwmax;
        uint8_t txop_limit;
        uint8_t byte6;
    };
    static const struct wme_info param = {
        .id = 221,
        .len = 24,
        .oui = {0x00, 0x50, 0xf2},
        .type = 2,
        .subtype = 1,
        .version = 1,
    };
    static const struct wme_ac_params s_ac_param[4] = {
        {0, 0, 3, 4, 10, 0, 0},
        {1, 0, 7, 4, 10, 0, 0},
        {2, 0, 2, 3, 4, 94, 0},
        {3, 0, 2, 2, 3, 47, 0},
    };

    memcpy(frm, &param, sizeof(param));
    frm += offsetof(struct wme_info, qos_info);
    *frm++ = 4;
    *frm++ = 0;
    for (uint8_t i = 0; i < 4; i++) {
        const struct wme_ac_params *ac = &s_ac_param[i];

        *frm++ = (i << 5) | ((ac->acm << 4) & 0x10) | (ac->aifsn & 0x0f);
        *frm++ = (ac->logcwmax << 4) | (ac->logcwmin & 0x0f);
        frm[0] = ac->txop_limit;
        frm[1] = 0;
        frm += 2;
    }

    return frm;
}

uint8_t *ieee80211_add_dh_param(uint8_t *frm)
{
    uint8_t *dh_ie = g_ic.wpa_cb->owe_build_dhie(OWE_DH_GROUP);

    if (dh_ie) {
        memcpy(frm, dh_ie, len_dh_ie);
        frm += len_dh_ie;
    }

    return frm;
}

uint8_t *ieee80211_add_csa(uint8_t *frm)
{
    *frm++ = IEEE80211_ELEMID_CSA;
    *frm++ = 3;
    *frm++ = 1;
    *frm++ = g_ic.ic_csa_chan.chan;
    *frm++ = g_ic.ic_csa_count;

    return frm;
}

uint8_t *ieee80211_add_rm_enable_cap(uint8_t *frm)
{
    uint8_t caps[5] = { 0 };

    frm[0] = IEEE80211_ELEMID_RRM_ENACAP;
    frm[1] = sizeof(caps);
    caps[0] = IEEE80211_RRM_CAPS_BEACON_REPORT;
    memcpy(frm + 2, caps, sizeof(caps));

    return frm + 2 + sizeof(caps);
}

uint8_t *ieee80211_add_supportedchannels(uint8_t *frm, struct ieee80211_node *ni)
{
    struct wifi_nvs *nvs = g_wifi_nvs;

    frm[0] = IEEE80211_ELEMID_SUPPCHAN;
    frm[1] = 0;
    if (chm_get_current_band() == WIFI_BAND_2G) {
        frm[2] = nvs->country.schan;
        frm[3] = nvs->country.nchan;
        frm[1] += 2;
    }

    return frm + frm[1] + 2;
}

int ieee80211_vnd_lora_ie_size(wifi_vendor_ie_type_t type)
{
    if (chm_get_current_band() == WIFI_BAND_2G) {
        if (g_ic.ic_lora_ie[WIFI_IF_STA] &&
            (type == WIFI_VND_IE_TYPE_PROBE_REQ || type == WIFI_VND_IE_TYPE_ASSOC_REQ))
            return g_ic.ic_lora_ie[WIFI_IF_STA]->ie_len;

        if (g_ic.ic_lora_ie[WIFI_IF_AP] &&
            (type == WIFI_VND_IE_TYPE_BEACON || type == WIFI_VND_IE_TYPE_PROBE_RESP ||
             type == WIFI_VND_IE_TYPE_ASSOC_RESP))
            return g_ic.ic_lora_ie[WIFI_IF_AP]->ie_len;
    }

    return 0;
}

uint8_t *ieee80211_vnd_lora_ie_set(uint8_t *frm, wifi_vendor_ie_type_t type)
{
    if ((g_ic.ic_lora_ie[WIFI_IF_STA] || g_ic.ic_lora_ie[WIFI_IF_AP]) && frm && type <= WIFI_VND_IE_TYPE_ASSOC_RESP &&
        chm_get_current_band() == WIFI_BAND_2G) {
        if (g_ic.ic_lora_ie[WIFI_IF_STA] &&
            (type == WIFI_VND_IE_TYPE_PROBE_REQ || type == WIFI_VND_IE_TYPE_ASSOC_REQ)) {
            memcpy(frm, g_ic.ic_lora_ie[WIFI_IF_STA]->ie_data, g_ic.ic_lora_ie[WIFI_IF_STA]->ie_len);
            frm += g_ic.ic_lora_ie[WIFI_IF_STA]->ie_len;
        } else if (g_ic.ic_lora_ie[WIFI_IF_AP] &&
                   (type == WIFI_VND_IE_TYPE_BEACON || type == WIFI_VND_IE_TYPE_PROBE_RESP ||
                    type == WIFI_VND_IE_TYPE_ASSOC_RESP)) {
            memcpy(frm, g_ic.ic_lora_ie[WIFI_IF_AP]->ie_data, g_ic.ic_lora_ie[WIFI_IF_AP]->ie_len);
            frm += g_ic.ic_lora_ie[WIFI_IF_AP]->ie_len;
        }
    }

    return frm;
}

void ieee80211_setup_robust_mgmtframe(struct ieee80211_node *ni, struct esf_buf *eb)
{
    struct esf_dma_desc *desc = eb->desc;
    struct ieee80211_frame *wh;
    struct ieee80211_key *key;

    if (eb->half36 & (1u << 13))
        wh = (void *)((uint8_t *)desc->buf + 8);
    else
        wh = (void *)desc->buf;
    desc->buf = (void *)((uint8_t *)desc->buf + eb->prefix_len + IEEE80211_CCMP_HDR_LEN);
    key = ieee80211_crypto_encap(ni, eb);
    if (!key) {
        eb->txinfo->flags &= ~1u;
        wh->i_fc[1] &= ~IEEE80211_FC1_PROTECTED;
        memmove((uint8_t *)eb->desc->buf - IEEE80211_CCMP_HDR_LEN, eb->desc->buf, eb->payload_len);
        eb->desc->buf = (void *)((uint8_t *)eb->desc->buf - (eb->prefix_len + IEEE80211_CCMP_HDR_LEN));
        return;
    }

    eb->desc->buf = (void *)((uint8_t *)eb->desc->buf - eb->prefix_len);
    eb->txinfo->key_type = key->wk_cipher->ic_cipher;
    eb->txinfo->flags &= ~1u;
    eb->txinfo->keyslot = key->wk_keyix | (eb->txinfo->ifidx << 6);
}

struct esf_buf *ieee80211_deauth_construct(struct ieee80211_node *ni, int reason)
{
    uint8_t *frm;
    struct esf_buf *eb = ieee80211_get_robustmgtframe(&frm, sizeof(struct ieee80211_frame), sizeof(uint16_t), ni);

    if (eb) {
        if (ni->byte764)
            eb->txinfo->flags |= 1;
        eb->prefix_len = sizeof(struct ieee80211_frame);
        *(uint16_t *)frm = reason;
        eb->payload_len = sizeof(uint16_t);
    } else {
        WIFI_LOGW(36, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6), "m f deauth reason:%d\n", reason);
    }

    return eb;
}

struct esf_buf *ieee80211_disassoc_construct(struct ieee80211_node *ni, int reason)
{
    uint8_t *frm;
    struct esf_buf *eb = ieee80211_get_robustmgtframe(&frm, sizeof(struct ieee80211_frame), sizeof(uint16_t), ni);

    if (eb) {
        if (ni->byte764)
            eb->txinfo->flags |= 1;
        eb->prefix_len = sizeof(struct ieee80211_frame);
        *(uint16_t *)frm = reason;
        eb->payload_len = sizeof(uint16_t);
    } else {
        WIFI_LOGW(37, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6), "m f disassoc\n");
    }

    return eb;
}

int ieee80211_delete_node(const uint8_t *mac)
{
    static const uint8_t ZERO_ADDR[IEEE80211_ADDR_LEN] = { 0 };
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_AP];
    struct ieee80211_node *ni;

    if (!vap || !mac)
        return -1;

    if (vap->iv_ifidx != WIFI_IF_AP) {
        WIFI_LOGI(39, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "%s: is only supported for softAP mode", __func__);
        return -1;
    }

    if (!memcmp(mac, ZERO_ADDR, IEEE80211_ADDR_LEN)) {
        for (int aid = 1; aid <= g_wifi_nvs->ap_max_connection; aid++) {
            if (vap->iv_aid_node[aid])
                cnx_node_leave(vap->iv_aid_node[aid]);
        }

        return 0;
    }

    ni = cnx_node_search(mac);
    if (ni)
        cnx_node_leave(ni);

    return 0;
}

WIFI_IRAM_SECTION(44) bool ieee80211_is_tx_allowed(struct ieee80211_node *ni, bool eapol)
{
    if (!ni->byte36)
        return true;

    if (ni->byte36 == 1 || ni->byte36 == 2)
        return eapol;

    return false;
}

struct ieee80211_node *ieee80211_search_node(uint32_t ifx, const uint8_t *data, int *error)
{
    const struct ether_header *eh = (const void *)data;
    struct ieee80211vap *vap;
    struct ieee80211_node *ni;
    int eapol = 0;

    if (g_ic.ic_hmac_stop) {
        *error = ESP_ERR_WIFI_NOT_STARTED;
        return NULL;
    }

    if (ifx == WIFI_IF_STA) {
        vap = g_ic.ic_vap[WIFI_IF_STA];
    } else if (ifx == WIFI_IF_AP) {
        vap = g_ic.ic_vap[WIFI_IF_AP];
    } else {
        *error = ESP_ERR_WIFI_IF;
        return NULL;
    }

    if (!vap) {
        *error = ESP_ERR_WIFI_CONN;
        return NULL;
    }

    if (vap->iv_state != IEEE80211_S_RUN) {
        *error = ESP_ERR_WIFI_STATE;
        return NULL;
    }

    if (ifx == WIFI_IF_STA)
        ni = vap->iv_bss;
    else if (data)
        ni = cnx_node_search(data);
    else
        ni = NULL;
    if (!ni || (!ni->ni_associd && (ni->ni_flags & BIT(17)))) {
        *error = ESP_ERR_WIFI_NOT_ASSOC;
        return NULL;
    }

    if (eh) {
        uint16_t type = __builtin_bswap16(eh->ether_type);

        eapol = type == ETHERTYPE_PAE || type == ETHERTYPE_WAI;
    }

    if (!ieee80211_is_tx_allowed(ni, eapol)) {
        *error = ESP_ERR_WIFI_TX_DISALLOW;
        return NULL;
    }

    return ni;
}

WIFI_EXTRA_IRAM_SECTION(4) int ieee80211_output_do(uint8_t ifx, void *buffer, uint16_t len, int type, void *netstack_buf)
{
    struct ieee80211_node *ni;
    struct esf_buf *eb;
    int error = 0;

    if (!buffer || !len) {
        WIFI_LOGW(5, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6), "buffer null\n");
        return ESP_ERR_INVALID_ARG;
    }

    if (len > 1560) {
        WIFI_LOGW(6, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6),
                  "ieee80211_output_do: Packets larger than static buffer size, len = %d\n", len);
        return ESP_ERR_INVALID_ARG;
    }

    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    if (ifx == WIFI_IF_STA)
        g_hmac_cnt.sta_tx++;
    else
        g_hmac_cnt.ap_tx++;

    ni = ieee80211_search_node(ifx, buffer, &error);
    if (!ni) {
        g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
        return error;
    }

    if (ifx == WIFI_IF_AP) {
        if (ni->byte766) {
            g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
            return ESP_ERR_WIFI_NOT_CONNECT;
        }

        if ((ni->ni_flags & IEEE80211_NODE_PWR_MGT) && !type &&
            g_ic.ic_vap[WIFI_IF_AP]->iv_gpsq.len >= g_ic.ic_vap[WIFI_IF_AP]->iv_gpsq.maxlen &&
            ni->ni_psq.psq_len > 0) {
            g_hmac_cnt.ps_uc1++;
            g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
            return ESP_ERR_NO_MEM;
        }
    }

    if (is_wapi_alloc_tx_buf(ni) && !config_is_cache_tx_buf_enabled())
        eb = ieee80211_wapi_alloc_tx_buf(buffer, len);
    else
        eb = ieee80211_alloc_tx_buf(buffer, len, netstack_buf);
    if (!eb) {
        g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
        return ESP_ERR_NO_MEM;
    }

    eb->txinfo->ifidx = ifx;
    eb->word28_bit16 = g_ic.ic_mesh ? type == 1 : 0;
    ieee80211_post_hmac_tx(eb);
    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);

    return 0;
}

esp_err_t esp_wifi_internal_tx_by_ref(wifi_interface_t ifx, void *buffer, size_t len, void *netstack_buf)
{
    wifi_gpio_debug(8, 2);

    return ieee80211_output_do(ifx, buffer, len, 0, netstack_buf);
}

int ieee80211_output(uint8_t ifx, void *buffer, uint16_t len)
{
    return ieee80211_output_do(ifx, buffer, len, 2, NULL);
}

WIFI_EXTRA_IRAM_SECTION(7) int esp_wifi_internal_tx(wifi_interface_t ifx, void *buffer, uint16_t len)
{
    wifi_gpio_debug(8, 2);

    return ieee80211_output_do(ifx, buffer, len, 0, NULL);
}

int esp_wifi_mesh_tx(int ifidx, void *buffer, uint32_t len)
{
    int ret = ieee80211_output_do(ifidx, buffer, len, 1, NULL);

    switch (ret) {
    case ESP_ERR_NO_MEM:
        return 84;
    case ESP_ERR_WIFI_IF:
        return 85;
    case ESP_ERR_WIFI_NOT_STARTED:
    case ESP_ERR_WIFI_CONN:
        return 86;
    case ESP_ERR_WIFI_STATE:
        return get_wifi_internal_state(ifidx);
    case ESP_ERR_WIFI_NOT_ASSOC:
        return 80;
    case ESP_ERR_WIFI_TX_DISALLOW:
        return 81;
    case ESP_ERR_WIFI_POST:
        return 82;
    case 83:
        return 83;
    default:
        return ret;
    }
}

bool ieee80211_amsdu_send_check(struct esf_buf *eb)
{
    const uint8_t *data;
    const struct ether_header *eh;
    struct ieee80211_node *ni;
    struct ieee80211_tx_ampdu *tap;
    uint32_t tid;
    int error;

    if (!(eb->txinfo->flags & BIT(14))) {
        if (eb->payload_len + sizeof(struct llc) >= IEEE80211_MAX_AMSDU_LEN)
            return false;

        data = (const uint8_t *)eb->desc->buf;
        eh = (const void *)data;
        if (eb->bit13)
            eh = (const void *)(data + 8);
        if (__builtin_bswap16(eh->ether_type) == ETHERTYPE_PAE)
            return false;

        ni = ieee80211_search_node(eb->txinfo->ifidx, data, &error);
        if (!ni)
            return false;

        if ((ni->ni_flags & (IEEE80211_NODE_QOS | IEEE80211_NODE_AMSDU_TX)) !=
            (IEEE80211_NODE_QOS | IEEE80211_NODE_AMSDU_TX))
            return false;

        if (ni->ni_vap->iv_ifidx == WIFI_IF_AP && (eh->ether_dhost[0] & 1))
            return false;

        if (eb->txinfo->tid == IEEE80211_NONQOS_TID) {
            tid = ieee80211_classify(ni, eb);
            eb->txinfo->tid = tid;
        } else {
            tid = eb->txinfo->tid;
        }

        if (ni->ni_flags & IEEE80211_NODE_AMPDU_TX) {
            tap = ni->ni_tx_ampdu[tid];
            if (!tap || !(tap->txa_flags & IEEE80211_AGGR_AMSDU))
                return false;
        }

        return true;
    }

    return false;
}

struct esf_buf *ieee80211_alloc_deauth(struct ieee80211_node *ni, void *arg1, int reason)
{
    uint8_t *frm;
    struct esf_buf *eb = ieee80211_getmgtframe(&frm, sizeof(struct ieee80211_frame), sizeof(uint16_t));

    if (!eb) {
        WIFI_LOGW(48, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6), "m f deauth reason:%d\n", reason);
    } else {
        *(uint16_t *)frm = reason;
        frm += sizeof(uint16_t);
        eb->prefix_len = sizeof(struct ieee80211_frame);
        eb->payload_len = frm - ((uint8_t *)eb->desc->buf + sizeof(struct ieee80211_frame));
    }

    return eb;
}

int ieee80211_output_raw_process(uint8_t ifx, struct esf_buf *eb)
{
    static uint16_t s_raw_seq = 1;
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_STA];
    bool connected;
    struct ieee80211_node *ni;
    struct ieee80211_frame *wh;
    struct esf_dma_desc *desc;
    struct esf_tx_info *txinfo;
    uint8_t mac[IEEE80211_ADDR_LEN];
    bool assign_seq = false;
    uint32_t length;
    int mismatch;
    uint16_t seq;
    uint32_t ret;

    if (ifx == WIFI_IF_AP)
        vap = g_ic.ic_vap[WIFI_IF_AP];
    if (!vap) {
        ic_ebuf_recycle_tx(eb);
        WIFI_LOGW(51, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6), "conn is released");
        ret = ESP_ERR_INVALID_ARG;
        goto out;
    }

    desc = eb->desc;
    wh = (struct ieee80211_frame *)desc->buf;
    if (eb->bit13)
        wh = (struct ieee80211_frame *)((uint8_t *)wh + 8);
    length = eb->payload_len + eb->prefix_len;
    desc->owner = 1;
    desc->eof = 1;
    desc->sosf = 0;
    desc->length = length;

    txinfo = eb->txinfo;
    txinfo->lmac_ac = 0;
    txinfo->tid = 7;
    txinfo->timestamp = hal_now();
    eb->txinfo->ifidx = ifx;
    if (wh->i_addr1[0] & 1)
        eb->txinfo->flags |= 0x402;
    if (eb->txinfo->flags & PP_TXINFO_FLAG_BIT0) {
        eb->txinfo->flags &= ~PP_TXINFO_FLAG_BIT0;
        assign_seq = true;
    }

    wifi_get_macaddr(ifx, mac);
    mismatch = memcmp(mac, wh->i_addr2, IEEE80211_ADDR_LEN);
    if (vap->iv_state == IEEE80211_S_RUN) {
        if (ifx == WIFI_IF_STA) {
            ni = vap->iv_bss;
            if (ni)
                connected = !memcmp(ni->ni_macaddr, wh->i_addr1, IEEE80211_ADDR_LEN);
            else
                connected = false;
        } else {
            ni = cnx_node_search(wh->i_addr1);
            connected = ni != NULL;
        }
    } else {
        ni = NULL;
        connected = false;
    }

    if (assign_seq) {
        if (!mismatch && connected)
            seq = ni->ni_txseqs[16]++;
        else
            seq = s_raw_seq++;
        wh->i_seq = seq << 4;
    }

    ret = 0;
    if (ppTxPkt(eb, 1))
        WIFI_LOGW(52, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6), "tx op fail");

out:
    return ret;
}

esp_err_t ieee80211_raw_frame_sanity_check(wifi_interface_t ifx, const void *buffer, int len, bool en_sys_seq)
{
    const struct ieee80211_frame *wh = buffer;
    struct ieee80211vap *vap;
    uint8_t mac[IEEE80211_ADDR_LEN];
    uint8_t type;
    uint8_t subtype;
    esp_err_t ret;
    int mismatch;

    if (!buffer) {
        WIFI_LOGE(53, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6), "invalid buffer");
        return ESP_ERR_INVALID_ARG;
    }

    if (len < sizeof(*wh) || len > 1500) {
        WIFI_LOGE(54, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6), "invalid buffer length: %d", len);
        return ESP_ERR_INVALID_ARG;
    }

    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    if (ifx == WIFI_IF_STA)
        vap = g_ic.ic_vap[WIFI_IF_STA];
    else if (ifx == WIFI_IF_AP)
        vap = g_ic.ic_vap[WIFI_IF_AP];
    else
        vap = NULL;
    if (!vap) {
        WIFI_LOGE(55, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6), "invalid interface %d", ifx);
        ret = ESP_ERR_WIFI_IF;
        goto out;
    }

    type = wh->i_fc[0] & IEEE80211_FC0_TYPE_MASK;
    subtype = wh->i_fc[0] & IEEE80211_FC0_SUBTYPE_MASK;
    if (wh->i_fc[1] & IEEE80211_FC1_PROTECTED) {
        WIFI_LOGE(56, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6), "invalid frame control, unsupport crypto frame");
        goto invalid;
    }

    if (type != IEEE80211_FC0_TYPE_DATA) {
        if (type != IEEE80211_FC0_TYPE_MGT ||
            (subtype != IEEE80211_FC0_SUBTYPE_BEACON && (wh->i_fc[0] & 0xe0) != IEEE80211_FC0_SUBTYPE_PROBE_REQ &&
             subtype != IEEE80211_FC0_SUBTYPE_ACTION)) {
            WIFI_LOGE(57, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6), "unsupport frame type: %x%x", type, subtype);
            goto invalid;
        }
    } else if (subtype & IEEE80211_FC0_SUBTYPE_QOS) {
        WIFI_LOGE(58, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6), "unsupport QoS frame type: %x%x", type, subtype);
        goto invalid;
    }

    wifi_get_macaddr(ifx, mac);
    mismatch = memcmp(mac, wh->i_addr2, IEEE80211_ADDR_LEN);
    if (ifx == WIFI_IF_STA) {
        if (!vap->iv_bss || memcmp(vap->iv_bss->ni_macaddr, wh->i_addr1, IEEE80211_ADDR_LEN)) {
            g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);

            return ESP_OK;
        }

        if (mismatch)
            goto ok;
    } else if (!cnx_node_search(wh->i_addr1) || mismatch) {
        g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);

        return ESP_OK;
    }

    if (!en_sys_seq) {
        WIFI_LOGE(59, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6),
                  "en_sys_seq should be true to avoid side-effect to WiFi connection");
        goto invalid;
    }

    if (wh->i_fc[1] & (IEEE80211_FC1_RETRY | IEEE80211_FC1_PWR_MGT | IEEE80211_FC1_MORE_FRAG | IEEE80211_FC1_MORE_DATA)) {
        WIFI_LOGE(60, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6),
                  "invalid frame control, retry/power/frag/more data bit should not set");
        goto invalid;
    }

    if ((wh->i_fc[0] & IEEE80211_FC0_TYPE_MASK) == IEEE80211_FC0_TYPE_DATA) {
        if (ifx == WIFI_IF_STA) {
            if ((wh->i_fc[1] & IEEE80211_FC1_DIR_MASK) != IEEE80211_FC1_DIR_TODS) {
                WIFI_LOGE(61, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6),
                          "invalid frame control, sta->ap ToDS should be 1, FromDS should be 0");
                goto invalid;
            }
        } else if ((wh->i_fc[1] & IEEE80211_FC1_DIR_MASK) != IEEE80211_FC1_DIR_FROMDS) {
            WIFI_LOGE(62, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6),
                      "invalid frame control, ap->sta ToDS should be 0, FromDS should be 1");
            goto invalid;
        }
    }

ok:
    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);

    return ESP_OK;

invalid:
    ret = ESP_ERR_INVALID_ARG;
out:
    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);

    return ret;
}

esp_err_t esp_wifi_80211_tx(wifi_interface_t ifx, const void *buffer, int len, bool en_sys_seq)
{
    wifi_tx_rate_config_t config;
    struct esf_tx_info *txinfo;
    struct esf_buf *eb;
    esp_err_t ret;

    ret = ieee80211_raw_frame_sanity_check(ifx, buffer, len, en_sys_seq);
    if (ret)
        return ret;

    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    eb = ic_ebuf_alloc((void *)buffer, 1, len);
    if (!eb) {
        g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
        return ESP_ERR_NO_MEM;
    }

    chm_get_band_from_chan(chm_get_current_channel()->chan);
    eb->payload_len = len - sizeof(struct ieee80211_frame);
    eb->prefix_len = sizeof(struct ieee80211_frame);
    txinfo = eb->txinfo;
    txinfo->flags |= PP_TXINFO_FLAG_BIT14;
    txinfo->sched = ic_get_default_sched();
    eb->txinfo->rate = ic_get_80211_tx_rate(ifx);
    memset(&config, 0, sizeof(config));
    ic_get_80211_tx_rate_config(ifx, &config);

    if (config.rate)
        eb->txinfo->rate = config.rate;
    else
        eb->txinfo->rate = 0;
    txinfo = eb->txinfo;
    if (config.phymode == WIFI_PHY_MODE_HE20) {
        txinfo->flags |= PP_TXINFO_FLAG_HE;
        txinfo->tx_format = config.ersu + 6;
        if (config.dcm)
            txinfo->he_dcm.dcm = 1;
    }
    txinfo->bit18 = (ifx == WIFI_IF_STA ? g_ic.sta_bandwidth : g_ic.ap_bandwidth) == WIFI_BW40;
    if (en_sys_seq)
        txinfo->flags |= PP_TXINFO_FLAG_BIT0;
    txinfo->ifidx = ifx;
    txinfo->tx_cb_bitmap = 0x100;
    ieee80211_post_hmac_tx(eb);
    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);

    return ret;
}

uint8_t ieee80211_get_nvs_he_dcm_max_constellation_tx(void)
{
    return g_wifi_nvs->byte1098;
}

WIFI_EXTRA_IRAM_SECTION(69) void ieee80211_set_tx_desc(struct ieee80211_node *ni, struct esf_buf *eb, uint8_t tid, uint32_t type, uint32_t arg)
{
    struct ieee80211vap *sta = g_ic.ic_vap[WIFI_IF_STA];
    struct ieee80211vap *vap = ni->ni_vap;
    wifi_interface_t ifx = vap != sta;
    uint8_t ac;
    uint8_t index;
    struct esf_tx_txop *txop;

    if (tid == 0 || tid == 3)
        ac = 2;
    else if (tid < 3)
        ac = 3;
    else
        ac = tid < 6;

    index = 0;
    if (vap != sta)
        index = ni->ni_associd;

    struct esf_tx_info *txinfo = eb->txinfo;

    txinfo->tid = tid;
    txinfo->lmac_ac = ac;
    txinfo->timestamp = hal_now();
    eb->txinfo->ifidx = ifx;
    eb->txinfo->flags |= type;
    eb->txinfo->bits12 = ni->ni_ant;
    if (eb->txinfo->flags & PP_TXINFO_FLAG_HE) {
        uint32_t bitmap = wifi_he_get_hetb_tid_bitmap();
        bool ul_mu = (bitmap >> tid) & 1;

        if (ul_mu)
            ul_mu = !eb->txinfo->ifidx && !ni->ni_htc_omc.ul_mu_disable;
        eb->bit12 = ul_mu;
        txop = &eb->txinfo->txop;
        txop->txop_duration_rts_threshold = ni->ni_txop_rts_threshold;
        if (!hal_he_get_bss_color(eb->txinfo->ifidx))
            eb->txinfo->he_flags.bss_color = 0;
        else
            eb->txinfo->he_flags.bss_color = 1;
    } else {
        eb->txinfo->rts_threshold = 0;
        txop = &eb->txinfo->txop;
        txop->txop_duration_rts_threshold = 0;
    }

    eb->txinfo->byte42 = 1;
    eb->txinfo->byte46 = 1;
    if (!eb->byte40) {
        eb->txinfo->byte57 = g_itwt_fid;
        eb->txinfo->timeout = ni->dword928[g_itwt_fid];
    }

    uint8_t x = 0;

    if (vap == sta) {
        x = 1;
        if (!ni->byte908)
            x = ni->byte1114;
    }
    eb->txinfo->byte56 = x & 1;
    eb->txinfo->bits0 = g_wifi_nvs->byte1098 & ni->ni_he_dcm_max_const_rx;
    eb->txinfo->dcm = 0;
    uint8_t er_su = ni->ni_er_su_disable ? 0 : ni->byte1267;

    eb->txinfo->bit2 = er_su;
    eb->trc = ic_get_trc(ifx, index);
    if (vap == sta) {
        if (sta->iv_phymode == 4)
            eb->txinfo->word16_bit16 = 1;
        else
            eb->txinfo->word16_bit16 = 0;
    }
}

bool ieee80211_pm_tx_null_process(bool sleep, bool mcs, uint32_t arg2)
{
    struct esf_buf *eb;

    if (pm_is_sending_keep_alive()) {
        struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_STA];

        if (!vap) {
            WIFI_LOGD(68, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "pm tx null stop: sta not start");
            return false;
        }

        struct ieee80211_node *ni = vap->iv_bss;

        if (ni && ni->ni_bss_max_idle_protected && (vap->iv_flags & IEEE80211_F_PRIVACY) && !ni->byte36) {
            eb = ieee80211_encap_keep_alive_data(sleep);
            if (eb)
                goto transmit;
        }
    }

    eb = ieee80211_encap_null_data(sleep, mcs, arg2, 0);
transmit:
    if (eb) {
        eb->txinfo->flags |= BIT(5);

        return ppTxPkt(eb, 1) == 0;
    }

    return false;
}

uint8_t *ieee80211_vnd_ie_set(uint8_t *frm, wifi_vendor_ie_type_t type)
{
    struct wifi_vendor_ie *ie;

    if (!frm || type > 5)
        return frm;

    ie = g_ic.ic_vendor_ie[type][0];
    if (ie && ie->data) {
        memcpy(frm, ie->data, ie->len);
        frm += g_ic.ic_vendor_ie[type][0]->len;
    }

    ie = g_ic.ic_vendor_ie[type][1];
    if (ie && ie->data) {
        memcpy(frm, ie->data, ie->len);
        frm += g_ic.ic_vendor_ie[type][1]->len;
    }

    return frm;
}

struct ieee80211_node *ieee80211_search_node(uint32_t ifx, const uint8_t *data, int *error);
bool ieee80211_amsdu_encap_check(struct esf_buf *head, struct esf_buf *next)
{
    const uint8_t *destination = (const uint8_t *)head->desc->buf;
    uint32_t ifx;
    struct ieee80211_node *ni;
    int error;

    if (head->bit13)
        destination += 8;
    const uint8_t *data = (const uint8_t *)next->desc->buf;
    const uint8_t *next_destination = data;

    if (next->bit13)
        next_destination += 8;
    ifx = next->txinfo->ifidx;
    if (ifx != head->txinfo->ifidx)
        return false;
    ni = ieee80211_search_node(ifx, data, &error);
    if (!ni)
        return false;
    if (ifx && memcmp(destination, next_destination, 6))
        return false;
    uint32_t tid = ieee80211_classify(ni, next);

    return head->txinfo->tid == tid;
}

void ieee80211_encap_amsdu(struct esf_buf **ebp)
{
    if (!g_wifi_menuconfig.amsdu_tx_enable)
        return;

    struct esf_buf *eb = *ebp;

    if (!ieee80211_amsdu_send_check(eb))
        return;

    struct ieee80211_tx_cacheq amsdu = { NULL, &amsdu.stqh_first };
    uint16_t len = roundup2(eb->payload_len + 8, 4);
    uint16_t last_len = 0;
    uint16_t count = 1;
    struct esf_buf *next;

    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    next = s_tx_cacheq.stqh_first;
    while (next) {
        if (count == 3 || !ieee80211_amsdu_length_check(next, len))
            break;

        struct esf_buf *following;

        if (!ieee80211_amsdu_encap_check(eb, next)) {
            following = next->next;
        } else {
            last_len = next->payload_len;
            count++;
            len += roundup2(last_len + 8, 4);
            following = next->next;

            struct esf_buf *prev = s_tx_cacheq.stqh_first;

            if (prev == next) {
                if (!(s_tx_cacheq.stqh_first = s_tx_cacheq.stqh_first->next))
                    s_tx_cacheq.stqh_last = &s_tx_cacheq.stqh_first;
            } else {
                struct esf_buf *cur;

                while ((cur = prev->next) != next)
                    prev = cur;
                if (!(prev->next = cur->next))
                    s_tx_cacheq.stqh_last = &prev->next;
            }
            next->next = NULL;
            *amsdu.stqh_last = next;
            amsdu.stqh_last = &next->next;
            if (!(eb->txinfo->flags & PP_TXINFO_FLAG_BIT15)) {
                ieee80211_amsdu_adjust_head((uint8_t *)eb->desc->buf - 8, eb);
                eb->txinfo->flags |= PP_TXINFO_FLAG_BIT15;
            }
        }
        next = following;
    }
    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);

    if (!(eb->txinfo->flags & PP_TXINFO_FLAG_BIT15))
        return;

    memmove((uint8_t *)eb->desc->buf + sizeof(struct ether_header), eb->desc->buf, eb->payload_len);

    uint16_t offset = eb->payload_len;

    eb->desc->buf = (void *)((uint8_t *)eb->desc->buf + sizeof(struct ether_header));
    while ((next = amsdu.stqh_first)) {
        ieee80211_amsdu_adjust_head((uint8_t *)eb->desc->buf + offset, next);
        memcpy((uint8_t *)eb->desc->buf + offset + 22, (uint8_t *)next->desc->buf + 22, next->payload_len - 22);
        offset += next->payload_len;
        amsdu.stqh_first = next->next;
        if (!amsdu.stqh_first)
            amsdu.stqh_last = &amsdu.stqh_first;
        ieee80211_recycle_cache_eb(next);
    }

    len -= roundup2(last_len, 4) - last_len;
    eb->payload_len = len;
    if (eb->desc)
        eb->desc->size = len + 46;
}

static void ieee80211_check_beacon_probe_head(struct ieee80211com *ic)
{
    struct wifi_appie *head = ic->ic_appie_beacon_probe_head;

    if (!head) {
        WIFI_LOGW(23, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6), "hosted beacon/probe head not set by host\n");
        return;
    }

    if (head->ie_len <= 2 || head->ie_data[2] != 0)
        WIFI_LOGW(24, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6),
                  "hosted head len=%d does not start at capinfo+SSID (elem=%d)\n",
                  head->ie_len, head->ie_len > 2 ? head->ie_data[2] : -1);
}

__attribute__((weak)) struct esf_buf *ieee80211_alloc_proberesp(struct ieee80211_node *ni, int legacy)
{
    uint8_t *frm;
    uint16_t pktlen, head_len, tail_len, app_len;
    int lora_len, vendor_len;
    struct esf_buf *eb;

    NET80211_ASSERT(45, ni && ni->ni_vap, "ieee80211_output.c", 4814);
    ieee80211_check_beacon_probe_head(&g_ic);
    lora_len = ieee80211_vnd_lora_ie_size(WIFI_VND_IE_TYPE_PROBE_RESP);
    vendor_len = ieee80211_vnd_ie_size(WIFI_VND_IE_TYPE_PROBE_RESP);
    head_len = 10;
    if (g_ic.ic_appie_beacon_probe_head)
        head_len += g_ic.ic_appie_beacon_probe_head->ie_len;
    tail_len = g_ic.ic_appie_beacon_probe_tail ? g_ic.ic_appie_beacon_probe_tail->ie_len : 0;
    app_len = g_ic.ic_appie_probe_resp ? g_ic.ic_appie_probe_resp->ie_len : 0;
    pktlen = lora_len + vendor_len + head_len + tail_len + app_len;
    eb = ieee80211_getmgtframe(&frm, sizeof(struct ieee80211_frame), pktlen);
    if (!eb)
        return NULL;

    eb->prefix_len = sizeof(struct ieee80211_frame);
    memset(frm, 0, 8);
    frm += 8;
    *(uint16_t *)frm = g_wifi_nvs->beacon_interval;
    frm += 2;
    frm = ieee80211_add_beacon_probe_head_app_ies(frm, &g_ic);
    frm = ieee80211_add_beacon_probe_tail_app_ies(frm, &g_ic);
    frm = ieee80211_add_probe_resp_app_ies(frm, &g_ic);
    frm = ieee80211_vnd_lora_ie_set(frm, WIFI_VND_IE_TYPE_PROBE_RESP);
    frm = ieee80211_vnd_ie_set(frm, WIFI_VND_IE_TYPE_PROBE_RESP);
    eb->prefix_len = sizeof(struct ieee80211_frame);
    eb->payload_len = frm - ((uint8_t *)eb->desc->buf + sizeof(struct ieee80211_frame));
    NET80211_ASSERT(46, eb->payload_len <= pktlen, "ieee80211_output.c", 4864);

    return eb;
}

void ieee80211_send_setup(struct ieee80211_node *ni, struct esf_buf *eb,
                         int type, int tid, const uint8_t *sa,
                         const uint8_t *da, const uint8_t *bssid);
int ieee80211_send_nulldata(struct ieee80211_node *ni)
{
    uint8_t *frm = NULL;
    uint8_t source[6];
    struct esf_buf *eb;

    if (!ni || !ni->ni_vap) {
        WIFI_LOGE(16, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(11),
                  "%s %d\n", "ieee80211_output.c", 1777);
        while (1) {
        }
    }
    struct ieee80211vap *vap = ni->ni_vap;

    wifi_get_macaddr(vap != g_ic.ic_vap[WIFI_IF_STA], source);
    eb = ieee80211_getmgtframe(&frm, sizeof(struct ieee80211_frame), 0);
    if (!eb) {
        WIFI_LOGW(17, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6), "m f null\n");
        return 1;
    }
    struct ieee80211_frame *wh = (void *)eb->desc->buf;

    memset(wh, 0, sizeof(*wh));
    struct esf_dma_desc *desc = eb->desc;

    eb->prefix_len = sizeof(*wh);
    eb->payload_len = 0;
    desc->owner = 1;
    desc->eof = 1;
    desc->sosf = 0;
    desc->length = sizeof(*wh);
    ieee80211_send_setup(ni, eb, IEEE80211_FC0_TYPE_DATA | IEEE80211_FC0_SUBTYPE_NODATA,
                         16, ic_get_addr(WIFI_IF_AP)->addr, vap->iv_bssid, source);
    ieee80211_set_tx_desc(ni, eb, 7, 8, 0);
    wh->i_fc[1] &= ~0x10;
    if (chm_is_at_home_channel())
        return ic_tx_pkt(eb);
    eb->next = NULL;
    *g_ic.ic_pending_ebq.stqh_last = eb;
    g_ic.ic_pending_ebq.stqh_last = &eb->next;
    return 0;
}

WIFI_IRAM_SECTION(20) struct esf_buf *ieee80211_encap_esfbuf(struct ieee80211_node *ni, struct esf_buf *eb, int tid)
{
    int hdrsize;
    int ac = TID_TO_WME_AC(tid);
    struct ieee80211vap *vap;
    struct ieee80211_frame *wh;
    struct ieee80211_key *key;
    struct esf_tx_info *txinfo;
    struct ether_header eh;
    uint8_t myaddr[6];
    uint8_t *qos;
    int addqos;
    bool htc;
    int ivlen;
    uint16_t seqno;

    NET80211_ASSERT(21, ni && ni->ni_vap, "ieee80211_output.c", 2036);

    vap = ni->ni_vap;
    wifi_get_macaddr(vap != g_ic.ic_vap[WIFI_IF_STA], myaddr);

    struct esf_dma_desc *desc = eb->desc;
    uint8_t *data = (uint8_t *)desc->buf;

    memcpy(&eh, data, sizeof(eh));
    txinfo = eb->txinfo;
    if (!(txinfo->flags & PP_TXINFO_FLAG_BIT15)) {
        desc->buf = (void *)(data + sizeof(eh));
        eb->payload_len -= sizeof(eh);
    }

    if (vap->iv_ifidx == WIFI_IF_AP && IEEE80211_IS_MULTICAST(eh.ether_dhost))
        txinfo->flags |= PP_TXINFO_FLAG_BIT1;

    if ((ni->ni_flags & IEEE80211_NODE_QOS) && !(txinfo->flags & PP_TXINFO_FLAG_BIT1)) {
        addqos = 1;
        hdrsize = sizeof(struct ieee80211_qosframe);
    } else {
        addqos = 0;
        ac = WME_AC_VO;
        hdrsize = sizeof(struct ieee80211_frame);
    }

    txinfo->tx_format = 1;
    txinfo->he_flags.smpdu = 0;
    txinfo->tid = tid;

    htc = vap->iv_ifidx == WIFI_IF_STA && addqos && (ni->ni_htc_uph || ni->byte902) &&
          (((uint32_t)wifi_he_get_hetb_tid_bitmap() >> tid) & 1) && !(eb->txinfo->flags & PP_TXINFO_FLAG_BIT25);
    if (htc)
        hdrsize = sizeof(struct ieee80211_qosframe) + 4;

    eb->prefix_len = hdrsize;

    if (!(eb->txinfo->flags & PP_TXINFO_FLAG_BIT15)) {
        struct llc *llc;

        desc = eb->desc;
        desc->buf = (void *)((uint8_t *)desc->buf - sizeof(*llc));
        eb->payload_len += sizeof(*llc);
        if (eb->bit13)
            llc = (struct llc *)((uint8_t *)desc->buf + 8);
        else
            llc = (struct llc *)desc->buf;
        llc->llc_dsap = llc->llc_ssap = LLC_SNAP_LSAP;
        llc->llc_control = LLC_UI;
        if (g_ic.ic_mesh && eb->word28_bit16) {
            llc->llc_org_code[0] = 0x18;
            llc->llc_org_code[1] = 0xfe;
            llc->llc_org_code[2] = 0x34;
        } else {
            llc->llc_org_code[0] = 0;
            llc->llc_org_code[1] = 0;
            llc->llc_org_code[2] = 0;
        }
        llc->llc_ether_type = eh.ether_type;
    }

    eb->msdu_len = eb->payload_len;
    ivlen = g_ic.ic_mesh ? eb->payload_len : 0;

    key = NULL;
    if (vap->iv_flags & IEEE80211_F_PRIVACY) {
        if (ni->byte36 == 1 && (eb->txinfo->flags & PP_TXINFO_FLAG_BIT2))
            key = ieee80211_crypto_encap(ni, eb);
        else if (ni->ni_flags & IEEE80211_NODE_AUTH)
            key = ieee80211_crypto_encap(ni, eb);
    }

    if (g_ic.ic_mesh)
        ivlen = eb->payload_len - ivlen;

    ieee80211_align_eb(eb, hdrsize);

    if (eb->bit13)
        wh = (void *)((uint8_t *)eb->desc->buf + 8);
    else
        wh = (void *)eb->desc->buf;
    wh->i_fc[0] = IEEE80211_FC0_TYPE_DATA;
    wh->i_dur = 0;
    switch (vap->iv_ifidx) {
    case WIFI_IF_STA:
        wh->i_fc[1] = IEEE80211_FC1_DIR_TODS;
        memcpy(wh->i_addr1, ni->ni_macaddr, IEEE80211_ADDR_LEN);
        memcpy(wh->i_addr2, eh.ether_shost, IEEE80211_ADDR_LEN);
        memcpy(wh->i_addr3, eh.ether_dhost, IEEE80211_ADDR_LEN);
        break;
    case WIFI_IF_AP:
        wh->i_fc[1] = IEEE80211_FC1_DIR_FROMDS;
        memcpy(wh->i_addr1, eh.ether_dhost, IEEE80211_ADDR_LEN);
        memcpy(wh->i_addr2, myaddr, IEEE80211_ADDR_LEN);
        memcpy(wh->i_addr3, eh.ether_shost, IEEE80211_ADDR_LEN);
        break;
    default:
        ic_ebuf_recycle_tx(eb);
        return NULL;
    }

    qos = NULL;
    if (addqos) {
        qos = ((struct ieee80211_qosframe *)wh)->i_qos;
        qos[0] = tid & IEEE80211_QOS_TID;
        if (ni->ni_wme_ac[ac].byte6)
            qos[0] |= IEEE80211_QOS_ACKPOLICY_NOACK;
        qos[1] = 0;
        wh->i_fc[0] |= IEEE80211_FC0_SUBTYPE_QOS;
        if (eb->txinfo->flags & PP_TXINFO_FLAG_BIT15)
            qos[0] |= IEEE80211_QOS_AMSDU;
        if (htc)
            ieee80211_encap_esfbuf_htc(ni, eb, qos);

        txinfo = eb->txinfo;
        if (!(txinfo->flags & (PP_TXINFO_FLAG_BIT25 | PP_TXINFO_FLAG_BIT1))) {
            if (((ni->ni_flags & IEEE80211_NODE_AMPDU_TX) && (vap->iv_flags_ht & IEEE80211_FHT_AMPDU_TX)) ||
                ((ni->ni_flags & IEEE80211_NODE_HE) && (vap->word552 & 1))) {
                if ((ni->ni_flags & IEEE80211_NODE_HE) && (vap->word552 & 1)) {
                    txinfo->flags |= PP_TXINFO_FLAG_HE;
                    txinfo->tx_format = 6;
                    if (!eb->bit13) {
                        struct esf_dma_desc *head = eb->desc;

                        head->buf = (void *)((uint8_t *)head->buf - 8);
                        eb->prefix_len += 8;
                        eb->bit13 = 1;
                        head->length += 8;
                    }
                }

                if (!g_ic.ic_mesh || g_mesh_is_root) {
                    struct ieee80211_tx_ampdu *tap = ni->ni_tx_ampdu[tid];

                    if (tap && IEEE80211_AMPDU_RUNNING(tap)) {
                        if (((uint32_t)ni->ni_tx_ampdu_bitmap >> tid) & 1) {
                            uint32_t flags = txinfo->flags;

                            txinfo->flags = flags | PP_TXINFO_FLAG_BIT18;
                            if (!(txinfo->flags & PP_TXINFO_FLAG_HE) && !(flags & PP_TXINFO_FLAG_BIT24) &&
                                !eb->bit13) {
                                struct esf_dma_desc *head = eb->desc;

                                head->buf = (void *)((uint8_t *)head->buf - 8);
                                eb->prefix_len += 8;
                                eb->bit13 = 1;
                                head->length += 8;
                            }
                            eb->winsize = tap->txa_wnd;
                        }
                    } else if ((!tap || !IEEE80211_AMPDU_REQUESTED(tap)) && ieee80211_ampdu_enable(ni, tid) &&
                               g_wifi_menuconfig.ampdu_tx_enable && esp_test_tx_addba_request) {
                        ieee80211_ampdu_request(ni, tid);
                    }
                }
            }
        }
    }

    seqno = ni->ni_txseqs[tid]++;
    eb->seqno = seqno;
    txinfo = eb->txinfo;
    if (qos && !txinfo->ifidx && txinfo->format == 3) {
        qos[0] |= IEEE80211_QOS_QUEUE_SIZE;
        qos[1] = 0xff;
    }
    eb->half28 = seqno;
    wh->i_seq = seqno << IEEE80211_SEQ_SEQ_SHIFT;

    if (key) {
        uint8_t keyslot;

        wh->i_fc[1] |= IEEE80211_FC1_PROTECTED;
        txinfo->flags |= PP_TXINFO_FLAG_BIT0;
        keyslot = key->wk_keyix;
        if (vap == g_ic.ic_vap[WIFI_IF_AP])
            keyslot |= 0x40;
        txinfo->keyslot = keyslot;
        txinfo->key_type = key->wk_cipher->ic_cipher;
    } else {
        txinfo->key_type = 0;
    }

    ieee80211_set_tx_desc(ni, eb, tid, 8, 0);
    ieee80211_set_tx_pti(eb, ac == WME_AC_VO ? 10 : ac == WME_AC_VI ? 11 : ac == WME_AC_BK ? 13 : 12);

    if (vap == g_ic.ic_vap[WIFI_IF_AP])
        eb->txinfo->tx_cb_bitmap |= BIT(12);

    if (g_ic.ic_mesh && eb->word28_bit16) {
        struct mesh_hdr *mh;
        uint32_t optlen;
        bool unicast = false;

        eb->byte32 = ivlen;
        mh = (struct mesh_hdr *)((uint8_t *)eb->desc->buf + eb->prefix_len + sizeof(struct llc) + ivlen);
        optlen = g_mesh_topology == MESH_TOPO_TREE ? 28 : 33;
        txinfo = eb->txinfo;
        uint32_t flags = mh->flags;

        if ((flags & (BIT(27) | BIT(24))) == BIT(24) && (!(mh->dst[0] & 1) || (mh->byte0 & BIT(5)))) {
            if (memcmp(ieee80211_ethbroadcast, mh->dst, IEEE80211_ADDR_LEN)) {
                unicast = true;
                if (vap->iv_ifidx == WIFI_IF_AP)
                    txinfo->tx_cb_bitmap = BIT(11);
            }
        }
        if (!(flags & (BIT(15) | BIT(14))) &&
            (unicast || ((((flags & BIT(24)) && mh->len * 4 - optlen > 3) ||
                          ((flags & BIT(23)) && mh->len * 4 - optlen > 2)) &&
                         ((uint8_t *)mh)[optlen] == 4)))
            txinfo->tx_cb_bitmap |= BIT(10);
        txinfo->he_flags.smpdu = 1;
    }

    return eb;
}

WIFI_IRAM_SECTION(8) int ieee80211_output_process(void)
{
    int error = 0;
    struct esf_buf *ceb;
    struct esf_buf *eb;
    struct ieee80211_node *ni;
    struct ether_header *eh;
    struct esf_tx_info *txinfo;
    bool home;
    uint32_t ifx;
    uint32_t tid;

    home = chm_is_at_home_channel();
    if (g_ic.ic_pending_ebq.stqh_first && home)
        ieee80211_output_pending_eb();

    while (1) {
        g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
        ceb = s_tx_cacheq.stqh_first;
        if (ceb) {
            s_tx_cacheq.stqh_first = ceb->next;
            if (!s_tx_cacheq.stqh_first)
                s_tx_cacheq.stqh_last = &s_tx_cacheq.stqh_first;
        }
        g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
        if (!ceb)
            return 0;

        ifx = ceb->txinfo->ifidx;
        if (config_is_cache_tx_buf_enabled()) {

            WIFI_LOGV(9, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6),
                      "tx process: alloc static tx buf, pb=%p l=%d hdr=%d data=%d", (void *)ceb->word0,
                      ceb->payload_len + ceb->prefix_len, ceb->prefix_len, ceb->payload_len);
            ni = ieee80211_search_node(ifx, (const uint8_t *)ceb->desc->buf, &error);
            if (ni && is_wapi_alloc_tx_buf(ni))
                eb = ieee80211_wapi_alloc_tx_buf((uint8_t *)ceb->desc->buf, ceb->prefix_len + ceb->payload_len);
            else
                eb = ic_ebuf_alloc(ceb->desc->buf, WIFI_EB_TYPE_TX, ceb->payload_len + ceb->prefix_len);
            if (eb) {
                ieee80211_copy_eb_header(eb, ceb);
                ieee80211_recycle_cache_eb(ceb);
                if (s_encap_amsdu_func)
                    s_encap_amsdu_func(&eb);
            } else {
                g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
                ceb->next = s_tx_cacheq.stqh_first;
                if (!s_tx_cacheq.stqh_first)
                    s_tx_cacheq.stqh_last = &ceb->next;
                s_tx_cacheq.stqh_first = ceb;
                g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);

                return ESP_ERR_NO_MEM;
            }
        } else {
            eb = ceb;
        }

        if (eb->txinfo->flags & PP_TXINFO_FLAG_BIT14) {
            ieee80211_output_raw_process(ifx, eb);
            continue;
        }

        eh = (struct ether_header *)eb->desc->buf;
        ni = ieee80211_search_node(ifx, (const uint8_t *)eh, &error);
        if (!ni) {
            ic_ebuf_recycle_tx(eb);
            continue;
        }

        txinfo = eb->txinfo;
        if (!(txinfo->flags & PP_TXINFO_FLAG_BIT15)) {
            uint16_t type = __builtin_bswap16(eh->ether_type);

            if (type == ETHERTYPE_PAE || type == ETHERTYPE_WAI) {
                txinfo->flags |= 4;
                if (ifx == WIFI_IF_STA) {
                    if (type == ETHERTYPE_WAI) {
                        if (((uint8_t *)eh)[17] == 12)
                            txinfo->tx_cb_bitmap = 0x10000;
                    } else {
                        txinfo->tx_cb_bitmap = 8;
                    }
                }
            }
        }

        if (txinfo->tid == 15)
            tid = ieee80211_classify(ni, eb);
        else
            tid = txinfo->tid;
        eb = ieee80211_encap_esfbuf(ni, eb, tid);
        if (!eb)
            continue;

        if ((ni->ni_flags & IEEE80211_NODE_PWR_MGT) && ifx) {
            ieee80211_pwrsave(ni, eb);
            g_hmac_cnt.psq_tx++;
        } else if (home) {
            ppTxPkt(eb, 1);
        } else {
            eb->next = NULL;
            *g_ic.ic_pending_ebq.stqh_last = eb;
            g_ic.ic_pending_ebq.stqh_last = &eb->next;
        }
    }
}

struct esf_buf *ieee80211_encap_keep_alive_data(bool sleep)
{
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_STA];
    struct ieee80211_node *ni = vap ? vap->iv_bss : NULL;
    struct ieee80211_frame *wh;
    struct ether_header *eh;
    struct esf_dma_desc *desc;
    struct esf_buf *eb;
    uint8_t *buf;
    uint8_t source[6];

    wifi_get_macaddr(WIFI_IF_STA, source);
    if (!ni) {
        WIFI_LOGW(10, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6), "tx action vendor, bss is null");
        return NULL;
    }

    eb = ic_ebuf_alloc(NULL, 3, 54);
    if (!eb) {
        WIFI_LOGW(11, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6), "m f keep alive data for max idle\n");
        return NULL;
    }

    desc = eb->desc;
    buf = (uint8_t *)desc->buf;
    desc->buf = (void *)(buf + 40);
    desc->size -= 40;
    eb->payload_len -= 40;
    if (eb->bit13)
        eh = (struct ether_header *)(buf + 48);
    else
        eh = (struct ether_header *)(buf + 40);
    eh->ether_type = __builtin_bswap16(ETHERTYPE_IP);
    memcpy(eh->ether_dhost, ni->ni_macaddr, sizeof(eh->ether_dhost));
    memcpy(eh->ether_shost, source, sizeof(eh->ether_shost));
    eb = ieee80211_encap_esfbuf(ni, eb, 7);
    if (!eb)
        return NULL;

    if (eb->bit13)
        wh = (void *)((uint8_t *)eb->desc->buf + 8);
    else
        wh = (void *)eb->desc->buf;
    if (sleep) {
        wh->i_fc[1] |= IEEE80211_FC1_PWR_MGT;
        eb->txinfo->tx_cb_bitmap = 32;
    } else {
        eb->txinfo->tx_cb_bitmap = 64;
    }

    return eb;
}

static int ieee80211_rates_space(uint8_t nrates)
{
    if (nrates < IEEE80211_RATE_SIZE) {
        uint8_t ie_len = nrates + 2;

        return ie_len;
    }
    return IEEE80211_RATE_SIZE + 2;
}

int ieee80211_send_probereq(struct ieee80211_node *ni, const uint8_t *source, const uint8_t *destination,
                            const uint8_t *bssid, const uint8_t *ssid, uint8_t ssid_len, uint32_t tx_cb_id,
                            uint32_t arg7)
{
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_STA];
    const struct ieee80211_channel *chan;
    const struct ieee80211_rateset *rs;
    struct esf_dma_desc *desc;
    struct esf_buf *eb;
    uint8_t *frm;
    int dsparams_len = 0;
    int lora_len;
    int vnd_len;
    int ie_len;
    int mesh_len;
    int user_len;

    reset_cs_thres();
    chan = chm_get_chan_info(chm_get_current_channel()->chan);
    if (chan && (chan->ic_flags & 0x80))
        dsparams_len = 3;

    lora_len = ieee80211_vnd_lora_ie_size(WIFI_VND_IE_TYPE_PROBE_REQ);
    vnd_len = ieee80211_vnd_ie_size(WIFI_VND_IE_TYPE_PROBE_REQ);
    ie_len = 2 + IEEE80211_NWID_LEN + dsparams_len +
              ieee80211_rates_space(vap->iv_nrates) +
              (vap->iv_nrates > IEEE80211_RATE_SIZE ? vap->iv_nrates - IEEE80211_RATE_SIZE + 2 : 0) +
              (g_ic.ic_appie96 ? g_ic.ic_appie96->ie_len : 0) + (g_ic.ic_appie[5] ? g_ic.ic_appie[5]->ie_len : 0) +
              (g_ic.ic_appie[0] ? g_ic.ic_appie[0]->ie_len : 0);
    mesh_len = g_ic.ic_mesh ? 71 : 0;
    user_len = g_ic.ic_user_ie[1] && g_ic.ic_user_ie[1]->data ? g_ic.ic_user_ie[1]->len + 10 : 0;
    eb = ieee80211_getmgtframe(&frm, sizeof(struct ieee80211_frame), lora_len + vnd_len + ie_len + mesh_len + user_len);
    if (!eb) {
        WIFI_LOGW(26, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6), "m f probe req l=%d\n",
                  g_ic.ic_appie96 ? g_ic.ic_appie96->ie_len : 0);
        return 1;
    }

    eb->prefix_len = sizeof(struct ieee80211_frame);
    rs = &vap->iv_rateset;
    frm = ieee80211_add_ssid(frm, ssid, ssid_len);
    frm = ieee80211_add_rates(frm, rs);
    frm = ieee80211_add_xrates(frm, rs);
    frm = ieee80211_add_probe_req_ies(frm, &g_ic);
    if (g_ic.ic_appie96)
        frm = add_appie(frm, g_ic.ic_appie96);
    if (g_ic.ic_appie[5])
        frm = add_appie(frm, g_ic.ic_appie[5]);
    frm = ieee80211_add_dsparams(frm, chan);
    if (g_ic.ic_mesh)
        frm = esp_mesh_quick_funcs.callback60(frm, source);
    if (g_ic.ic_user_ie[1] && g_ic.ic_user_ie[1]->data)
        frm = ieee80211_add_ie_vendor_esp_manufacturer(frm, g_ic.ic_user_ie[1]->oui, g_ic.ic_user_ie[1]->data,
                                                       g_ic.ic_user_ie[1]->len);
    frm = ieee80211_vnd_lora_ie_set(frm, WIFI_VND_IE_TYPE_PROBE_REQ);
    frm = ieee80211_vnd_ie_set(frm, WIFI_VND_IE_TYPE_PROBE_REQ);

    desc = eb->desc;
    eb->payload_len = frm - ((uint8_t *)desc->buf + eb->prefix_len);
    desc->owner = 1;
    desc->eof = 1;
    desc->sosf = 0;
    desc->length = eb->prefix_len + eb->payload_len;
    ieee80211_send_setup(ni, eb, IEEE80211_FC0_SUBTYPE_PROBE_REQ, 16, source, destination, bssid);
    ieee80211_set_tx_desc(ni, eb, 7, 0x30, arg7);
    ieee80211_set_tx_pti(eb, 5);
    eb->txinfo->word16_bit17 = arg7;
    eb->txinfo->tx_cb_bitmap = 1 << tx_cb_id;

    return ic_tx_pkt(eb);
}

int ieee80211_send_mgmt(struct ieee80211_node *ni, int type, int arg)
{
    struct esf_buf *eb;
    uint32_t event = 6;

    if (!ni || !ni->ni_vap) {
        WIFI_LOGE(38, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(11),
                  "%s %d\n", "ieee80211_output.c", 4449);
        while (1) {
        }
    }
    switch (type) {
    case IEEE80211_FC0_SUBTYPE_AUTH:
        eb = ieee80211_auth_construct(ni, arg);
        break;
    case IEEE80211_FC0_SUBTYPE_DEAUTH:
        eb = ieee80211_deauth_construct(ni, arg);
        event = 7;
        break;
    case 0:
    case 32:
        if (g_ic.byte640) {
            g_ic.byte640 = 0;
            type = 32;
        }
        eb = ieee80211_assoc_req_construct(ni, type);
        break;
    case 16:
    case 48:
        eb = ieee80211_assoc_resp_construct(ni, arg);
        if (arg)
            ni->ni_flags &= ~(1u << 25);
        break;
    case IEEE80211_FC0_SUBTYPE_DISASSOC:
        eb = ieee80211_disassoc_construct(ni, arg);
        event = 7;
        break;
    default:
        goto fail;
    }
    if (!eb)
        goto fail;
    ieee80211_set_tx_desc(ni, eb, 7, 0, 0);
    ieee80211_set_tx_pti(eb, event);
    return ieee80211_mgmt_output(ni, eb, type);

fail:
    ic_ebuf_recycle_tx(NULL);
    return 1;
}

int ieee80211_send_mgmt_internal(wifi_interface_t ifx, const uint8_t *data, uint32_t len)
{
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_AP];
    struct ieee80211_node *ni;
    struct ieee80211_frame *wh;
    struct esf_buf *eb;
    uint8_t *frm;
    uint32_t body_len;
    uint8_t subtype;
    uint8_t category = 0;
    int trailer = 0;
    struct ieee80211_node *sta = NULL;
    bool protect = false;
    int robust;
    int tid = 7;
    int ret;

    if (!vap || !data || len < sizeof(struct ieee80211_frame))
        return -1;

    if (vap->iv_ifidx != WIFI_IF_AP) {
        WIFI_LOGI(42, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "%s: is only supported for softAP mode", __func__);
        return -1;
    }

    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    ni = vap->iv_aid_node[0];
    if (!ni) {
        g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
        return -1;
    }

    body_len = len - sizeof(struct ieee80211_frame);
    subtype = data[0] & IEEE80211_FC0_SUBTYPE_MASK;
    if (subtype == IEEE80211_FC0_SUBTYPE_ACTION && body_len)
        category = data[sizeof(struct ieee80211_frame)];
    robust = ieee80211_is_robust_mgmt_frm(subtype, category);
    if (robust) {
        if (data[4] & 1) {
            if (g_ic.ap_group_mgmt_cipher == MGMT_GROUP_CIPHER_BIP_CMAC_128)
                trailer = 18;
            else
                trailer = 26;
        } else {
            robust = 0;
            sta = cnx_node_search(data + 4);
            if (sta) {
                struct ieee80211_key *key;

                protect = sta->byte764;
                if (protect) {
                    key = g_ic.ic_keys[sta->ni_ucastkey_idx];
                    if ((sta->ni_flags & 1) && key) {
                        uint8_t cipher = sta->ni_pairwise_cipher;

                        if (!cipher && key->wk_cipher)
                            cipher = key->wk_cipher->ic_cipher == WIFI_CIPHER_GCMP ? WIFI_CIPHER_TYPE_GCMP :
                                                                                     WIFI_CIPHER_TYPE_CCMP;
                        trailer = ieee80211_get_cipher_mic_len(cipher);
                    } else {
                        protect = false;
                    }
                }
            }
        }
    }

    eb = ieee80211_getmgtframe(&frm, protect ? sizeof(struct ieee80211_frame) + IEEE80211_CCMP_HDR_LEN :
                                               sizeof(struct ieee80211_frame), trailer + body_len);
    if (!eb) {
        WIFI_LOGE(43, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6), "m f mgmt NULL\n");
        g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
        return -1;
    }

    memcpy(eb->desc->buf, data, sizeof(struct ieee80211_frame));
    if (body_len)
        memcpy(frm, data + sizeof(struct ieee80211_frame), body_len);
    eb->payload_len = body_len;
    eb->prefix_len = sizeof(struct ieee80211_frame);
    eb->txinfo->ifidx = ifx;
    ieee80211_set_tx_desc(ni, eb, tid, 0, 0);
    if (eb->half36 & 0x2000)
        wh = (struct ieee80211_frame *)((uint8_t *)eb->desc->buf + 8);
    else
        wh = (struct ieee80211_frame *)eb->desc->buf;
    if (wh->i_fc[0] == IEEE80211_FC0_SUBTYPE_BEACON || wh->i_fc[0] == IEEE80211_FC0_SUBTYPE_PROBE_RESP)
        ieee80211_set_tx_pti(eb, 4);
    else if (wh->i_fc[0] == IEEE80211_FC0_SUBTYPE_ASSOC_RESP || wh->i_fc[0] == IEEE80211_FC0_SUBTYPE_AUTH)
        ieee80211_set_tx_pti(eb, 6);
    else if (wh->i_fc[0] == IEEE80211_FC0_SUBTYPE_ACTION)
        ieee80211_set_tx_pti(eb, 8);
    else if (wh->i_fc[0] == IEEE80211_FC0_SUBTYPE_DEAUTH)
        ieee80211_set_tx_pti(eb, 7);

    wh->i_seq = ni->ni_txseqs[tid]++ << IEEE80211_SEQ_SEQ_SHIFT;
    if (wh->i_addr1[0] & 1)
        eb->txinfo->flags |= PP_TXINFO_FLAG_BIT1 | PP_TXINFO_FLAG_BIT10;

    if (protect) {
        wh->i_fc[1] |= IEEE80211_FC1_PROTECTED;
        ieee80211_setup_robust_mgmtframe(sta, eb);
    } else if (robust && add_mic_ie_bip(eb)) {
        ic_ebuf_recycle_tx(eb);
        g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
        return -1;
    }

    eb->txinfo->flags |= PP_TXINFO_FLAG_BIT14;
    eb->txinfo->tx_cb_bitmap = 4;
    ret = ieee80211_output_raw_process(ifx, eb);
    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);

    return ret;
}

int ieee80211_send_proberesp(struct ieee80211_node *ni, const uint8_t *destination, int legacy)
{
    uint8_t source[6];
    struct esf_buf *eb;

    if (!ni || !ni->ni_vap) {
        WIFI_LOGE(47, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(11),
                  "%s %d\n", "ieee80211_output.c", 5167);
        while (1) {
        }
    }
    wifi_get_macaddr(ni->ni_vap != g_ic.ic_vap[WIFI_IF_STA], source);
    eb = ieee80211_alloc_proberesp(ni, legacy);
    if (!eb)
        return 1;
    struct esf_dma_desc *desc = eb->desc;
    uint32_t length = eb->payload_len + eb->prefix_len;

    desc->owner = 1;
    desc->eof = 1;
    desc->sosf = 0;
    desc->length = length;
    ieee80211_send_setup(ni, eb, IEEE80211_FC0_SUBTYPE_PROBE_RESP, 16,
                         source, destination, source);
    ieee80211_set_tx_desc(ni, eb, 7, 16, 1);
    if (chm_is_at_home_channel())
        return ic_tx_pkt(eb);
    ic_ebuf_recycle_tx(eb);
    return 0;
}

uint8_t *chm_get_home_channel(void);

__attribute__((weak)) void ieee80211_beacon_construct(struct esf_buf *eb, uint8_t *frm,
                                                      struct ieee80211_beacon_offsets *bo,
                                                      struct ieee80211_node *ni)
{
    struct ieee80211vap *vap = ni->ni_vap;

    memset(bo, 0, sizeof(*bo));
    memset(frm, 0, 8);
    *(uint16_t *)(frm + 8) = g_wifi_nvs->beacon_interval;
    frm += 10;
    frm = ieee80211_add_beacon_probe_head_app_ies(frm, &g_ic);
    frm = ieee80211_add_dsparams(frm, chm_get_chan_info(*chm_get_home_channel()));
    bo->bo_tim = frm;
    if (vap->iv_ifidx == WIFI_IF_AP) {
        frm[0] = 5;
        frm[1] = 6;
        frm[2] = 0;
        uint8_t period = g_wifi_nvs->ap_dtim_period;

        if (g_ic.ic_mesh)
            period = 1;
        frm[3] = period;
        frm[4] = 0;
        frm[5] = 0;
        frm[6] = 0;
        frm[7] = 0;
        frm += 8;
        bo->bo_tim_len = 1;
    }
    bo->bo_tim_trailer = frm;
    frm = ieee80211_add_beacon_probe_tail_app_ies(frm, &g_ic);
    frm = ieee80211_add_beacon_app_ies(frm, &g_ic);
    frm = ieee80211_vnd_lora_ie_set(frm, WIFI_VND_IE_TYPE_BEACON);
    frm = ieee80211_vnd_ie_set(frm, WIFI_VND_IE_TYPE_BEACON);
    bo->bo_tim_trailer_len = frm - bo->bo_tim_trailer;
    eb->payload_len = frm - ((uint8_t *)eb->desc->buf + eb->prefix_len);
}

_Static_assert(offsetof(struct if_ctrl, addr) == 0, "interface address");
_Static_assert(sizeof(struct if_ctrl) == 10, "interface state");

bool hostap_query_mac_in_list(const uint8_t *mac, int type);
int hostap_add_in_mac_list(const uint8_t *mac, int type);

int ieee80211_send_deauth_no_bss(struct ieee80211_node *ni, const uint8_t *destination, uint16_t reason)
{
    uint8_t source[6];
    struct esf_buf *eb;

    if (hostap_query_mac_in_list(destination, 0)) {
        WIFI_LOGW(49, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3),
                  "no need to send deauth when softap is sending deauth");
        return 1;
    }
    if (!ni || !ni->ni_vap) {
        WIFI_LOGE(50, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(11),
                  "%s %d\n", "ieee80211_output.c", 5268);
        while (1) {
        }
    }
    wifi_get_macaddr(ni->ni_vap != g_ic.ic_vap[WIFI_IF_STA], source);
    eb = ieee80211_alloc_deauth(ni, (void *)destination, reason);
    if (!eb)
        return 1;
    struct esf_dma_desc *desc = eb->desc;
    uint16_t header_len = eb->prefix_len;
    uint16_t payload_len = eb->payload_len;
    uint32_t length = payload_len + header_len;

    desc->owner = 1;
    desc->eof = 1;
    desc->sosf = 0;
    desc->length = length;
    ieee80211_send_setup(ni, eb, IEEE80211_FC0_SUBTYPE_DEAUTH, 16,
                         source, destination, source);
    ieee80211_set_tx_desc(ni, eb, 7, 16, 0);
    eb->txinfo->tx_cb_bitmap |= 4;
    hostap_add_in_mac_list(destination, 0);
    if (chm_is_at_home_channel())
        return ic_tx_pkt(eb);
    eb->next = NULL;
    *g_ic.ic_pending_ebq.stqh_last = eb;
    g_ic.ic_pending_ebq.stqh_last = &eb->next;
    return 0;
}

int ieee80211_add_node(wifi_interface_t ifx, const uint8_t *mac, uint16_t aid, const uint8_t *rates,
                       const uint8_t *htcap, const uint8_t *arg5, const uint8_t *arg6, bool pmf)
{
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_AP];
    struct ieee80211_node *ni;
    int ht;

    if (!vap || !mac)
        return -1;

    if (vap->iv_ifidx != WIFI_IF_AP) {
        WIFI_LOGI(40, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "%s: is only supported for softAP mode", __func__);
        return -1;
    }

    ni = cnx_node_search(mac);
    if (!ni) {
        ni = cnx_node_alloc(mac);
        if (!ni) {
            WIFI_LOGI(41, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "max connection reached, not able to add node");
            ieee80211_send_deauth_no_bss(vap->iv_aid_node[0], mac, IEEE80211_REASON_ASSOC_TOOMANY);
            return -1;
        }
    }

    ni->byte764 = pmf;
    ni->ni_associd = aid;
    ni->ni_channel.chan = vap->iv_channel.chan;
    ni->ni_channel.second = 0;
    if (htcap) {
        ni->ni_flags |= IEEE80211_NODE_HT;
        ieee80211_ht_node_init(ni);
        ieee80211_ht_updatehtcap(ni, htcap);
        ht = 1;
    } else {
        ieee80211_update_channel(&ni->ni_channel);
        ht = 0;
    }

    if (vap->iv_flags & IEEE80211_F_WME)
        ni->ni_flags |= IEEE80211_NODE_QOS;
    ieee80211_setup_rates(ni, rates, NULL, 15);
    ieee80211_setup_phy_mode(ni, ht, 0, 0);
    if (ni->ni_associd) {
        uint16_t map = g_ic.half436;

        g_ic.half436 = map | 1 << ni->ni_associd;
    }
    ic_set_sta(1, ni);
    ni->byte36 = 1;
    g_osi_funcs_p->_timer_disarm(ni->timer316);
    g_osi_funcs_p->_timer_done(ni->timer316);
    g_osi_funcs_p->_timer_setfn(ni->timer316, (void (*)(void *))hostap_handle_timer, ni);

    return 0;
}

struct esf_buf *ieee80211_beacon_alloc(struct ieee80211_node *ni,
                                     struct ieee80211_beacon_offsets *bo)
{
    uint8_t broadcast[6] = { 255, 255, 255, 255, 255, 255 };
    uint8_t destination[6];
    uint8_t source[6];
    uint8_t *frm;
    int pktlen;
    struct esf_buf *eb;

    NET80211_ASSERT(63, ni && ni->ni_vap, "ieee80211_output.c", 5734);
    ieee80211_check_beacon_probe_head(&g_ic);
    pktlen = 18;
    if (g_ic.ic_appie_beacon_probe_head)
        pktlen += g_ic.ic_appie_beacon_probe_head->ie_len;
    int dsparams_len = chm_get_band_from_chan(*chm_get_home_channel()) == WIFI_BAND_2G ? 3 : 0;

    pktlen += dsparams_len;
    uint32_t tail_len = g_ic.ic_appie_beacon_probe_tail ? g_ic.ic_appie_beacon_probe_tail->ie_len : 0;

    pktlen += tail_len;
    uint32_t app_len = g_ic.ic_appie_beacon ? g_ic.ic_appie_beacon->ie_len : 0;

    pktlen += app_len;
    pktlen += ieee80211_vnd_lora_ie_size(WIFI_VND_IE_TYPE_BEACON);
    pktlen += ieee80211_vnd_ie_size(WIFI_VND_IE_TYPE_BEACON);
    eb = ieee80211_getbcnframe(&frm, sizeof(struct ieee80211_frame), pktlen);
    if (!eb) {
        WIFI_LOGW(64, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6),
                  "m f beacon l=%d\n", pktlen);
    } else {
        eb->prefix_len = sizeof(struct ieee80211_frame);
        ieee80211_beacon_construct(eb, frm, bo, ni);
        NET80211_ASSERT(65, eb->payload_len <= pktlen, "ieee80211_output.c", 5773);

        struct esf_dma_desc *desc = eb->desc;
        uint16_t length = eb->payload_len + eb->prefix_len;

        desc->owner = 1;
        desc->eof = 1;
        desc->sosf = 0;
        desc->length = length;
        memcpy(destination, broadcast, sizeof(destination));
        wifi_get_macaddr(WIFI_IF_AP, source);
        ieee80211_send_setup(ni, eb, 128, 16, source, destination, source);
        ieee80211_set_tx_desc(ni, eb, 7, 16, 0);
        ieee80211_set_tx_pti(eb, 4);
        eb->txinfo->tx_cb_bitmap = 16;
    }

    return eb;
}

struct esf_buf *ieee80211_encap_null_data(bool sleep, bool qos_req, uint32_t arg2, int htc_req)
{
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_STA];
    uint8_t *frm = NULL;
    struct ieee80211_node *ni;
    struct esf_buf *eb;
    size_t len = sizeof(struct ieee80211_frame);
    bool qos = false;
    int htc = 0;

    if (!vap)
        return NULL;

    ni = vap->iv_bss;
    if (!ni)
        return NULL;

    if (ni->ni_vap != vap) {
        WIFI_LOGW(66, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6), "tx null, bss_conn is null");
        return NULL;
    }

    if ((ni->ni_flags & BIT(21)) || !(ni->ni_vap->word552 & 1)) {
        qos = qos_req;
        htc = htc_req;
        if (qos) {
            if (ni->ni_htc_uph) {
                len = sizeof(struct ieee80211_frame) + 2 + 4;
            } else {
                len = sizeof(struct ieee80211_frame) + 2;
            }
        }
    }

    eb = ieee80211_getmgtframe(&frm, len, 0);
    if (!eb) {
        WIFI_LOGW(67, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6), "m f null\n");
        return NULL;
    }

    uint8_t *buf = (uint8_t *)eb->desc->buf;

    memset(buf, 0, len);

    struct esf_dma_desc *desc = eb->desc;

    eb->prefix_len = len;
    eb->payload_len = 0;
    desc->owner = 1;
    desc->eof = 1;
    desc->sosf = 0;
    desc->length = len;

    int type = qos ? IEEE80211_FC0_TYPE_DATA | IEEE80211_FC0_SUBTYPE_QOS_NULL
                   : IEEE80211_FC0_TYPE_DATA | IEEE80211_FC0_SUBTYPE_NODATA;
    int tid = qos ? 7 : 16;

    ieee80211_send_setup(ni, eb, type, tid, ic_get_addr(WIFI_IF_STA)->addr, ni->ni_macaddr, ni->ni_macaddr);

    struct esf_tx_info *txinfo = eb->txinfo;

    if (qos) {
        txinfo->flags |= PP_TXINFO_FLAG_HE;
        txinfo->tx_format = 6;
        if (!eb->bit13) {
            struct esf_dma_desc *head = eb->desc;

            head->buf = (void *)((uint8_t *)head->buf - 8);
            eb->prefix_len += 8;
            eb->bit13 = 1;
            head->length += 8;
        }
        txinfo->he_flags.qos_null = 1;
        txinfo->he_flags.smpdu = 1;

        struct ieee80211_tx_ampdu *tap = ni->ni_tx_ampdu[7];

        if (tap && (tap->txa_flags & IEEE80211_AGGR_RUNNING) && ((ni->ni_tx_ampdu_bitmap >> 7) & 1))
            eb->winsize = tap->txa_wnd;
        buf[24] = 7;
        buf[25] = 0;
        if (htc)
            ieee80211_encap_esfbuf_htc(ni, eb, buf + 24);
    } else {
        txinfo->he_flags.qos_null = 0;
    }

    ieee80211_set_tx_desc(ni, eb, 7, 8, 0);
    ieee80211_set_tx_pti(eb, 9);

    if (sleep) {
        buf[1] |= IEEE80211_FC1_PWR_MGT;
        eb->txinfo->tx_cb_bitmap = htc ? eb->txinfo->tx_cb_bitmap : 32;
    } else {
        eb->txinfo->tx_cb_bitmap = htc ? eb->txinfo->tx_cb_bitmap : 64;
    }

    return eb;
}

int hostap_del_mac_info_from_list(const uint8_t *mac, int type);
void create_new_bss_for_sa_query_failed_sta(const uint8_t *mac);
void clear_ic_key(uint32_t idx);
void ic_del_key_all(uint32_t ifidx, uint32_t keep);
void offchan_send_action_tx_status(uint8_t ifx, uint32_t status);
void ieee80211_sta_tx_disconnect_cb(void);

void ieee80211_tx_mgt_cb(struct esf_buf *eb)
{
    struct ieee80211_frame *wh = (void *)eb->desc->buf;

    if (eb->bit13)
        wh = (void *)((uint8_t *)wh + 8);
    if ((wh->i_fc[0] & IEEE80211_FC0_TYPE_MASK) != IEEE80211_FC0_TYPE_MGT)
        return;
    uint8_t subtype = wh->i_fc[0] & IEEE80211_FC0_SUBTYPE_MASK;

    if (eb->txinfo->ifidx &&
        (subtype == IEEE80211_FC0_SUBTYPE_DISASSOC || subtype == IEEE80211_FC0_SUBTYPE_DEAUTH)) {
        if (!g_ic.ic_vap[WIFI_IF_AP])
            return;
        if (subtype == IEEE80211_FC0_SUBTYPE_DEAUTH && hostap_query_mac_in_list(wh->i_addr1, 0))
            hostap_del_mac_info_from_list(wh->i_addr1, 0);
        if (wh->i_addr1[0] & 1) {
            struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_AP];

            for (int aid = 1; aid <= g_wifi_nvs->ap_max_connection; aid++) {
                struct ieee80211_node *ni;

                if (aid <= IEEE80211_AID_NODE_MAX)
                    ni = vap->iv_aid_node[aid];
                else
                    ni = vap->iv_aid_node_ext[aid - IEEE80211_AID_NODE_MAX - 1];
                if (ni)
                    cnx_node_leave(ni);
            }
        } else {
            struct ieee80211_node *ni = cnx_node_search(wh->i_addr1);

            if (ni)
                cnx_node_leave(ni);
        }
        if (subtype == IEEE80211_FC0_SUBTYPE_DISASSOC && hostap_query_mac_in_list(wh->i_addr1, 1)) {
            create_new_bss_for_sa_query_failed_sta(wh->i_addr1);
            hostap_del_mac_info_from_list(wh->i_addr1, 1);
        }
    }
    if (!eb->txinfo->ifidx &&
        (!g_ic.ic_vap[WIFI_IF_STA] || g_ic.ic_vap[WIFI_IF_STA]->byte320 == 6) &&
        (subtype == IEEE80211_FC0_SUBTYPE_DISASSOC || subtype == IEEE80211_FC0_SUBTYPE_DEAUTH)) {
        ic_clear_data_ifx_tx_queue(WIFI_IF_STA);
        if (g_ic.sta_pmf_enabled) {
            g_ic.sta_pmf_enabled = 0;
            g_ic.sta_mgmt_group_cipher = 0;
            if (g_ic.ic_vap[WIFI_IF_STA]) {
                WIFI_LOGD(15, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                          "connect status %d -> %d", g_ic.ic_vap[WIFI_IF_STA]->byte320, 0);
                g_ic.ic_vap[WIFI_IF_STA]->byte320 = 0;
            }
            ic_del_key_all(WIFI_IF_STA, g_ic.ic_mt_key_mask[0]);
            clear_ic_key(4);
            clear_ic_key(0);
            clear_ic_key(1);
        }
    }
    if (offchan_in_progress() && subtype == IEEE80211_FC0_SUBTYPE_ACTION)
        offchan_send_action_tx_status(eb->txinfo->ifidx, eb->txinfo->byte19 != 1);
    if (!eb->txinfo->ifidx &&
        (subtype == IEEE80211_FC0_SUBTYPE_DISASSOC || subtype == IEEE80211_FC0_SUBTYPE_DEAUTH))
        ieee80211_sta_tx_disconnect_cb();
}

WIFI_EXTRA_IRAM_SECTION(18) void ieee80211_align_eb(struct esf_buf *eb, uint32_t headroom)
{
    uint8_t *data = (uint8_t *)eb->desc->buf - headroom;
    int pad;

    eb->desc->buf = (union esf_buf_head *)data;
    pad = (uintptr_t)data % 4;
    if (pad) {
        memmove(data - pad, data, eb->prefix_len + eb->payload_len);
        eb->desc->buf = (union esf_buf_head *)((uint8_t *)eb->desc->buf - pad);
    }

    struct esf_dma_desc *desc = eb->desc;
    uint32_t len = eb->prefix_len + eb->payload_len;

    desc->owner = 1;
    desc->eof = 1;
    desc->sosf = 0;
    desc->length = len;
}

uint8_t *ieee80211_add_extcap(uint8_t *frm, struct ieee80211_node *ni)
{
    uint8_t element[14] = { 0 };
    bool present = false;

    if (!ni) {
        WIFI_LOGE(25, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(11),
                  "%s %d\n", "ieee80211_output.c", 3324);
        while (1) {
        }
    }

    struct ieee80211vap *vap = ni->ni_vap;
    if (vap == g_ic.ic_vap[WIFI_IF_AP] && ftm_is_responder_supported()) {
        element[10] = 0x40;
        present = true;
    }
    if (vap == g_ic.ic_vap[WIFI_IF_STA] && ftm_is_initiator_supported()) {
        element[10] |= 0x80;
        present = true;
    }
    if (g_ic.word580 & 1) {
        element[2] = 1;
        present = true;
    }
    if (vap == g_ic.ic_vap[WIFI_IF_AP] && g_ic.ap_bandwidth == 2) {
        element[2] = 1;
        present = true;
    }
    if (g_wifi_nvs->sta_btm_enabled) {
        element[4] = 8;
        present = true;
    }

    if (!(vap->word552 & 1) || !(ni->ni_flags & (1u << 21)) || !ieee80211_is_he_cipher()) {
        if (vap != g_ic.ic_vap[WIFI_IF_AP])
            goto append;
    }
    if (vap == g_ic.ic_vap[WIFI_IF_STA]) {
        element[2] |= 0x80;
        element[4] |= 0x40;
        element[11] = 0x20;
        present = true;
    }
append:
    if (!present)
        return frm;

    element[0] = 127;
    element[1] = sizeof(element) - 2;
    memcpy(frm, element, sizeof(element));
    return frm + sizeof(element);
}

int ieee80211_vnd_ie_size(wifi_vendor_ie_type_t type)
{
    struct wifi_vendor_ie *ie;
    int len = 0;

    if (type > 5)
        return 0;

    ie = g_ic.ic_vendor_ie[type][0];
    if (ie && ie->data)
        len = ie->len;

    ie = g_ic.ic_vendor_ie[type][1];
    if (ie && ie->data)
        len += ie->len;

    return len;
}

void ieee80211_send_setup(struct ieee80211_node *ni, struct esf_buf *eb, int type, int tid,
                          const uint8_t *source, const uint8_t *destination, const uint8_t *bssid)
{
    struct ieee80211_frame *wh = (struct ieee80211_frame *)eb->desc->buf;
    uint16_t sequence = 0;

    if (eb->bit13)
        wh = (struct ieee80211_frame *)((uint8_t *)wh + 8);

    if (!ni) {
        WIFI_LOGE(12, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(11),
                  "%s %d\n", "ieee80211_output.c", 1397);
        while (1) {
        }
    }
    if (!ni->ni_vap) {
        WIFI_LOGE(13, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(11),
                  "%s %d\n", "ieee80211_output.c", 1398);
        while (1) {
        }
    }

    wh->i_fc[0] = type;
    if ((type & IEEE80211_FC0_TYPE_MASK) == IEEE80211_FC0_TYPE_DATA) {
        switch (ni->ni_vap->iv_ifidx) {
        case WIFI_IF_STA:
            wh->i_fc[1] = IEEE80211_FC1_DIR_TODS;
            memcpy(wh->i_addr1, bssid, sizeof(wh->i_addr1));
            memcpy(wh->i_addr2, source, sizeof(wh->i_addr2));
            memcpy(wh->i_addr3, destination, sizeof(wh->i_addr3));
            break;
        case WIFI_IF_AP:
            wh->i_fc[1] = IEEE80211_FC1_DIR_FROMDS;
            memcpy(wh->i_addr1, destination, sizeof(wh->i_addr1));
            memcpy(wh->i_addr2, bssid, sizeof(wh->i_addr2));
            memcpy(wh->i_addr3, source, sizeof(wh->i_addr3));
            break;
        }
    } else {
        wh->i_fc[1] = IEEE80211_FC1_DIR_NODS;
        memcpy(wh->i_addr1, destination, sizeof(wh->i_addr1));
        memcpy(wh->i_addr2, source, sizeof(wh->i_addr2));
        memcpy(wh->i_addr3, bssid, sizeof(wh->i_addr3));
    }

    int frame_type = wh->i_fc[0] & IEEE80211_FC0_TYPE_MASK;
    int subtype = wh->i_fc[0] & IEEE80211_FC0_SUBTYPE_MASK;

    wh->i_dur = 0;
    if ((frame_type == IEEE80211_FC0_TYPE_MGT && subtype != IEEE80211_FC0_SUBTYPE_BEACON) ||
        (frame_type == IEEE80211_FC0_TYPE_DATA && subtype !=
         (IEEE80211_FC0_SUBTYPE_QOS | IEEE80211_FC0_SUBTYPE_NODATA))) {
        sequence = ni->ni_txseqs[tid];
        ni->ni_txseqs[tid] = sequence + 1;
    }

    eb->seqno = sequence;
    wh->i_seq = sequence << 4;
    if (destination[0] & 1)
        eb->txinfo->flags |= PP_TXINFO_FLAG_BIT1 | PP_TXINFO_FLAG_BIT10;
}

struct ieee80211_timeout_interval {
    uint8_t element_id;
    uint8_t length;
    uint8_t type;
    uint32_t interval;
} __attribute__((packed));

uint8_t *ieee80211_add_tie_param(uint8_t *frm, struct ieee80211_node *ni)
{
    uint32_t interval = IEEE80211_ASSOC_COMEBACK_TIME;

    if (ni->ni_sa_query_pending) {
        uint32_t elapsed = (hal_now() - ni->ni_sa_query_start) >> 10;

        interval -= elapsed;
        if (elapsed > IEEE80211_ASSOC_COMEBACK_TIME)
            interval = 100;
    }

    frm[0] = IEEE80211_ELEMID_TIMEOUT_INTERVAL;
    frm[1] = 5;
    frm[2] = IEEE80211_TIE_ASSOC_COMEBACK;
    struct ieee80211_timeout_interval *tie = (void *)frm;

    tie->interval = interval;
    return frm + sizeof(*tie);
}

enum {
    IEEE80211_CAPINFO_ESS = 0x0001,
    IEEE80211_CAPINFO_PRIVACY = 0x0010,
    IEEE80211_CAPINFO_SHORT_PREAMBLE = 0x0020,
    IEEE80211_CAPINFO_SPECTRUM_MGMT = 0x0100,
    IEEE80211_CAPINFO_SHORT_SLOTTIME = 0x0400,
    IEEE80211_CAPINFO_RADIOMEAS = 0x1000,
};

uint16_t ieee80211_getcapinfo(struct ieee80211_node *ni)
{
    if (!ni || !ni->ni_vap) {
        WIFI_LOGE(27, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(11),
                  "%s %d\n", "ieee80211_output.c", 3661);
        while (1) {
        }
    }

    struct ieee80211vap *vap = ni->ni_vap;
    uint16_t capabilities = 0;

    if (vap->iv_ifidx == WIFI_IF_STA) {
        capabilities = IEEE80211_CAPINFO_ESS;
        if (g_ic.sta_pairwise_cipher)
            capabilities |= IEEE80211_CAPINFO_PRIVACY;
    } else if (vap->iv_ifidx == WIFI_IF_AP) {
        capabilities = IEEE80211_CAPINFO_ESS;
        if (vap->iv_flags & IEEE80211_F_PRIVACY)
            capabilities |= IEEE80211_CAPINFO_PRIVACY;
    }

    capabilities |= IEEE80211_CAPINFO_SHORT_PREAMBLE;
    if ((vap == g_ic.ic_vap[WIFI_IF_AP]) | (ni->ni_capinfo & IEEE80211_CAPINFO_SHORT_SLOTTIME))
        capabilities |= IEEE80211_CAPINFO_SHORT_SLOTTIME;
    if (g_wifi_nvs->sta_rrm_enabled)
        capabilities |= IEEE80211_CAPINFO_RADIOMEAS;
    if (ni->ni_capinfo & IEEE80211_CAPINFO_SPECTRUM_MGMT)
        capabilities |= IEEE80211_CAPINFO_SPECTRUM_MGMT;
    return capabilities;
}

struct ieee80211_bss_max_idle_ie {
    uint8_t element_id;
    uint8_t length;
    uint16_t max_idle_period;
    uint8_t idle_options;
};

uint8_t *ieee80211_add_bss_max_idle(uint8_t *frm, struct ieee80211_node *ni)
{
    struct ieee80211vap *vap = ni->ni_vap;
    struct ieee80211_bss_max_idle_ie *ie = (void *)frm;
    bool is_ap;

    frm[0] = IEEE80211_ELEMID_BSS_MAX_IDLE_PERIOD;
    frm[1] = 3;
    frm += 5;
    is_ap = vap == g_ic.ic_vap[WIFI_IF_AP];
    if (is_ap)
        ie->max_idle_period = ni->ni_bss_max_idle_period;
    else
        ie->max_idle_period = vap->iv_bss_max_idle_period;
    if (is_ap) {
        int protected = g_wifi_nvs->ap_authmode ? vap->iv_bss_max_idle_protected : 0;

        ie->idle_options = protected;
    } else {
        ie->idle_options = ni->byte651 != 0;
    }

    return frm;
}

static uint8_t *ieee80211_add_erp(uint8_t *frm, struct ieee80211com *ic)
{
    uint8_t erp;

    *frm++ = IEEE80211_ELEMID_ERP;
    *frm++ = 1;
    erp = (ic->ic_flags >> 19) & IEEE80211_ERP_USE_PROTECTION;
    if (ic->ic_flags & IEEE80211_F_USEBARKER)
        erp |= IEEE80211_ERP_LONG_PREAMBLE;
    *frm++ = erp;

    return frm;
}

__attribute__((weak)) struct esf_buf *ieee80211_assoc_resp_construct(struct ieee80211_node *ni, int status)
{
    struct ieee80211vap *vap;
    struct esf_buf *eb;
    uint8_t *frm;
    uint16_t pktlen;
    uint32_t lora_len;
    uint32_t vendor_len;
    uint8_t nrates;
    uint16_t xrates_len;
    uint8_t rates_len;
    int idle_len;
    uint16_t auth_len;
    uint16_t mesh_len;
    int mesh_assoc_len;
    int mesh_ps_len;
    uint16_t app_len;
    uint16_t user_len;
    uint16_t tie_len;
    struct wifi_user_ie *user_ie;
    struct ieee80211_assoc_resp_body *body;
    uint16_t capinfo;

    NET80211_ASSERT(32, ni && ni->ni_vap, "ieee80211_output.c", 3999);
    vap = ni->ni_vap;
    lora_len = ieee80211_vnd_lora_ie_size(WIFI_VND_IE_TYPE_ASSOC_RESP);
    vendor_len = ieee80211_vnd_ie_size(WIFI_VND_IE_TYPE_ASSOC_RESP);
    nrates = vap->iv_rateset.rs_nrates;
    if (nrates < IEEE80211_RATE_SIZE) {
        rates_len = nrates + 8;
        xrates_len = 0;
    } else {
        rates_len = IEEE80211_RATE_SIZE + 8;
        xrates_len = nrates > IEEE80211_RATE_SIZE ? nrates - IEEE80211_RATE_SIZE + 2 : 0;
    }
    idle_len = vap->byte568 ? 5 : 0;
    auth_len = g_ic.ic_appie104 ? g_ic.ic_appie104->ie_len : 0;
    mesh_len = g_ic.ic_mesh ? 71 : 0;
    mesh_assoc_len = g_ic.ic_mesh ? 23 : 0;
    mesh_ps_len = 0;
    if (g_ic.ic_mesh && g_mesh_init_ps_type)
        mesh_ps_len = 39;
    app_len = g_ic.ic_appie[WIFI_APPIE_ASSOC_RESP] ? g_ic.ic_appie[WIFI_APPIE_ASSOC_RESP]->ie_len : 0;
    user_ie = g_ic.ic_user_ie[4];
    user_len = user_ie && user_ie->data ? user_ie->len + 10 : 0;
    tie_len = status == IEEE80211_STATUS_ASSOC_REJECTED_TEMPORARILY ? 7 : 0;
    pktlen = vendor_len + lora_len + 152 + xrates_len + rates_len + idle_len + auth_len + mesh_len + mesh_assoc_len +
             mesh_ps_len + app_len + user_len + tie_len;
    eb = ieee80211_getmgtframe(&frm, sizeof(struct ieee80211_frame), pktlen);
    if (!eb) {
        WIFI_LOGW(33, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6), "m f assoc rsp l=%d\n", pktlen);
        return NULL;
    }

    eb->prefix_len = sizeof(struct ieee80211_frame);
    capinfo = ieee80211_getcapinfo(ni);
    body = (struct ieee80211_assoc_resp_body *)frm;
    body->capinfo = capinfo;
    body->status = status;
    body->associd = status == IEEE80211_STATUS_SUCCESS ? ni->ni_associd : 0;
    frm = ieee80211_add_rates(body->ies, &ni->ni_rates);
    frm = ieee80211_add_xrates(frm, &ni->ni_rates);
    if ((vap->iv_phymode == IEEE80211_PHYMODE_11BG || vap->iv_phymode == IEEE80211_PHYMODE_11BGN) &&
        (ni->byte49 == IEEE80211_PHYMODE_11BG || ni->byte49 == IEEE80211_PHYMODE_11BGN))
        frm = ieee80211_add_erp(frm, &g_ic);

    if ((vap->iv_flags_ht & IEEE80211_FHT_HT) && (ni->ni_flags & IEEE80211_NODE_HT)) {
        frm = ieee80211_add_htcap(frm, ni);
        frm = ieee80211_add_htinfo(frm, ni);
    }

    if (vap->byte568 && ni->ni_bss_max_idle_period) {
        ni->ni_bss_max_idle_period = MIN(ni->ni_bss_max_idle_period, vap->iv_bss_max_idle_period);
        frm = ieee80211_add_bss_max_idle(frm, ni);
    }

    frm = ieee80211_add_extcap(frm, ni);
    if ((vap->word552 & 1) && (ni->ni_flags & IEEE80211_NODE_HE)) {
        frm = ieee80211_add_hecap(frm, ni);
        frm = ieee80211_add_heopr(frm, ni);
        frm = ieee80211_add_he_mu_edca_parameter_set(frm, ni);
        frm = ieee80211_softap_add_bss_color_change_announcement(frm, ni);
    }

    if ((vap->iv_flags & IEEE80211_F_WME) && (ni->ni_flags & IEEE80211_NODE_QOS))
        frm = ieee80211_add_wme_param(frm, NULL);
    if ((ni->ni_flags & (IEEE80211_NODE_HT | IEEE80211_NODE_HTCOMPAT)) ==
        (IEEE80211_NODE_HT | IEEE80211_NODE_HTCOMPAT)) {
        frm = ieee80211_add_htcap_vendor(frm, ni);
        frm = ieee80211_add_htinfo_vendor(frm, ni);
    }

    if (g_ic.ic_appie104)
        frm = add_appie(frm, g_ic.ic_appie104);

    if (status == IEEE80211_STATUS_ASSOC_REJECTED_TEMPORARILY)
        frm = ieee80211_add_tie_param(frm, ni);
    if (g_ic.ic_mesh) {
        uint8_t mac[6] = { 0 };

        wifi_get_macaddr(WIFI_IF_AP, mac);
        frm = esp_mesh_quick_funcs.callback60(frm, mac);
        frm = esp_mesh_quick_funcs.callback64(frm, mac);
        if (g_mesh_init_ps_type)
            frm = esp_mesh_quick_funcs.callback72(16, frm, mac);
    }

    frm = ieee80211_add_assoc_resp_ies(frm, &g_ic);
    user_ie = g_ic.ic_user_ie[4];
    if (user_ie && user_ie->data)
        frm = ieee80211_add_ie_vendor_esp_manufacturer(frm, user_ie->oui, user_ie->data, user_ie->len);
    frm = ieee80211_vnd_lora_ie_set(frm, WIFI_VND_IE_TYPE_ASSOC_RESP);
    frm = ieee80211_vnd_ie_set(frm, WIFI_VND_IE_TYPE_ASSOC_RESP);
    eb->payload_len = frm - ((uint8_t *)eb->desc->buf + eb->prefix_len);
    NET80211_ASSERT(34, eb->payload_len <= pktlen, "ieee80211_output.c", 4185);

    return eb;
}

struct esf_buf *ieee80211_get_robustmgtframe(uint8_t **frm, int headroom, int pktlen, struct ieee80211_node *ni)
{
    bool multicast = ni->ni_macaddr[0] & 1;
    int miclen;

    if (ni->byte764 && !multicast) {
        headroom += IEEE80211_CCMP_HDR_LEN;
        miclen = ieee80211_get_cipher_mic_len(ni->ni_pairwise_cipher);
    } else if (multicast) {
        miclen = ieee80211_get_cipher_mic_len(g_wifi_nvs->ap_pairwise_cipher);
        pktlen += IEEE80211_MMIE_HDR_LEN;
    } else {
        goto alloc;
    }
    pktlen += miclen;

alloc:
    return ieee80211_getmgtframe(frm, headroom, pktlen);
}

bool ieee80211_is_bufferable_mmpdu(struct esf_buf *eb);
void ieee80211_setup_robust_mgmtframe(struct ieee80211_node *ni, struct esf_buf *eb);

int ieee80211_mgmt_output(struct ieee80211_node *ni, struct esf_buf *eb, int type)
{
    struct ieee80211_frame *wh;
    uint8_t source[6];

    if (!ni || !ni->ni_vap) {
        WIFI_LOGE(14, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(11),
                  "%s %d\n", "ieee80211_output.c", 1532);
        while (1) {
        }
    }
    struct ieee80211vap *vap = ni->ni_vap;

    wifi_get_macaddr(vap != g_ic.ic_vap[WIFI_IF_STA], source);
    if (eb->half36 & (1u << 13))
        wh = (void *)((uint8_t *)eb->desc->buf + 8);
    else
        wh = (void *)eb->desc->buf;
    if (vap->iv_ifidx == WIFI_IF_STA)
        ieee80211_send_setup(ni, eb, type, 16, source, ni->ni_macaddr, ni->ni_macaddr);
    else
        ieee80211_send_setup(ni, eb, type, 16, source, ni->ni_macaddr, source);
    bool bufferable = false;

    if (vap->iv_ifidx == WIFI_IF_AP)
        bufferable = ieee80211_is_bufferable_mmpdu(eb);
    struct esf_tx_info *info = eb->txinfo;
    uint32_t flags = info->flags;

    info->tx_cb_bitmap |= 4;
    if (flags & 1) {
        uint8_t control = wh->i_fc[1];

        wh->i_fc[1] = control | IEEE80211_FC1_PROTECTED;
        if (ni->ni_vap == g_ic.ic_vap[WIFI_IF_STA] && g_ic.sta_pmf_enabled) {
            ieee80211_setup_robust_mgmtframe(ni, eb);
        } else if (vap == g_ic.ic_vap[WIFI_IF_AP] && ni->byte764) {
            if (!(wh->i_addr1[0] & 1)) {
                ieee80211_setup_robust_mgmtframe(ni, eb);
            } else {
                info->flags = flags & ~1u;
                wh->i_fc[1] = control & ~IEEE80211_FC1_PROTECTED;
                if (add_mic_ie_bip(eb)) {
                    ic_ebuf_recycle_tx(eb);
                    return -1;
                }
            }
        }
    }
    struct esf_dma_desc *desc = eb->desc;
    uint16_t header_len = eb->prefix_len;
    uint16_t payload_len = eb->payload_len;
    uint32_t length = payload_len + header_len;

    desc->owner = 1;
    desc->eof = 1;
    desc->sosf = 0;
    desc->length = length;
    if (vap->iv_ifidx == WIFI_IF_STA) {
        if (type == IEEE80211_FC0_SUBTYPE_DISASSOC || type == IEEE80211_FC0_SUBTYPE_DEAUTH)
            eb->txinfo->tx_cb_bitmap |= 4;
    } else if (vap->iv_ifidx == WIFI_IF_AP) {
        if (type == IEEE80211_FC0_SUBTYPE_DISASSOC || type == IEEE80211_FC0_SUBTYPE_DEAUTH) {
            if (!(wh->i_addr1[0] & 1)) {
                if (ni == vap->iv_aid_node[0])
                    goto power_save;
                eb->txinfo->tx_cb_bitmap |= 4;
                ni->byte766 = 1;
                g_osi_funcs_p->_timer_disarm(ni->timer316);
                g_osi_funcs_p->_timer_arm(ni->timer316,
                                         g_wifi_nvs->ap_dtim_period * g_wifi_nvs->beacon_interval * 3,
                                         false);
            }
            if ((wh->i_addr1[0] & 1) && ni == vap->iv_aid_node[0])
                eb->txinfo->tx_cb_bitmap |= 4;
            if (__predict_true(vap->iv_ifidx == WIFI_IF_AP))
                goto power_save;
            goto transmit;
        }
power_save:
        if (bufferable && (ni->ni_flags & IEEE80211_NODE_PWR_MGT))
            return ieee80211_pwrsave(ni, eb);
    }

transmit:
    if (chm_is_at_home_channel())
        return ic_tx_pkt(eb);
    eb->next = NULL;
    *g_ic.ic_pending_ebq.stqh_last = eb;
    g_ic.ic_pending_ebq.stqh_last = &eb->next;
    return 0;
}

static int ieee80211_auth_frame_space(int pktlen)
{
    register int bound_body __asm__("a2") = pktlen;
    __asm__ ("" : "=r"(pktlen) : "0"(bound_body));
    int mesh_len = 0;

    if (g_ic.ic_mesh && !g_mesh_is_root)
        mesh_len = 71;
    register int bound_mesh __asm__("a5") = mesh_len;
    __asm__ ("" : "=r"(mesh_len) : "0"(bound_mesh));
    return pktlen + mesh_len;
}

struct esf_buf *ieee80211_auth_construct(struct ieee80211_node *ni, int arg)
{
    struct ieee80211vap *vap = ni->ni_vap;
    struct esf_buf *eb;
    uint8_t *frm;
    int status = arg >> 16;
    int seq = arg & 0xffff;
    int has_challenge = 0;
    int is_shared = 0;
    int is_sae = 0;
    int is_ft = 0;
    int headroom = sizeof(struct ieee80211_frame);
    int pktlen = 3 * sizeof(uint16_t);
    int sae_len = -1;
    const uint8_t *sae_data = NULL;
    uint16_t alg;

    if (vap->iv_ifidx == WIFI_IF_STA && sta_is_wpa3_enabled() && g_ic.byte516 == 6) {
        if (g_ic.ic_appie_auth) {
            pktlen = g_ic.ic_appie_auth->ie_len + 3 * sizeof(uint16_t);
            if (ni->ni_auth_alg == IEEE80211_AUTH_ALG_FT) {
                g_ic.byte640 = 1;
                is_ft = 1;
            } else {
                sae_len = g_ic.ic_appie_auth->ie_len;
                sae_data = g_ic.ic_appie_auth->ie_data;
                is_sae = 1;
            }
        } else {
            is_sae = status != 0;
        }
    } else if (vap->iv_ifidx == WIFI_IF_STA && g_ic.byte516 == 8) {
        if (g_ic.ic_appie_auth) {
            pktlen = g_ic.ic_appie_auth->ie_len + 3 * sizeof(uint16_t);
            g_ic.byte640 = 1;
            is_ft = 1;
        }
    } else {
        has_challenge = (seq == IEEE80211_AUTH_SHARED_CHALLENGE || seq == IEEE80211_AUTH_SHARED_RESPONSE) &&
                        vap->iv_challenge != NULL;
        is_shared = has_challenge || seq >= IEEE80211_AUTH_SHARED_RESPONSE ||
                    (seq == IEEE80211_AUTH_SHARED_REQUEST && g_ic.byte516 == 2);
        if (has_challenge && status == IEEE80211_STATUS_SUCCESS) {
            pktlen += sizeof(uint16_t) + IEEE80211_CHALLENGE_LEN;
            headroom += 4;
        }
    }

    int total = ieee80211_auth_frame_space(pktlen);
    register int status_register __asm__("a4") = status;
    __asm__ volatile ("" : "+r"(total), "+r"(status_register));
    status = status_register;
    eb = ieee80211_getmgtframe(&frm, headroom, total);
    if (!eb) {
        WIFI_LOGW(35, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6), "m f auth\n");
        return NULL;
    }

    eb->prefix_len = sizeof(struct ieee80211_frame);
    if (is_shared)
        alg = IEEE80211_AUTH_ALG_SHARED;
    else if (is_sae)
        alg = IEEE80211_AUTH_ALG_SAE;
    else if (is_ft)
        alg = IEEE80211_AUTH_ALG_FT;
    else
        alg = IEEE80211_AUTH_ALG_OPEN;
    ni->ni_auth_alg = alg;
    ((uint16_t *)frm)[0] = alg;
    ((uint16_t *)frm)[1] = arg;
    if (is_sae && g_ic.byte664 && seq == IEEE80211_AUTH_SHARED_REQUEST) {
        if (g_ic.sta_sae_pk)
            ((uint16_t *)frm)[2] = IEEE80211_STATUS_SAE_PK;
        else
            ((uint16_t *)frm)[2] = IEEE80211_STATUS_SAE_HASH_TO_ELEMENT;
    } else {
        ((uint16_t *)frm)[2] = status;
    }

    if (has_challenge && status == IEEE80211_STATUS_SUCCESS) {
        struct ieee80211_key *key;
        struct esf_tx_info *txinfo;

        ((uint16_t *)frm)[3] = (IEEE80211_CHALLENGE_LEN << 8) | IEEE80211_ELEMID_CHALLENGE;
        memcpy(&((uint16_t *)frm)[4], vap->iv_challenge, IEEE80211_CHALLENGE_LEN);
        eb->payload_len = 4 * sizeof(uint16_t) + IEEE80211_CHALLENGE_LEN;
        eb->desc->buf = (union esf_buf_head *)((uint8_t *)eb->desc->buf + 28);
        key = ieee80211_crypto_encap(ni, eb);
        eb->desc->buf = (union esf_buf_head *)((uint8_t *)eb->desc->buf - 24);
        txinfo = eb->txinfo;
        if (key) {
            uint8_t keyslot;

            txinfo->flags |= 1;
            keyslot = key->wk_keyix;
            if (g_ic.ic_vap[WIFI_IF_AP] == vap)
                keyslot |= 0x40;
            txinfo->keyslot = keyslot;
            txinfo->key_type = key->wk_cipher->ic_cipher;
        } else {
            txinfo->key_type = 0;
        }
    } else {
        eb->payload_len = 3 * sizeof(uint16_t);
    }

    if (is_sae && sae_data) {
        memcpy(&((uint16_t *)frm)[3], sae_data, sae_len);
        eb->payload_len += sae_len;
        ieee80211_set_appie(WIFI_APPIE_RAM_STA_AUTH, NULL, 0, 0);
    }

    if (is_ft) {
        memcpy(&((uint16_t *)frm)[3], g_ic.ic_appie_auth->ie_data, g_ic.ic_appie_auth->ie_len);
        eb->payload_len += g_ic.ic_appie_auth->ie_len;
    }

    if (g_ic.ic_mesh && !g_mesh_is_root) {
        uint8_t mac[6] = { 0 };

        frm += eb->payload_len;
        wifi_get_macaddr(WIFI_IF_STA, mac);
        esp_mesh_quick_funcs.callback60(frm, mac);
        eb->payload_len += 71;
    }

    return eb;
}

static uint8_t *add_ie(uint8_t *frm, const uint8_t *ie)
{
    memcpy(frm, ie, 2 + ie[1]);

    return frm + 2 + ie[1];
}

struct ieee80211_wme_information {
    uint8_t id;
    uint8_t len;
    uint8_t oui[3];
    uint8_t type;
    uint8_t subtype;
    uint8_t version;
    uint8_t qos_info;
};

static const struct ieee80211_wme_information info = {
    .id = IEEE80211_ELEMID_VENDOR,
    .len = 7,
    .oui = { 0, 0x50, 0xf2 },
    .type = 2,
    .version = 1,
};

struct ieee80211_assoc_appie_space {
    uint16_t wpa_len;
    int rsn_len;
    uint16_t app_len;
    uint16_t wps_len;
};

static struct ieee80211_assoc_appie_space ieee80211_assoc_appie_space(void)
{
    struct ieee80211_assoc_appie_space space;
    const struct wifi_appie *wps = g_ic.ic_appie[WIFI_APPIE_WPS_AR];

    space.wpa_len = 0;
    space.rsn_len = 0;
    space.app_len = 0;
    space.wps_len = 0;
    if (!wps && g_ic.ic_appie[WIFI_APPIE_WPA])
        space.wpa_len = g_ic.ic_appie[WIFI_APPIE_WPA]->ie_len;
    if (!wps && g_ic.ic_appie[WIFI_APPIE_RSN])
        space.rsn_len = g_ic.ic_appie[WIFI_APPIE_RSN]->ie_len;
    if (g_ic.ic_appie100)
        space.app_len = g_ic.ic_appie100->ie_len;
    if (wps)
        space.wps_len = wps->ie_len;

    return space;
}

struct esf_buf *ieee80211_assoc_req_construct(struct ieee80211_node *ni, int type)
{
    struct ieee80211vap *vap;
    const struct wifi_ssid *ssid = &g_wifi_nvs->sta_ssid;
    struct esf_buf *eb;
    uint8_t *frm;
    uint16_t capinfo;
    uint16_t pktlen;
    uint32_t lora_len;
    uint32_t vendor_len;
    uint8_t nrates;
    uint16_t xrates_len;
    uint8_t rates_len;
    uint16_t req_len = 0;
    struct ieee80211_assoc_appie_space appie_space;
    int mesh_len = 0;
    int mesh_ps_len = 0;
    uint16_t user_len = 0;
    int wapi_len = 0;
    int he = 0;
    struct wifi_user_ie *user_ie;
    struct wifi_appie *wps;

    NET80211_ASSERT(29, ni && ni->ni_vap, "ieee80211_output.c", 3728);
    vap = ni->ni_vap;
    if (g_wifi_nvs->sta_owe && !g_wifi_nvs->sta_minauth && g_ic.sta_authmode == 15 &&
        !memcmp(g_wifi_nvs->sta_bssid, ni->ni_owe_transition_bssid, IEEE80211_ADDR_LEN))
        ssid = &sta_get_owe_data()->ssid;
    capinfo = ieee80211_getcapinfo(ni);
    lora_len = ieee80211_vnd_lora_ie_size(WIFI_VND_IE_TYPE_ASSOC_REQ);
    vendor_len = ieee80211_vnd_ie_size(WIFI_VND_IE_TYPE_ASSOC_REQ);
    nrates = vap->iv_rateset.rs_nrates;
    if (nrates < IEEE80211_RATE_SIZE) {
        rates_len = nrates + 46;
        xrates_len = 0;
    } else {
        rates_len = IEEE80211_RATE_SIZE + 46;
        xrates_len = 0;
        if (nrates > IEEE80211_RATE_SIZE)
            xrates_len = nrates - IEEE80211_RATE_SIZE + 2;
    }
    if (g_ic.ic_appie[WIFI_APPIE_ASSOC_REQ])
        req_len = g_ic.ic_appie[WIFI_APPIE_ASSOC_REQ]->ie_len;
    appie_space = ieee80211_assoc_appie_space();
    int promoted_wpa = appie_space.wpa_len;
    register int bound_wpa __asm__("a1") = promoted_wpa;
    __asm__ volatile ("" : : "r"(bound_wpa));
    if (g_ic.ic_mesh)
        mesh_len = 71;
    if (g_ic.ic_mesh && g_mesh_init_ps_type)
        mesh_ps_len = 39;
    user_ie = g_ic.ic_user_ie[3];
    if (user_ie && user_ie->data)
        user_len = user_ie->len + 10;
    if (g_ic.wapi_ops)
        wapi_len = 32;
    pktlen = vendor_len + lora_len + wapi_len + xrates_len + rates_len + req_len +
             promoted_wpa + appie_space.rsn_len + appie_space.app_len + appie_space.wps_len +
             mesh_len + mesh_ps_len + user_len;
    if (g_ic.sta_authmode != 15) {
        pktlen += 134;
    } else {
        len_dh_ie = 37;
        pktlen += 171;
    }
    register uint16_t bound_cap __asm__("s5") = capinfo;
    __asm__ ("" : "=r"(capinfo) : "0"(bound_cap));
    if (!(capinfo & IEEE80211_CAPINFO_SPECTRUM_MGMT))
        pktlen += 14;
    else
        pktlen += 18;
    eb = ieee80211_getmgtframe(&frm, sizeof(struct ieee80211_frame), pktlen);
    if (!eb) {
        WIFI_LOGW(30, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6), "m f assoc req l=%d\n", pktlen);
        return NULL;
    }

    eb->prefix_len = sizeof(struct ieee80211_frame);
    *(uint16_t *)frm = capinfo;
    *(uint16_t *)(frm + 2) = g_wifi_nvs->sta_listen_interval;
    frm += 4;
    if (type == IEEE80211_FC0_SUBTYPE_REASSOC_REQ) {
        memcpy(frm, ni->ni_macaddr, IEEE80211_ADDR_LEN);
        frm += IEEE80211_ADDR_LEN;
    }

    frm = ieee80211_add_ssid(frm, ssid->ssid, ssid->len);
    frm = ieee80211_add_rates(frm, &ni->ni_rates);
    if ((g_ic.sta_authmode == 4 || g_ic.sta_authmode == 5 || g_ic.sta_authmode == 7 || g_ic.sta_authmode == 8 ||
         g_ic.sta_authmode == 9 || g_ic.sta_authmode == 10 || g_ic.sta_authmode == 13 || g_ic.sta_authmode == 14 ||
         g_ic.sta_authmode == 16 || (g_ic.sta_authmode == 15 && g_wifi_nvs->sta_owe) || g_ic.sta_authmode == 17) &&
        g_ic.ic_appie[WIFI_APPIE_RSN] && !g_ic.ic_appie[WIFI_APPIE_WPS_AR])
        frm = add_ie(frm, g_ic.ic_appie[WIFI_APPIE_RSN]->ie_data);
    if ((vap->word552 & 1) && (ni->ni_flags & IEEE80211_NODE_HE) && ieee80211_is_he_cipher()) {
        he = 1;
        frm = ieee80211_add_power_cap(frm, ni);
    }

    if (capinfo & IEEE80211_CAPINFO_SPECTRUM_MGMT)
        frm = ieee80211_add_supportedchannels(frm, ni);
    frm = ieee80211_add_xrates(frm, &ni->ni_rates);
    if ((vap->iv_flags_ht & IEEE80211_FHT_HT) && (ni->ni_flags & (IEEE80211_NODE_HT | IEEE80211_NODE_HTCOMPAT)) &&
        ieee80211_is_ht_cipher())
        frm = ieee80211_add_htcap(frm, ni);
    if (he) {
        frm = ieee80211_add_hecap(frm, ni);
        frm = ieee80211_add_ulmu_pwrcap(frm, ni);
    }

    if (sta_is_bss_max_idle_enabled()) {
        uint32_t keep_alive = ic_get_keep_alive_time();

        vap->iv_bss_max_idle_period = keep_alive / 1000000;
        if (keep_alive >= 1000000)
            frm = ieee80211_add_bss_max_idle(frm, ni);
    }

    if (esp_wifi_sta_prof_is_wpa_internal() && g_ic.ic_appie[WIFI_APPIE_WPA] && !g_ic.ic_appie[WIFI_APPIE_WPS_AR])
        frm = add_ie(frm, g_ic.ic_appie[WIFI_APPIE_WPA]->ie_data);

    if ((g_ic.byte516 == 7 || g_ic.sta_authmode == 11 || g_ic.sta_authmode == 12) && g_ic.wapi_ops && g_ic.wapi_ops->callback8)
        frm += g_ic.wapi_ops->callback8(frm);
    if (g_ic.sta_authmode == 15 && g_wifi_nvs->sta_owe)
        frm = ieee80211_add_dh_param(frm);
    if ((vap->iv_flags & IEEE80211_F_WME) && (ni->ni_flags & IEEE80211_NODE_QOS)) {
        frm = memcpy(frm, &info, sizeof(info));
        frm += sizeof(info);
    }

    if ((vap->iv_flags_ht & IEEE80211_FHT_HTCOMPAT) && (ni->ni_flags & (IEEE80211_NODE_HT | IEEE80211_NODE_HTCOMPAT)))
        frm = ieee80211_add_htcap_vendor(frm, ni);
    if (g_ic.ic_appie100)
        frm = add_appie(frm, g_ic.ic_appie100);

    frm = ieee80211_add_assoc_req_ies(frm, &g_ic);
    frm = ieee80211_add_extcap(frm, ni);
    wps = g_ic.ic_appie[WIFI_APPIE_WPS_AR];
    if (wps && g_misc_nvs->wps_status == 2)
        frm = add_appie(frm, wps);

    if (g_ic.ic_mesh) {
        uint8_t mac[6] = { 0 };

        wifi_get_macaddr(WIFI_IF_STA, mac);
        frm = esp_mesh_quick_funcs.callback60(frm, mac);
        if (g_mesh_init_ps_type)
            frm = esp_mesh_quick_funcs.callback72(0, frm, mac);
    }

    user_ie = g_ic.ic_user_ie[3];
    if (user_ie && user_ie->data)
        frm = ieee80211_add_ie_vendor_esp_manufacturer(frm, user_ie->oui, user_ie->data, user_ie->len);
    frm = ieee80211_vnd_lora_ie_set(frm, WIFI_VND_IE_TYPE_ASSOC_REQ);
    frm = ieee80211_vnd_ie_set(frm, WIFI_VND_IE_TYPE_ASSOC_REQ);
    eb->payload_len = frm - ((uint8_t *)eb->desc->buf + eb->prefix_len);
    NET80211_ASSERT(31, eb->payload_len <= pktlen, "ieee80211_output.c", 3983);

    return eb;
}
