#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "pm_types.h"
#include "pp_api.h"
#include "wifi_osi.h"

#define IEEE80211_ELEMID_TIM 5
#define IEEE80211_ELEMID_MULTIPLE_BSSID 71
#define IEEE80211_ELEMID_NONTX_BSSID_CAP 83
#define IEEE80211_ELEMID_MULTIPLE_BSSID_INDEX 85

/* The highest BSSID index of a nontransmitted BSSID, as in Linux. */
#define IEEE80211_MBSSID_INDEX_MAX 46

/* An element as the Linux cfg80211 struct element. */
struct ieee80211_elem {
    uint8_t id;
    uint8_t datalen;
    uint8_t data[];
};

/* Walk the elements of a buffer as for_each_element() of Linux. */
#define for_each_elem(elem, start, len)                                                          \
    for (elem = (const struct ieee80211_elem *)(start);                                          \
         (const uint8_t *)(start) + (len) - (const uint8_t *)elem >= (int)sizeof(*elem) &&       \
         (const uint8_t *)(start) + (len) - (const uint8_t *)elem >= (int)sizeof(*elem) + elem->datalen; \
         elem = (const struct ieee80211_elem *)(elem->data + elem->datalen))

const struct ieee80211_elem *ieee80211_find_elem(uint8_t eid, const uint8_t *ies, int len);
uint8_t ieee80211_merge_mbssid_profile(const uint8_t *ie, int ielen, const struct ieee80211_elem *mbssid,
                                       const struct ieee80211_elem *sub, uint8_t *merged);
uint8_t *ieee80211_find_ie(uint8_t eid, const uint8_t *ies, int len);

/* If a nontransmitted BSSID profile of a Multiple BSSID element matches the
 * BSSID index of the station, copy its DTIM period and count into the TIM
 * element of the beacon. */
void pm_parse_mbssid_element(uint8_t *ies, int len)
{
    const struct ieee80211_elem *elem;
    const struct ieee80211_elem *sub;
    uint8_t *profile;

    if (!ieee80211_find_elem(IEEE80211_ELEMID_MULTIPLE_BSSID, ies, len))
        return;
    if (!g_pm.byte448)
        return;

    profile = g_osi_funcs_p->_wifi_malloc(len);
    if (!profile)
        return;

    for_each_elem(elem, ies, len) {
        if (elem->id != IEEE80211_ELEMID_MULTIPLE_BSSID || elem->datalen < 4)
            continue;

        for_each_elem(sub, elem->data + 1, elem->datalen - 1) {
            uint8_t profile_len;
            uint8_t *index;
            uint8_t *tim;

            if (sub->id != 0 || sub->datalen < 4)
                continue;
            if (sub->data[0] != IEEE80211_ELEMID_NONTX_BSSID_CAP || sub->data[1] != 2)
                continue;

            memset(profile, 0, len);
            profile_len = ieee80211_merge_mbssid_profile(ies, len, elem, sub, profile);
            index = ieee80211_find_ie(IEEE80211_ELEMID_MULTIPLE_BSSID_INDEX, profile, profile_len);
            if (!index || !index[1] || !index[2] || index[2] > IEEE80211_MBSSID_INDEX_MAX)
                continue;
            if (index[2] != g_pm.byte448 || index[1] == 1)
                continue;

            tim = ieee80211_find_ie(IEEE80211_ELEMID_TIM, ies, len);
            if (tim) {
                if (index[1] == 2) {
                    tim[3] = index[3];
                } else if (index[1] == 3) {
                    tim[3] = index[3];
                    tim[2] = index[4];
                }
            }
            break;
        }
    }

    g_osi_funcs_p->_free(profile);
}
