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

#define IEEE80211_WEP_EXTIV 0x20
#define IEEE80211_WEP_KEYID_S 6
#define IEEE80211_KEYIDX_NONE 0xff

#define WLAN_EID_MMIE 76
#define BIP_MMIE_LEN 18
#define BIP_IPN_LEN 6
#define BIP_MIC_LEN 8
#define BIP_AAD_LEN 20
#define BIP_GMAC_MMIE_LEN 26
#define BIP_GMAC_MIC_LEN 16
#define BIP_GMAC_NONCE_LEN 12

/* Values of g_ic.sta_mgmt_group_cipher and of the cipher argument of the
 * BIP functions. */
#define MGMT_GROUP_CIPHER_BIP_CMAC_128 9
#define MGMT_GROUP_CIPHER_BIP_GMAC_256 14

#define BIP_MMIE_HDR_LEN 10

/* Retry, Power Management and More Data, which the BIP AAD masks. */
#define IEEE80211_FC1_BIP_MASK 0x38

wifi_wpa_igtk_t *ieee80211w_get_igtk_from_keyidx(uint8_t ifx, uint16_t keyidx);

/* The value of ni->byte651 for which the first IV byte holds the key index. */
#define NI_BYTE651_KEYIDX_IN_IV 8

#define CRYPTO_ASSERT(n, cond, line)                                                                         \
    do {                                                                                                     \
        if (!(cond)) {                                                                                       \
            WIFI_LOGE(n, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(11), "%s %d\n", "ieee80211_crypto.c", line); \
            while (1) {                                                                                      \
            }                                                                                                \
        }                                                                                                    \
    } while (0)

wpa_crypto_funcs_t wpa_crypto_funcs;

void ieee80211_crypto_attach(void)
{
}

int ieee80211_crypto_available(void)
{
    return 0;
}

int ieee80211_crypto_setkey(void)
{
    return 0;
}

struct ieee80211_key *ieee80211_crypto_encap(struct ieee80211_node *ni, struct esf_buf *eb)
{
    struct ieee80211_key *k;
    uint8_t keyid;

    CRYPTO_ASSERT(2, ni != NULL, 107);

    if (eb->txinfo->flags & PP_TXINFO_FLAG_BIT1) {
        uint8_t idx = ni->ni_gtk_idx;

        keyid = idx > 1 ? idx - 1 : idx + 1;
        k = g_ic.ic_keys[idx];
    } else {
        k = g_ic.ic_keys[ni->ni_ucastkey_idx];
        keyid = 0;
    }

    if (!k || !k->wk_cipher || !k->wk_cipher->ic_encap(k, eb, keyid << IEEE80211_WEP_KEYID_S))
        return NULL;

    return k;
}

struct ieee80211_key *ieee80211_crypto_decap(struct ieee80211_node *ni, struct esf_buf *eb, int hdrlen)
{
    struct ieee80211_frame *wh;
    struct ieee80211_key *k;
    uint8_t *ivp;
    uint8_t idx;
    uint8_t cipher;

    CRYPTO_ASSERT(3, ni != NULL, 154);

    cipher = ni->byte651;
    if (eb->payload_len + eb->prefix_len < 32)
        return NULL;

    wh = (struct ieee80211_frame *)eb->desc->buf;
    if (eb->bit13)
        wh = (struct ieee80211_frame *)((uint8_t *)wh + 8);

    if (wh->i_addr1[0] & 1) {
        ivp = (uint8_t *)wh + hdrlen;
        if (ivp[3] & IEEE80211_WEP_EXTIV) {
            if (cipher != NI_BYTE651_KEYIDX_IN_IV) {
                idx = ni->ni_gtk_idx_by_keyid[ivp[3] >> IEEE80211_WEP_KEYID_S];
                if (idx == IEEE80211_KEYIDX_NONE)
                    return NULL;
            } else {
                idx = ivp[0];
            }
        } else if (cipher == NI_BYTE651_KEYIDX_IN_IV) {
            idx = ivp[0];
        } else {
            idx = ni->ni_gtk_idx;
        }

        k = g_ic.ic_keys[idx];
    } else {
        k = g_ic.ic_keys[ni->ni_ucastkey_idx];
    }

    if (k && k->wk_cipher->ic_decap(k, eb, hdrlen))
        return k;

    return NULL;
}

static int ieee80211_bip_select_key(uint8_t ifx, uint8_t *mmie, wifi_wpa_igtk_t **igtk)
{
    uint16_t keyid = ieee80211w_get_active_igtk_key_id(ifx);

    mmie[2] = keyid;
    mmie[3] = keyid >> 8;
    if (keyid != 4 && keyid != 5)
        return ESP_FAIL;
    *igtk = ieee80211w_get_igtk_from_keyidx(ifx, keyid);
    if (!*igtk)
        return ESP_FAIL;

    return ESP_OK;
}

static void bip_ipn_inc(uint8_t *ipn)
{
    uint64_t pn = 0;
    int i;

    for (i = 0; i < BIP_IPN_LEN; i++)
        pn = pn << 8 | ipn[i];

    pn++;
    for (i = BIP_IPN_LEN - 1; i >= 0; i--) {
        ipn[i] = pn;
        pn >>= 8;
    }
}

int ieee80211_crypto_bip_encrypt(uint8_t ifx, struct esf_buf *eb, uint16_t cipher)
{
    uint32_t ret;
    int mic_len = cipher == MGMT_GROUP_CIPHER_BIP_CMAC_128 ? BIP_MIC_LEN : BIP_GMAC_MIC_LEN;
    uint8_t *wh = (uint8_t *)eb->desc->buf;
    uint8_t nonce[BIP_GMAC_NONCE_LEN];
    uint8_t mic[BIP_GMAC_MIC_LEN];
    wifi_wpa_igtk_t *igtk;
    uint8_t *frm, *mmie;
    uint8_t *aad = NULL, *pos;
    size_t len;

    if (eb->bit13)
        wh += 8;

    frm = wh + sizeof(struct ieee80211_frame);
    mmie = frm + eb->payload_len;
    eb->payload_len += BIP_MMIE_HDR_LEN + mic_len;
    mmie[0] = WLAN_EID_MMIE;
    mmie[1] = mic_len + 8;

    ret = ieee80211_bip_select_key(ifx, mmie, &igtk);
    if (ret)
        goto out;

    bip_ipn_inc(igtk->pn);
    memcpy(&mmie[4], igtk->pn, BIP_IPN_LEN);

    ret = ESP_ERR_NO_MEM;
    aad = g_osi_funcs_p->_wifi_zalloc(eb->payload_len + BIP_AAD_LEN);
    if (!aad)
        goto out;

    aad[0] = wh[0];
    aad[1] = wh[1] & ~IEEE80211_FC1_BIP_MASK;
    memcpy(&aad[2], &wh[4], 3 * IEEE80211_ADDR_LEN);
    pos = &aad[BIP_AAD_LEN];
    memcpy(pos, frm, eb->payload_len - mic_len);
    pos += eb->payload_len;
    len = pos - aad;

    if (cipher == MGMT_GROUP_CIPHER_BIP_CMAC_128) {
        ret = wpa_crypto_funcs.omac1_aes_128(igtk->igtk, aad, len, mic);
    } else {
        memcpy(nonce, &wh[10], IEEE80211_ADDR_LEN);
        nonce[6] = igtk->pn[5];
        nonce[7] = igtk->pn[4];
        nonce[8] = igtk->pn[3];
        nonce[9] = igtk->pn[2];
        nonce[10] = igtk->pn[1];
        nonce[11] = igtk->pn[0];
        ret = wpa_crypto_funcs.aes_gmac(igtk->igtk, cipher == MGMT_GROUP_CIPHER_BIP_GMAC_256 ? 32 : 16, nonce,
                                        sizeof(nonce), aad, len, mic);
    }

    if (ret)
        WIFI_LOGE(4, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5), "MIC computation for BIP Failed(res=%d)", ret);
    else
        memcpy(&mmie[BIP_MMIE_HDR_LEN], mic, mic_len);

out:
    if (aad)
        g_osi_funcs_p->_free(aad);

    return ret;
}

int ieee80211_crypto_bip_encrypt_with_key(struct esf_buf *eb, wifi_wpa_igtk_t *igtk, uint16_t keyid, int cipher)
{
    if (!igtk)
        return ESP_ERR_INVALID_ARG;

    int mic_len = cipher == MGMT_GROUP_CIPHER_BIP_CMAC_128 ? BIP_MIC_LEN : BIP_GMAC_MIC_LEN;
    uint8_t *wh = (uint8_t *)eb->desc->buf;
    uint8_t nonce[BIP_GMAC_NONCE_LEN];
    uint8_t mic[BIP_GMAC_MIC_LEN];
    uint8_t *frm;
    uint8_t *mmie;
    uint8_t *aad;
    uint8_t *pos;
    size_t len;
    uint32_t ret;

    if (eb->bit13)
        wh += 8;

    frm = wh + sizeof(struct ieee80211_frame);
    mmie = frm + eb->payload_len;
    eb->payload_len += BIP_MMIE_HDR_LEN + mic_len;
    mmie[0] = WLAN_EID_MMIE;
    mmie[1] = mic_len + 8;
    mmie[2] = keyid;
    mmie[3] = keyid >> 8;

    uint8_t *pn = igtk->pn;
    for (int i = 0; i < BIP_IPN_LEN; i++) {
        if (++pn[i])
            break;
    }

    memcpy(&mmie[4], igtk->pn, BIP_IPN_LEN);
    ret = ESP_ERR_NO_MEM;
    aad = g_osi_funcs_p->_wifi_zalloc(eb->payload_len + BIP_AAD_LEN);
    if (!aad)
        goto out;

    aad[0] = wh[0];
    aad[1] = wh[1] & ~IEEE80211_FC1_BIP_MASK;
    memcpy(&aad[2], &wh[4], 3 * IEEE80211_ADDR_LEN);
    pos = &aad[BIP_AAD_LEN];
    memcpy(pos, frm, eb->payload_len - mic_len);
    if ((wh[0] & IEEE80211_FC0_SUBTYPE_MASK) == IEEE80211_FC0_SUBTYPE_BEACON)
        memset(pos, 0, 8);

    pos += eb->payload_len;
    len = pos - aad;
    if (cipher == MGMT_GROUP_CIPHER_BIP_CMAC_128) {
        ret = wpa_crypto_funcs.omac1_aes_128(igtk->igtk, aad, len, mic);
    } else {
        memcpy(nonce, &wh[10], IEEE80211_ADDR_LEN);
        nonce[6] = igtk->pn[5];
        nonce[7] = igtk->pn[4];
        nonce[8] = igtk->pn[3];
        nonce[9] = igtk->pn[2];
        nonce[10] = igtk->pn[1];
        nonce[11] = igtk->pn[0];
        ret = wpa_crypto_funcs.aes_gmac(igtk->igtk, cipher == MGMT_GROUP_CIPHER_BIP_GMAC_256 ? 32 : 16,
                                        nonce, sizeof(nonce), aad, len, mic);
    }

    if (ret)
        WIFI_LOGE(5, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6),
                  "BIP MIC computation failed (key_id=%d res=%d)", keyid, ret);
    else
        memcpy(&mmie[BIP_MMIE_HDR_LEN], mic, mic_len);

    g_osi_funcs_p->_free(aad);

out:
    return ret;
}

int ieee80211_crypto_bip_verify_with_key(struct esf_buf *eb, wifi_wpa_igtk_t *igtk, int cipher)
{
    if (!igtk)
        return ESP_ERR_INVALID_ARG;

    int mic_len = cipher == MGMT_GROUP_CIPHER_BIP_CMAC_128 ? BIP_MIC_LEN : BIP_GMAC_MIC_LEN;
    uint8_t *wh = (uint8_t *)eb->desc->buf;
    uint8_t nonce[BIP_GMAC_NONCE_LEN];
    uint8_t mic[BIP_GMAC_MIC_LEN];
    uint8_t *frm;
    uint8_t *mmie;
    uint8_t *aad;
    size_t len;
    int comparison;
    uint32_t ret;

    if (eb->bit13)
        wh += 8;

    frm = wh + sizeof(struct ieee80211_frame);
    int min_len = mic_len + BIP_MMIE_HDR_LEN + 2;
    if (eb->payload_len < min_len)
        return ESP_ERR_INVALID_SIZE;

    mmie = frm + (eb->payload_len - BIP_MMIE_HDR_LEN - mic_len);
    if (mmie[0] != WLAN_EID_MMIE || mmie[1] != mic_len + 8)
        return ESP_FAIL;

    const uint8_t *ipn = &mmie[4 + BIP_IPN_LEN - 1];
    const uint8_t *pn = &igtk->pn[BIP_IPN_LEN - 1];

    do {
        comparison = *ipn - *pn;
        if (ipn == &mmie[4])
            break;
        ipn--;
        pn--;
    } while (!comparison);

    if (comparison <= 0) {
        WIFI_LOGD(6, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5),
                  "NAN BIP replay detected (key_id=%d)", mmie[2] | mmie[3] << 8);
        return ESP_FAIL;
    }

    len = eb->payload_len + BIP_AAD_LEN;
    aad = g_osi_funcs_p->_wifi_zalloc(len);
    if (!aad)
        return ESP_ERR_NO_MEM;

    aad[0] = wh[0];
    aad[1] = wh[1] & ~IEEE80211_FC1_BIP_MASK;
    memcpy(aad + 2, wh + 4, 3 * IEEE80211_ADDR_LEN);
    memcpy(aad + BIP_AAD_LEN, frm, eb->payload_len - mic_len);
    if ((wh[0] & IEEE80211_FC0_SUBTYPE_MASK) == IEEE80211_FC0_SUBTYPE_BEACON)
        memset(aad + BIP_AAD_LEN, 0, 8);

    if (cipher == MGMT_GROUP_CIPHER_BIP_CMAC_128) {
        ret = wpa_crypto_funcs.omac1_aes_128(igtk->igtk, aad, len, mic);
    } else {
        memcpy(nonce, wh + 10, IEEE80211_ADDR_LEN);
        nonce[6] = igtk->pn[5];
        nonce[7] = igtk->pn[4];
        nonce[8] = igtk->pn[3];
        nonce[9] = igtk->pn[2];
        nonce[10] = igtk->pn[1];
        nonce[11] = igtk->pn[0];
        ret = wpa_crypto_funcs.aes_gmac(igtk->igtk,
                                      cipher == MGMT_GROUP_CIPHER_BIP_GMAC_256 ? 32 : 16,
                                      nonce, sizeof(nonce), aad, len, mic);
    }

    if (ret) {
        WIFI_LOGE(7, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5),
                  "NAN BIP MIC computation failed (res=%d)", ret);
    } else if (memcmp(mic, mmie + BIP_MMIE_HDR_LEN, mic_len)) {
        WIFI_LOGE(8, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5),
                  "NAN BIP MIC mismatch (key_id=%d)", mmie[2] | mmie[3] << 8);
        ret = ESP_FAIL;
    } else {
        memcpy(igtk->pn, mmie + 4, BIP_IPN_LEN);
    }

    g_osi_funcs_p->_free(aad);
    return ret;
}

int ieee80211_crypto_aes_128_cmac_decrypt(uint8_t ifx, struct esf_buf *eb)
{
    uint8_t *wh = (uint8_t *)eb->desc->buf;
    wifi_wpa_igtk_t *igtk;
    uint8_t mic[16];
    uint8_t *frm, *efrm, *mmie;
    uint16_t keyid;
    uint8_t *aad;
    size_t len;
    int ret;

    if (eb->bit13)
        wh += 8;

    if (eb->payload_len < BIP_AAD_LEN)
        return ESP_ERR_INVALID_SIZE;

    frm = wh + sizeof(struct ieee80211_frame);
    efrm = frm + eb->payload_len;
    mmie = efrm - BIP_MMIE_LEN;
    if (mmie[0] != WLAN_EID_MMIE || mmie[1] != BIP_MMIE_LEN - 2 ||
        ((keyid = mmie[2] | mmie[3] << 8) != 4 && keyid != 5)) {
        WIFI_LOGE(9, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5), "Invalid MMIE");
        return ESP_FAIL;
    }

    igtk = ieee80211w_get_igtk_from_keyidx(ifx, keyid);
    if (memcmp(&mmie[4], igtk->pn, BIP_IPN_LEN) <= 0) {
        WIFI_LOGE(10, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5), "BIP replay detected");
        return ESP_FAIL;
    }

    len = eb->payload_len + BIP_AAD_LEN;
    aad = g_osi_funcs_p->_wifi_zalloc(len);
    if (!aad)
        return ESP_ERR_NO_MEM;

    aad[0] = wh[0];
    aad[1] = wh[1] & ~IEEE80211_FC1_BIP_MASK;
    memcpy(&aad[2], &wh[4], 3 * IEEE80211_ADDR_LEN);
    memcpy(&aad[BIP_AAD_LEN], frm, eb->payload_len - BIP_MIC_LEN);

    ret = wpa_crypto_funcs.omac1_aes_128(igtk->igtk, aad, len, mic);
    if (ret) {
        WIFI_LOGE(11, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5), "MIC computation for BIP Failed(res=%d)", ret);
    } else {
        ret = memcmp(mic, efrm - BIP_MIC_LEN, BIP_MIC_LEN);
        if (ret)
            WIFI_LOGE(12, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5),
                      "MIC mismatch for the Bcast Mgmt frame(res=%d)", ret);
        else
            memcpy(igtk->pn, &mmie[4], BIP_IPN_LEN);
    }

    g_osi_funcs_p->_free(aad);

    return ret;
}

int ieee80211_crypto_gmac_decrypt(uint8_t ifx, struct esf_buf *eb)
{
    uint8_t *wh = (uint8_t *)eb->desc->buf;
    uint8_t nonce[BIP_GMAC_NONCE_LEN];
    uint8_t mic[BIP_GMAC_MIC_LEN];
    wifi_wpa_igtk_t *igtk;
    uint8_t *frm, *efrm, *mmie;
    uint16_t keyid;
    uint8_t *aad;
    size_t len;
    int ret;

    if (eb->bit13)
        wh += 8;

    if (eb->payload_len < BIP_GMAC_MMIE_LEN + 2)
        return ESP_ERR_INVALID_SIZE;

    frm = wh + sizeof(struct ieee80211_frame);
    efrm = frm + eb->payload_len;
    mmie = efrm - BIP_GMAC_MMIE_LEN;
    if (mmie[0] != WLAN_EID_MMIE || mmie[1] != BIP_GMAC_MMIE_LEN - 2 ||
        ((keyid = mmie[2] | mmie[3] << 8) != 4 && keyid != 5)) {
        WIFI_LOGE(13, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5), "Invalid MMIE");
        return ESP_FAIL;
    }

    igtk = ieee80211w_get_igtk_from_keyidx(ifx, keyid);
    if (memcmp(&mmie[4], igtk->pn, BIP_IPN_LEN) <= 0) {
        WIFI_LOGE(14, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5), "BIP replay detected");
        return ESP_FAIL;
    }

    len = eb->payload_len + BIP_AAD_LEN;
    aad = g_osi_funcs_p->_wifi_zalloc(len);
    if (!aad)
        return ESP_ERR_NO_MEM;

    aad[0] = wh[0];
    aad[1] = wh[1] & ~IEEE80211_FC1_BIP_MASK;
    memcpy(&aad[2], &wh[4], 3 * IEEE80211_ADDR_LEN);
    memcpy(&aad[BIP_AAD_LEN], frm, eb->payload_len - BIP_GMAC_MIC_LEN);

    memcpy(nonce, &wh[10], IEEE80211_ADDR_LEN);
    nonce[6] = mmie[9];
    nonce[7] = mmie[8];
    nonce[8] = mmie[7];
    nonce[9] = mmie[6];
    nonce[10] = mmie[5];
    nonce[11] = mmie[4];

    ret = wpa_crypto_funcs.aes_gmac(igtk->igtk, g_ic.sta_mgmt_group_cipher == MGMT_GROUP_CIPHER_BIP_GMAC_256 ? 32 : 16,
                                    nonce, sizeof(nonce), aad, len, mic);
    if (ret) {
        WIFI_LOGE(15, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5), "MIC computation for BIP Failed(res=%d)", ret);
    } else {
        ret = memcmp(mic, efrm - BIP_GMAC_MIC_LEN, BIP_GMAC_MIC_LEN);
        if (ret)
            WIFI_LOGE(16, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5),
                      "MIC mismatch for the Bcast Mgmt frame(res=%d)", ret);
        else
            memcpy(igtk->pn, &mmie[4], BIP_IPN_LEN);
    }

    g_osi_funcs_p->_free(aad);

    return ret;
}

uint8_t ieee80211_get_cipher_mic_len(uint8_t cipher)
{
    switch (cipher) {
    case 3:
        return 8;
    case 4:
        return 8;
    case 5:
        return 0;
    case 6:
        return 0;
    case 7:
        return 16;
    case 8:
        return 16;
    case 9:
        return 16;
    default:
        return 0;
    }
}
