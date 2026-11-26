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


