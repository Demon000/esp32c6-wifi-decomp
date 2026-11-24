#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "coex_internal.h"
#include "esp_wifi_api.h"
#include "ieee80211.h"
#include "net80211_api.h"
#include "net80211_types.h"
#include "pp_types.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"
#include "wifi_osi.h"

#define LE_READ_4(p) ((uint32_t)((p)[0] | ((p)[1] << 8) | ((p)[2] << 16) | ((p)[3] << 24)))

#define ESP_OUI 0x34fe18
/* The Espressif OUI followed by the manufacturer IE type. */
#define ESP_MANUFACTURER_OUI_TYPE 0xdd34fe18

/* Action categories, IEEE 802.11-2020 table 9-51. */
#define IEEE80211_ACTION_CAT_PUBLIC 4
#define IEEE80211_ACTION_CAT_HT 7
#define IEEE80211_ACTION_CAT_UNPROT_WNM 11
#define IEEE80211_ACTION_CAT_SELF_PROT 15
#define IEEE80211_ACTION_CAT_VHT 21
#define IEEE80211_ACTION_CAT_UNPROT_S1G 22
#define IEEE80211_ACTION_CAT_VENDOR 127

/* The cipher values of libnet80211. */
#define IEEE80211_CIPHER_NONE 0
#define IEEE80211_CIPHER_TKIP 1
#define IEEE80211_CIPHER_AES_CCM 3
#define IEEE80211_CIPHER_WEP40 7
#define IEEE80211_CIPHER_WEP104 8
#define IEEE80211_CIPHER_AES_CMAC 9
#define IEEE80211_CIPHER_SMS4 10
#define IEEE80211_CIPHER_GCMP 11
#define IEEE80211_CIPHER_GCMP_256 12
#define IEEE80211_CIPHER_AES_GMAC 13
#define IEEE80211_CIPHER_AES_GMAC_256 14
#define IEEE80211_CIPHER_INVALID 32

/* The head of a vendor specific element. */
struct vendor_ie_head {
    uint8_t eid;
    uint8_t len;
    uint32_t oui : 24;
} __attribute__((packed));

int ieee80211_timer_process(uint32_t sig, uint8_t type, void *arg);

uint32_t APRecvBcnStartTick;
ETSTimer ApFreqCalTimer;
static uint32_t BcnIntvl;
void *ap_rxcb;
static uint8_t beacon_send_start_flag;
static ETSTimer beacon_timer;
static uint8_t g_beacon_dtim_send_mc;
struct esf_buf *g_beacon_eb[2];
static uint8_t g_beacon_eb_allocated;
uint8_t g_beacon_idx;
uint8_t g_deauth_mac_list[12];
uint8_t g_sa_query_mac_list[12];
static uint8_t tim_offset;
uint8_t TmpSTAAPCloseAP = 1;

void wifi_ap_reg_rxcb(void *cb)
{
    ap_rxcb = cb;
}

int ap_sa_query_timeout(void *arg)
{
    return ieee80211_timer_process(7, 24, arg);
}

int ap_try_sa_query(void *arg)
{
    return ieee80211_timer_process(7, 23, arg);
}

int hostap_handle_timer(void *arg)
{
    return ieee80211_timer_process(7, 12, arg);
}

int ieee80211_hostap_send_beacon(void *arg)
{
    return ieee80211_timer_process(7, 9, arg);
}

WIFI_IRAM_SECTION(58) int wifi_softap_cur_max_ap_bss_num(void)
{
    return g_wifi_nvs->ap_max_connection + 1;
}

uint8_t cipher_type_map_public_to_internal(wifi_cipher_type_t cipher)
{
    switch (cipher) {
    case WIFI_CIPHER_TYPE_NONE:
        return IEEE80211_CIPHER_NONE;
    case WIFI_CIPHER_TYPE_WEP40:
        return IEEE80211_CIPHER_WEP40;
    case WIFI_CIPHER_TYPE_WEP104:
        return IEEE80211_CIPHER_WEP104;
    case WIFI_CIPHER_TYPE_TKIP:
        return IEEE80211_CIPHER_TKIP;
    case WIFI_CIPHER_TYPE_CCMP:
        return IEEE80211_CIPHER_AES_CCM;
    case WIFI_CIPHER_TYPE_AES_CMAC128:
        return IEEE80211_CIPHER_AES_CMAC;
    case WIFI_CIPHER_TYPE_SMS4:
        return IEEE80211_CIPHER_SMS4;
    case WIFI_CIPHER_TYPE_GCMP:
        return IEEE80211_CIPHER_GCMP;
    case WIFI_CIPHER_TYPE_GCMP256:
        return IEEE80211_CIPHER_GCMP_256;
    case WIFI_CIPHER_TYPE_AES_GMAC128:
        return IEEE80211_CIPHER_AES_GMAC;
    case WIFI_CIPHER_TYPE_AES_GMAC256:
        return IEEE80211_CIPHER_AES_GMAC_256;
    default:
        return IEEE80211_CIPHER_INVALID;
    }
}

void free_mac_info(void *mac)
{
    if (!mac) {
        WIFI_LOGD(19, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "freed mac is NULL");
        return;
    }

    g_osi_funcs_p->_free(mac);
}

bool ieee80211_is_action_category_robust(int category)
{
    switch (category) {
    case IEEE80211_ACTION_CAT_PUBLIC:
    case IEEE80211_ACTION_CAT_HT:
    case IEEE80211_ACTION_CAT_UNPROT_WNM:
    case IEEE80211_ACTION_CAT_SELF_PROT:
    case 20:
    case IEEE80211_ACTION_CAT_VHT:
    case IEEE80211_ACTION_CAT_UNPROT_S1G:
    case IEEE80211_ACTION_CAT_VENDOR:
        return false;
    default:
        return true;
    }
}

bool is_non_esp_oui(const uint8_t *ie)
{
    if (ie[1] < 4)
        return false;

    return ((const struct vendor_ie_head *)ie)->oui != ESP_OUI;
}

bool is_esp_manufacturer_oui(const uint8_t *ie)
{
    if (ie[1] < 4)
        return false;

    return LE_READ_4(ie + 2) == ESP_MANUFACTURER_OUI_TYPE;
}
