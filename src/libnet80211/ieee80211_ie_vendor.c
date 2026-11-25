#include <stdint.h>
#include <string.h>

#include "net80211_api.h"

#define IEEE80211_ELEMID_VENDOR 221

#define ESP_IE_HDR_LEN 7
#define ESP_IE_OUI_LEN 3

/* Types in byte 5 of an Espressif vendor element. */
#define ESP_IE_TYPE_MESH_GROUP 2
#define ESP_IE_TYPE_FREQ_ANNON 3
#define ESP_IE_TYPE_SIMPLE_PAIR 5
#define ESP_IE_TYPE_SSID 6
#define ESP_IE_TYPE_MANUFACTURER 221

extern uint8_t g_espnow_user_oui[ESP_IE_OUI_LEN];
extern int g_mesh_init_ps_type;

uint8_t *ieee80211_add_ie_vendor_esp_head(uint8_t *frm, uint8_t type, uint8_t version, uint8_t len)
{
    frm[0] = IEEE80211_ELEMID_VENDOR;
    frm[1] = len;
    memcpy(&frm[2], g_espnow_user_oui, ESP_IE_OUI_LEN);
    frm[5] = type;
    frm[6] = version;

    return frm + ESP_IE_HDR_LEN;
}

uint8_t *ieee80211_add_ie_vendor_esp_now_head(uint8_t *frm, uint8_t type, uint8_t version, uint8_t flags, uint8_t len)
{
    frm[0] = IEEE80211_ELEMID_VENDOR;
    frm[1] = len;
    memcpy(&frm[2], g_espnow_user_oui, ESP_IE_OUI_LEN);
    frm[5] = type;
    frm[6] = flags << 4 | (version & 0xf);

    return frm + ESP_IE_HDR_LEN;
}

uint8_t *ieee80211_add_ie_vendor_esp_mesh_group(uint8_t *frm, uint8_t arg, const uint8_t *id)
{
    frm[0] = IEEE80211_ELEMID_VENDOR;
    frm[1] = 12;
    memcpy(&frm[2], g_espnow_user_oui, ESP_IE_OUI_LEN);
    frm[5] = ESP_IE_TYPE_MESH_GROUP;
    frm[6] = 1;
    frm[7] = arg;
    memcpy(&frm[8], id, 6);

    return frm + 14;
}

uint8_t *ieee80211_add_ie_vendor_esp_simple_pair(uint8_t *frm, uint8_t arg1, uint8_t arg2, uint8_t arg3, uint8_t arg4,
                                                 const uint8_t *data, uint8_t len)
{
    frm[0] = IEEE80211_ELEMID_VENDOR;
    frm[1] = len + 9;
    memcpy(&frm[2], g_espnow_user_oui, ESP_IE_OUI_LEN);
    frm[5] = ESP_IE_TYPE_SIMPLE_PAIR;
    frm[6] = 1;
    frm[7] = arg1;
    frm[8] = arg2;
    frm[9] = arg3;
    frm[10] = arg4;
    memcpy(&frm[11], data, len);

    return frm + 11 + len;
}

uint8_t *ieee80211_add_ie_vendor_esp_freq_annon(uint8_t *frm, uint8_t arg1, uint8_t arg2, uint16_t arg3)
{
    frm[0] = IEEE80211_ELEMID_VENDOR;
    frm[1] = 9;
    memcpy(&frm[2], g_espnow_user_oui, ESP_IE_OUI_LEN);
    frm[5] = ESP_IE_TYPE_FREQ_ANNON;
    frm[6] = 1;
    frm[7] = arg1;
    frm[8] = arg2;
    frm[9] = arg3;
    frm[10] = arg3 >> 8;

    return frm + 11;
}

enum {
    ESPNOW_IE_MAX_LEN = 250,
    ESPNOW_IE_VERSION = 2,
    ESP_IE_TYPE_ESP_NOW = 4,
};

struct ieee80211_espnow_element {
    uint8_t id;
    uint8_t length;
    uint8_t oui[3];
    uint8_t type;
    uint8_t version : 4;
    uint8_t more_data : 1;
    uint8_t reserved : 3;
} __attribute__((packed));

uint8_t *ieee80211_add_ie_vendor_esp_now(uint8_t *frm, const uint8_t *data, uint16_t len)
{
    do {
        uint16_t count = len;

        if (len > ESPNOW_IE_MAX_LEN)
            count = ESPNOW_IE_MAX_LEN;
        frm[1] = count + 5;
        frm[0] = IEEE80211_ELEMID_VENDOR;
        memcpy(frm + 2, g_espnow_user_oui, ESP_IE_OUI_LEN);
        struct ieee80211_espnow_element *element = (void *)frm;

        element->version = ESPNOW_IE_VERSION;
        element->more_data = (int)len - (int)count > 0;
        element->reserved = 0;
        frm[5] = ESP_IE_TYPE_ESP_NOW;
        memcpy(frm + ESP_IE_HDR_LEN, data, count);
        len -= count;
        frm += count + ESP_IE_HDR_LEN;
        data += count;
    } while (len);
    return frm;
}

uint8_t *ieee80211_add_ie_vendor_esp_ssid(uint8_t *frm, const uint8_t *ssid, uint8_t len)
{
    uint8_t version = g_mesh_init_ps_type ? 2 : 1;

    frm[0] = IEEE80211_ELEMID_VENDOR;
    frm[1] = len + 7;
    memcpy(&frm[2], g_espnow_user_oui, ESP_IE_OUI_LEN);
    frm[5] = ESP_IE_TYPE_SSID;
    frm[6] = version;
    frm[7] = 0;
    frm[8] = len;
    memcpy(&frm[9], ssid, len);

    return frm + 9 + len;
}

uint8_t *ieee80211_add_ie_vendor_esp_manufacturer(uint8_t *frm, const uint8_t *oui, const uint8_t *data, uint8_t len)
{
    frm[1] = len + 8;
    frm[0] = IEEE80211_ELEMID_VENDOR;
    memcpy(&frm[2], g_espnow_user_oui, ESP_IE_OUI_LEN);
    frm[5] = ESP_IE_TYPE_MANUFACTURER;
    frm[6] = 1;
    memcpy(&frm[7], oui, 3);
    if (len && data)
        memcpy(&frm[10], data, len);

    return frm + 10 + len;
}
