#include <stdint.h>

#include "net80211_api.h"
#include "net80211_types.h"
#include "pp_types.h"

#define WIFI_CIPHER_TKIP 2

#define IEEE80211_WEP_EXTIV 0x20

int ieee80211_gettid(const void *wh);

int tkip_decap(struct ieee80211_key *k, struct esf_buf *eb, int hdrlen)
{
    uint8_t *wh = (uint8_t *)eb->desc->buf;
    uint8_t *ivp;
    uint64_t pn;
    int tid;

    if (eb->bit13)
        wh += 8;

    ivp = wh + hdrlen;
    if (!(ivp[3] & IEEE80211_WEP_EXTIV))
        return 0;

    if (g_ic.ic_flags & IEEE80211_F_COUNTERM)
        return 0;

    tid = ieee80211_gettid(wh);
    pn = (uint64_t)(ivp[2] | ivp[0] << 8 | ivp[4] << 16 | (uint32_t)ivp[5] << 24) |
         (uint64_t)(ivp[6] | ivp[7] << 8) << 32;
    if (k->wk_keyrsc[tid] != UINT64_MAX && (pn == k->wk_keyrsc[tid] || ((pn - k->wk_keyrsc[tid]) & (1ull << 47))))
        return 0;

    k->wk_keyrsc[tid] = pn;
    eb->desc->buf = (union esf_buf_head *)((uint8_t *)eb->desc->buf + hdrlen + k->wk_cipher->ic_header);
    eb->payload_len -= k->wk_cipher->ic_header + k->wk_cipher->ic_trailer;

    return 1;
}

int tkip_encap(struct ieee80211_key *k, struct esf_buf *eb, uint8_t keyid)
{
    uint8_t *ivp;

    if (g_ic.ic_flags & IEEE80211_F_COUNTERM)
        return 0;

    ivp = (uint8_t *)eb->desc->buf - tkip.ic_header;
    eb->desc->buf = (union esf_buf_head *)ivp;
    eb->payload_len += tkip.ic_header;

    ivp[0] = k->wk_keytsc >> 8;
    ivp[1] = (ivp[0] | 0x20) & 0x7f;
    ivp[2] = k->wk_keytsc;
    ivp[3] = keyid | IEEE80211_WEP_EXTIV;
    ivp[4] = k->wk_keytsc >> 16;
    ivp[5] = k->wk_keytsc >> 24;
    ivp[6] = k->wk_keytsc >> 32;
    ivp[7] = k->wk_keytsc >> 40;
    k->wk_keytsc += 3;

    return 1;
}

struct ieee80211_cipher tkip = {
    .ic_cipher = WIFI_CIPHER_TKIP,
    .ic_header = 8,
    .ic_trailer = 12,
    .ic_miclen = 8,
    .ic_encap = tkip_encap,
    .ic_decap = tkip_decap,
};
