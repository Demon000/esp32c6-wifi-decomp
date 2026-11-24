#include <stdint.h>
#include <string.h>

#include "net80211_api.h"
#include "net80211_types.h"
#include "pp_types.h"
#include "wifi_log.h"

#define WIFI_CIPHER_SMS4 4

int ieee80211_gettid(const void *wh);

static int sms4_decap(struct ieee80211_key *k, struct esf_buf *eb, int hdrlen)
{
    uint8_t *wh;
    uint8_t *ivp;
    uint64_t pn;
    int tid;

    wh = (uint8_t *)eb->desc->buf;
    if (eb->bit13)
        wh += 8;

    tid = ieee80211_gettid(wh);
    if (eb->bit13)
        wh = (uint8_t *)eb->desc->buf + 8;
    else
        wh = (uint8_t *)eb->desc->buf;

    ivp = wh + hdrlen;
    pn = *(uint64_t *)&ivp[2];
    if (k->wk_keyrsc[tid] != UINT64_MAX && (pn == k->wk_keyrsc[tid] || ((pn - k->wk_keyrsc[tid]) & (1ull << 47))))
        WIFI_LOGW(2, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                  "WAPI: pn err rcv(0x%08x), rcd(0x%08x), not dropped<tid-%d>.\n", (uint32_t)pn,
                  (uint32_t)k->wk_keyrsc[tid], tid);

    k->wk_keyrsc[tid] = pn;
    eb->desc->buf = (union esf_buf_head *)((uint8_t *)eb->desc->buf + hdrlen + k->wk_cipher->ic_header);
    eb->payload_len -= k->wk_cipher->ic_header + k->wk_cipher->ic_trailer;

    return 1;
}

static int sms4_encap(struct ieee80211_key *k, struct esf_buf *eb, uint8_t keyid)
{
    uint8_t *ivp;

    if (!eb)
        return 0;

    ivp = (uint8_t *)eb->desc->buf - sms4.ic_header;
    eb->desc->buf = (union esf_buf_head *)ivp;
    eb->payload_len += sms4.ic_header;

    if (eb->txinfo->flags & PP_TXINFO_FLAG_BIT1)
        k->wk_keytsc += 1;
    else
        k->wk_keytsc += 2;
    ivp[0] = keyid;
    ivp[1] = 0;
    ivp[2] = k->wk_keytsc;
    ivp[3] = k->wk_keytsc >> 8;
    ivp[4] = k->wk_keytsc >> 16;
    ivp[5] = k->wk_keytsc >> 24;
    ivp[6] = k->wk_keytsc >> 32;
    ivp[7] = k->wk_keytsc >> 40;
    ivp[8] = k->wk_keytsc >> 48;
    ivp[9] = k->wk_keytsc >> 56;
    memcpy(&ivp[10], "6\\6\\6\\6\\", 8);

    return 1;
}

struct ieee80211_cipher sms4 = {
    .ic_cipher = WIFI_CIPHER_SMS4,
    .ic_header = 18,
    .ic_trailer = 16,
    .ic_miclen = 16,
    .ic_encap = sms4_encap,
    .ic_decap = sms4_decap,
};
