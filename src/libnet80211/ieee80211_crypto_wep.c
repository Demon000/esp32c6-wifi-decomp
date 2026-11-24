#include <stdint.h>

#include "net80211_api.h"
#include "net80211_types.h"
#include "pp_types.h"

#define WIFI_CIPHER_WEP 1

int wep_encap(struct ieee80211_key *k, struct esf_buf *eb, uint8_t keyid)
{
    uint8_t *ivp;

    if (!eb)
        return 0;

    ivp = (uint8_t *)eb->desc->buf - wep.ic_header;
    eb->desc->buf = (union esf_buf_head *)ivp;
    eb->payload_len += wep.ic_header;

    k->wk_keytsc += 3;
    ivp[2] = k->wk_keytsc >> 16;
    ivp[1] = k->wk_keytsc >> 8;
    ivp[0] = k->wk_keytsc;
    ivp[3] = keyid;

    return 1;
}

int wep_decap(struct ieee80211_key *k, struct esf_buf *eb, int hdrlen)
{
    eb->desc->buf = (union esf_buf_head *)((uint8_t *)eb->desc->buf + hdrlen + k->wk_cipher->ic_header);
    eb->payload_len -= k->wk_cipher->ic_header + k->wk_cipher->ic_trailer;

    return 1;
}

struct ieee80211_cipher wep = {
    .ic_cipher = WIFI_CIPHER_WEP,
    .ic_header = 4,
    .ic_trailer = 4,
    .ic_miclen = 0,
    .ic_encap = wep_encap,
    .ic_decap = wep_decap,
};
