/*-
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

#include "esp_wifi.h"

#include "ieee80211.h"
#include "net80211_api.h"
#include "net80211_types.h"
#include "pp_types.h"
#include "wdev_types.h"
#include "wifi_log.h"
#include "wifi_osi.h"

#define LE_READ_4(p) ((uint32_t)((p)[0] | ((p)[1] << 8) | ((p)[2] << 16) | ((p)[3] << 24)))

#define WPA_OUI 0xf25000
#define WPA_SEL(x) (((x) << 24) | WPA_OUI)
#define WPA_CSE_NULL 0x00
#define WPA_CSE_WEP40 0x01
#define WPA_CSE_TKIP 0x02
#define WPA_CSE_CCMP 0x04
#define WPA_CSE_WEP104 0x05
#define RSN_OUI 0xac0f00
#define RSN_SEL(x) (((x) << 24) | RSN_OUI)
#define RSN_CSE_WRAP 3
#define RSN_CSE_AES_CMAC 6
#define RSN_CSE_GCMP 8
#define RSN_CSE_GCMP_256 9
#define RSN_CSE_AES_GMAC 11
#define RSN_CSE_AES_GMAC_256 12

/* The WFA OUI with the type of the RSNE Override element. */
#define RSNE_OVERRIDE_OUI_TYPE 0x299a6f50

/* The cipher values of libnet80211. They follow BSD net80211's
 * IEEE80211_CIPHER_* except for WEP and none, which trade places. */
#define IEEE80211_CIPHER_NONE 0
#define IEEE80211_CIPHER_TKIP 1
#define IEEE80211_CIPHER_AES_OCB 2
#define IEEE80211_CIPHER_AES_CCM 3
#define IEEE80211_CIPHER_WEP 6
#define IEEE80211_CIPHER_AES_CMAC 9
#define IEEE80211_CIPHER_GCMP 11
#define IEEE80211_CIPHER_GCMP_256 12
#define IEEE80211_CIPHER_AES_GMAC 13
#define IEEE80211_CIPHER_AES_GMAC_256 14
#define IEEE80211_CIPHER_INVALID 32

#define IEEE80211_RATE_BASIC 0x80

#define IEEE80211_CHALLENGE_LEN 128

#define IEEE80211_ACTION_CAT_BA 3
#define IEEE80211_ACTION_CAT_PUBLIC 4
#define IEEE80211_ACTION_CAT_HT 7
#define IEEE80211_ACTION_CAT_SA_QUERY 8
#define IEEE80211_ACTION_CAT_VENDOR 127
#define IEEE80211_ACTION_BA_ADDBA_REQUEST 0
#define IEEE80211_ACTION_BA_ADDBA_RESPONSE 1
#define IEEE80211_ACTION_BA_DELBA 2
#define IEEE80211_ACTION_HT_TXCHWIDTH 0
#define IEEE80211_ACTION_HT_MIMOPWRSAVE 1
bool is_rsne_override_oui(const uint8_t *ie)
{
    if (ie[1] < 4)
        return false;

    return LE_READ_4(ie + 2) == RSNE_OVERRIDE_OUI_TYPE;
}

int wpa_cipher(const uint8_t *sel, uint8_t *keylen)
{
    uint32_t w = LE_READ_4(sel);

    switch (w) {
    case WPA_SEL(WPA_CSE_NULL):
        return IEEE80211_CIPHER_NONE;
    case WPA_SEL(WPA_CSE_WEP40):
        *keylen = 40 / 8;
        return IEEE80211_CIPHER_WEP;
    case WPA_SEL(WPA_CSE_WEP104):
        *keylen = 104 / 8;
        return IEEE80211_CIPHER_WEP;
    case WPA_SEL(WPA_CSE_TKIP):
        return IEEE80211_CIPHER_TKIP;
    case WPA_SEL(WPA_CSE_CCMP):
        return IEEE80211_CIPHER_AES_CCM;
    }

    return IEEE80211_CIPHER_INVALID;
}

int rsn_cipher(const uint8_t *sel, uint8_t *keylen)
{
    int w = LE_READ_4(sel);

    switch (w) {
    case RSN_SEL(WPA_CSE_NULL):
        return IEEE80211_CIPHER_NONE;
    case RSN_SEL(WPA_CSE_WEP40):
        *keylen = 40 / 8;
        return IEEE80211_CIPHER_WEP;
    case RSN_SEL(WPA_CSE_WEP104):
        *keylen = 104 / 8;
        return IEEE80211_CIPHER_WEP;
    case RSN_SEL(WPA_CSE_TKIP):
        return IEEE80211_CIPHER_TKIP;
    case RSN_SEL(RSN_CSE_WRAP):
        return IEEE80211_CIPHER_AES_OCB;
    case RSN_SEL(WPA_CSE_CCMP):
        return IEEE80211_CIPHER_AES_CCM;
    case RSN_SEL(RSN_CSE_AES_CMAC):
        return IEEE80211_CIPHER_AES_CMAC;
    case RSN_SEL(RSN_CSE_GCMP):
        if (g_wifi_menuconfig.feature_caps & CONFIG_FEATURE_GCMP_BIT)
            return IEEE80211_CIPHER_GCMP;
    case RSN_SEL(RSN_CSE_GCMP_256):
        if (g_wifi_menuconfig.feature_caps & CONFIG_FEATURE_GCMP_BIT)
            return IEEE80211_CIPHER_GCMP_256;
        return IEEE80211_CIPHER_AES_OCB;
    case RSN_SEL(RSN_CSE_AES_GMAC):
        if (g_wifi_menuconfig.feature_caps & CONFIG_FEATURE_GMAC_BIT)
            return IEEE80211_CIPHER_AES_GMAC;
    case RSN_SEL(RSN_CSE_AES_GMAC_256):
        if (g_wifi_menuconfig.feature_caps & CONFIG_FEATURE_GMAC_BIT)
            return IEEE80211_CIPHER_AES_GMAC_256;
    }

    return IEEE80211_CIPHER_INVALID;
}

bool ieee80211_is_support_rate(const uint8_t *rates, const uint8_t *xrates, uint8_t rate)
{
    if (rates) {
        for (int i = 0; i < rates[1]; i++) {
            if ((rates[i + 2] & 0x7f) == (rate & 0x7f))
                return true;
        }
    }

    if (xrates) {
        for (int i = 0; i < xrates[1]; i++) {
            if ((xrates[i + 2] & 0x7f) == (rate & 0x7f))
                return true;
        }
    }

    return false;
}

bool ieee80211_is_11b_rate(uint8_t rate)
{
    return (rate & IEEE80211_RATE_BASIC) != 0;
}

bool ieee80211_is_lr_only(struct ieee80211_node *ni)
{
    if (!ni)
        return false;

    return ni->ni_lr_only != 0;
}

int ieee80211_alloc_challenge(struct ieee80211_node *ni)
{
    if (!ni->ni_challenge) {
        ni->ni_challenge = g_osi_funcs_p->_wifi_malloc(IEEE80211_CHALLENGE_LEN);
        if (!ni->ni_challenge)
            WIFI_LOGE(9, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "alloc challenge: out of memory!");
    }

    return ni->ni_challenge != NULL;
}

int ieee80211_rsn_cipher_priority(int cipher)
{
    const int priority[] = {
        IEEE80211_CIPHER_GCMP_256, IEEE80211_CIPHER_AES_CCM, IEEE80211_CIPHER_GCMP,
        IEEE80211_CIPHER_TKIP,     IEEE80211_CIPHER_NONE,    IEEE80211_CIPHER_INVALID,
    };
    int i;

    for (i = 0; i < 6; i++) {
        if (priority[i] == cipher)
            break;
    }

    return i;
}

bool ieee80211_better_rsn_pairwise_cipher(int cipher)
{
    int cur = ieee80211_rsn_cipher_priority(g_ic.sta_pairwise_cipher);

    return ieee80211_rsn_cipher_priority(cipher) < cur;
}

bool ieee80211_is_ht_cipher(void)
{
    uint8_t cipher = g_ic.sta_pairwise_cipher;

    if (cipher == IEEE80211_CIPHER_TKIP)
        return false;

    return !(cipher == 7 || cipher == 8);
}

bool ieee80211_is_he_cipher(void)
{
    return ieee80211_is_ht_cipher();
}

int ieee80211_parse_action(struct ieee80211_node *ni, const struct ieee80211_frame *wh,
                          const uint8_t *frm, const uint8_t *efrm)
{
    unsigned int len = efrm - frm;

    if (len < 2)
        return -1;

    if (frm[0] == IEEE80211_ACTION_CAT_VENDOR || frm[0] == IEEE80211_ACTION_CAT_PUBLIC)
        return 0;

    if (ni && memcmp(wh->i_addr2, ni->ni_macaddr, sizeof(ni->ni_macaddr)))
        return -1;

    switch (frm[0]) {
    case IEEE80211_ACTION_CAT_BA:
        switch (frm[1]) {
        case IEEE80211_ACTION_BA_ADDBA_REQUEST:
            return len < 9 ? -1 : 0;
        case IEEE80211_ACTION_BA_ADDBA_RESPONSE:
            return len < 9 ? -1 : 0;
        case IEEE80211_ACTION_BA_DELBA:
            return len < 6 ? -1 : 0;
        }
        break;
    case IEEE80211_ACTION_CAT_HT:
        switch (frm[1]) {
        case IEEE80211_ACTION_HT_TXCHWIDTH:
            return len < 3 ? -1 : 0;
        case IEEE80211_ACTION_HT_MIMOPWRSAVE:
            return len < 3 ? -1 : 0;
        }
        break;
    case IEEE80211_ACTION_CAT_SA_QUERY:
        if (frm[1] <= 1 && len < 4)
            return -1;
        break;
    }

    return 0;
}

int ieee80211_setup_rateset(void)
{
    return 0;
}

void ieee80211_deliver_data(void)
{
}

void ic_set_sta(unsigned int ifidx, struct ieee80211_node *ni);

void ieee80211_set_max_rate(struct ieee80211_node *ni)
{
    uint8_t old_mode = ni->ni_phymode;
    uint8_t old_rate;
    uint8_t signal;

    if (old_mode == IEEE80211_PHYMODE_LR)
        return;
    old_rate = ni->ni_max_rate;
    ni->ni_max_rate = ni->ni_max_rate_n;
    if (ni->ni_max_rate_n < ni->ni_max_rate_g) {
        ni->ni_max_rate = ni->ni_max_rate_g;
        ni->ni_phymode = IEEE80211_PHYMODE_11BG;
    }
    if (ni->ni_max_rate < ni->ni_max_rate_b) {
        ni->ni_max_rate = ni->ni_max_rate_b;
        ni->ni_phymode = IEEE80211_PHYMODE_11B;
    }
    if (ni->ni_max_rate_he) {
        ni->ni_max_rate = ni->ni_max_rate_he;
        ni->ni_phymode = IEEE80211_PHYMODE_11AX;
    }
    if (ni->ni_phymode == IEEE80211_PHYMODE_11B)
        signal = ni->ni_rate_sig_b;
    else if (ni->ni_phymode == IEEE80211_PHYMODE_11BG || ni->ni_phymode == 5)
        signal = ni->ni_rate_sig_g;
    else
        signal = ni->ni_rate_sig_n;
    if ((ni->pad10[0] & 4) && (ni->ni_max_rate != old_rate || signal != ni->ni_rate_sig)) {
        WIFI_LOGD(4, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3),
                  "set max rate: from <rate=%d, phy=%d, sig=%d> to <rate=%d, phy=%d sig=%d>",
                  old_rate, old_mode, ni->ni_rate_sig, ni->ni_max_rate, ni->ni_phymode, signal);
        WIFI_LOGD(5, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3),
                  "sig_b=%d, sig_g=%d, sig_n=%d, max_b=%d, max_g=%d, max_n=%d",
                  ni->ni_rate_sig_b, ni->ni_rate_sig_g, ni->ni_rate_sig_n,
                  ni->ni_max_rate_b, ni->ni_max_rate_g, ni->ni_max_rate_n);
        ni->ni_rate_sig = signal;
        if (ni->ni_vap && ni->ni_vap->iv_bss == ni && ni->ni_vap->iv_state == 5) {
            WIFI_LOGD(6, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "update trc");
            WIFI_LOGW(7, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3),
                      "(unexpected)set max rate, o(rate:%d, phymode:%d), n(rate:%d, phymode:%d)",
                      old_rate, old_mode, ni->ni_max_rate, ni->ni_phymode);
            ic_set_sta(1, ni);
        }
    } else {
        ni->ni_rate_sig = signal;
    }
    ni->ni_rate_sig_b = 0;
    ni->ni_rate_sig_g = 0;
    ni->ni_rate_sig_n = 0;
    ni->ni_max_rate_b = 0;
    ni->ni_max_rate_g = 0;
    ni->ni_max_rate_n = 0;
}

struct input_ether_header {
    uint8_t dhost[6];
    uint8_t shost[6];
    uint16_t ether_type;
} __attribute__((packed));

struct input_llc_snap {
    uint8_t dsap;
    uint8_t ssap;
    uint8_t control;
    uint8_t org_code[3];
    uint16_t ether_type;
} __attribute__((packed));

struct input_mesh_rx_flags {
    uint32_t bits0 : 16;
    uint32_t mesh : 1;
    uint32_t : 15;
};

_Static_assert(sizeof(struct input_ether_header) == 14, "Ethernet header size");
_Static_assert(offsetof(struct input_ether_header, ether_type) == 12, "Ethernet type offset");
_Static_assert(sizeof(struct input_llc_snap) == 8, "LLC SNAP header size");
_Static_assert(offsetof(struct input_llc_snap, ether_type) == 6, "LLC SNAP type offset");
_Static_assert(offsetof(struct esf_buf, pad28) == 28, "mesh receive flags offset");

struct esf_buf *ieee80211_decap(struct esf_buf *eb, const struct ieee80211_frame *frame,
                              unsigned int len, size_t hdrlen)
{
    struct ieee80211_qosframe_addr4 wh;
    const uint8_t *header = (const uint8_t *)frame;
    uint8_t qos = 0;
    uint8_t *data;
    struct input_llc_snap *llc;
    struct input_ether_header *eh;
    struct input_mesh_rx_flags *flags = (struct input_mesh_rx_flags *)eb->pad28;

    if ((frame->i_fc[0] & IEEE80211_FC0_SUBTYPE_MASK) == IEEE80211_FC0_SUBTYPE_QOS) {
        if ((frame->i_fc[1] & IEEE80211_FC1_DIR_MASK) == IEEE80211_FC1_DIR_DSTODS)
            qos = header[30];
        else
            qos = header[24];
    }
    if (len < hdrlen + sizeof(*eh)) {
        ic_ebuf_recycle_rx(eb);
        return NULL;
    }
    memcpy(&wh, frame, hdrlen);
    flags->mesh = 0;
    data = (uint8_t *)eb->desc->buf;
    llc = (struct input_llc_snap *)data;
    if (eb->half36 & 0x2000)
        llc++;
    if (llc->dsap == 0xaa && llc->ssap == 0xaa && llc->control == 3 &&
        llc->org_code[0] == 0 && llc->org_code[1] == 0 && llc->org_code[2] == 0 &&
        llc->ether_type != 0xf380 && llc->ether_type != 0x3781) {
        uint16_t type = llc->ether_type;

        if (qos & 0x80) {
            WIFI_LOGW(2, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5),
                      "invalid LLC/SNAP header, drop pkt!");
            ic_ebuf_recycle_rx(eb);
            return NULL;
        }
        uint16_t payload_len = eb->payload_len;

        eb->desc->buf = (union esf_buf_head *)(data - 6);
        eb->payload_len = payload_len + 6;
        eh = (struct input_ether_header *)(data - 6);
        if (eb->half36 & 0x2000)
            eh = (struct input_ether_header *)(data + 2);
        eh->ether_type = type;
    } else if (g_ic.ic_mesh && llc->org_code[0] == 0x18 && llc->org_code[1] == 0xfe &&
               llc->org_code[2] == 0x34 && llc->ether_type == 0xeeee) {
        eb->desc->buf = (union esf_buf_head *)(data - 6);
        eb->payload_len += 6;
        eh = (struct input_ether_header *)(data - 6);
        if (eb->half36 & 0x2000)
            eh = (struct input_ether_header *)(data + 2);
        eh->ether_type = 0xeeee;
        flags->mesh = 1;
    } else {
        eb->desc->buf = (union esf_buf_head *)(data - 14);
        eb->payload_len += 14;
        eh = (struct input_ether_header *)(data - 14);
        if (eb->half36 & 0x2000)
            eh = (struct input_ether_header *)(data - 6);
    }
    switch (wh.i_fc[1] & IEEE80211_FC1_DIR_MASK) {
    case IEEE80211_FC1_DIR_NODS:
        memcpy(eh->dhost, wh.i_addr1, 6);
        memcpy(eh->shost, wh.i_addr2, 6);
        break;
    case IEEE80211_FC1_DIR_TODS:
        memcpy(eh->dhost, wh.i_addr3, 6);
        memcpy(eh->shost, wh.i_addr2, 6);
        break;
    case IEEE80211_FC1_DIR_FROMDS:
        memcpy(eh->dhost, wh.i_addr1, 6);
        memcpy(eh->shost, wh.i_addr3, 6);
        break;
    }
    return eb;
}

void ieee80211_amsdu_negotiate(struct ieee80211_node *ni, uint8_t capable, uint8_t required)
{
    uint16_t local = 0;

    if (ni->ni_vap->iv_ifidx == 0)
        local = g_ic.spp_attr[0];
    else if (ni->ni_vap->iv_ifidx == 1)
        local = g_ic.spp_attr[1];
    int16_t peer = (capable << 10) | (required << 11);
    uint8_t spp = 0;

    ni->ni_flags &= ~0x80000;
    switch (local) {
    case 0:
        if (!(peer & ~0x7ff))
            ni->ni_flags |= 0x80000;
        break;
    case 0x400:
        if (!peer) {
            ni->ni_flags |= 0x80000;
        } else if ((peer & ~0x800) == 0x400) {
            ni->ni_flags |= 0x80000;
            spp = 1;
        }
        break;
    case 0xc00:
        if ((peer & ~0x800) == 0x400) {
            ni->ni_flags |= 0x80000;
            spp = 1;
        }
        break;
    }
    ni->byte760 = spp;
}
