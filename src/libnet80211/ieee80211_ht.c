/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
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

#include "chm_types.h"
#include "ieee80211.h"
#include "net80211_api.h"
#include "net80211_types.h"
#include "pp_api.h"
#include "pp_types.h"
#include "scan_types.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"
#include "wifi_osi.h"

#define IEEE80211_ELEMID_VENDOR 221

#define IEEE80211_FC0_SUBTYPE_ACTION 0xd0

#define IEEE80211_ACTION_CAT_BA 3
#define IEEE80211_ACTION_CAT_PUBLIC 4
#define IEEE80211_ACTION_BA_ADDBA_REQUEST 0
#define IEEE80211_ACTION_BA_ADDBA_RESPONSE 1
#define IEEE80211_ACTION_BA_DELBA 2

/* txa_flags bits, as in BSD net80211. */
#define IEEE80211_AGGR_IMMEDIATE 0x0001
#define IEEE80211_AGGR_XCHGPEND 0x0002
#define IEEE80211_AGGR_NAK 0x0010
#define IEEE80211_AGGR_BARPEND 0x0020
#define IEEE80211_AGGR_WAITRX 0x0040
#define IEEE80211_AGGR_AMSDU 0x0080

/* The TID field of the Block Ack Parameter Set, as in BSD net80211. */
#define IEEE80211_BAPS_AMSDU 0x0001
#define IEEE80211_BAPS_TID 0x003c
#define IEEE80211_BAPS_TID_S 2
#define IEEE80211_BAPS_POLICY_IMMEDIATE 0x0002
#define IEEE80211_BAPS_BUFSIZ_S 6
#define IEEE80211_BASEQ_START_S 4

/* Sequence number arithmetic, as in BSD net80211. */
#define IEEE80211_SEQ_SEQ_SHIFT 4
#define IEEE80211_SEQ_RANGE 4096
#define IEEE80211_SEQ_BA_RANGE 2048
#define IEEE80211_SEQ_ADD(seq, incr) (((seq) + (incr)) & (IEEE80211_SEQ_RANGE - 1))
#define IEEE80211_SEQ_INC(seq) IEEE80211_SEQ_ADD(seq, 1)
#define IEEE80211_SEQ_SUB(a, b) (((a) + IEEE80211_SEQ_RANGE - (b)) & (IEEE80211_SEQ_RANGE - 1))

#define IEEE80211_QOS_ACKPOLICY 0x60
#define IEEE80211_QOS_ACKPOLICY_NOACK 0x20

#define IEEE80211_STATUS_SUCCESS 0
#define IEEE80211_STATUS_UNSPECIFIED 1
#define IEEE80211_REASON_UNSPECIFIED 1

/* The TIDs (0, 6 and 7) for which the station gives up the receive block ack
 * session of another TID when the MAC has no free slot. */
#define BA_PRIORITY_TIDS 0xc1

#define MIN(a, b) ((a) < (b) ? (a) : (b))

/* The initiator bit of the DELBA Parameter Set, BSD IEEE80211_DELBAPS_INIT. */
#define IEEE80211_DELBAPS_INIT 0x0800

/* Broadcom's OUI and the type of its pre-standard HT capabilities element. */
#define IEEE80211_ELEMID_HT2040_COEX 72
#define IEEE80211_ELEMID_HT2040_CHAN_REPORT 73

/* The bits of the 20/40 BSS Coexistence element that the softAP reads. */
#define IEEE80211_HT2040_COEX_INTOLERANT 0x02
#define IEEE80211_HT2040_COEX_WIDTH_REQ 0x04

#define BCM_OUI 0x4c9000
#define BCM_OUI_HTCAP 51

#define WME_NUM_TID 8

#define ADDSHORT(frm, v)       \
    do {                       \
        frm[0] = (v) & 0xff;   \
        frm[1] = (v) >> 8;     \
        frm += 2;              \
    } while (0)

/* hostapd's HT_PROT_NON_HT_MIXED operation mode. */
#define HT_PROT_NON_HT_MIXED 3

#define IEEE80211_FHT_HT 0x00080000
#define IEEE80211_FHT_AMPDU_TX 0x00100000
#define IEEE80211_FHT_AMPDU_RX 0x00200000
#define IEEE80211_FHT_AMSDU_TX 0x00400000
#define IEEE80211_FHT_AMSDU_RX 0x00800000
#define IEEE80211_FHT_USEHT40 0x01000000
#define IEEE80211_FHT_SHORTGI20 0x04000000
#define IEEE80211_FHT_SHORTGI40 0x08000000
#define IEEE80211_FHT_STBC_RX 0x80000000
#define IEEE80211_HTCAP_CHWIDTH40 0x0002
#define IEEE80211_HTCAP_SMPS 0x000c
#define IEEE80211_HTCAP_SMPS_OFF 0x000c
#define IEEE80211_HTCAP_SMPS_DYNAMIC 0x0004
#define IEEE80211_HTCAP_SMPS_ENA 0x0000
#define IEEE80211_HTCAP_SHORTGI20 0x0020
#define IEEE80211_HTCAP_SHORTGI40 0x0040
#define IEEE80211_HTCAP_RXSTBC_1STREAM 0x0100
#define IEEE80211_HTCAP_DSSSCCK40 0x1000
#define IEEE80211_HTCAP_MAXRXAMPDU_8K 0
#define IEEE80211_HTCAP_MAXRXAMPDU_16K 1
#define IEEE80211_HTCAP_MAXRXAMPDU_32K 2
#define IEEE80211_HTCAP_MAXRXAMPDU_64K 3
#define IEEE80211_HTC_AMPDU 0x00010000
#define IEEE80211_HTC_AMSDU 0x00020000
#define IEEE80211_HTC_HT 0x00040000
#define IEEE80211_HTC_RXUNEQUAL 0x00200000
#define IEEE80211_HTC_RXMCS32 0x00400000
#define IEEE80211_HTC_TXUNEQUAL 0x00800000
#define IEEE80211_NODE_AUTH 0x0001
#define IEEE80211_NODE_HT 0x0040
#define IEEE80211_NODE_HTCOMPAT 0x0080
#define IEEE80211_NODE_AMPDU 0x0c00
#define IEEE80211_NODE_SGI20 0x008000
#define IEEE80211_NODE_SGI40 0x010000
#define IEEE80211_NODE_AMSDU_TX 0x00080000
#define IEEE80211_NODE_MIMO_PS 0x001000
#define IEEE80211_NODE_MIMO_RTS 0x002000
#define IEEE80211_NODE_RIFS 0x004000
#define IEEE80211_FHT_RIFS 0x20000000

/* HT Operation element fields, as in BSD net80211. */
#define IEEE80211_HTINFO_2NDCHAN 0x03
#define IEEE80211_HTINFO_2NDCHAN_ABOVE 0x01
#define IEEE80211_HTINFO_2NDCHAN_BELOW 0x03
#define IEEE80211_HTINFO_TXWIDTH_2040 0x04
#define IEEE80211_HTINFO_RIFSMODE_PERM 0x08
#define IEEE80211_HTINFO_OPMODE 0x03
#define IEEE80211_HTINFO_BASIC_STBCMCS 0x7f

/* The receive reordering state of one TID, as BSD's ieee80211_rx_ampdu. */
struct ieee80211_rx_ampdu {
    int rxa_flags;
    uint32_t rxa_qbytes;
    int16_t rxa_qframes;
    uint16_t rxa_seqstart;
    uint16_t rxa_start;
    uint16_t rxa_wnd;
    uint32_t word16;
    uint32_t rxa_nframes;
    struct esf_buf **rxa_m;
    struct esf_buf *rxa_addba_resp;
    int rxa_ba_index;
    uint8_t byte36;
    uint8_t byte37;
    uint8_t rxa_token;
    uint8_t pad39;
};

int ieee80211_timer_process(uint32_t sig, uint8_t type, void *arg);
int ieee80211_mgmt_output(struct ieee80211_node *ni, struct esf_buf *eb, int subtype);
static uint8_t *ieee80211_add_htcap_body(uint8_t *frm, struct ieee80211_node *ni);
uint8_t *ieee80211_add_htinfo_body(uint8_t *frm, struct ieee80211_node *ni);
int ieee80211_send_action(struct ieee80211_node *ni, int category, int action, void *arg);
static void ampdu_tx_stop(struct ieee80211_node *ni, uint8_t tid);
static void ampdu_rx_stop(struct ieee80211_node *ni, uint8_t tid, int reason);
void ampdu_dispatch(struct ieee80211_node *ni, struct esf_buf *eb);
void ampdu_dispatch_as_many_as_possible(struct ieee80211_rx_ampdu *rap, struct ieee80211_node *ni);
void ampdu_dispatch_all(struct ieee80211_node *ni, struct ieee80211_rx_ampdu *rap);
void ampdu_dispatch_upto(struct ieee80211_node *ni, struct ieee80211_rx_ampdu *rap, uint16_t winstart);
void ieee80211_ht_node_cleanup(struct ieee80211_node *ni);

static int ieee80211_ampdu_timeout(void *arg);
static int addba_timeout(void *arg);
static int ieee80211_ampdu_stop_age_timer(void);
static int ampdu_rx_start(struct ieee80211_node *ni, int baparamset, int batimeout, int baseqctl, uint8_t token);
int ampdu_alloc_rx_ba_index(struct ieee80211vap *vap);
void ampdu_free_rx_ba_index(uint8_t index);
static int ht_recv_action_ba_addba_response(struct ieee80211_node *ni, const struct ieee80211_frame *wh,
                                            const uint8_t *frm, const uint8_t *efrm);
static int ht_send_action_ba_delba(struct ieee80211_node *ni, int category, int action, void *arg);
static int ht_send_action_ba_addba(struct ieee80211_node *ni, int category, int action, void *arg);
static int ht_recv_action_ba_delba(struct ieee80211_node *ni, const struct ieee80211_frame *wh,
                                    const uint8_t *frm, const uint8_t *efrm);
static int public_recv_action_ht2040_coex(struct ieee80211_node *ni, const struct ieee80211_frame *wh,
                                         const uint8_t *frm, const uint8_t *efrm);
static void addba_response_txcb(struct esf_buf *eb);

uint8_t esp_test_baparas_support_amsdu;
uint8_t g_phy_cap_rx_stbc = 1;

uint8_t chm_get_current_band(void);
int ieee80211_set_phy_bw(uint8_t ifx, wifi_bandwidth_t bw, int band);
void ieee80211_parse_htcap(struct ieee80211_node *ni, const uint8_t *ie);
void ic_set_sta(unsigned int ifidx, struct ieee80211_node *ni);

struct chm_chan *chm_get_home_channel(void);
void chm_set_home_channel(const struct chm_chan *chan);
void chm_set_current_channel(const struct chm_chan *chan);
void chm_set_snd_chan(struct chm_chan *chan);
bool ieee80211_is_40mhz_valid_bw(uint8_t chan);
int ieee80211_phy_type_get(struct ieee80211_node *ni);
int ieee80211_has_ht40_bss(void);
void ieee80211_ht_attach(struct ieee80211vap *vap);
void ieee80211_ht_deattach(struct ieee80211vap *vap);
void ieee80211_he_attach(struct ieee80211vap *vap);
void ieee80211_he_deattach(struct ieee80211vap *vap);

extern struct scan_ctx gScanStruct;

void sta_input(struct ieee80211vap *vap, struct esf_buf *eb, int rssi, int noise);
void ieee80211_process_bar_info(struct ieee80211_node *ni, uint16_t barctl, uint16_t seqctl);

int ieee80211_recv_action_register(int category, int action, void *func);
int ieee80211_send_action_register(int category, int action, void *func);
static int ht_recv_action_ba_addba_request(struct ieee80211_node *ni, const struct ieee80211_frame *wh,
                                           const uint8_t *frm, const uint8_t *efrm);

void ieee80211_ht_attach(struct ieee80211vap *vap)
{
    uint8_t rx_bufs = (g_wifi_menuconfig.static_rx_buf_num - 1) * 3 / 2;
    uint16_t rxmax;
    bool ht40;
    int ampdu_rx;
    int ampdu_tx;
    int amsdu_tx;

    if (rx_bufs <= 15)
        rxmax = IEEE80211_HTCAP_MAXRXAMPDU_8K;
    else if (rx_bufs <= 31)
        rxmax = IEEE80211_HTCAP_MAXRXAMPDU_16K;
    else if (rx_bufs <= 63)
        rxmax = IEEE80211_HTCAP_MAXRXAMPDU_32K;
    else
        rxmax = IEEE80211_HTCAP_MAXRXAMPDU_64K;

    NET80211_ASSERT(2, vap, "ieee80211_ht.c", 120);

    vap->iv_flags_ht = IEEE80211_FHT_HT | IEEE80211_FHT_SHORTGI20;
    if (g_phy_cap_rx_stbc == 1)
        vap->iv_flags_ht |= IEEE80211_FHT_STBC_RX;

    if (chm_get_current_band() == WIFI_BAND_2G)
        ht40 = (vap != g_ic.ic_vap[NET80211_IF_STA] ? g_ic.ap_bandwidth : g_ic.sta_bandwidth) != WIFI_BW20;
    else
        ht40 = (vap != g_ic.ic_vap[NET80211_IF_STA] ? g_ic.ap_bandwidth_5g : g_ic.sta_bandwidth_5g) != WIFI_BW20;

    if (ht40) {
        if (ieee80211_is_40mhz_valid_bw(1))
            vap->iv_flags_ht |= IEEE80211_FHT_USEHT40 | IEEE80211_FHT_SHORTGI40;
    } else {
        vap->iv_flags_ht &= ~(IEEE80211_FHT_USEHT40 | IEEE80211_FHT_SHORTGI40);
    }

    ampdu_rx = g_wifi_menuconfig.ampdu_rx_enable;
    ampdu_tx = g_wifi_menuconfig.ampdu_tx_enable;
    amsdu_tx = g_wifi_menuconfig.amsdu_tx_enable;
    if (ampdu_rx) {
        int ifx = vap != g_ic.ic_vap[NET80211_IF_STA];

        vap->iv_flags_ht |= IEEE80211_FHT_AMPDU_RX;
        if (!g_ic.byte592)
            g_osi_funcs_p->_timer_setfn(g_ic.ic_ampdu_age_timer, ieee80211_ampdu_timeout, NULL);
        g_ic.byte592 |= 1 << ifx;
    }
    if (ampdu_tx)
        vap->iv_flags_ht |= IEEE80211_FHT_AMPDU_TX;
    if (amsdu_tx)
        vap->iv_flags_ht |= IEEE80211_FHT_AMSDU_TX;
    vap->iv_flags_ht |= IEEE80211_FHT_AMSDU_RX;

    vap->iv_htcaps = IEEE80211_HTCAP_SMPS_OFF | IEEE80211_HTCAP_DSSSCCK40;
    if (vap->iv_flags_ht & IEEE80211_FHT_STBC_RX)
        vap->iv_htcaps |= IEEE80211_HTCAP_RXSTBC_1STREAM;
    if (vap->iv_flags_ht & IEEE80211_FHT_HT)
        vap->iv_htcaps |= IEEE80211_HTC_HT;
    if (vap->iv_flags_ht & (IEEE80211_FHT_AMPDU_TX | IEEE80211_FHT_AMPDU_RX))
        vap->iv_htcaps |= IEEE80211_HTC_AMPDU;
    vap->iv_htcaps |= IEEE80211_HTC_AMSDU;
    vap->iv_htextcaps = 0;
    vap->iv_rxstream = 1;
    vap->iv_txstream = 1;
    vap->iv_ampdu_params = rxmax;

    ic_register_tx_cb(addba_response_txcb, 13, true);
    ieee80211_recv_action_register(IEEE80211_ACTION_CAT_BA, IEEE80211_ACTION_BA_DELBA, ht_recv_action_ba_delba);
    ieee80211_recv_action_register(IEEE80211_ACTION_CAT_BA, IEEE80211_ACTION_BA_ADDBA_REQUEST,
                                   ht_recv_action_ba_addba_request);
    ieee80211_send_action_register(IEEE80211_ACTION_CAT_BA, IEEE80211_ACTION_BA_ADDBA_RESPONSE,
                                   ht_send_action_ba_addba);
    ieee80211_send_action_register(IEEE80211_ACTION_CAT_BA, IEEE80211_ACTION_BA_ADDBA_REQUEST, ht_send_action_ba_addba);
    ieee80211_recv_action_register(IEEE80211_ACTION_CAT_BA, IEEE80211_ACTION_BA_ADDBA_RESPONSE,
                                   ht_recv_action_ba_addba_response);
    ieee80211_send_action_register(IEEE80211_ACTION_CAT_BA, IEEE80211_ACTION_BA_DELBA, ht_send_action_ba_delba);
    ieee80211_recv_action_register(IEEE80211_ACTION_CAT_PUBLIC, 0, public_recv_action_ht2040_coex);
}

void ampdu_free_rx_ba_index(uint8_t index)
{
    if (index >= sizeof(g_ic.ic_rx_ba_index)) {
        WIFI_LOGW(3, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10), "invalid free ba index=%d", index);
        return;
    }

    g_ic.ic_rx_ba_index[index] = 0;
}

int ampdu_alloc_rx_ba_index(struct ieee80211vap *vap)
{
    int first;
    int end;

    NET80211_ASSERT(4, vap, "ieee80211_ht.c", 274);

    if (vap == g_ic.ic_vap[WIFI_IF_STA]) {
        first = 0;
        end = 4;
    } else if (vap == g_ic.ic_vap[WIFI_IF_AP]) {
        first = 4;
        end = 8;
    } else {
        return -1;
    }

    for (int i = first; i < end; i++) {
        if (!g_ic.ic_rx_ba_index[i]) {
            g_ic.ic_rx_ba_index[i] = 1;
            return i;
        }
    }

    return -1;
}

void ieee80211_ht_deattach(struct ieee80211vap *vap)
{
    int ifx;

    NET80211_ASSERT(5, vap, "ieee80211_ht.c", 333);

    vap->iv_flags_ht = 0;
    vap->iv_htcaps = 0;
    vap->iv_ampdu_params = 0;
    ifx = vap == g_ic.ic_vap[WIFI_IF_STA] ? WIFI_IF_STA : WIFI_IF_AP;
    if (g_ic.byte592) {
        g_ic.byte592 &= ~BIT(ifx);
        if (!g_ic.byte592) {
            ieee80211_ampdu_stop_age_timer();
            g_osi_funcs_p->_timer_done(g_ic.ic_ampdu_age_timer);
        }
    }
}

static void addba_stop_timeout(struct ieee80211_tx_ampdu *tap)
{
    g_osi_funcs_p->_timer_disarm(&tap->txa_timer);
    g_osi_funcs_p->_timer_done(&tap->txa_timer);
}

static void ampdu_tx_stop(struct ieee80211_node *ni, uint8_t tid)
{
    if (tid >= WME_NUM_TID) {
        WIFI_LOGW(6, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10), "invalid tid=%d", tid);
        return;
    }

    struct ieee80211_tx_ampdu *tap = ni->ni_tx_ampdu[tid];

    if (tap) {
        uint8_t aid;

        if (ni->ni_vap == g_ic.ic_vap[WIFI_IF_STA])
            aid = 0;
        else if (ni->ni_vap == g_ic.ic_vap[WIFI_IF_AP])
            aid = ni->ni_associd;
        else if (ni->ni_vap == g_ic.vap668)
            aid = ni->ni_associd;
        else
            aid = 0;
        ic_ampdu_op(ni->ni_vap != g_ic.ic_vap[WIFI_IF_STA], aid, tap->txa_tid, 0, ni->ni_macaddr);
        addba_stop_timeout(tap);
        g_osi_funcs_p->_free(tap);
        ni->ni_tx_ampdu[tid] = NULL;
    }
}

static void addba_response_cb(uint8_t ifx, const uint8_t *mac, uint8_t tid, uint8_t status)
{
    struct ieee80211_rx_ampdu *rap;
    struct ieee80211_node *ni;

    if (ifx == WIFI_IF_STA) {
        if (!g_ic.ic_vap[WIFI_IF_STA]) {
            WIFI_LOGE(7, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10), "addba response cb: sta conn deleted");
            return;
        }

        ni = g_ic.ic_vap[WIFI_IF_STA]->iv_bss;
        if (!ni) {
            WIFI_LOGE(8, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10), "addba response cb: sta bss deleted");
            return;
        }

        if (memcmp(mac, ni->ni_macaddr, IEEE80211_ADDR_LEN)) {
            WIFI_LOGE(9, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10),
                      "addba response cb: bssid change from %02x:%02x:%02x:%02x:%02x:%02x to "
                      "%02x:%02x:%02x:%02x:%02x:%02x",
                      mac[0], mac[1], mac[2], mac[3], mac[4], mac[5], ni->ni_macaddr[0], ni->ni_macaddr[1],
                      ni->ni_macaddr[2], ni->ni_macaddr[3], ni->ni_macaddr[4], ni->ni_macaddr[5]);
            return;
        }

        rap = ni->ni_rx_ampdu[tid];
    } else {
        if (!g_ic.ic_vap[WIFI_IF_AP]) {
            WIFI_LOGE(10, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10), "addba response cb: ap conn deleted");
            return;
        }

        ni = cnx_node_search(mac);
        if (!ni) {
            WIFI_LOGE(11, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10), "addba response cb: ap bss deleted");
            return;
        }

        rap = ni->ni_rx_ampdu[tid];
    }

    if (!rap || !(rap->rxa_flags & IEEE80211_AGGR_XCHGPEND))
        return;

    rap->byte37 = status;
    if (status)
        return;

    rap->byte36 = 1;
    rap->rxa_flags &= ~IEEE80211_AGGR_XCHGPEND;
    rap->rxa_flags |= IEEE80211_AGGR_RUNNING | IEEE80211_AGGR_WAITRX;
    ic_add_rx_ba(ifx, rap->rxa_ba_index, ni->ni_macaddr, tid, rap->rxa_start, 64);
}

static void addba_response_txcb(struct esf_buf *eb)
{
    struct ieee80211_frame *wh;
    struct ieee80211_node *ni;
    uint8_t tid;
    int ifx;

    if (!eb) {
        WIFI_LOGE(13, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10), "addba response invalid param");
        return;
    }

    if (eb->txinfo->byte19 == 1)
        return;

    ifx = eb->txinfo->ifidx;
    wh = (struct ieee80211_frame *)eb->desc->buf;
    if (eb->bit13)
        wh = (struct ieee80211_frame *)((uint8_t *)wh + 8);
    tid = (((uint8_t *)wh)[29] >> 2) & 0xf;
    if (ifx == WIFI_IF_STA) {
        if (!g_ic.ic_vap[WIFI_IF_STA]) {
            WIFI_LOGE(14, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10), "addba response cb: sta conn deleted");
            return;
        }

        ni = g_ic.ic_vap[WIFI_IF_STA]->iv_bss;
        if (!ni) {
            WIFI_LOGE(15, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10), "addba response cb: sta bss deleted");
            return;
        }
    } else {
        if (!g_ic.ic_vap[WIFI_IF_AP]) {
            WIFI_LOGE(16, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10), "addba response cb: ap conn deleted");
            return;
        }

        ni = cnx_node_search(wh->i_addr1);
        if (!ni) {
            WIFI_LOGE(17, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10), "addba response cb: ap bss deleted");
            return;
        }
    }

    ampdu_rx_stop(ni, tid, 0);
}

static bool is_40_allowed(const struct chm_chan *home, int channel)
{
    int pri = home->chan;
    int sec;
    int affected_start;
    int affected_end;

    if (home->second == 1 && home->chan >= 1 && home->chan <= 9)
        sec = pri + 4;
    else
        sec = pri - 4;

    affected_start = (pri + sec) / 2 - 5;
    affected_end = (pri + sec) / 2 + 5;
    if (channel < affected_start || channel > affected_end)
        return true;

    return false;
}

static int public_recv_action_ht2040_coex(struct ieee80211_node *ni, const struct ieee80211_frame *wh,
                                          const uint8_t *frm, const uint8_t *efrm)
{
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_AP];
    uint8_t band = chm_get_current_band();
    const uint8_t *ie;
    bool ht40_allowed;
    int ret = -1;

    if (!vap)
        return ret;

    if (band == 1) {
        if (g_ic.ap_bandwidth != WIFI_BW40 || (vap->iv_flags_ht & IEEE80211_FHT_USEHT40)) {
            WIFI_LOGD(19, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(14),
                      "Ignore 20/40 BSS Coexist management frame, since 40 mhz is not enabled");
            return 0;
        }
    } else if (band == 2) {
        if (g_ic.ap_bandwidth_5g != WIFI_BW40 || (vap->iv_flags_ht & IEEE80211_FHT_USEHT40)) {
            WIFI_LOGD(20, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(14),
                      "Ignore 20/40 BSS Coexist management frame, since 40 mhz is not enabled");
            return 0;
        }
    }

    if (efrm - frm < 5u) {
        WIFI_LOGD(21, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(14),
                  "Ignore too short 20/40 BSS Coexist management frame");
        return 0;
    }

    if (frm[2] != IEEE80211_ELEMID_HT2040_COEX || !frm[3]) {
        WIFI_LOGD(22, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(14), "Unexpected 20/40 Coexist IE id=%u, len=%u",
                  frm[2], frm[3]);
        return 0;
    }

    if (frm[3] + 3 >= efrm - frm) {
        WIFI_LOGD(23, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(14), "Truncated 20/40 Coexist IE");
        return 0;
    }

    ht40_allowed = true;
    if (frm[4] & IEEE80211_HT2040_COEX_WIDTH_REQ) {
        struct ieee80211_node *sta = cnx_node_search(wh->i_addr2);

        if (!sta || !(sta->ni_flags & IEEE80211_NODE_AUTH)) {
            WIFI_LOGD(24, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(14),
                      "Ignore 20/40 BSS Coexist frame from non associated station");
            return 0;
        }

        WIFI_LOGD(25, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(14),
                  "20mhz BSS width req is set in BSS coexist information field");
        ht40_allowed = false;
    }

    if (frm[4] & IEEE80211_HT2040_COEX_INTOLERANT) {
        WIFI_LOGI(26, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(14),
                  "Intolerant bit is set in BSS coexist information field");
        ht40_allowed = false;
    }

    ie = frm + 4 + frm[3];
    while (efrm - ie > 2 && ie[0] == IEEE80211_ELEMID_HT2040_CHAN_REPORT && ie[1]) {
        int len = ie[1];
        struct chm_chan *home;

        WIFI_LOGD(27, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(14), "IEEE80211_ELEMID_HT2040_CHAN_REPORT");
        if (len >= efrm - ie - 1) {
            WIFI_LOGI(28, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(14), "Truncated 20/40 Intolerant Channel Report IE");
            break;
        }

        WIFI_LOGD(29, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(14),
                  "20/40 Bss Intolerant Channel report: Operating class %u", ie[2]);
        home = chm_get_home_channel();
        for (int i = 0; i < len - 1; i++) {
            uint8_t chan = ie[3 + i];

            if (home->chan == chan)
                continue;

            if (!is_40_allowed(home, chan)) {
                WIFI_LOGD(30, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(14), "20_40 Intolerant channel %d reported",
                          chan);
                ht40_allowed = false;
            }
        }
        ie += len + 2;
    }

    ret = 0;
    if (!ht40_allowed) {
        vap->iv_channel.second = 0;
        ieee80211_update_channel(&vap->iv_channel);
    }

    return ret;
}

static int ht_recv_action_ba_addba_response(struct ieee80211_node *ni, const struct ieee80211_frame *wh,
                                            const uint8_t *frm, const uint8_t *efrm)
{
    struct ieee80211_tx_ampdu *tap;
    uint8_t dialogtoken = frm[2];
    int code = frm[3] | frm[4] << 8;
    int baparamset = frm[5] | frm[6] << 8;
    int tid = (baparamset & IEEE80211_BAPS_TID) >> IEEE80211_BAPS_TID_S;
    uint8_t policy = (baparamset >> 1) & 1;
    int batimeout = frm[7] | frm[8] << 8;
    int bufsiz;
    uint8_t wnd;
    uint32_t bitmap;
    uint8_t aid;

    tap = ni->ni_tx_ampdu[tid];
    if (!tap) {
        WIFI_LOGW(31, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10), "[ADDBA]RX addba response, tid:%d, ba not setup",
                  tid);
        return 0;
    }

    addba_stop_timeout(tap);
    if (!(tap->txa_flags & IEEE80211_AGGR_XCHGPEND)) {
        WIFI_LOGW(32, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10),
                  "[ADDBA]RX addba response, tid:%d, txa_attempts:%d, state wrong txa_flags:0x%x", tid,
                  tap->txa_attempts, tap->txa_flags);
        return 0;
    }

    if (dialogtoken != tap->txa_token) {
        WIFI_LOGW(33, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10),
                  "[ADDBA]RX addba response, tid:%d, txa_attempts:%d, token mismatch, expect:%d(rx:%d), status:%d%s",
                  tid, tap->txa_attempts, tap->txa_token, dialogtoken, code, code == 37 ? "(declined)" : "");
        return 0;
    }

    if (policy != (tap->txa_flags & IEEE80211_AGGR_IMMEDIATE))
        return 0;

    if (code == IEEE80211_STATUS_SUCCESS) {
        wnd = tap->txa_wnd;
        bufsiz = baparamset >> IEEE80211_BAPS_BUFSIZ_S;
        tap->txa_wnd = bufsiz == 0 ? wnd : MIN(bufsiz, wnd);
        if (!g_wifi_menuconfig.tx_buf_type && g_wifi_menuconfig.static_tx_buf_num > 5 &&
            tap->txa_wnd > g_wifi_menuconfig.static_tx_buf_num / 2)
            tap->txa_wnd = g_wifi_menuconfig.static_tx_buf_num / 2;

        struct ieee80211vap *sta = g_ic.ic_vap[WIFI_IF_STA];

        if (ni->ni_vap == g_ic.ic_vap[WIFI_IF_AP])
            aid = ni->ni_associd;
        else if (ni->ni_vap == g_ic.vap668)
            aid = ni->ni_associd;
        else
            aid = 0;
        ic_ampdu_op(ni->ni_vap != sta, aid, tid, 1, ni->ni_macaddr);
        tap->txa_attempts = 0;
        tap->txa_flags |= IEEE80211_AGGR_RUNNING;
        ni->ni_tx_ampdu_bitmap |= 1 << tid;
        if ((ni->ni_flags & IEEE80211_NODE_AMSDU_TX) && (baparamset & IEEE80211_BAPS_AMSDU))
            tap->txa_flags |= IEEE80211_AGGR_AMSDU;
        if (wifi_he_get_hetb_tid_bitmap() & (1UL << tid))
            hal_he_set_tid_bitmap(tid);
        bitmap = wifi_he_get_hetb_tid_bitmap();
        WIFI_LOGI(37, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10),
                  "[ADDBA]RX addba response, status:%d, tid:%d/tb:%d(0x%x), bufsize:%d, batimeout:%d, txa_wnd:%d", code,
                  tid, (bitmap >> tid) & 1, wifi_he_get_hetb_tid_bitmap(), bufsiz, batimeout, tap->txa_wnd);
    } else {
        tap->txa_flags |= IEEE80211_AGGR_NAK;
        WIFI_LOGI(38, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10), "[ADDBA]RX addba response, status:%d", code);
    }

    return 0;
}

int ieee80211_cal_tx_pps(struct ieee80211vap *vap, int ac)
{
    uint32_t now = hal_now();
    struct ieee80211_tx_pps *pps = &vap->iv_tx_pps[ac];

    pps->count++;
    if (!pps->start) {
        pps->start = now;
    } else if (now - pps->start > 100000) {
        pps->pps = pps->count;
        pps->count = 0;
        pps->start = now;
    }

    return 0;
}

int ieee80211_ampdu_enable(struct ieee80211_node *ni, uint8_t tid)
{
    return 1;
}

static int ieee80211_ampdu_timeout(void *arg)
{
    return ieee80211_timer_process(7, 18, arg);
}

static int addba_timeout(void *arg)
{
    return ieee80211_timer_process(7, 10, arg);
}

void addba_timeout_process(struct ieee80211_tx_ampdu *tap)
{
    if (tap) {
        tap->txa_attempts++;
        tap->txa_flags &= ~IEEE80211_AGGR_XCHGPEND;
    }
}

uint8_t wifi_he_get_hetb_tid_bawin(uint32_t tid);

static void addba_start_timeout(struct ieee80211_tx_ampdu *tap)
{
    g_osi_funcs_p->_timer_disarm(&tap->txa_timer);
    g_osi_funcs_p->_timer_done(&tap->txa_timer);
    g_osi_funcs_p->_timer_setfn(&tap->txa_timer, addba_timeout, tap);
    if (tap->txa_attempts > 2)
        g_osi_funcs_p->_timer_arm(&tap->txa_timer, 10000, false);
    else
        g_osi_funcs_p->_timer_arm(&tap->txa_timer, 1000, false);
    tap->txa_flags |= IEEE80211_AGGR_XCHGPEND;
}

static int ieee80211_addba_request(struct ieee80211_node *ni,
                                 struct ieee80211_tx_ampdu *tap,
                                 int dialogtoken, int baparamset, int batimeout)
{
    tap->txa_flags |= 1;
    tap->txa_wnd = baparamset >> 6;
    uint8_t *token = &tap->txa_token;

    *token = dialogtoken;
    addba_start_timeout(tap);
    return 1;
}

int ieee80211_ampdu_request(struct ieee80211_node *ni, uint8_t tid)
{
    static int tokens;
    uint32_t window = 64;

    if (ni->ni_phymode == 7)
        window = wifi_he_get_hetb_tid_bawin(tid);
    hal_now();
    struct ieee80211_tx_ampdu *tap = ni->ni_tx_ampdu[tid];

    if (!tap) {
        tap = g_osi_funcs_p->_wifi_zalloc(sizeof(*tap));
        if (!tap)
            return 1;
        tap->txa_ni = ni;
        tap->txa_tid = tid;
        ni->ni_tx_ampdu[tid] = tap;
    }
    if (!(tap->txa_flags & 8))
        tap->txa_flags |= 8;
    tap->txa_flags &= ~0x10;
    int dialog = (tokens + 1) % 63;
    uint16_t args[5];
    int parameters = ((tid << 2) & 0x3c) | (window << 6) | 2;

    tap->txa_start = ni->ni_txseqs[tid];
    args[0] = dialog;
    args[1] = 0;
    args[2] = parameters;
    args[3] = 0;
    if (ni->ni_flags & IEEE80211_NODE_AMSDU_TX)
        args[2] |= 1;
    ieee80211_addba_request(ni, tap, dialog, args[2], args[3]);
    tokens = dialog;
    args[4] = (tap->txa_start << 4) & 0xfff0;
    WIFI_LOGI(36, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10),
              "[ADDBA]TX addba request, tid:%d, dialogtoken:%d, bufsize:%d, A-MSDU:%d(%s), policy:%d(%s), ssn:%d(0x%x)",
              tid, dialog, window, 0, "not supported", 1, "IMR", args[3], args[4]);
    return ieee80211_send_action(ni, IEEE80211_ACTION_CAT_BA, 0, args);
}
void ieee80211_ampdu_stop(struct ieee80211_node *ni, struct ieee80211_tx_ampdu *tap, int reason)
{
    uint16_t args[3];

    tap->txa_flags &= ~IEEE80211_AGGR_BARPEND;
    if (tap->txa_flags & IEEE80211_AGGR_RUNNING) {
        uint8_t tid = tap->txa_tid;

        ampdu_tx_stop(ni, tid);
        args[0] = tid;
        args[1] = IEEE80211_DELBAPS_INIT;
        args[2] = reason;
        ieee80211_send_action(ni, IEEE80211_ACTION_CAT_BA, IEEE80211_ACTION_BA_DELBA, args);
    }
}

static void ampdu_rx_stop(struct ieee80211_node *ni, uint8_t tid, int reason)
{
    struct ieee80211_rx_ampdu *rap = ni->ni_rx_ampdu[tid];

    if (tid >= WME_NUM_TID) {
        WIFI_LOGW(39, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10), "invalid tid=%d", tid);
        return;
    }

    if (!rap)
        return;

    for (int i = 0; i < rap->rxa_wnd; i++) {
        struct esf_buf *eb = rap->rxa_m[i];

        if (!eb)
            continue;

        rap->rxa_m[i] = NULL;
        rap->rxa_qbytes -= eb->payload_len;
        ic_ebuf_recycle_rx(eb);
        if (--rap->rxa_qframes == 0)
            break;
    }

    rap->rxa_flags &= ~(IEEE80211_AGGR_XCHGPEND | IEEE80211_AGGR_RUNNING | IEEE80211_AGGR_WAITRX);
    ic_del_rx_ba(rap->rxa_ba_index);
    ampdu_free_rx_ba_index(rap->rxa_ba_index);
    if (rap->rxa_m)
        g_osi_funcs_p->_free(rap->rxa_m);
    g_osi_funcs_p->_free(rap);
    ni->ni_rx_ampdu[tid] = NULL;
    ni->ni_rx_ampdu_bitmap &= ~(1 << tid);
}

static int ampdu_rx_start(struct ieee80211_node *ni, int baparamset, int batimeout, int baseqctl, uint8_t token)
{
    uint8_t bawmax = g_wifi_menuconfig.rx_ba_win;
    struct ieee80211_rx_ampdu *rap;
    int bufsiz;
    uint8_t tid;
    int index;

    NET80211_ASSERT(40, ni, "ieee80211_ht.c", 1211);

    tid = (baparamset & IEEE80211_BAPS_TID) >> IEEE80211_BAPS_TID_S;
    ampdu_rx_stop(ni, tid, 0);
    index = ampdu_alloc_rx_ba_index(ni->ni_vap);
    if (index == -1)
        return 1;

    rap = g_osi_funcs_p->_wifi_zalloc(sizeof(*rap));
    if (!rap) {
        WIFI_LOGE(41, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10), "rap mem fail tid=%d", tid);
        return 1;
    }

    rap->rxa_m = g_osi_funcs_p->_wifi_zalloc(bawmax * sizeof(*rap->rxa_m));
    if (!rap->rxa_m) {
        g_osi_funcs_p->_free(rap);
        WIFI_LOGE(42, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10), "rxa_eb mem fail tid=%d", tid);
        return 1;
    }

    ni->ni_rx_ampdu[tid] = rap;
    bufsiz = baparamset >> IEEE80211_BAPS_BUFSIZ_S;
    rap->rxa_ba_index = index;
    rap->rxa_wnd = bufsiz == 0 ? bawmax : MIN(bufsiz, bawmax);
    rap->rxa_flags |= IEEE80211_AGGR_XCHGPEND;
    rap->rxa_seqstart = rap->rxa_start = baseqctl >> IEEE80211_BASEQ_START_S;
    rap->rxa_token = token;
    ni->ni_rx_ampdu_bitmap |= 1 << tid;

    return 0;
}

void WIFI_RX_IRAM_SECTION(43) ampdu_dispatch(struct ieee80211_node *ni, struct esf_buf *eb)
{
    NET80211_ASSERT(44, ni && ni->ni_vap, "ieee80211_ht.c", 1287);

    struct ieee80211vap *vap = ni->ni_vap;

    eb->rxinfo->flags |= 0x20;
    if (vap == g_ic.ic_vap[WIFI_IF_STA])
        sta_input(vap, eb, 0, 0);
    else
        ((void (*)(struct ieee80211vap *, struct esf_buf *, int, int,
                   struct ieee80211_node *))net80211_funcs->_hostap_input)(vap, eb, 0, 0, ni);
}

void ampdu_dispatch_movement(struct ieee80211_rx_ampdu *rap, int start)
{
    int n = rap->rxa_qframes;

    if (!n)
        return;

    for (int i = start + 1; i < rap->rxa_wnd; i++) {
        if (rap->rxa_m[i]) {
            rap->rxa_m[i - start] = rap->rxa_m[i];
            rap->rxa_m[i] = NULL;
            if (--n == 0)
                return;
        }
    }
}

void WIFI_RX_IRAM_SECTION(45) ampdu_dispatch_as_many_as_possible(struct ieee80211_rx_ampdu *rap,
                                                               struct ieee80211_node *ni)
{
    int i;

    NET80211_ASSERT(46, rap && ni, "ieee80211_ht.c", 1337);

    for (i = 1; i < rap->rxa_wnd; i++) {
        struct esf_buf *eb = rap->rxa_m[i];

        if (!eb)
            break;
        rap->rxa_m[i] = NULL;
        rap->rxa_qbytes -= eb->payload_len;
        rap->rxa_qframes--;
        ampdu_dispatch(ni, eb);
    }

    ampdu_dispatch_movement(rap, (uint8_t)i);
    rap->rxa_start = (rap->rxa_start + i) & 0xfff;
}

void WIFI_RX_IRAM_SECTION(47) ampdu_dispatch_all(struct ieee80211_node *ni, struct ieee80211_rx_ampdu *rap)
{
    int i;

    NET80211_ASSERT(48, ni && rap, "ieee80211_ht.c", 1361);

    for (i = 0; i < rap->rxa_wnd; i++) {
        struct esf_buf *eb = rap->rxa_m[i];

        if (eb) {
            rap->rxa_m[i] = NULL;
            rap->rxa_qbytes -= eb->payload_len;
            rap->rxa_qframes--;
            ampdu_dispatch(ni, eb);
            if (!rap->rxa_qframes)
                break;
        }
    }

    rap->rxa_start = (rap->rxa_start + i + 1) & 0xfff;
}

void WIFI_RX_IRAM_SECTION(49) ampdu_dispatch_upto(struct ieee80211_node *ni, struct ieee80211_rx_ampdu *rap,
                                               uint16_t winstart)
{
    int i;
    uint16_t seqno;
    int next;

    NET80211_ASSERT(50, ni && rap, "ieee80211_ht.c", 1390);

    seqno = rap->rxa_start;
    for (i = 0; i < rap->rxa_wnd; i++) {
        struct esf_buf *eb = rap->rxa_m[i];

        next = seqno + 1;
        if (eb) {
            rap->rxa_m[i] = NULL;
            rap->rxa_qbytes -= eb->payload_len;
            rap->rxa_qframes--;
            ampdu_dispatch(ni, eb);
        } else {
            if (((winstart + 0x1000 - next) & 0xfff) >= 2047)
                break;
            g_hmac_cnt.reorder++;
        }
        seqno++;
        seqno &= 0xfff;
    }

    next = seqno + 1;
    ampdu_dispatch_movement(rap, (uint8_t)i);
    if (((winstart + 0x1000 - next) & 0xfff) >= 2047)
        winstart = seqno;
    rap->rxa_start = winstart;
}

static int ampdu_rx_age(struct ieee80211_node *ni, struct ieee80211_rx_ampdu *rap)
{
    int age = 600000;
    int n = rap->rxa_qframes;
    uint32_t now;

    if (n <= 0)
        return age;

    now = hal_now();
    for (uint8_t i = rap->rxa_wnd - 1; i; i--) {
        struct esf_buf *eb = rap->rxa_m[i];

        if (eb) {
            int remaining = (int)(eb->rxinfo->timestamp + 300000 - now);

            if (remaining <= 0) {
                ampdu_dispatch_upto(ni, rap, (rap->rxa_start + i + 1) & 0xfff);
                break;
            }
            if (remaining < age)
                age = remaining;
            if (--n == 0)
                break;
        }
    }

    return age;
}

static int ieee80211_ampdu_age_bss(struct ieee80211_node *ni, int *next_age)
{
    *next_age = 600000;

    if (ni) {
        uint32_t tids = ni->ni_rx_ampdu_bitmap;

        while (tids) {
            int tid = __builtin_ctz(tids);
            struct ieee80211_rx_ampdu *rap = ni->ni_rx_ampdu[tid];
            int age = 600000;

            if (!rap)
                WIFI_LOGE(51, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10), "age_reorder: null rap");
            else
                age = ampdu_rx_age(ni, rap);
            if (age < *next_age)
                *next_age = age;
            tids &= ~(1u << tid);
        }
    }

    return 0;
}

int ieee80211_ampdu_start_age_timer(uint32_t usec)
{
    if (!g_ic.ic_ampdu_age_timer_armed) {
        NET80211_ASSERT(52, g_ic.byte592, "ieee80211_ht.c", 1601);
        g_osi_funcs_p->_timer_arm_us(g_ic.ic_ampdu_age_timer, usec, false);
        g_ic.ic_ampdu_age_timer_armed = 1;
    }
    return 0;
}

static int ieee80211_ampdu_stop_age_timer(void)
{
    if (!g_ic.ic_ampdu_age_timer_armed)
        return 0;

    g_ic.ic_ampdu_age_timer_armed = 0;
    g_osi_funcs_p->_timer_disarm(g_ic.ic_ampdu_age_timer);

    return 0;
}

void ieee80211_ampdu_age_all(void)
{
    struct ieee80211vap *sta = g_ic.ic_vap[WIFI_IF_STA];
    struct ieee80211vap *ap = g_ic.ic_vap[WIFI_IF_AP];
    int age = 600000;

    if (sta) {
        int next_age;

        ieee80211_ampdu_age_bss(sta->iv_bss, &next_age);
        age = next_age;
    }

    if (ap && ap->iv_aid_bitmap) {
        uint32_t aid_bitmap = ap->iv_aid_bitmap;

        do {
            int aid = __builtin_ctz(aid_bitmap);
            struct ieee80211_node *ni;
            int next_age;

            if (aid <= IEEE80211_AID_NODE_MAX)
                ni = ap->iv_aid_node[aid];
            else
                ni = ap->iv_aid_node_ext[aid - IEEE80211_AID_NODE_MAX - 1];
            ieee80211_ampdu_age_bss(ni, &next_age);
            if (next_age < age)
                age = next_age;
            aid_bitmap &= ~(1u << aid);
        } while (aid_bitmap);
    }

    ieee80211_ampdu_stop_age_timer();
    if (age != 600000) {
        if (age < 100000)
            age = 100000;
        ieee80211_ampdu_start_age_timer(age);
    }
}

void ampdu_process_multicast_address_qos_frame(struct ieee80211_rx_ampdu *rap, uint16_t seqno)
{
    uint32_t ssn;
    uint32_t bitmap0 = 0;
    uint32_t bitmap1 = 0;
    int off = (seqno + 4096 - rap->rxa_start) & 0xfff;

    if (off < rap->rxa_wnd || ((seqno + 4096 - rap->rxa_start) & 0x800))
        return;

    ssn = rap->rxa_start;
    if (off >= 2 * rap->rxa_wnd && rap->rxa_qframes) {
        for (int i = 0; i < rap->rxa_wnd; i++) {
            if (!rap->rxa_m[i])
                continue;

            /* For i of 32 and above, the shift uses only the low five bits of i. */
            if (i < 32)
                bitmap1 |= BIT(i);
            else
                bitmap0 |= BIT(i);
        }
    }

    hal_ba_session_restore_by_hw_index(rap->rxa_ba_index, &ssn, &bitmap0, &bitmap1);
}

int WIFI_RX_IRAM_SECTION(53) ieee80211_ampdu_reorder(struct ieee80211_node *ni, struct esf_buf *eb)
{
    struct wdev_rx_ctrl *rx = eb->buf;
    struct ieee80211_rx_ampdu *rap;
    struct ieee80211_frame *wh;
    uint16_t rxseq;
    uint8_t qos;
    int dir;
    int tid;
    bool reset;
    int off;

    NET80211_ASSERT(54, ni, "ieee80211_ht.c", 1686);

    wh = (struct ieee80211_frame *)eb->desc->buf;
    if (eb->bit13)
        wh = (struct ieee80211_frame *)((uint8_t *)wh + 8);
    if (wh->i_fc[0] != (IEEE80211_FC0_TYPE_DATA | IEEE80211_FC0_SUBTYPE_QOS))
        return 0;

    dir = wh->i_fc[1] & IEEE80211_FC1_DIR_MASK;
    if (dir == IEEE80211_FC1_DIR_DSTODS)
        qos = ((struct ieee80211_qosframe_addr4 *)wh)->i_qos[0];
    else
        qos = ((struct ieee80211_qosframe *)wh)->i_qos[0];
    tid = qos & IEEE80211_QOS_TID;
    if (tid >= WME_NUM_TID) {
        WIFI_LOGW(55, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10), "discard, invalid tid=%d", tid);
        ic_ebuf_recycle_rx(eb);
        return 1;
    }

    if (dir == IEEE80211_FC1_DIR_FROMDS && IEEE80211_IS_MULTICAST(wh->i_addr1) &&
        (((struct ieee80211_qosframe *)wh)->i_qos[0] & IEEE80211_QOS_ACKPOLICY) == IEEE80211_QOS_ACKPOLICY_NOACK)
        return 0;

    rap = ni->ni_rx_ampdu[tid];
    if (!rap || !(rap->rxa_flags & IEEE80211_AGGR_RUNNING))
        return 0;

    rxseq = wh->i_seq;
    if ((rxseq & IEEE80211_SEQ_FRAG_MASK) || (wh->i_fc[1] & IEEE80211_FC1_MORE_FRAG)) {
        WIFI_LOGW(56, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10),
                  "discard: fragments not support%s, bb_format:%d, single:%d, rx_state:0x%x, sig_len:%d, seq:%d, "
                  "frag:%d",
                  (eb->rxinfo->flags & ESF_RX_INFO_AMPDU) ? " in ampdu" : "", rx->cur_bb_format, rx->cur_single_mpdu,
                  rx->rx_state, rx->sig_len, rxseq >> IEEE80211_SEQ_SEQ_SHIFT, rxseq & IEEE80211_SEQ_FRAG_MASK);
        ic_ebuf_recycle_rx(eb);
        return 1;
    }

    rxseq >>= IEEE80211_SEQ_SEQ_SHIFT;
    if (IEEE80211_IS_MULTICAST(wh->i_addr1)) {
        ampdu_process_multicast_address_qos_frame(rap, rxseq);
        return 0;
    }

    rap->rxa_nframes++;
    reset = false;
    if ((eb->rxinfo->flags & ESF_RX_INFO_AMPDU) && (rap->rxa_flags & IEEE80211_AGGR_WAITRX)) {
        rap->rxa_flags &= ~IEEE80211_AGGR_WAITRX;
        reset = true;
    }

again:
    if (rxseq == rap->rxa_start) {
        if (rap->rxa_qframes) {
            ampdu_dispatch(ni, eb);
            ampdu_dispatch_as_many_as_possible(rap, ni);
            return 1;
        }

        rap->rxa_start = IEEE80211_SEQ_INC(rxseq);
        return 0;
    }

    off = IEEE80211_SEQ_SUB(rxseq, rap->rxa_start);
    if (off < rap->rxa_wnd) {
        if (rap->rxa_m[off]) {
            ic_ebuf_recycle_rx(eb);
            return 1;
        }

        if (!rap->rxa_qframes)
            ieee80211_ampdu_start_age_timer(300000);
        rap->rxa_m[off] = eb;
        rap->rxa_qframes++;
        rap->rxa_qbytes += eb->payload_len;
        return 1;
    }

    if (off < IEEE80211_SEQ_BA_RANGE) {
        ampdu_dispatch_upto(ni, rap, IEEE80211_SEQ_INC(IEEE80211_SEQ_SUB(rxseq, rap->rxa_wnd)));
        goto again;
    }

    if (reset) {
        ampdu_dispatch_all(ni, rap);
        if (rx->cur_bb_format > 3) {
            rap->rxa_start = rxseq;
        } else {
            rap->rxa_start = rap->rxa_seqstart;
            if (IEEE80211_SEQ_SUB(rxseq, rap->rxa_seqstart) >= IEEE80211_SEQ_BA_RANGE)
                rap->rxa_start = IEEE80211_SEQ_INC(IEEE80211_SEQ_SUB(rxseq, rap->rxa_wnd));
            ic_reset_rx_ba(rap->rxa_ba_index, tid, rap->rxa_start, 64);
        }
        reset = false;
        goto again;
    }

    if (!(eb->rxinfo->flags & ESF_RX_INFO_AMPDU) && (rap->rxa_flags & IEEE80211_AGGR_WAITRX)) {
        ampdu_dispatch_all(ni, rap);
        rap->rxa_start = rxseq;
        goto again;
    }

    g_hmac_cnt.oos++;
    ic_ebuf_recycle_rx(eb);

    return 1;
}

void ieee80211_process_bar_info(struct ieee80211_node *ni, uint16_t barctl, uint16_t seqctl)
{
    uint32_t tid = barctl >> 12;

    if (tid < WME_NUM_TID) {
        struct ieee80211_rx_ampdu *rap = ni->ni_rx_ampdu[tid];

        if (rap && (rap->rxa_flags & IEEE80211_AGGR_RUNNING)) {
            uint16_t seqno = seqctl >> 4;

            if (seqno != rap->rxa_start && !((seqno + 0x1000 - rap->rxa_start) & 0x800))
                ampdu_dispatch_upto(ni, rap, seqno);
        }
    }
}

void ieee80211_recv_bar(struct ieee80211_node *ni, struct esf_buf *eb)
{
    NET80211_ASSERT(57, ni && eb, "ieee80211_ht.c", 1954);

    uint8_t *frm = (uint8_t *)eb->desc->buf;

    if (eb->half36 & 0x2000)
        frm += 8;
    ieee80211_process_bar_info(ni, frm[16] | (frm[17] << 8), frm[18] | (frm[19] << 8));
}

void ieee80211_ht_node_cleanup(struct ieee80211_node *ni)
{
    if (!ni)
        return;

    for (int tid = 0; tid < WME_NUM_TID; tid++) {
        ampdu_tx_stop(ni, tid);
        ampdu_rx_stop(ni, tid, 0);
    }

    ni->ni_htcap = 0;
    ni->ni_flags &= ~IEEE80211_NODE_HT;
}

void ieee80211_ht_node_init(struct ieee80211_node *ni)
{
    NET80211_ASSERT(58, ni, "ieee80211_ht.c", 1978);

    struct ieee80211vap *vap = ni->ni_vap;

    if (ni->ni_flags & IEEE80211_NODE_HT)
        ieee80211_ht_node_cleanup(ni);
    ni->ni_flags |= IEEE80211_NODE_HT;
    if ((vap->iv_flags_ht & IEEE80211_FHT_AMPDU_TX) &&
        (vap->iv_ifidx != WIFI_IF_STA || g_ic.sta_pairwise_cipher != 1))
        ni->ni_flags |= IEEE80211_NODE_AMPDU;
    if (vap->iv_flags_ht & IEEE80211_FHT_AMSDU_TX)
        ni->ni_flags |= IEEE80211_NODE_AMSDU_TX;
}

void ieee80211_parse_htcap(struct ieee80211_node *ni, const uint8_t *ie)
{
    NET80211_ASSERT(59, ni && ie, "ieee80211_ht.c", 2082);

    if (ie[0] == IEEE80211_ELEMID_VENDOR) {
        ni->ni_flags |= IEEE80211_NODE_HTCOMPAT;
        ie += 4;
    } else if (g_ic.sta_pairwise_cipher != 1) {
        ni->ni_flags |= IEEE80211_NODE_HT;
    }

    ni->ni_htcap = ie[2] | (ie[3] << 8);
    ni->ni_htparam = ie[4];

    struct ieee80211vap *vap = ni->ni_vap;

    ni->ni_flags &= ~(IEEE80211_NODE_SGI20 | IEEE80211_NODE_SGI40);
    if ((ni->ni_htcap & IEEE80211_HTCAP_SHORTGI20) && (vap->iv_flags_ht & IEEE80211_FHT_SHORTGI20))
        ni->ni_flags |= IEEE80211_NODE_SGI20;
    if ((ni->ni_htcap & IEEE80211_HTCAP_SHORTGI40) && (vap->iv_flags_ht & IEEE80211_FHT_SHORTGI40))
        ni->ni_flags |= IEEE80211_NODE_SGI40;

    uint32_t rx_mcs = ie[5];
    struct {
        uint8_t mcs;
        uint8_t rate;
    } rates[8] = {
        {7, 130}, {6, 117}, {5, 104}, {4, 78},
        {3, 52}, {2, 39}, {1, 26}, {0, 13},
    };
    uint8_t rate = 0;

    if (rx_mcs <= 128)
        ni->ni_rate_sig_n = 1;
    for (uint8_t i = 0; i < 8; i++) {
        if ((rx_mcs >> (7 - i)) & 1) {
            if (i == 0 && (ni->ni_flags & (IEEE80211_NODE_SGI20 | IEEE80211_NODE_SGI40)))
                rate = 144;
            else
                rate = rates[i].rate;
            break;
        }
    }
    ni->ni_max_rate_n = rate;
}

int ieee80211_has_ht40_bss(void)
{
    uint32_t mode = g_wifi_nvs->mode;

    if (mode == WIFI_MODE_STA || mode == WIFI_MODE_APSTA) {
        struct ieee80211vap *sta = g_ic.ic_vap[WIFI_IF_STA];

        if (sta && sta->iv_bss) {
            struct ieee80211_node *ni = sta->iv_bss;
            uint8_t channel;

            if (ni->ni_channel.second == WIFI_SECOND_CHAN_ABOVE) {
                channel = ni->ni_channel.chan - 1;
            } else if (ni->ni_channel.second == WIFI_SECOND_CHAN_BELOW) {
                channel = ni->ni_channel.chan - 5;
            } else {
                goto ap;
            }
            if (channel < 9)
                return 1;
        }
    }
ap:
    if (mode - WIFI_MODE_AP > 1u)
        return 0;
    struct ieee80211vap *ap = g_ic.ic_vap[WIFI_IF_AP];

    if (!ap)
        return 0;
    for (uint8_t aid = 1; aid <= g_wifi_nvs->ap_max_connection; aid++) {
        struct ieee80211_node *ni;

        if (aid <= IEEE80211_AID_NODE_MAX)
            ni = ap->iv_aid_node[aid];
        else
            ni = ap->iv_aid_node_ext[aid - IEEE80211_AID_NODE_MAX - 1];
        if (ni && ni->ni_associd) {
            if ((ni->ni_channel.second == WIFI_SECOND_CHAN_ABOVE &&
                 ni->ni_channel.chan >= 1 && ni->ni_channel.chan <= 9) ||
                (ni->ni_channel.second == WIFI_SECOND_CHAN_BELOW &&
                 ni->ni_channel.chan >= 5 && ni->ni_channel.chan <= 13))
                return 1;
        }
    }
    return 0;
}

void ieee80211_update_channel(struct chm_chan *channel)
{
    struct chm_chan *home = chm_get_home_channel();
    struct ieee80211vap *ap = g_ic.ic_vap[WIFI_IF_AP];
    struct ieee80211vap *sta = g_ic.ic_vap[WIFI_IF_STA];
    struct chm_chan new_chan = { 0 };

    if (channel && channel->second && !ieee80211_is_40mhz_valid_bw(channel->chan)) {
        WIFI_LOGW(65, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "40Mhz not supported, updated bw to 20Mhz");
        channel->second = 0;
    }

    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_AP];
    struct ieee80211vap *sta_vap = g_ic.ic_vap[WIFI_IF_STA];

    if (vap) {
        struct chm_chan *chan = channel;

        if (!chan) {
            if (!sta_vap || !sta_vap->iv_bss || !sta_vap->iv_state)
                goto nodes;
            chan = &sta_vap->iv_bss->ni_channel;
        }

        struct chm_chan *ap_chan = &vap->iv_channel;
        uint8_t phymode = g_ic.ap_phymode;

        NET80211_ASSERT(62, chan->chan >= 1 && chan->chan <= 14, "ieee80211_ht.c", 2212);

        uint8_t old_chan = ap_chan->chan;
        uint8_t old_second = ap_chan->second;
        bool changed = false;

        if (chan->chan != old_chan) {
            ap_chan->chan = chan->chan;
            changed = true;
        }
        uint8_t second;

        if (__predict_true(old_second && (second = chan->second))) {
            if (old_second != second) {
                ap_chan->second = second;
                changed = true;
            }
        } else if (old_second && changed) {
            chm_set_snd_chan(ap_chan);
        }
        if (!changed)
            goto nodes;

        WIFI_LOGI(63, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(14), "ap channel adjust o:%u,%u n:%u,%u", old_chan,
                  old_second, ap_chan->chan, ap_chan->second);
        if (ap_chan->chan == 14) {
            vap->iv_phymode = IEEE80211_PHYMODE_11B;
            ap_chan->second = 0;
            ieee80211_phy_init(vap, WIFI_BAND_2G, IEEE80211_PHYMODE_11B);
            ieee80211_ht_deattach(vap);
            ieee80211_he_deattach(vap);
            ieee80211_set_phy_bw(WIFI_IF_AP, WIFI_BW20, WIFI_BAND_2G);
        }
        if (old_chan == 14 && phymode != IEEE80211_PHYMODE_11B) {
            uint8_t band = ap_chan->chan > 14 ? WIFI_BAND_5G : WIFI_BAND_2G;

            vap->iv_phymode = phymode;
            ieee80211_phy_init(vap, band, phymode);
            if (phymode == IEEE80211_PHYMODE_11BGN) {
                ieee80211_ht_attach(vap);
            } else if (phymode == IEEE80211_PHYMODE_11AX) {
                ieee80211_ht_attach(vap);
                ieee80211_he_attach(vap);
            }
            if (chan->second) {
                ap_chan->second = chan->second;
                ieee80211_set_phy_bw(WIFI_IF_AP, WIFI_BW40, band);
            }
        }
        if (!ieee80211_is_40mhz_valid_bw(ap_chan->chan)) {
            WIFI_LOGI(64, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "40Mhz not supported, updated bw to 20Mhz");
            ap_chan->second = 0;
        }

        for (int aid = 1; aid <= g_wifi_nvs->ap_max_connection; aid++) {
            struct ieee80211_node *ni;

            if (aid <= IEEE80211_AID_NODE_MAX)
                ni = vap->iv_aid_node[aid];
            else
                ni = vap->iv_aid_node_ext[aid - IEEE80211_AID_NODE_MAX - 1];
            if (!ni || !ni->ni_associd)
                continue;

            ni->ni_channel.chan = ap_chan->chan;
            if (!ap_chan->second) {
                if ((ni->ni_channel.second == WIFI_SECOND_CHAN_ABOVE && ni->ni_channel.chan >= 1 && ni->ni_channel.chan <= 9) ||
                    (ni->ni_channel.second == WIFI_SECOND_CHAN_BELOW && ni->ni_channel.chan >= 5 && ni->ni_channel.chan <= 13)) {
                    ni->ni_channel.second = 0;

                    uint8_t phy_type = ieee80211_phy_type_get(ni);

                    ic_update_trc_params(WIFI_IF_AP, ni->ni_associd, phy_type, ni->ni_htparam);
                }
            } else if ((ni->ni_channel.second == WIFI_SECOND_CHAN_ABOVE && ni->ni_channel.chan >= 1 && ni->ni_channel.chan <= 9) ||
                       (ni->ni_channel.second == WIFI_SECOND_CHAN_BELOW && ni->ni_channel.chan >= 5 && ni->ni_channel.chan <= 13)) {
                ni->ni_channel.second = ap_chan->second;
            }
        }
    }

nodes:
    if (ap) {
        for (int aid = 1; aid <= g_wifi_nvs->ap_max_connection; aid++) {
            struct ieee80211_node *ni;

            if (aid <= IEEE80211_AID_NODE_MAX)
                ni = ap->iv_aid_node[aid];
            else
                ni = ap->iv_aid_node_ext[aid - IEEE80211_AID_NODE_MAX - 1];
            if (!ni || !ni->ni_associd)
                continue;
            if (((ni->ni_channel.second == WIFI_SECOND_CHAN_ABOVE && ni->ni_channel.chan >= 1 && ni->ni_channel.chan <= 9) ||
                 (ni->ni_channel.second == WIFI_SECOND_CHAN_BELOW && ni->ni_channel.chan >= 5 && ni->ni_channel.chan <= 13)) &&
                !ap->iv_channel.second) {
                ni->ni_channel.second = 0;
            } else if ((ni->ni_htcap & IEEE80211_HTCAP_CHWIDTH40) && !ni->ni_channel.second) {
                if ((ap->iv_channel.second == WIFI_SECOND_CHAN_ABOVE && ap->iv_channel.chan >= 1 && ap->iv_channel.chan <= 9) ||
                    (ap->iv_channel.second == WIFI_SECOND_CHAN_BELOW && ap->iv_channel.chan >= 5 && ap->iv_channel.chan <= 13))
                    ni->ni_channel.second = ap->iv_channel.second;
            }
        }
    }

    uint8_t coex_chan;

    new_chan.second = 0;
    if (ap) {
        new_chan.chan = ap->iv_channel.chan;
        coex_chan = new_chan.chan;
    } else if (sta) {
        new_chan.chan = sta->iv_channel.chan;
        coex_chan = channel ? new_chan.chan : 0;
    } else {
        return;
    }

    if (ieee80211_has_ht40_bss()) {
        if (ap && ((ap->iv_channel.second == WIFI_SECOND_CHAN_ABOVE && ap->iv_channel.chan >= 1 && ap->iv_channel.chan <= 9) ||
                   (ap->iv_channel.second == WIFI_SECOND_CHAN_BELOW && ap->iv_channel.chan >= 5 && ap->iv_channel.chan <= 13)))
            new_chan.second = ap->iv_channel.second;
        else if (sta && sta->iv_bss)
            new_chan.second = sta->iv_bss->ni_channel.second;
    } else if (channel && ((channel->second == WIFI_SECOND_CHAN_ABOVE && channel->chan >= 1 && channel->chan <= 9) ||
                           (channel->second == WIFI_SECOND_CHAN_BELOW && channel->chan >= 5 && channel->chan <= 13))) {
        new_chan.second = channel->second;
    }

    uint8_t coex_second = coex_chan ? new_chan.second : 0;

    g_osi_funcs_p->_coex_wifi_channel_set(coex_chan, coex_second);
    if (new_chan.chan != home->chan || new_chan.second != home->second) {
        WIFI_LOGI(66, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                  "new:<%d,%d>, old:<%d,%d>, ap:<%d,%d>, sta:<%d,%d>, prof:%d, snd_ch_cfg:0x%x", new_chan.chan,
                  new_chan.second, home->chan, home->second, ap ? ap->iv_channel.chan : 255,
                  ap ? ap->iv_channel.second : 255, sta ? sta->iv_channel.chan : 255,
                  sta ? sta->iv_channel.second : 255, g_wifi_nvs->ap_channel, 0);
        chm_set_home_channel(&new_chan);
        if (gScanStruct.byte70 & 1) {
            WIFI_LOGI(67, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "scan in process, ignore set current channel");
        } else {
            chm_set_current_channel(&new_chan);
            hal_init_tx_pwr();
        }
    }
}

void ieee80211_ht_updatehtcap(struct ieee80211_node *ni, const uint8_t *htcapie)
{
    struct ieee80211vap *vap = ni->ni_vap;
    uint8_t band = chm_get_current_band();

    ieee80211_parse_htcap(ni, htcapie);
    if (vap->iv_flags_ht & IEEE80211_FHT_USEHT40) {
        if (ni->ni_htcap & 0x4000) {
            ni->ni_channel.second = 0;
            uint8_t *count = &vap->byte578;

            (*count)++;
            WIFI_LOGD(68, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                      "ht40 intolerant sta bss->bss_channel prim %d second %d \n", ni->ni_channel.chan, 0);
            ieee80211_set_phy_bw(WIFI_IF_AP, WIFI_BW20, band);
        } else if (ni->ni_htcap & IEEE80211_HTCAP_CHWIDTH40) {
            ni->ni_channel.second = vap->iv_channel.second;
        }
    }
    ieee80211_update_channel(&ni->ni_channel);
}

static void htcap_update_mimo_ps(struct ieee80211_node *ni)
{
    switch (ni->ni_htcap & IEEE80211_HTCAP_SMPS) {
    case IEEE80211_HTCAP_SMPS_DYNAMIC:
        ni->ni_flags |= IEEE80211_NODE_MIMO_PS;
        ni->ni_flags |= IEEE80211_NODE_MIMO_RTS;
        break;

    case IEEE80211_HTCAP_SMPS_ENA:
        ni->ni_flags |= IEEE80211_NODE_MIMO_PS;
        ni->ni_flags &= ~IEEE80211_NODE_MIMO_RTS;
        break;

    default:
        ni->ni_flags &= ~(IEEE80211_NODE_MIMO_PS | IEEE80211_NODE_MIMO_RTS);
        break;
    }
}

struct ieee80211_htinfo_word {
    uint8_t id;
    uint8_t len;
    uint8_t control_channel;
    uint32_t info;
} __attribute__((packed));

static uint32_t htinfo_parse(struct ieee80211_node *ni, const struct ieee80211_ie_htinfo *htinfo)
{
    ni->ni_htctlchan = htinfo->hi_ctrlchannel;
    const struct ieee80211_htinfo_word *operation = (const struct ieee80211_htinfo_word *)htinfo;
    uint32_t info = operation->info;

    ni->ni_ht2ndchan = htinfo->hi_byte1 & IEEE80211_HTINFO_2NDCHAN;
    ni->ni_htopmode = htinfo->hi_byte2 & IEEE80211_HTINFO_OPMODE;
    ni->ni_htstbc = htinfo->hi_byte45 & IEEE80211_HTINFO_BASIC_STBCMCS;
    return info;
}

void ieee80211_ht_updateparams(struct ieee80211_node *ni, const uint8_t *htcapie, const uint8_t *htinfoie)
{
    struct chm_chan *home = chm_get_home_channel();
    const struct ieee80211_ie_htinfo *htinfo;
    struct ieee80211vap *vap;
    wifi_second_chan_t second;

    NET80211_ASSERT(69, ni && ni->ni_vap, "ieee80211_ht.c", 2506);

    vap = ni->ni_vap;
    ieee80211_parse_htcap(ni, htcapie);
    if (vap->iv_htcaps & IEEE80211_HTCAP_SMPS)
        htcap_update_mimo_ps(ni);

    if (htinfoie[0] == IEEE80211_ELEMID_VENDOR)
        htinfoie += 4;
    htinfo = (const struct ieee80211_ie_htinfo *)htinfoie;
    ni->ni_flags |= IEEE80211_NODE_HT | IEEE80211_NODE_HTCOMPAT;
    uint32_t info = htinfo_parse(ni, htinfo);

    second = WIFI_SECOND_CHAN_NONE;
    if ((info & IEEE80211_HTINFO_TXWIDTH_2040) && (vap->iv_flags_ht & IEEE80211_FHT_USEHT40)) {
        if (ni->ni_ht2ndchan == IEEE80211_HTINFO_2NDCHAN_ABOVE)
            second = WIFI_SECOND_CHAN_ABOVE;
        else if (ni->ni_ht2ndchan == IEEE80211_HTINFO_2NDCHAN_BELOW)
            second = WIFI_SECOND_CHAN_BELOW;
    }

    if ((htinfo->hi_byte1 & IEEE80211_HTINFO_RIFSMODE_PERM) && (vap->iv_flags_ht & IEEE80211_FHT_RIFS))
        ni->ni_flags |= IEEE80211_NODE_RIFS;
    else
        ni->ni_flags &= ~IEEE80211_NODE_RIFS;

    if (ni->ni_channel.second != second) {
        ni->ni_channel.second = second;
        if (vap->iv_bss == ni) {
            WIFI_LOGV(70, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "update channel");
            vap->iv_channel.second = second;
            ieee80211_update_channel(&ni->ni_channel);
            ic_set_sta(1, ni);
        }
    }

    if (home->second != second && second)
        WIFI_LOGV(71, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "home channel=%d, new channel=%d", home->second,
                  second);
}

int ieee80211_setup_htrates(struct ieee80211_node *ni, const uint8_t *ie)
{
    NET80211_ASSERT(72, ni && ni->ni_vap, "ieee80211_ht.c", 2569);

    struct ieee80211vap *vap = ni->ni_vap;
    int maxequalmcs = vap->iv_txstream * 8 - 1;
    int maxunequalmcs = 0;

    if (vap->iv_htcaps & IEEE80211_HTC_TXUNEQUAL) {
        maxunequalmcs = 38;
        if (vap->iv_txstream >= 3)
            maxunequalmcs = 52;
        if (vap->iv_txstream >= 4)
            maxunequalmcs = 76;
    }

    struct ieee80211_htrateset *rs = &ni->ni_htrates;

    memset(rs, 0, sizeof(*rs));
    if (ie) {
        if (ie[0] == IEEE80211_ELEMID_VENDOR)
            ie += 4;
        for (int i = 0; i < 127; i++) {
            if (!(ie[5 + (i >> 3)] & (1 << (i & 7))))
                continue;
            if (rs->rs_nrates == 127)
                break;
            if (i <= 31 && i > maxequalmcs)
                continue;
            if (i == 32 && !(vap->iv_htcaps & 0x01000000))
                continue;
            if (i > 32 && i > maxunequalmcs)
                continue;
            rs->rs_rates[rs->rs_nrates++] = i;
        }
    }
    return 0;
}

void ieee80211_setup_basic_htrates(struct ieee80211_node *ni, const uint8_t *ie)
{
    NET80211_ASSERT(73, ni, "ieee80211_ht.c", 2624);

    if (ie[0] == IEEE80211_ELEMID_VENDOR)
        ie += 4;

    struct ieee80211_htrateset *rs = &ni->ni_htrates;

    if (rs->rs_nrates == 0) {
        WIFI_LOGW(74, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5), "mcs set is empty!");
        return;
    }
    for (int i = 0; i < 127; i++) {
        if (!(ie[8 + (i >> 3)] & (1 << (i & 7))))
            continue;
        for (int j = 0; j < rs->rs_nrates; j++) {
            if ((rs->rs_rates[j] & 0x7f) == i)
                rs->rs_rates[j] |= 0x80;
        }
    }
}

static int htcap_density(int params)
{
    return (params >> 2) & 7;
}

static uint8_t *ieee80211_add_htcap_body(uint8_t *frm, struct ieee80211_node *ni)
{
    NET80211_ASSERT(75, ni && ni->ni_vap, "ieee80211_ht.c", 2696);
    struct ieee80211vap *vap = ni->ni_vap;
    uint16_t caps = vap->iv_htcaps;
    int rxmax;
    int density;

    if (__predict_true(vap->iv_flags_ht & IEEE80211_FHT_USEHT40))
        caps |= IEEE80211_HTCAP_CHWIDTH40;
    else
        caps &= ~IEEE80211_HTCAP_CHWIDTH40;
    if (__predict_true(vap->iv_ifidx == WIFI_IF_STA)) {
        rxmax = ni->ni_htparam & 3;
        int local_rxmax = vap->iv_ampdu_params & 3;

        if (local_rxmax - rxmax < 0)
            rxmax = local_rxmax;
        int peer_density = (ni->ni_htparam >> 2) & 0x1c;
        int local_density = (vap->iv_ampdu_params >> 2) & 0x1c;

        if (__predict_true(peer_density - local_density > 0))
            density = htcap_density(ni->ni_htparam);
        else
            density = htcap_density(vap->iv_ampdu_params);
    } else {
        rxmax = 0;
        density = 0;
    }
    if (__predict_true(!(vap->iv_flags_ht & IEEE80211_FHT_SHORTGI20)))
        caps &= ~IEEE80211_HTCAP_SHORTGI20;
    else
        caps |= IEEE80211_HTCAP_SHORTGI20;
    if (__predict_true(!(vap->iv_flags_ht & IEEE80211_FHT_SHORTGI40) ||
                       !(caps & IEEE80211_HTCAP_CHWIDTH40)))
        caps &= ~IEEE80211_HTCAP_SHORTGI40;
    else
        caps |= IEEE80211_HTCAP_SHORTGI40;
    frm[0] = caps;
    frm[1] = caps >> 8;
    frm[2] = rxmax | (density << 2);

    uint8_t *mcs = frm + 3;

    memset(mcs, 0, 23);
    struct ieee80211vap *ratevap = ni->ni_vap;

    for (int i = 0; i < ratevap->iv_rxstream * 8; i++)
        mcs[i / 8] |= 1 << (i % 8);
    if ((ratevap->iv_flags_ht & IEEE80211_FHT_USEHT40) && (ratevap->iv_htcaps & IEEE80211_HTC_RXMCS32))
        frm[7] |= 1;
    if (ratevap->iv_htcaps & IEEE80211_HTC_RXUNEQUAL) {
        if (ratevap->iv_rxstream >= 2)
            frm[7] |= 0x7e;
        if (ratevap->iv_rxstream >= 3) {
            for (int i = 39; i < 53; i++)
                mcs[i / 8] |= 1 << (i % 8);
        }
        if (ratevap->iv_txstream >= 4) {
            for (int i = 53; i < 77; i++)
                mcs[i / 8] |= 1 << (i % 8);
        }
    }
    uint8_t txparams = 1;

    if (ratevap->iv_rxstream != ratevap->iv_txstream) {
        txparams = ((ratevap->iv_txstream - 1) << 2) | 3;
        if (ratevap->iv_htcaps & IEEE80211_HTC_TXUNEQUAL)
            txparams |= 0x10;
    }
    frm[15] = txparams;
    uint16_t extcaps = vap->iv_htextcaps;

    frm[19] = extcaps;
    frm[20] = extcaps >> 8;
    return frm + 26;
}

uint8_t *ieee80211_add_htcap(uint8_t *frm, struct ieee80211_node *ni)
{
    NET80211_ASSERT(76, ni, "ieee80211_ht.c", 2792);

    frm[0] = 45;
    frm[1] = 26;

    return ieee80211_add_htcap_body(frm + 2, ni);
}

uint8_t *ieee80211_add_htcap_vendor(uint8_t *frm, struct ieee80211_node *ni)
{
    frm[0] = IEEE80211_ELEMID_VENDOR;
    frm[1] = 30;
    frm[2] = (BCM_OUI >> 0) & 0xff;
    frm[3] = (BCM_OUI >> 8) & 0xff;
    frm[4] = (BCM_OUI >> 16) & 0xff;
    frm[5] = BCM_OUI_HTCAP;

    return ieee80211_add_htcap_body(frm + 6, ni);
}

uint8_t *ieee80211_add_htinfo_body(uint8_t *frm, struct ieee80211_node *ni)
{
    NET80211_ASSERT(77, ni && ni->ni_vap, "ieee80211_ht.c", 2846);

    struct ieee80211vap *vap = ni->ni_vap;

    memset(frm, 0, 22);
    *frm++ = chm_get_home_channel()->chan;
    frm[0] = (ni->ni_vap->iv_flags_ht >> 26) & 8;
    if (vap->iv_channel.second == 1 && vap->iv_channel.chan >= 1 && vap->iv_channel.chan <= 9)
        frm[0] |= 1;
    else if (vap->iv_channel.second == 2 && vap->iv_channel.chan >= 5 && vap->iv_channel.chan <= 13)
        frm[0] |= 3;
    if ((vap->iv_channel.second == 1 && vap->iv_channel.chan >= 1 && vap->iv_channel.chan <= 9) ||
        (vap->iv_channel.second == 2 && vap->iv_channel.chan >= 5 && vap->iv_channel.chan <= 13))
        frm[0] |= 4;
    frm[1] = ni->ni_vap->iv_ht_op_mode;
    frm += 5;

    const struct ieee80211_rateset *basic = &ni->ni_vap->iv_basic_rateset;

    for (int i = 0; i < basic->rs_nrates; i++) {
        int rate = basic->rs_rates[i] & 0x7f;

        if ((basic->rs_rates[i] & 0x80) && rate < 127)
            frm[rate >> 3] |= 1 << (rate & 7);
    }
    return frm + 16;
}

uint8_t *ieee80211_add_htinfo(uint8_t *frm, struct ieee80211_node *ni)
{
    NET80211_ASSERT(78, ni, "ieee80211_ht.c", 2887);

    frm[0] = 61;
    frm[1] = 22;

    return ieee80211_add_htinfo_body(frm + 2, ni);
}

uint8_t *ieee80211_add_htinfo_vendor(uint8_t *frm, struct ieee80211_node *ni)
{
    NET80211_ASSERT(79, ni, "ieee80211_ht.c", 2900);

    frm[0] = IEEE80211_ELEMID_VENDOR;
    frm[1] = 26;
    frm[2] = (BCM_OUI >> 0) & 0xff;
    frm[3] = (BCM_OUI >> 8) & 0xff;
    frm[4] = (BCM_OUI >> 16) & 0xff;
    frm[5] = 52;

    return ieee80211_add_htinfo_body(frm + 6, ni);
}

int ht_action_output(struct ieee80211_node *ni, struct esf_buf *eb)
{
    ieee80211_set_tx_desc(ni, eb, 7, 0, 0);

    return ieee80211_mgmt_output(ni, eb, IEEE80211_FC0_SUBTYPE_ACTION);
}

static int ht_recv_action_ba_addba_request(struct ieee80211_node *ni, const struct ieee80211_frame *wh,
                                           const uint8_t *frm, const uint8_t *efrm)
{
    uint8_t bawmax = g_wifi_menuconfig.rx_ba_win;
    struct ieee80211_rx_ampdu *rap;
    uint16_t baparamset;
    uint16_t baseqctl;
    uint16_t args[5];
    uint8_t dialogtoken;
    const uint8_t *mac;
    uint16_t bufsiz;
    uint16_t wnd;
    int tid;
    uint8_t ifx;
    uint8_t tid8;
    struct ieee80211vap *vap;
    struct ieee80211_node *bss;
    int ret;

    NET80211_ASSERT(80, ni, "ieee80211_ht.c", 2935);

    dialogtoken = frm[2];
    baparamset = frm[3] | frm[4] << 8;
    baseqctl = frm[7] | frm[8] << 8;
    tid = (baparamset & IEEE80211_BAPS_TID) >> IEEE80211_BAPS_TID_S;
    if (tid >= WME_NUM_TID)
        return 0;

    rap = ni->ni_rx_ampdu[tid];
    if (rap && (rap->rxa_flags & IEEE80211_AGGR_XCHGPEND))
        return 0;

    args[0] = dialogtoken;
    if (ni->ni_vap->iv_flags_ht & IEEE80211_FHT_AMPDU_RX) {
        ret = ampdu_rx_start(ni, baparamset, 0, baseqctl, dialogtoken);
        if (ret == 1) {
            if (ni->ni_vap == g_ic.ic_vap[NET80211_IF_STA] && (BA_PRIORITY_TIDS & (1UL << tid))) {
                uint16_t bitmap = ni->ni_rx_ampdu_bitmap;

                while (bitmap) {
                    int other = __builtin_ctz(bitmap);

                    if (!(BA_PRIORITY_TIDS & (1UL << other))) {
                        uint16_t delba[3];

                        ampdu_rx_stop(ni, other, 0);
                        delba[0] = other;
                        delba[1] = 0;
                        delba[2] = IEEE80211_REASON_UNSPECIFIED;
                        ieee80211_send_action(ni, IEEE80211_ACTION_CAT_BA, IEEE80211_ACTION_BA_DELBA, delba);
                        break;
                    }
                    bitmap &= ~(1UL << other);
                }
                ret = ampdu_rx_start(ni, baparamset, 0, baseqctl, dialogtoken);
                if (ret != 1)
                    args[1] = IEEE80211_STATUS_SUCCESS;
                else
                    args[1] = IEEE80211_STATUS_UNSPECIFIED;
            } else {
                args[1] = IEEE80211_STATUS_UNSPECIFIED;
            }
        } else {
            args[1] = IEEE80211_STATUS_SUCCESS;
        }
    } else {
        args[1] = IEEE80211_STATUS_UNSPECIFIED;
    }

    if (ni->ni_rx_ampdu[tid])
        ni->ni_rx_ampdu[tid]->byte37 = args[1];
    bufsiz = baparamset >> IEEE80211_BAPS_BUFSIZ_S;
    wnd = bufsiz == 0 ? bawmax : MIN(bawmax, bufsiz);
    args[2] = tid << IEEE80211_BAPS_TID_S | wnd << IEEE80211_BAPS_BUFSIZ_S | IEEE80211_BAPS_POLICY_IMMEDIATE;
    args[3] = 0;
    args[4] = 0;
    if (ni->ni_flags & IEEE80211_NODE_AMSDU_TX)
        args[2] |= esp_test_baparas_support_amsdu;
    if (ieee80211_send_action(ni, IEEE80211_ACTION_CAT_BA, IEEE80211_ACTION_BA_ADDBA_RESPONSE, args))
        return 0;

    vap = ni->ni_vap;
    if (vap != g_ic.ic_vap[NET80211_IF_STA])
        ifx = WIFI_IF_AP;
    else
        ifx = WIFI_IF_STA;

    tid8 = tid;
    if (ifx == WIFI_IF_STA) {
        mac = ni->ni_macaddr;
    } else {
        bss = vap->iv_aid_node[0];
        mac = bss == ni ? vap->iv_bssid : ni->ni_macaddr;
    }

    addba_response_cb(ifx, mac, tid8, args[1]);

    return 0;
}

static int ht_send_action_ba_addba(struct ieee80211_node *ni, int category, int action, void *arg)
{
    uint16_t *args = arg;
    struct ieee80211_rx_ampdu *rap;
    struct esf_buf *eb;
    uint8_t *frm;

    NET80211_ASSERT(81, ni, "ieee80211_ht.c", 3092);

    eb = ieee80211_get_robustmgtframe(&frm, sizeof(struct ieee80211_frame), 9, ni);
    if (eb) {
        if (ni->byte764)
            eb->txinfo->flags |= 1;
        *frm++ = category;
        *frm++ = action;
        *frm++ = args[0];
        if (action == IEEE80211_ACTION_BA_ADDBA_RESPONSE)
            ADDSHORT(frm, args[1]);
        ADDSHORT(frm, args[2]);
        ADDSHORT(frm, args[3]);
        if (action == IEEE80211_ACTION_BA_ADDBA_REQUEST)
            ADDSHORT(frm, args[4]);
        eb->prefix_len = sizeof(struct ieee80211_frame);
        eb->payload_len = 9;
        if (action == IEEE80211_ACTION_BA_ADDBA_RESPONSE) {
            rap = ni->ni_rx_ampdu[(args[2] & IEEE80211_BAPS_TID) >> IEEE80211_BAPS_TID_S];
            if (rap)
                rap->rxa_addba_resp = eb;
            eb->txinfo->tx_cb_bitmap |= BIT(13);
        }

        return ht_action_output(ni, eb);
    }

    if (action == IEEE80211_ACTION_BA_ADDBA_RESPONSE)
        ampdu_rx_stop(ni, (args[2] & IEEE80211_BAPS_TID) >> IEEE80211_BAPS_TID_S, 0);
    WIFI_LOGW(82, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10), "mem fail");

    return 1;
}

static int ht_send_action_ba_delba(struct ieee80211_node *ni, int category, int action, void *arg)
{
    uint16_t *args = arg;
    struct esf_buf *eb;
    uint16_t baparamset;
    uint8_t *frm;

    NET80211_ASSERT(83, ni, "ieee80211_ht.c", 3145);

    eb = ieee80211_get_robustmgtframe(&frm, sizeof(struct ieee80211_frame), 3 * sizeof(uint16_t), ni);
    if (eb) {
        if (ni->byte764)
            eb->txinfo->flags |= 1;
        *frm++ = category;
        *frm++ = action;
        baparamset = args[0] << 12 | args[1];
        ADDSHORT(frm, baparamset);
        ADDSHORT(frm, args[2]);
        eb->prefix_len = sizeof(struct ieee80211_frame);
        eb->payload_len = 3 * sizeof(uint16_t);

        return ht_action_output(ni, eb);
    }

    WIFI_LOGW(84, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10), "mem fail");

    return 1;
}

static int ht_recv_action_ba_delba(struct ieee80211_node *ni, const struct ieee80211_frame *wh, const uint8_t *frm,
                                   const uint8_t *efrm)
{
    uint16_t baparamset;
    uint16_t code;
    int tid;

    NET80211_ASSERT(85, ni, "ieee80211_ht.c", 3183);

    baparamset = frm[2] | (frm[3] << 8);
    code = frm[4] | (frm[5] << 8);
    tid = baparamset >> 12;
    WIFI_LOGI(86, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10), "[ADDBA]RX DELBA, reason:%d, delete tid:%d, initiator:%d(%s)",
              code, tid, (baparamset >> 11) & 1, baparamset & IEEE80211_DELBAPS_INIT ? "originator" : "recipient");
    if (!(baparamset & IEEE80211_DELBAPS_INIT)) {
        ampdu_tx_stop(ni, tid);
        uint32_t bitmap = wifi_he_get_hetb_tid_bitmap();

        if ((bitmap >> tid) & 1)
            hal_he_clr_tid_bitmap(tid);
    } else {
        ampdu_rx_stop(ni, tid, 0);
    }

    return 0;
}

struct esf_buf *ieee80211_decap1(struct esf_buf *eb, uint32_t *length)
{
    struct amsdu_subframe {
        uint8_t addresses[12];
        uint16_t length;
        uint8_t llc[6];
        uint8_t ethertype[2];
    } __attribute__((packed));

    int prefix_len = eb->prefix_len;

    if (prefix_len + eb->payload_len >= 22) {
        uint16_t flags = eb->half36 & 0x2000;
        uint8_t *buf = (uint8_t *)eb->desc->buf;
        uint8_t *frm = buf;

        if (flags)
            frm += 8;
        struct amsdu_subframe *subframe = (struct amsdu_subframe *)frm;
        uint32_t subframe_len = __builtin_bswap16(subframe->length) + 6u;

        *length = subframe_len;
        if (subframe_len <= 1700) {
            frm[12] = subframe->ethertype[0];
            frm[13] = subframe->ethertype[1];
            uint8_t *dest = flags ? buf + 16 : buf + 8;

            memmove(dest, frm, 14);
            eb->desc->buf = (union esf_buf_head *)((uint8_t *)eb->desc->buf + 8);
            eb->payload_len -= 8;
            return eb;
        }
    }

    return NULL;
}

extern void *sta_rxcb;
extern void *ap_rxcb;
int ieee80211_output(uint8_t ifx, void *buffer, uint16_t len);

struct esf_buf *ieee80211_decap_amsdu(struct ieee80211vap *vap, struct esf_buf *eb)
{
    uint32_t length;
    uint16_t remaining = eb->payload_len;

    eb->desc->buf = (union esf_buf_head *)((uint8_t *)eb->desc->buf + 14);
    eb->payload_len = remaining - 14;
    for (;;) {
        if (!ieee80211_decap1(eb, &length))
            break;
        int frame_length = length;
        struct esf_buf *frame = ic_ebuf_alloc(NULL, 7, frame_length);

        if (!frame)
            break;
        uint16_t payload_length = frame_length;

        frame->rxinfo->flags |= 0x80;
        memcpy(frame->desc->buf, eb->desc->buf, frame_length);
        if (vap == g_ic.ic_vap[WIFI_IF_STA]) {
            if (sta_rxcb)
                ((int (*)(void *, uint16_t, void *))sta_rxcb)(frame->desc->buf,
                                                           payload_length, frame);
        } else if (ap_rxcb) {
            uint8_t *buffer = (uint8_t *)frame->desc->buf;
            uint8_t *destination = buffer;

            if (frame->half36 & 0x2000)
                destination += 8;
            if ((destination[0] & 1) || memcmp(destination, g_ic.ap_macaddr, 6))
                ieee80211_output(WIFI_IF_AP, buffer, payload_length);
            ((int (*)(void *, uint16_t, void *))ap_rxcb)(frame->desc->buf,
                                                      payload_length, frame);
        }
        remaining = eb->payload_len;
        eb->desc->buf = (union esf_buf_head *)((uint8_t *)eb->desc->buf + frame_length);
        eb->payload_len = remaining - payload_length;
        if (eb->payload_len < 22)
            break;
        int padding = ((frame_length + 3) & ~3) - frame_length;

        eb->desc->buf = (union esf_buf_head *)((uint8_t *)eb->desc->buf + padding);
        eb->payload_len = remaining - ((payload_length + 3) & ~3u);
    }
    ic_ebuf_recycle_rx(eb);
    return NULL;
}

int hostap_ht_operation_update(struct ieee80211vap *vap)
{
    uint16_t cur_op_mode = vap->iv_ht_op_mode;
    uint16_t new_op_mode = HT_PROT_NON_HT_MIXED;

    WIFI_LOGD(87, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(18), "%s current operation mode=0x%X", __func__,
              cur_op_mode);
    if (!(vap->word572 & 0x00ffff00))
        new_op_mode = 0;
    if (new_op_mode == cur_op_mode)
        return 0;
    vap->iv_ht_op_mode = new_op_mode;
    return 1;
}
