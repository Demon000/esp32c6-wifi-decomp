#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "esp_wifi_crypto_types.h"

#include "ieee80211.h"
#include "net80211_api.h"
#include "net80211_types.h"
#include "pp_types.h"
#include "wifi_log.h"
#include "wifi_osi.h"

#define WIFI_CIPHER_CCMP 3

#define IEEE80211_WEP_EXTIV 0x20
#define IEEE80211_WEP_KEYID_RESERVED 0x1f

#define CCMP_LOGE(n, format, ...) \
    WIFI_LOGE(n, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5), format, ##__VA_ARGS__)

int ieee80211_gettid(const void *wh);
struct ieee80211_key *get_iav_key(const uint8_t *addr);

extern wpa_crypto_funcs_t wpa_crypto_funcs;

int ccmp_encap(struct ieee80211_key *k, struct esf_buf *eb, uint8_t keyid)
{
    uint8_t *ivp;

    ivp = (uint8_t *)eb->desc->buf - ccmp.ic_header;
    eb->desc->buf = (union esf_buf_head *)ivp;
    eb->payload_len += ccmp.ic_header;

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

int ccmp_decap(struct ieee80211_key *k, struct esf_buf *eb, int hdrlen)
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

int ieee80211_decrypt_espnow_pkt(struct esf_buf *eb)
{
    uint8_t *wh = (uint8_t *)eb->desc->buf;
    struct ieee80211_key *k;

    if (eb->bit13)
        wh += 8;

    k = get_iav_key(wh + 10);
    if (!k)
        return ESP_FAIL;

    eb->desc->buf = (union esf_buf_head *)(wh + sizeof(struct ieee80211_frame) + k->wk_cipher->ic_header);
    eb->payload_len -= k->wk_cipher->ic_header + k->wk_cipher->ic_trailer;

    return ESP_OK;
}

int ieee80211_ccmp_decrypt(struct esf_buf *eb, struct ieee80211_key *k)
{
    uint8_t *wh = (uint8_t *)eb->desc->buf;
    struct ieee80211_frame *f;
    uint8_t *ivp;
    uint64_t pn;
    int tid;

    if (eb->bit13)
        wh += 8;

    if (!k)
        return ESP_FAIL;

    if (eb->payload_len + eb->prefix_len < 32)
        return ESP_ERR_INVALID_SIZE;

    f = (struct ieee80211_frame *)wh;
    ivp = wh + sizeof(struct ieee80211_frame);
    if (!(ivp[3] & IEEE80211_WEP_EXTIV)) {
        CCMP_LOGE(2, "Expected CCMP frame from " MACSTR " did not have ExtIV bit set to 1", MAC2STR(f->i_addr2));
        return ESP_FAIL;
    }

    if ((ivp[3] & IEEE80211_WEP_KEYID_RESERVED) | ivp[2]) {
        CCMP_LOGE(3, "CCMP mgmt frame from " MACSTR " used non-zero reserved bit", MAC2STR(f->i_addr2));
        return ESP_FAIL;
    }

    tid = ieee80211_gettid(wh);
    pn = (uint64_t)(ivp[0] | ivp[1] << 8 | ivp[4] << 16 | (uint32_t)ivp[5] << 24) |
         (uint64_t)(ivp[6] | ivp[7] << 8) << 32;
    if (k->wk_keyrsc[tid] != UINT64_MAX && (pn == k->wk_keyrsc[tid] || ((pn - k->wk_keyrsc[tid]) & (1ull << 47)))) {
        CCMP_LOGE(4, "CCMP replay detected: A1=" MACSTR " A2=" MACSTR " PN=%llu, RSC=%llu seq=%u", MAC2STR(f->i_addr1),
                  MAC2STR(f->i_addr2), pn, k->wk_keyrsc[tid], f->i_seq);
        return ESP_FAIL;
    }

    eb->desc->buf = (union esf_buf_head *)(wh + sizeof(struct ieee80211_frame) + k->wk_cipher->ic_header);
    eb->payload_len -= k->wk_cipher->ic_header + k->wk_cipher->ic_trailer;
    k->wk_keyrsc[tid] = pn;

    return ESP_OK;
}

int ieee80211_ccmp_encrypt(struct esf_buf *eb, struct ieee80211_key *k)
{
    uint64_t tsc = ++k->wk_keytsc;
    uint8_t *wh;
    uint8_t pn[6] = { 0 };
    size_t enc_len;
    uint8_t *enc;

    if (eb->bit13)
        wh = (uint8_t *)eb->desc->buf + 8;
    else
        wh = (uint8_t *)eb->desc->buf;

    if (tsc) {
        pn[5] = tsc;
        pn[4] = tsc >> 8;
        pn[3] = tsc >> 16;
        pn[2] = tsc >> 24;
        pn[1] = tsc >> 32;
        pn[0] = tsc >> 40;
    } else {
        pn[5] = 1;
    }

    enc = wpa_crypto_funcs.ccmp_encrypt(k->wk_key, wh, eb->payload_len + eb->prefix_len, sizeof(struct ieee80211_frame),
                                        pn, 0, &enc_len);
    if (!enc) {
        WIFI_LOGE(5, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6), "Failed to encrypt CCMP frame");
        return 0;
    }

    memcpy(wh, enc, enc_len);
    g_osi_funcs_p->_free(enc);
    eb->payload_len += 16;
    eb->txinfo->flags &= ~1u;
    eb->txinfo->keyslot = 0xc0;
    eb->txinfo->key_type = 0;

    return 0;
}


struct ieee80211_cipher ccmp = {
    .ic_cipher = WIFI_CIPHER_CCMP,
    .ic_header = 8,
    .ic_trailer = 8,
    .ic_miclen = 0,
    .ic_encap = ccmp_encap,
    .ic_decap = ccmp_decap,
};
