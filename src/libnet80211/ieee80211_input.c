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
#define LE_READ_2(p) ((uint16_t)((p)[0] | ((p)[1] << 8)))

#define WPA_OUI 0xf25000
#define WPA_VERSION 1
#define WPA_ASE_NONE 0x00
#define WPA_ASE_8021X_UNSPEC 0x01
#define WPA_ASE_8021X_PSK 0x02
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
#define RSN_VERSION 1
#define RSN_ASE_8021X_UNSPEC 1
#define RSN_ASE_8021X_PSK 2
#define RSN_ASE_FT_PSK 4
#define RSN_ASE_8021X_SHA256 5
#define RSN_ASE_PSK_SHA256 6
#define RSN_ASE_SAE 8
#define RSN_ASE_FT_SAE 9
#define RSN_ASE_8021X_SUITE_B_192 12
#define RSN_ASE_OWE 18
#define RSN_ASE_SAE_EXT_KEY 24
#define RSN_CAP_MFPR BIT(6)
#define RSN_CAP_MFPC BIT(7)
#define RSN_CAP_SPP_AMSDU_CAPABLE BIT(10)
#define RSN_CAP_SPP_AMSDU_REQUIRED BIT(11)
#define PMKID_LEN 16

/* The WFA OUI with the DPP AKM suite type. */
#define DPP_AKM_SEL 0x029a6f50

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
static __attribute__((noinline)) bool is_rsne_override_oui(const uint8_t *ie)
{
    if (ie[1] < 4)
        return false;

    return LE_READ_4(ie + 2) == RSNE_OVERRIDE_OUI_TYPE;
}

static bool ieee80211_is_11b_bss(struct ieee80211_node *ni)
{
    uint8_t rates[] = { 2, 4, 11, 22 };
    uint8_t i;
    uint8_t j;

    if (ni->ni_rates.rs_nrates > 4)
        return false;

    for (i = 0; i < ni->ni_rates.rs_nrates; i++) {
        for (j = 0; j < 4; j++) {
            if ((ni->ni_rates.rs_rates[i] & 0x7f) == rates[j])
                break;
        }

        if (j == 4)
            return false;
    }

    return true;
}

static int wpa_cipher(const uint8_t *sel, uint8_t *keylen)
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

static int wpa_keymgmt(const uint8_t *sel)
{
    uint32_t w = LE_READ_4(sel);

    switch (w) {
    case WPA_SEL(WPA_ASE_8021X_UNSPEC):
        return WPA_ASE_8021X_UNSPEC;
    case WPA_SEL(WPA_ASE_8021X_PSK):
        return WPA_ASE_8021X_PSK;
    case WPA_SEL(WPA_ASE_NONE):
        return WPA_ASE_NONE;
    }

    return 0;
}

static int rsn_cipher(const uint8_t *sel, uint8_t *keylen)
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

void ieee80211_deliver_data(void)
{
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

_Static_assert(sizeof(struct input_ether_header) == 14, "Ethernet header size");
_Static_assert(offsetof(struct input_ether_header, ether_type) == 12, "Ethernet type offset");
_Static_assert(sizeof(struct input_llc_snap) == 8, "LLC SNAP header size");
_Static_assert(offsetof(struct input_llc_snap, ether_type) == 6, "LLC SNAP type offset");

struct esf_buf *ieee80211_decap(struct esf_buf *eb, const struct ieee80211_frame *frame,
                              unsigned int len, size_t hdrlen)
{
    struct ieee80211_qosframe_addr4 wh;
    const uint8_t *header = (const uint8_t *)frame;
    uint8_t qos = 0;
    uint8_t *data;
    struct input_llc_snap *llc;
    struct input_ether_header *eh;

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
    eb->word28_bit16 = 0;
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
        eb->word28_bit16 = 1;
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

int ieee80211_setup_rates(struct ieee80211_node *ni, const uint8_t *rates, const uint8_t *xrates, int flags)
{
    struct ieee80211vap *vap = ni->ni_vap;
    struct ieee80211_rateset *rs = &ni->ni_rates;
    uint8_t max_rate_b = 0;
    uint8_t max_rate_g = 0;
    uint8_t nrates_b = 0;
    uint8_t nrates_g = 0;
    uint8_t rate;
    int i;

    memset(rs, 0, sizeof(*rs));
    for (i = 0; i < vap->iv_nrates; i++) {
        rate = vap->iv_rates[i];
        if (!ieee80211_is_support_rate(rates, xrates, rate))
            continue;

        rs->rs_rates[rs->rs_nrates++] = rate;
        if (!ieee80211_is_11b_rate(rs->rs_rates[rs->rs_nrates - 1])) {
            rate = rs->rs_rates[rs->rs_nrates - 1];
            if (rate > max_rate_g)
                max_rate_g = rate;
            nrates_g++;
        } else {
            rate = rs->rs_rates[rs->rs_nrates - 1] & ~IEEE80211_RATE_BASIC;
            if (rate > max_rate_b)
                max_rate_b = rate;
            nrates_b++;
        }
    }

    ni->ni_max_rate_b = max_rate_b;
    ni->ni_max_rate_g = max_rate_g;
    if (nrates_b != 4)
        ni->ni_rate_sig_b = 1;
    if (nrates_g == 1 || max_rate_g != 108)
        ni->ni_rate_sig_g = 1;

    return 0;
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
    if ((ni->byte10 & 4) && (ni->ni_max_rate != old_rate || signal != ni->ni_rate_sig)) {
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

bool ieee80211_is_lr_only(struct ieee80211_node *ni)
{
    if (!ni)
        return false;

    return ni->ni_lr_only != 0;
}

void ieee80211_setup_phy_mode(struct ieee80211_node *ni, bool ht, int vht, bool he)
{
    struct ieee80211vap *vap;
    uint8_t mode;

    NET80211_ASSERT(3, ni && ni->ni_vap, "ieee80211_input.c", 307);

    vap = ni->ni_vap;
    if (ieee80211_is_lr_only(ni)) {
        ni->ni_phymode = IEEE80211_PHYMODE_LR;
        return;
    }

    mode = vap->iv_phymode;
    if (mode <= IEEE80211_PHYMODE_11BGN) {
        if (ht)
            ni->byte49 = IEEE80211_PHYMODE_11BGN;
        else
            ni->byte49 = ieee80211_is_11b_bss(ni) ? IEEE80211_PHYMODE_11B : IEEE80211_PHYMODE_11BG;
    } else if (he) {
        ni->byte49 = IEEE80211_PHYMODE_11AX;
    } else if (ht) {
        ni->byte49 = IEEE80211_PHYMODE_11BGN;
    } else if (ieee80211_is_11b_bss(ni)) {
        ni->byte49 = IEEE80211_PHYMODE_11B;
    } else {
        ni->byte49 = IEEE80211_PHYMODE_11BG;
    }

    if (he && !(ni->ni_flags & 0x200000) && (vap->word552 & 1))
        return;

    ni->ni_phymode = ni->byte49 > mode ? mode : ni->byte49;
    if (mode == IEEE80211_PHYMODE_LR)
        ni->ni_phymode = IEEE80211_PHYMODE_LR;
}

int ieee80211_setup_lr_rates(struct ieee80211_node *ni, const uint8_t *lr_ie, int flags)
{
    struct ieee80211_lr_rateset *rs = &ni->ni_lr_rateset;
    struct ieee80211vap *vap;
    uint8_t rate;
    int i;
    int j;

    if (!lr_ie)
        return -1;

    memset(rs, 0, sizeof(*rs));
    vap = ni->ni_vap;
    rs->lr_only = lr_ie[0];
    for (i = 0; i < vap->iv_lr_rateset.lr_nrates; i++) {
        for (j = 0; j < lr_ie[1]; j++) {
            rate = vap->iv_lr_rateset.lr_rates[i];
            if (lr_ie[j + 2] == rate)
                rs->lr_rates[rs->lr_nrates++] = rate;
        }
    }

    return 0;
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

static __inline int iswpaoui(const uint8_t *frm)
{
    return frm[1] > 3 && LE_READ_4(frm + 2) == WPA_SEL(1);
}

static __inline int iswmeparam(const uint8_t *frm)
{
    return frm[1] > 5 && LE_READ_4(frm + 2) == WPA_SEL(2) && frm[6] == 1;
}

static __inline int iswmeinfo(const uint8_t *frm)
{
    return frm[1] > 5 && LE_READ_4(frm + 2) == WPA_SEL(2) && frm[6] == 0;
}

static __inline int ishtcapoui(const uint8_t *frm)
{
    return frm[1] > 3 && LE_READ_4(frm + 2) == 0x334c9000;
}

static __inline int ishtinfooui(const uint8_t *frm)
{
    return frm[1] > 3 && LE_READ_4(frm + 2) == 0x344c9000;
}

struct ieee80211_beacon_fixed {
    uint32_t timestamp[2];
    uint16_t interval;
    uint16_t capability;
};

void ieee80211_parse_extcap(struct ieee80211_node *ni, const uint8_t *ie, uint8_t subtype, const uint8_t *sender);

static inline int beacon_is_wme_param(const uint8_t *frm, unsigned int len)
{
    return len > 5 && LE_READ_4(frm + 2) == WPA_SEL(2) && frm[6] == 1;
}

static inline int beacon_is_wme_info(const uint8_t *frm, unsigned int len)
{
    return len > 5 && LE_READ_4(frm + 2) == WPA_SEL(2) && frm[6] == 0;
}

static inline bool beacon_is_rsnxe_override_oui(const uint8_t *frm, unsigned int len)
{
    return len > 3 && LE_READ_4(frm + 2) == 0x2b9a6f50;
}

static inline int beacon_is_wps_oui(const uint8_t *frm, unsigned int len)
{
    return len > 3 && LE_READ_4(frm + 2) == WPA_SEL(4);
}

static inline int beacon_is_owe_transition_oui(const uint8_t *frm, unsigned int len)
{
    return len > 3 && LE_READ_4(frm + 2) == 0x1c9a6f50;
}

static inline int beacon_is_manufacturer_oui(const uint8_t *frm)
{
    return frm[1] > 3 && LE_READ_4(frm + 2) == 0xdd34fe18;
}

static inline int beacon_is_other_vendor_oui(const uint8_t *frm)
{
    return frm[1] > 3 && (LE_READ_4(frm + 2) & 0xffffff) != 0x34fe18;
}

int ieee80211_parse_beacon(struct ieee80211_node *ni, struct esf_buf *eb,
                          struct ieee80211_scanparams *scan, int isprobe, int rssi)
{
    const uint8_t *frm;
    const uint8_t *efrm;
    const uint8_t *sender;
    const struct ieee80211_beacon_fixed *fixed;
    uint16_t payload_len;
    bool has_ssid = false;
    bool has_ds = false;
    unsigned int status = 0;

    NET80211_ASSERT(10, ni && ni->ni_vap, "ieee80211_input.c", 663);
    frm = (const uint8_t *)eb->desc->buf;
    if (eb->half36 & 0x2000)
        frm += 8;
    fixed = (const void *)(frm + sizeof(struct ieee80211_frame));
    sender = frm + offsetof(struct ieee80211_frame, i_addr2);
    payload_len = eb->payload_len;
    if (payload_len < 12)
        return 1;
    efrm = (const uint8_t *)fixed + payload_len;
    memset(&scan->chan, 0, sizeof(*scan) - offsetof(struct ieee80211_scanparams, chan));
    scan->rssi = rssi;
    scan->tstamp = (const uint8_t *)fixed;
    scan->bssid = sender;
    scan->bintval = fixed->interval;
    scan->capinfo = fixed->capability;
    frm = (const uint8_t *)(fixed + 1);
    scan->bchan = eb->rxinfo->channel;
    scan->chan = scan->bchan;
    scan->ies = frm;
    scan->ies_len = efrm - frm;
    while (efrm - frm > 1) {
        unsigned int len = frm[1];

        if (efrm - frm < (int)len + 2)
            return 1;
        switch (*frm) {
        case 0:
            if (!has_ssid) {
                scan->ssid = frm;
                has_ssid = true;
            }
            break;
        case 1:
            scan->rates = frm;
            break;
        case 7:
            scan->country = (const struct ieee80211_country_ie *)frm;
            break;
        case 37:
            scan->csa = (const struct ieee80211_csa_ie *)frm;
            break;
        case 3:
            has_ds = true;
            scan->chan = frm[2];
            break;
        case 5:
        {
            const uint8_t *start;

            scan->tim = (const struct ieee80211_tim_ie *)frm;
            start = (const uint8_t *)eb->desc->buf;
            if (eb->half36 & 0x2000)
                start += 8;
            scan->timoff = frm - start;
            break;
        }
        case 50:
            scan->xrates = frm;
            break;
        case 42:
            if (len == 1)
                scan->erp = frm[2] | 0x100;
            break;
        case 48:
            scan->rsn = frm;
            break;
        case 68:
            scan->wapi = frm;
            break;
        case 74:
            scan->obss_scan = frm;
            break;
        case 45:
            scan->htcap = frm;
            break;
        case 61:
            scan->htinfo = frm;
            break;
        case 127:
            scan->extcap = frm;
            ieee80211_parse_extcap(ni, frm, 128, sender);
            break;
        case 216:
            scan->twt = frm;
            break;
        case 255:
            if (len) {
                if (frm[2] == 35) {
                    scan->hecap = frm;
                } else {
                    switch (frm[2]) {
                    case 36:
                        scan->heopr = frm;
                        break;
                    case 38:
                        scan->mu_edca = frm;
                        break;
                    case 39:
                        scan->spatial_reuse = frm;
                        break;
                    case 37:
                        scan->uora = frm;
                        break;
                    case 42:
                        scan->color_change = frm;
                        break;
                    }
                }
            }
            break;
        case 244:
            scan->rsnxe = frm;
            break;
        case 221:
            if (len > 3 && LE_READ_4(frm + 2) == WPA_SEL(1))
                scan->wpa = frm;
            else if (is_rsne_override_oui(frm) && !g_wifi_nvs->sta_wpa3_com_d && g_wifi_nvs->sta_pmf_capable)
                scan->rsne_override = frm;
            else if (beacon_is_rsnxe_override_oui(frm, len) &&
                     !g_wifi_nvs->sta_wpa3_com_d && g_wifi_nvs->sta_pmf_capable)
                scan->rsnxe_override = frm;
            else if (beacon_is_wme_param(frm, len) || beacon_is_wme_info(frm, len))
                scan->wme = frm;
            else if (beacon_is_wps_oui(frm, len))
                scan->wps = frm;
            else if (beacon_is_owe_transition_oui(frm, len))
                scan->owe_transition = frm;
            else if (g_ic.ic_lora_ie[0] && len > 3 && LE_READ_4(frm + 2) == 0x0734fe18) {
                scan->mesh_lr = 1;
                memcpy(scan->lr_rates, frm + 7, sizeof(scan->lr_rates));
            } else if (g_ic.ic_mesh && !esp_mesh_quick_funcs.callback8(frm, sender)) {
                if (esp_mesh_quick_funcs.callback76(frm))
                    scan->mesh_association = frm;
                else if (esp_mesh_quick_funcs.callback84(frm))
                    scan->ssid = frm + 7;
                else if (esp_mesh_quick_funcs.callback88(frm))
                    scan->mesh_group = frm;
                else if (esp_mesh_quick_funcs.callback92(frm))
                    scan->mesh_network = frm;
                else if (esp_mesh_quick_funcs.callback96(frm))
                    scan->mesh_crypto = frm;
                else if (esp_mesh_quick_funcs.callback100(frm))
                    scan->mesh_id = frm;
                else if (esp_mesh_quick_funcs.callback80(frm))
                    scan->mesh_config = frm;
                else if (esp_mesh_quick_funcs.callback104(frm))
                    scan->mesh_channel_switch = frm;
            } else if (frm[1] > 3 && LE_READ_4(frm + 2) == 0x0334fe18) {
            } else if (beacon_is_manufacturer_oui(frm)) {
                if (g_ic.ic_user_ie_manufacturer_recv_cb) {
                    uint8_t kind = isprobe << 1;

                    ((void (*)(int, const uint8_t *, const uint8_t *, const uint8_t *, uint8_t, int))
                     g_ic.ic_user_ie_manufacturer_recv_cb)(kind, sender, frm + 7, frm + 10, frm[1] - 8, rssi);
                }
            } else if (ni->ni_vap->iv_flags_ht & 0x10000000) {
                if (ishtcapoui(frm)) {
                    if (!scan->htcap)
                        scan->htcap = frm;
                } else if (ishtinfooui(frm)) {
                    if (!scan->htinfo)
                        scan->htcap = frm;
                }
            } else if (beacon_is_other_vendor_oui(frm) && g_ic.vnd_ie_cb) {
                ((void (*)(void *, int, const uint8_t *, const uint8_t *, int))g_ic.vnd_ie_cb)
                    (g_ic.vnd_ie_cb_ctx, isprobe << 1, sender, frm, rssi);
            }
            break;
        }
        frm += frm[1] + 2;
    }
    if (!scan->rates)
        status |= 2;
    else if (scan->rates[1] > 15)
        status |= 2;
    if (scan->rates && scan->xrates) {
        if (scan->xrates[1] > 15 - scan->rates[1])
            status |= 4;
    }
    if (!scan->ssid)
        status |= 8;
    else if (scan->ssid[1] > 32)
        status |= 8;
    if (scan->country) {
        if (scan->country->len < 3U)
            scan->country = NULL;
    }
    if (g_ic.ic_mesh && scan->csa) {
        if (scan->csa->csa_len < 3U)
            status |= 0x80;
    }
    if (scan->htcap) {
        if (scan->htcap[1] < (scan->htcap[0] == 221 ? 30U : 26U))
            scan->htcap = NULL;
    }
    if (scan->htinfo) {
        if (scan->htinfo[1] < (scan->htinfo[0] == 221 ? 26U : 22U))
            scan->htinfo = NULL;
        if (!has_ds && scan->htinfo) {
            const uint8_t *info = scan->htinfo;

            if (info[0] == 221)
                info += 4;
            if (ieee80211_regdomain_chan_in_range(info[2]))
                scan->chan = info[2];
        }
    } else if (!has_ds) {
        scan->chan = eb->rxinfo->channel;
    }
    if (!ieee80211_regdomain_chan_in_range(scan->chan)) {
        WIFI_LOGD(11, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3),
                  "illegal channel number in ap ds, drop it , dsss is %d", scan->chan);
        return -1;
    }
    return status;
}

_Static_assert(sizeof(struct ieee80211_beacon_fixed) == 12, "beacon fixed body size");
_Static_assert(offsetof(struct ieee80211_beacon_fixed, interval) == 8, "beacon interval position");
_Static_assert(offsetof(struct ieee80211_beacon_fixed, capability) == 10, "beacon capability position");
bool ieee80211_parse_wpa(struct ieee80211_scanparams *scan)
{
    const uint8_t *ie = scan->wpa;
    const uint8_t *frm;
    uint8_t keylen = 0;
    uint8_t cipher;
    uint32_t w;
    uint16_t n;
    int len;
    uint32_t i;

    if (!ie)
        return false;

    len = ie[1];
    if (LE_READ_2(ie + 6) != WPA_VERSION)
        return false;

    g_ic.byte516 = 3;
    g_ic.sta_group_cipher = wpa_cipher(ie + 8, &keylen);

    n = LE_READ_2(ie + 12);
    len -= 12;
    for (i = 0; len > 0 && i < n; i++) {
        cipher = wpa_cipher(ie + 14 + 4 * i, &keylen);
        if (g_ic.sta_pairwise_cipher <= 1)
            g_ic.sta_pairwise_cipher = cipher;
        len -= 4;
    }

    if (len <= 0)
        return false;

    frm = ie + 14 + 4 * n;
    n = LE_READ_2(frm);
    frm += 2;
    len -= 2;
    for (i = 0; len > 0 && i < n; i++) {
        w = wpa_keymgmt(frm);
        if (w == WPA_ASE_8021X_UNSPEC)
            g_ic.sta_authmode = 4;
        else if (w == WPA_ASE_8021X_PSK)
            g_ic.sta_authmode = 3;
        frm += 4;
        len -= 4;
    }

    if (g_ic.wpa2_cb) {
        if (g_ic.sta_authmode != 4 && g_ic.sta_authmode != 10 && g_ic.sta_authmode != 13) {
            WIFI_LOGD(12, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "wpa: AKM mismatch: AP is not Enterprise");
            scan->incompatible = 1;
            return false;
        }

        scan->authmode = WIFI_AUTH_WPA_ENTERPRISE;
        g_ic.byte516 = 5;
    } else {
        scan->authmode = WIFI_AUTH_WPA_PSK;
    }

    return len >= 0;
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

#include "esp_mesh_quick.h"

static int rsn_keymgmt(const uint8_t *sel)
{
    switch (LE_READ_4(sel)) {
    case RSN_SEL(RSN_ASE_8021X_UNSPEC):
        return RSN_ASE_8021X_UNSPEC;
    case RSN_SEL(RSN_ASE_8021X_PSK):
        return RSN_ASE_8021X_PSK;
    case RSN_SEL(RSN_ASE_FT_PSK):
        return RSN_ASE_FT_PSK;
    case RSN_SEL(RSN_ASE_8021X_SHA256):
        return RSN_ASE_8021X_SHA256;
    case RSN_SEL(RSN_ASE_PSK_SHA256):
        return RSN_ASE_PSK_SHA256;
    case RSN_SEL(RSN_ASE_SAE):
        return RSN_ASE_SAE;
    case RSN_SEL(RSN_ASE_FT_SAE):
        return RSN_ASE_FT_SAE;
    case RSN_SEL(RSN_ASE_8021X_SUITE_B_192):
        return RSN_ASE_8021X_SUITE_B_192;
    case RSN_SEL(RSN_ASE_OWE):
        return RSN_ASE_OWE;
    case RSN_SEL(RSN_ASE_SAE_EXT_KEY):
        return RSN_ASE_SAE_EXT_KEY;
    }

    return 0;
}

static uint32_t rsn_key_mgmt_to_bitfield(const uint8_t *sel)
{
    if (LE_READ_4(sel) == DPP_AKM_SEL)
        return RSN_AKM_DPP;

    switch (rsn_keymgmt(sel)) {
    case RSN_ASE_8021X_UNSPEC:
        return RSN_AKM_8021X;
    case RSN_ASE_8021X_PSK:
        return RSN_AKM_PSK;
    case RSN_ASE_FT_PSK:
        return RSN_AKM_FT_PSK;
    case RSN_ASE_8021X_SHA256:
        return RSN_AKM_8021X_SHA256;
    case RSN_ASE_PSK_SHA256:
        return RSN_AKM_PSK_SHA256;
    case RSN_ASE_SAE:
        return RSN_AKM_SAE;
    case RSN_ASE_FT_SAE:
        return RSN_AKM_FT_SAE;
    case RSN_ASE_8021X_SUITE_B_192:
        return RSN_AKM_SUITE_B_192;
    case RSN_ASE_OWE:
        return RSN_AKM_OWE;
    case RSN_ASE_SAE_EXT_KEY:
        return RSN_AKM_SAE_EXT_KEY;
    }

    return 0;
}

bool ieee80211_parse_rsn(struct ieee80211_scanparams *scan, const uint8_t *ie)
{
    uint8_t keylen = 0;
    const uint8_t *pos;
    bool pairwise_incomplete = true;
    int akm_incomplete = 1;
    uint16_t caps = 0;
    uint8_t pmf_capable;
    bool pmf_required;
    int cipher;
    uint16_t n;
    uint32_t i;
    uint32_t akm = 0;
    int left;
    int min_len;

    if (!ie)
        return 0;

    g_ic.byte516 = 3;
    g_ic.sta_group_cipher = IEEE80211_CIPHER_AES_CCM;
    g_ic.sta_pairwise_cipher = IEEE80211_CIPHER_AES_CCM;
    g_ic.sta_authmode = WPA2_AUTH_ENT;
    g_ic.sta_mgmt_group_cipher = IEEE80211_CIPHER_AES_CMAC;
    pmf_capable = g_wifi_nvs->sta_pmf_capable;
    pmf_required = g_wifi_nvs->sta_pmf_required || g_ic.sta_wpa2_authmode_disabled;

    left = ie[1];
    if (left == 1) {
        WIFI_LOGD(13, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "rsn: %s truncated", "version");
        return 0;
    }

    if (is_rsne_override_oui(ie)) {
        pos = ie + 6;
        left -= 4;
    } else {
        pos = ie + 2;
    }

    if (LE_READ_2(pos) != RSN_VERSION) {
        WIFI_LOGD(14, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "rsn: invalid version");
        return 0;
    }

    pos += 2;
    left -= 2;
    if (left == 0) {
        WIFI_LOGD(15, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "rsn: end version");
        goto pmf;
    }

    if (left > 0 && left < 4) {
        WIFI_LOGD(16, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "rsn: %s truncated", "group cipher suite");
        return 0;
    }

    cipher = rsn_cipher(pos, &keylen);
    if (cipher == IEEE80211_CIPHER_NONE || cipher == IEEE80211_CIPHER_INVALID) {
        scan->incompatible = 1;
        return 0;
    }

    g_ic.sta_group_cipher = cipher;
    pos += 4;
    left -= 4;
    if (left == 0) {
        WIFI_LOGD(17, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "rsn: end gcipher");
        goto pmf;
    }

    if (left == 1) {
        WIFI_LOGD(18, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "rsn: %s truncated", "pairwise cipher suite count");
        return 0;
    }

    n = LE_READ_2(pos);
    pos += 2;
    left -= 2;
    if (n == 0 && left == 0) {
        WIFI_LOGD(19, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "rsn: end pcipher counter");
        goto pmf;
    }

    min_len = n ? 4 : 0;
    if (left > 0 && left < min_len) {
        WIFI_LOGD(20, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "rsn: %s truncated", "pairwise cipher suite");
        return 0;
    }

    if (n != 0) {
        g_ic.sta_pairwise_cipher = IEEE80211_CIPHER_INVALID;
        for (i = 0; i < n && left > 0; i++) {
            cipher = rsn_cipher(pos, &keylen);
            if (cipher != IEEE80211_CIPHER_INVALID && ieee80211_better_rsn_pairwise_cipher(cipher))
                g_ic.sta_pairwise_cipher = cipher;
            left -= 4;
            pos += 4;
        }
        pairwise_incomplete = false;
    }

    if (g_ic.sta_pairwise_cipher == IEEE80211_CIPHER_INVALID) {
        WIFI_LOGD(21, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "invalid pcipher");
        scan->incompatible = 1;
        return 0;
    }

    if (left == 0) {
        WIFI_LOGD(22, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "rsn: end pcipher");
        goto pmf;
    }

    if (left == 1) {
        WIFI_LOGD(23, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "rsn: %s truncated", "AKM suite count");
        return 0;
    }

    n = LE_READ_2(pos);
    pos += 2;
    left -= 2;
    if (n == 0 && left == 0) {
        WIFI_LOGD(24, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "rsn: end pcipher counter");
        goto pmf;
    }

    min_len = n ? 4 : 0;
    if (left > 0 && left < min_len) {
        WIFI_LOGD(25, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "rsn: %s truncated", "AKM suite");
        return 0;
    }

    if (n != 0) {
        g_ic.sta_authmode = WPA2_AUTH_INVALID;
        for (i = 0; left > 0 && i < n; i++) {
            akm |= rsn_key_mgmt_to_bitfield(pos);
            pos += 4;
            left -= 4;
        }
        akm_incomplete = 0;
    }

    scan->akm = akm;
    if (left == 0)
        goto pmf;

    if (left == 1) {
        WIFI_LOGD(26, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "rsn: %s truncated", "Cap");
        return 0;
    }

    caps = LE_READ_2(pos);
    pos += 2;
    left -= 2;
    if (left == 0)
        goto pmf;

    if (left == 1) {
        WIFI_LOGD(27, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "rsn: %s truncated", "PMKID count");
        return 0;
    }

    n = LE_READ_2(pos);
    pos += 2;
    left -= 2;
    if (left > 0 && left < n * PMKID_LEN) {
        WIFI_LOGD(28, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "rsn: %s truncated", "PMKID list");
        return 0;
    }

    pos += n * PMKID_LEN;
    left -= n * PMKID_LEN;
    if (left != 0 && pmf_capable) {
        if (left > 0 && left < 4) {
            WIFI_LOGD(29, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "rsn: %s truncated", "Group Mgmt cipher suite");
            return 0;
        }

        cipher = rsn_cipher(pos, &keylen);
        if (cipher != IEEE80211_CIPHER_AES_CMAC && cipher != IEEE80211_CIPHER_AES_GMAC &&
            cipher != IEEE80211_CIPHER_AES_GMAC_256) {
            WIFI_LOGW(30, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5), "Unsupported Group Mgmt cipher %d", cipher);
            scan->incompatible = 1;
            return 0;
        }

        g_ic.sta_mgmt_group_cipher = cipher;
    }


pmf:
    if (pmf_capable) {
        if (pmf_required && !(caps & RSN_CAP_MFPC)) {
            WIFI_LOGI(31, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5),
                      "AP not PMF Capable when STA requires, reject profile");
            scan->incompatible = 1;
            return 0;
        }

        if (caps & RSN_CAP_MFPC) {
            if (g_ic.sta_pairwise_cipher != IEEE80211_CIPHER_AES_CCM &&
                g_ic.sta_pairwise_cipher != IEEE80211_CIPHER_GCMP &&
                g_ic.sta_pairwise_cipher != IEEE80211_CIPHER_GCMP_256) {
                if (caps & RSN_CAP_MFPR) {
                    WIFI_LOGW(32, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5), "PMF required but TKIP-only pairwise in RSN IE%s",
                              scan->wpa ? ", will try fallback with WPA IE" : "");
                    return 0;
                }

                if (g_ic.sta_group_cipher != IEEE80211_CIPHER_AES_CCM && g_ic.sta_group_cipher != IEEE80211_CIPHER_GCMP &&
                    g_ic.sta_group_cipher != IEEE80211_CIPHER_GCMP_256 &&
                    (akm == RSN_AKM_OWE || akm == RSN_AKM_SAE_EXT_KEY || akm == RSN_AKM_SAE || akm == RSN_AKM_FT_SAE ||
                     akm == RSN_AKM_WPA3_PERSONAL)) {
                    WIFI_LOGW(33, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5),
                              "Rejecting PMF incapable ciphers for OWE/WPA3-Personal only auth mode");
                    return 0;
                }

                WIFI_LOGW(34, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5),
                          "Pairwise cipher must be AES-CCM/GCM for PMF %d,  Disable PMF for this connection.",
                          g_ic.sta_pairwise_cipher);
                g_ic.sta_pmf_enabled = 0;
            } else {
                g_ic.sta_pmf_enabled = 1;
            }
        }
    } else if (caps & RSN_CAP_MFPR) {
        scan->incompatible = 1;
        return 0;
    }

    if (caps & RSN_CAP_SPP_AMSDU_CAPABLE)
        scan->spp_capable = 1;

    if (caps & RSN_CAP_SPP_AMSDU_REQUIRED)
        scan->spp_required = 1;

    if (sta_is_wifi_ent_enabled() && (akm & RSN_AKM_SUITE_B_192) && g_ic.wpa2_cb && g_ic.sta_pmf_enabled &&
        (caps & RSN_CAP_MFPR)) {
        g_ic.sta_authmode = WPA2_AUTH_ENT_SHA384_SUITE_B;
        scan->authmode = WIFI_AUTH_WPA3_ENT_192;
    } else if ((akm & RSN_AKM_DPP) && pmf_capable && (caps & RSN_CAP_MFPC) && g_ic.sta_dpp_configured) {
        g_ic.sta_authmode = WPA3_AUTH_DPP;
        scan->authmode = WIFI_AUTH_DPP;
    } else if (akm & RSN_AKM_WPA3_PERSONAL) {
        bool wpa3_selectable = sta_is_wpa3_enabled() && pmf_capable &&
                               g_ic.sta_group_cipher != IEEE80211_CIPHER_TKIP;

        if (!wpa3_selectable) {
            WIFI_LOGW(35, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                      "WPA3 AKM advertised but not selectable: wpa3_en=%d pmf_capable=%d group_cipher=0x%x "
                      "akm_bitfield=0x%x",
                      sta_is_wpa3_enabled(), pmf_capable != 0, g_ic.sta_group_cipher, akm);
        } else if ((caps & RSN_CAP_MFPC) && (akm & (RSN_AKM_FT_PSK | RSN_AKM_PSK_SHA256 | RSN_AKM_PSK))) {
            if (akm & RSN_AKM_SAE_EXT_KEY) {
                g_ic.sta_authmode = WPA3_AUTH_PSK_EXT_KEY;
                g_ic.byte516 = 6;
                scan->authmode = WIFI_AUTH_WPA2_WPA3_PSK;
            } else if (akm & RSN_AKM_FT_SAE) {
                if (g_wifi_nvs->sta_ft && sta_is_11r_enabled()) {
                    g_ic.sta_authmode = WPA3_AUTH_FT_SAE;
                    g_ic.byte516 = 6;
                    scan->authmode = WIFI_AUTH_WPA2_WPA3_PSK;
                } else if (akm & RSN_AKM_SAE) {
                    g_ic.sta_authmode = WPA3_AUTH_PSK;
                    g_ic.byte516 = 6;
                    scan->authmode = WIFI_AUTH_WPA2_WPA3_PSK;
                } else {
                    if (akm & RSN_AKM_PSK_SHA256) {
                        g_ic.sta_authmode = WPA2_AUTH_PSK_SHA256;
                    } else if (akm & RSN_AKM_PSK) {
                        g_ic.sta_authmode = WPA2_AUTH_PSK;
                    } else {
                        WIFI_LOGW(36, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                                  "Only FT AKMs present but FT disabled, cannot connect");
                        goto reject;
                    }
                    WIFI_LOGW(37, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                              "FT-SAE present but FT disabled, falling back to WPA2-PSK");
                    scan->authmode = WIFI_AUTH_WPA2_PSK;
                }
            } else if (akm & RSN_AKM_SAE) {
                g_ic.sta_authmode = WPA3_AUTH_PSK;
                g_ic.byte516 = 6;
                scan->authmode = WIFI_AUTH_WPA2_WPA3_PSK;
            }
        } else if (caps & RSN_CAP_MFPR) {
            if (akm & RSN_AKM_SAE_EXT_KEY) {
                g_ic.sta_authmode = WPA3_AUTH_PSK_EXT_KEY;
            } else if (akm & RSN_AKM_FT_SAE) {
                if (g_wifi_nvs->sta_ft && sta_is_11r_enabled()) {
                    g_ic.sta_authmode = WPA3_AUTH_FT_SAE;
                } else if (akm & RSN_AKM_SAE) {
                    g_ic.sta_authmode = WPA3_AUTH_PSK;
                } else {
                    WIFI_LOGW(38, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                              "FT-SAE present but FT disabled, cannot use WPA3-only profile");
                    goto reject;
                }
            } else if (akm & RSN_AKM_SAE) {
                g_ic.sta_authmode = WPA3_AUTH_PSK;
            }
            g_ic.byte516 = 6;
            scan->authmode = WIFI_AUTH_WPA3_PSK;
        } else {
            WIFI_LOGD(39, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "WPA3 AP does not have PMF-required capability in RSNE");
            goto reject;
        }

        if (!wpa3_selectable) {
            if (akm & RSN_AKM_PSK_SHA256) {
                WIFI_LOGD(40, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                          "AP does not fulfill WPA3 requirements. Using auth WPA2_AUTH_PSK_SHA256");
                g_ic.sta_authmode = WPA2_AUTH_PSK_SHA256;
            } else if (akm & RSN_AKM_PSK) {
                WIFI_LOGD(41, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                          "AP does not fulfill WPA3 requirements. Using auth WPA2_AUTH_PSK");
                g_ic.sta_authmode = WPA2_AUTH_PSK;
            } else {
                WIFI_LOGD(42, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                          "AP does not fulfill WPA3 requirements Invalid AP configuration");
                goto reject;
            }
            scan->authmode = WIFI_AUTH_WPA2_PSK;
        }
    } else if ((akm & RSN_AKM_OWE) && pmf_capable) {
        if (caps & RSN_CAP_MFPR) {
            g_ic.sta_authmode = WPA3_AUTH_OWE;
            g_ic.byte516 = 9;
            scan->authmode = WIFI_AUTH_OWE;
        } else {
            WIFI_LOGD(43, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                      "Rejecting OWE AP as it does not advertise PMF-required RSN capability");
            goto reject;
        }
    } else if (sta_is_wifi_ent_enabled() && g_ic.wpa2_cb && (akm & (RSN_AKM_8021X | RSN_AKM_8021X_SHA256))) {
        if (g_ic.sta_pmf_enabled && g_ic.sta_group_cipher != IEEE80211_CIPHER_TKIP && (akm & RSN_AKM_8021X_SHA256) &&
            !scan->wpa) {
            if (akm == RSN_AKM_8021X_SHA256 && (caps & RSN_CAP_MFPR))
                scan->authmode = WIFI_AUTH_WPA3_ENTERPRISE;
            else if (caps & RSN_CAP_MFPC)
                scan->authmode = WIFI_AUTH_WPA2_WPA3_ENTERPRISE;
            else
                scan->authmode = WIFI_AUTH_WPA2_ENTERPRISE;
            g_ic.sta_authmode = WPA2_AUTH_ENT_SHA256;
        } else {
            g_ic.sta_authmode = (akm & RSN_AKM_8021X_SHA256) ? WPA2_AUTH_ENT_SHA256 : WPA2_AUTH_ENT;
            scan->authmode = WIFI_AUTH_WPA2_ENTERPRISE;
        }
    } else if (akm & RSN_AKM_FT_PSK) {
        if (g_wifi_nvs->sta_ft && sta_is_11r_enabled()) {
            g_ic.sta_authmode = WPA2_AUTH_FT_PSK;
            g_ic.byte516 = 8;
        } else if (akm & RSN_AKM_PSK_SHA256) {
            WIFI_LOGW(44, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "FT-PSK present but FT disabled, falling back to WPA2-PSK");
            g_ic.sta_authmode = WPA2_AUTH_PSK_SHA256;
        } else if (akm & RSN_AKM_PSK) {
            WIFI_LOGW(45, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "FT-PSK present but FT disabled, falling back to WPA2-PSK");
            g_ic.sta_authmode = WPA2_AUTH_PSK;
        } else {
            WIFI_LOGW(46, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "FT-PSK present but FT disabled, cannot connect");
            goto reject;
        }
        scan->authmode = WIFI_AUTH_WPA2_PSK;
    } else if (akm & RSN_AKM_PSK_SHA256) {
        g_ic.sta_authmode = WPA2_AUTH_PSK_SHA256;
        scan->authmode = WIFI_AUTH_WPA2_PSK;
    } else if (akm & RSN_AKM_PSK) {
        g_ic.sta_authmode = WPA2_AUTH_PSK;
        scan->authmode = WIFI_AUTH_WPA2_PSK;
    } else if ((akm & RSN_AKM_DPP) && pmf_capable) {
        if (caps & RSN_CAP_MFPR) {
            if (!g_ic.sta_dpp_configured) {
                WIFI_LOGD(47, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "DPP-only AP but no DPP credentials");
                g_ic.sta_authmode = WPA2_AUTH_INVALID;
                scan->incompatible = 1;
                return 0;
            }
            g_ic.sta_authmode = WPA3_AUTH_DPP;
            scan->authmode = WIFI_AUTH_DPP;
        } else {
            WIFI_LOGD(48, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                      "Rejecting DPP AP as it does not advertise PMF-required RSN capability");
            goto reject;
        }
    }

    if (g_ic.wpa2_cb) {
        if (g_ic.sta_authmode != WPA2_AUTH_ENT && g_ic.sta_authmode != WPA2_AUTH_ENT_SHA256 &&
            g_ic.sta_authmode != WPA2_AUTH_ENT_SHA384_SUITE_B) {
            WIFI_LOGD(49, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "AKM mismatch: AP is not Enterprise");
            scan->incompatible = 1;
            return 0;
        }
    } else if (g_ic.sta_authmode == WPA2_AUTH_INVALID) {
        if (akm & (RSN_AKM_8021X | RSN_AKM_8021X_SHA256 | RSN_AKM_SUITE_B_192))
            WIFI_LOGD(50, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "AKM mismatch: AP is Enterprise");
        else
            WIFI_LOGD(51, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "invalid akm");
        scan->incompatible = 1;
        return 0;
    }

    if (g_ic.sta_authmode == WPA3_AUTH_OWE) {
        if (!g_wifi_nvs->sta_owe) {
            scan->incompatible = 1;
            WIFI_LOGD(52, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "OWE beacon received but OWE is not enabled");
            return 0;
        }
    } else if (g_ic.sta_authmode == WPA2_AUTH_INVALID) {
        scan->incompatible = 1;
        return 0;
    }

    if (akm_incomplete || pairwise_incomplete) {
        WIFI_LOGD(53, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "RSNE no completed: akm=%d pairwise=%d", akm_incomplete,
                  pairwise_incomplete);
        g_ic.sta_ap_notify_completed_rsne = 0;
    } else {
        g_ic.sta_ap_notify_completed_rsne = 1;
    }

    if (g_ic.sta_pairwise_cipher == IEEE80211_CIPHER_TKIP) {
        if (scan->authmode == WIFI_AUTH_WPA2_PSK) {
            WIFI_LOGW(54, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5),
                      "TKIP-only pairwise in RSN IE, downgrading WPA2-PSK to WPA-PSK");
            scan->authmode = WIFI_AUTH_WPA_PSK;
        } else if (scan->authmode == WIFI_AUTH_WPA2_ENTERPRISE) {
            WIFI_LOGW(55, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5),
                      "TKIP-only pairwise in RSN IE, downgrading WPA2-Enterprise to WPA-Enterprise");
            scan->authmode = WIFI_AUTH_WPA_ENTERPRISE;
        }
    }

    if (!g_ic.sta_wpa2_authmode_disabled)
        return 1;

    if (g_ic.wpa2_cb && (akm == RSN_AKM_8021X || !(caps & RSN_CAP_MFPR))) {
        WIFI_LOGD(56, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                  "Received WPA3-Enterprise disable transition bit, required authmode is greater than WPA2");
        g_authmode_threshold_failure = true;
        return 0;
    }

    if (scan->authmode != WIFI_AUTH_WPA3_PSK && scan->authmode != WIFI_AUTH_WPA2_WPA3_PSK) {
        WIFI_LOGD(57, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                  "Received WPA3-Personal disable transition bit, required authmode is greater than WPA2");
        g_authmode_threshold_failure = true;
        return 0;
    }

    return g_ic.sta_wpa2_authmode_disabled;

reject:
    g_ic.sta_authmode = WPA2_AUTH_INVALID;
    scan->incompatible = 1;
    return 0;

}

bool ieee80211_is_ht_cipher(void)
{
    uint8_t cipher = g_ic.sta_pairwise_cipher;

    if (cipher == IEEE80211_CIPHER_TKIP)
        return false;

    return !(cipher == 7 || cipher == 8);
}

int ieee80211_parse_wapi(struct ieee80211_scanparams *scan)
{
    struct ieee80211_wapi_ie wapi;
    int len;

    if (!scan->wapi)
        return 0;

    len = scan->wapi[1];
    if (len < 20)
        return 0;

    if (g_ic.wapi_ops && g_ic.wapi_ops->callback4) {
        len += 2;
        if (g_ic.wapi_ops->callback4(scan->wapi, len, &wapi))
            return 0;

        if (g_ic.wapi_ops && g_ic.wapi_ops->callback12)
            g_ic.wapi_ops->callback12(scan->wapi, len);

        g_ic.sta_group_cipher = 10;
        g_ic.sta_pairwise_cipher = 10;
        g_ic.byte516 = 7;
    } else {
        WIFI_LOGW(58, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(7), "wapi parse: WTF no func pointer defined!");
        return 0;
    }

    if (wapi.key_mgmt != 0x1000)
        return 1;

    g_ic.sta_authmode = 11;
    scan->authmode = WIFI_AUTH_WAPI_PSK;

    return 1;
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
