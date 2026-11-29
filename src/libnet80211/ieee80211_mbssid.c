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

#define IEEE80211_ELEMID_MULTIPLE_BSSID 71
#define IEEE80211_ELEMID_NONTX_BSSID_CAP 83
#define IEEE80211_ELEMID_MULTIPLE_BSSID_INDEX 85
#define IEEE80211_ELEMID_SSID 0
#define IEEE80211_ELEMID_EXTENSION 255
#define IEEE80211_ELEMID_EXT_NON_INHERITANCE 56

/* Walk the elements of a buffer as for_each_element() of Linux. */
#define for_each_elem(elem, start, len)                                                          \
    for (elem = (const struct ieee80211_elem *)(start);                                          \
         (const uint8_t *)(start) + (len) - (const uint8_t *)elem >= (int)sizeof(*elem) &&       \
         (const uint8_t *)(start) + (len) - (const uint8_t *)elem >= (int)sizeof(*elem) + elem->datalen; \
         elem = (const struct ieee80211_elem *)(elem->data + elem->datalen))

const struct ieee80211_elem *ieee80211_find_elem(uint8_t eid, const uint8_t *ies, int len);
void hal_he_set_multi_bssid(uint8_t max_indicator, uint8_t index, uint8_t bssid_lsb);
void hal_he_clr_multi_bssid(void);

extern struct tx_rx_cxt *pTxRx;

uint8_t *ieee80211_find_ie(uint8_t eid, const uint8_t *ies, int len);
uint8_t *ieee80211_find_ext_ie(uint8_t ext_eid, const uint8_t *ies, int len);
const struct ieee80211_elem *ieee80211_find_ext_elem(uint8_t ext_eid, const uint8_t *ies, int len);
int scan_parse_beacon(struct esf_buf *eb, struct ieee80211_scanparams *sp, int isprobe);

int sta_update_mbssid(struct ieee80211_node *ni, const struct ieee80211_scanparams *sp)
{
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_STA];
    uint8_t max_indicator;
    uint8_t index;

    memcpy(ni->ni_macaddr, sp->bssid, 6);

    max_indicator = sp->mbssid_max_indicator;
    if (max_indicator) {
        index = sp->mbssid_index;
        if (index) {
            vap->byte572 = 1;
            if (ni->ni_mbssid_max_indicator == sp->mbssid_max_indicator && ni->ni_mbssid_index == sp->mbssid_index &&
                !memcmp(ni->ni_mbssid_tx_bssid, sp->mbssid_tx_bssid, 6))
                return 0;

            ni->ni_mbssid_max_indicator = max_indicator;
            ni->ni_mbssid_index = index;
            memcpy(ni->ni_mbssid_tx_bssid, sp->mbssid_tx_bssid, 6);
            hal_he_set_multi_bssid(max_indicator, index, ni->ni_mbssid_tx_bssid[5]);
            return 0;
        }

        ni->ni_mbssid_index = 0;
        memcpy(ni->ni_mbssid_tx_bssid, ni->ni_macaddr, 6);
        if (ni->ni_mbssid_max_indicator != sp->mbssid_max_indicator) {
            ni->ni_mbssid_max_indicator = sp->mbssid_max_indicator;
            hal_he_set_multi_bssid(sp->mbssid_max_indicator, 0, ni->ni_macaddr[5]);
        }
    } else {
        ni->ni_mbssid_max_indicator = 0;
        ni->ni_mbssid_index = 0;
        memset(ni->ni_mbssid_tx_bssid, 0, 6);
        hal_he_clr_multi_bssid();
    }

    vap->byte572 = 0;

    return 0;
}

/* Copies a nontransmitted BSSID profile, and its continuation in the next
 * Multiple BSSID element, as cfg80211_merge_profile() of Linux. */
uint8_t ieee80211_merge_mbssid_profile(const uint8_t *ie, int ielen, const struct ieee80211_elem *mbssid,
                                       const struct ieee80211_elem *sub, uint8_t *merged)
{
    uint8_t copied = sub->datalen;
    const uint8_t *end;
    const struct ieee80211_elem *next;
    const struct ieee80211_elem *next_sub;

    memcpy(merged, sub->data, copied);

    end = mbssid->data + mbssid->datalen;
    next = ieee80211_find_elem(IEEE80211_ELEMID_MULTIPLE_BSSID, end, ielen - (end - ie));
    if (sub->data + sub->datalen < end - 1 || !next || next->datalen < 4)
        return copied;

    next_sub = (const struct ieee80211_elem *)(next->data + 1);
    if (next->data + next->datalen < next_sub->data + next_sub->datalen)
        return copied;

    if (next_sub->id != 0 || next_sub->datalen < 2)
        return copied;

    if (next_sub->data[0] == IEEE80211_ELEMID_NONTX_BSSID_CAP)
        return copied;

    if (ielen < copied + next_sub->datalen)
        return 0;

    memcpy(merged + copied, next_sub->data, next_sub->datalen);
    copied += next_sub->datalen;

    return copied;
}

struct ieee80211_beacon_frame {
    struct ieee80211_frame hdr;
    uint8_t timestamp[8];
    uint16_t beacon_int;
    uint16_t capab_info;
    uint8_t variable[];
};

static bool ieee80211_is_element_inherited(const uint8_t *elem, const struct ieee80211_elem *non_inherit)
{
    uint8_t id_len;
    uint8_t ext_id_len;
    uint8_t loop_len;
    uint8_t id;
    uint8_t i;
    const uint8_t *list;

    if (elem[0] == IEEE80211_ELEMID_MULTIPLE_BSSID)
        return false;

    if (!non_inherit || non_inherit->datalen < 2)
        return true;

    id_len = non_inherit->data[1];
    if (non_inherit->datalen < 3 + id_len)
        return true;

    ext_id_len = non_inherit->data[2 + id_len];
    if (non_inherit->datalen < 3 + id_len + ext_id_len)
        return true;

    if (elem[0] == IEEE80211_ELEMID_EXTENSION) {
        if (!ext_id_len)
            return true;
        loop_len = ext_id_len;
        list = &non_inherit->data[3 + id_len];
        id = elem[2];
    } else {
        if (!id_len)
            return true;
        loop_len = id_len;
        list = &non_inherit->data[2];
        id = elem[0];
    }

    for (i = 0; i < loop_len; i++) {
        if (list[i] == id)
            return false;
    }

    return true;
}

struct ieee80211_nontransmitted_bssid_cap {
    uint8_t id;
    uint8_t len;
    uint16_t capinfo;
};

int ieee80211_parse_mbssid(struct ieee80211vap *vap, struct esf_buf *eb, struct ieee80211_scanparams *sp, int isprobe,
                           int rssi)
{
    const uint8_t *frm;
    const uint8_t *ie;
    const uint8_t *end;
    int ielen;
    struct wdev_rx_ctrl *rx_ctrl;
    uint16_t sig_len;
    struct esf_buf *neb;
    uint8_t *new_ie;
    int room;
    uint8_t *profile = NULL;
    uint8_t mask = 0;
    const struct ieee80211_elem *elem;
    const struct ieee80211_elem *sub;

    frm = (const uint8_t *)eb->desc->buf;
    if (eb->half36 & 0x2000)
        frm += 8;
    end = frm + sizeof(struct ieee80211_frame) + eb->payload_len;
    ie = ((const struct ieee80211_beacon_frame *)frm)->variable;
    ielen = end - ie;
    rx_ctrl = eb->buf;
    sig_len = rx_ctrl->sig_len;
    if (ielen < 12 || sig_len + WDEV_RX_CTRL_LEN > pTxRx->word1024)
        return -1;

    if (!ieee80211_find_elem(IEEE80211_ELEMID_MULTIPLE_BSSID, ie, ielen))
        return 0;

    neb = ic_ebuf_alloc(NULL, 7, pTxRx->word1024);
    if (!neb)
        return -1;

    neb->prefix_len = eb->prefix_len;
    neb->payload_len = eb->payload_len;
    neb->rx_interval = eb->rx_interval;
    memcpy(neb->rxinfo, eb->rxinfo, sizeof(*neb->rxinfo));
    memcpy(neb->buf, eb->buf, sig_len + WDEV_RX_CTRL_LEN);
    neb->desc->buf = (union esf_buf_head *)((uint8_t *)neb->buf + WDEV_RX_CTRL_LEN);
    new_ie = ((struct ieee80211_beacon_frame *)((uint8_t *)neb->buf + WDEV_RX_CTRL_LEN))->variable;
    room = pTxRx->word1024 - (WDEV_RX_CTRL_LEN + sizeof(struct ieee80211_frame) + 12);

    profile = g_osi_funcs_p->_wifi_malloc(ielen);
    if (!profile)
        goto out;

    for_each_elem(elem, ie, ielen) {
        if (elem->id != IEEE80211_ELEMID_MULTIPLE_BSSID || elem->datalen < 4)
            continue;

        for_each_elem(sub, elem->data + 1, elem->datalen - 1) {
            uint8_t profile_len;
            const uint8_t *index;
            uint8_t max_indicator;
            uint8_t *sub_copy;
            uint8_t *pos;
            uint8_t *tmp;
            const struct ieee80211_elem *non_inherit;
            const uint8_t *old;
            int len;

            if (sub->id != 0 || sub->datalen < 4)
                continue;
            if (sub->data[0] != IEEE80211_ELEMID_NONTX_BSSID_CAP || sub->data[1] != 2)
                continue;

            memset(profile, 0, ielen);
            profile_len = ieee80211_merge_mbssid_profile(ie, ielen, elem, sub, profile);
            if (!profile_len)
                continue;

            index = ieee80211_find_ie(IEEE80211_ELEMID_MULTIPLE_BSSID_INDEX, profile, profile_len);
            if (!index || !index[1] || !index[2])
                continue;

            max_indicator = elem->data[0];
            sub_copy = g_osi_funcs_p->_wifi_malloc(profile_len);
            if (!sub_copy)
                continue;

            memcpy(sub_copy, profile, profile_len);
            pos = new_ie;
            tmp = ieee80211_find_ie(IEEE80211_ELEMID_SSID, sub_copy, profile_len);
            if (tmp) {
                len = tmp[1] + 2;
                if (pos + len > new_ie + room) {
                    g_osi_funcs_p->_free(sub_copy);
                    continue;
                }
                memcpy(pos, tmp, len);
                pos += len;
            }

            non_inherit = ieee80211_find_ext_elem(IEEE80211_ELEMID_EXT_NON_INHERITANCE,
                                                                                 sub_copy, profile_len);
            old = ieee80211_find_ie(IEEE80211_ELEMID_SSID, ie, ielen);
            old = old ? old + old[1] + 2 : ie;
            while (old + old[1] + 2 <= end) {
                if (old[0] == IEEE80211_ELEMID_SSID) {
                    old++;
                    continue;
                }

                if (old[0] == IEEE80211_ELEMID_EXTENSION)
                    tmp = ieee80211_find_ext_ie(old[2], sub_copy, profile_len);
                else
                    tmp = ieee80211_find_ie(old[0], sub_copy, profile_len);

                if (!tmp) {
                    if (ieee80211_is_element_inherited(old, non_inherit)) {
                        len = old[1] + 2;
                        if (pos + len > new_ie + room) {
                            g_osi_funcs_p->_free(sub_copy);
                            goto next_profile;
                        }
                        memcpy(pos, old, len);
                        pos += len;
                    }
                } else {
                    if (old[0] == IEEE80211_ELEMID_VENDOR) {
                        if (!memcmp(old + 2, tmp + 2, 5)) {
                            len = tmp[1] + 2;
                            if (pos + len > new_ie + room) {
                                g_osi_funcs_p->_free(sub_copy);
                                goto next_profile;
                            }
                            memcpy(pos, tmp, len);
                            pos += len;
                            tmp[0] = IEEE80211_ELEMID_SSID;
                        } else {
                            len = old[1] + 2;
                            if (pos + len > new_ie + room) {
                                g_osi_funcs_p->_free(sub_copy);
                                goto next_profile;
                            }
                            memcpy(pos, old, len);
                            pos += len;
                        }
                    } else {
                        len = tmp[1] + 2;
                        if (pos + len > new_ie + room) {
                            g_osi_funcs_p->_free(sub_copy);
                            goto next_profile;
                        }
                        memcpy(pos, tmp, len);
                        pos += len;
                        tmp[0] = IEEE80211_ELEMID_SSID;
                    }
                }

                old += old[1] + 2;
                if (old == end)
                    break;
            }

            g_osi_funcs_p->_free(sub_copy);
            len = pos - new_ie;
            if (!len)
                continue;

            neb->payload_len = len + 12;
            {
                uint8_t lsb;
                uint8_t new_lsb;
                struct ieee80211_tim_ie *tim;
                int i;

                if (ieee80211_parse_beacon(vap->node232, neb, sp, isprobe, rssi))
                    goto out;

                memcpy(sp->mbssid_tx_bssid, frm + offsetof(struct ieee80211_frame, i_addr2), 6);
                lsb = sp->mbssid_tx_bssid[5];
                for (i = 0; i < max_indicator; i++)
                    mask |= 1 << i;
                new_lsb = lsb & ~mask;
                register uint8_t low __asm__("a5") = (index[2] + (lsb & mask)) % (1 << max_indicator) & mask;
                __asm__ volatile ("" : "+r" (low));
                new_lsb |= low;
                ((uint8_t *)sp->bssid)[5] = new_lsb;
                sp->mbssid_index = index[2];
                sp->capinfo = ((const struct ieee80211_nontransmitted_bssid_cap *)profile)->capinfo;
                sp->mbssid_max_indicator = max_indicator;
                tim = (struct ieee80211_tim_ie *)sp->tim;
                if (tim && index[1] != 1) {
                    if (index[1] == 2) {
                        tim->period = index[3];
                    } else if (index[1] == 3) {
                        tim->period = index[3];
                        tim->count = index[4];
                    }
                }

                if (scan_parse_beacon(neb, sp, isprobe) == -1)
                    goto out;
            }
next_profile:
            continue;
        }
    }

out:
    if (profile)
        g_osi_funcs_p->_free(profile);
    ic_ebuf_recycle_rx(neb);

    return 0;
}
