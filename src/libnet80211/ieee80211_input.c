#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "esp_wifi_api.h"
#include "ieee80211.h"
#include "net80211_api.h"
#include "net80211_types.h"
#include "pp_types.h"
#include "wifi_log.h"
#include "wifi_osi.h"

#define LE_READ_4(p) ((uint32_t)((p)[0] | ((p)[1] << 8) | ((p)[2] << 16) | ((p)[3] << 24)))

#define WPA_OUI 0xf25000
#define WPA_SEL(x) (((x) << 24) | WPA_OUI)
#define WPA_CSE_NULL 0x00
#define WPA_CSE_WEP40 0x01
#define WPA_CSE_TKIP 0x02
#define WPA_CSE_CCMP 0x04
#define WPA_CSE_WEP104 0x05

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
#define IEEE80211_CIPHER_INVALID 32

#define IEEE80211_RATE_BASIC 0x80

#define IEEE80211_CHALLENGE_LEN 128

bool is_rsne_override_oui(const uint8_t *ie)
{
    if (ie[1] < 4)
        return false;

    return LE_READ_4(ie + 2) == RSNE_OVERRIDE_OUI_TYPE;
}

int wpa_cipher(const uint8_t *sel, uint8_t *keylen)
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

bool ieee80211_is_11b_rate(uint8_t rate)
{
    return (rate & IEEE80211_RATE_BASIC) != 0;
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

bool ieee80211_is_ht_cipher(void)
{
    uint8_t cipher = g_ic.sta_pairwise_cipher;

    if (cipher == IEEE80211_CIPHER_TKIP)
        return false;

    return !(cipher == 7 || cipher == 8);
}

bool ieee80211_is_he_cipher(void)
{
    return ieee80211_is_ht_cipher();
}

int ieee80211_setup_rateset(void)
{
    return 0;
}

void ieee80211_deliver_data(void)
{
}
