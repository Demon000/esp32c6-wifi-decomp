#include <stdint.h>

#include "net80211_api.h"
#include "net80211_types.h"
#include "pp_types.h"

#define WIFI_CIPHER_GCMP 9

#define IEEE80211_WEP_EXTIV 0x20

int ieee80211_gettid(const void *wh);

static int gcmp_encap(struct ieee80211_key *k, struct esf_buf *eb, uint8_t keyid)
{
    uint8_t *ivp;

    ivp = (uint8_t *)eb->desc->buf - gcmp.ic_header;
    eb->desc->buf = (union esf_buf_head *)ivp;
    eb->payload_len += gcmp.ic_header;

    k->wk_keytsc += 3;
    ivp[0] = k->wk_keytsc;
    ivp[1] = k->wk_keytsc >> 8;
    ivp[2] = 0;
    ivp[3] = keyid | IEEE80211_WEP_EXTIV;
    ivp[4] = k->wk_keytsc >> 16;
    ivp[5] = k->wk_keytsc >> 24;
    ivp[6] = k->wk_keytsc >> 32;
    ivp[7] = k->wk_keytsc >> 40;

    return 1;
}

static int gcmp_decap(struct ieee80211_key *k, struct esf_buf *eb, int hdrlen)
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

    tid = ieee80211_gettid(wh);
    pn = (uint64_t)(ivp[0] | ivp[1] << 8 | ivp[4] << 16 | (uint32_t)ivp[5] << 24) |
         (uint64_t)(ivp[6] | ivp[7] << 8) << 32;
    if (k->wk_keyrsc[tid] != UINT64_MAX && (pn == k->wk_keyrsc[tid] || ((pn - k->wk_keyrsc[tid]) & (1ull << 47))))
        return 0;

    k->wk_keyrsc[tid] = pn;
    eb->desc->buf = (union esf_buf_head *)((uint8_t *)eb->desc->buf + hdrlen + k->wk_cipher->ic_header);
    eb->payload_len -= k->wk_cipher->ic_header + k->wk_cipher->ic_trailer;

    return 1;
}

struct ieee80211_cipher gcmp = {
    .ic_cipher = WIFI_CIPHER_GCMP,
    .ic_header = 8,
    .ic_trailer = 16,
    .ic_miclen = 0,
    .ic_encap = gcmp_encap,
    .ic_decap = gcmp_decap,
};
