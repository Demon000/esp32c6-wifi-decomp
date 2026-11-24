#include <stddef.h>
#include <stdint.h>

#include "net80211_api.h"
#include "pp_types.h"
#include "wdev_types.h"
#include "wifi_log.h"

#define IEEE80211_BEACON_MIN_LEN 752

extern uint8_t g_beacon_idx;
extern struct esf_buf *g_beacon_eb[];

struct esf_buf *ieee80211_getmgtframe(uint8_t **frm, int headroom, int pktlen)
{
    uint32_t len = roundup2(headroom + pktlen, 4);
    uint32_t type;

    if (len > 256)
        type = 4;
    else if (len > 64)
        type = 2;
    else
        type = 3;

    struct esf_buf *eb = ic_ebuf_alloc(NULL, type, len);

    if (eb) {
        *frm = (uint8_t *)eb->desc->buf + headroom;
        eb->payload_len = pktlen;
    }

    return eb;
}

struct esf_buf *ieee80211_getbcnframe(uint8_t **frm, int headroom, uint16_t pktlen)
{
    struct esf_buf *eb = g_beacon_eb[g_beacon_idx];

    if (!eb) {
        int len = g_wifi_menuconfig.beacon_max_len;

        if (len < IEEE80211_BEACON_MIN_LEN)
            len = IEEE80211_BEACON_MIN_LEN;
        WIFI_LOGI(2, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0), "Init max length of beacon: %d/%d",
                  g_wifi_menuconfig.beacon_max_len, len);

        eb = ic_ebuf_alloc(NULL, 4, len);
    }

    if (eb) {
        *frm = (uint8_t *)eb->desc->buf + headroom;
        eb->payload_len = pktlen;
    } else {
        WIFI_LOGW(3, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6), "alloc eb len=%d type=%d fail\n",
                  IEEE80211_BEACON_MIN_LEN, 4);
    }

    return eb;
}
