#include <stdint.h>

#include "net80211_api.h"
#include "net80211_types.h"
#include "wifi_log.h"

#define TEST_LOGW(n, format, ...) \
    WIFI_LOGW(n, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6), format, ##__VA_ARGS__)

int ieee80211_ampdu_request(struct ieee80211_node *ni, uint8_t tid);
struct ieee80211_node *cnx_node_search(const uint8_t *mac);

int esp_test_sta_create_addba(int tid)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_STA];
    struct ieee80211_tx_ampdu *tap;
    struct ieee80211_node *ni;
    int ret;

    if (!vap)
        return -1;

    ni = vap->iv_bss;
    if (!ni)
        return -1;

    tap = ni->ni_tx_ampdu[tid];
    if (tap && (tap->txa_flags & IEEE80211_AGGR_RUNNING))
        return 0;

    ret = ieee80211_ampdu_request(ni, tid);
    if (ret)
        TEST_LOGW(2, "(addba)tid:%d, ret:%d", tid, ret);

    return 0;
}

int esp_test_ap_create_addba(const uint8_t *mac, int tid)
{
    struct ieee80211_tx_ampdu *tap;
    struct ieee80211_node *ni;
    int ret;

    if (!g_ic.ic_vap[NET80211_IF_AP])
        return -1;

    ni = cnx_node_search(mac);
    if (!ni) {
        TEST_LOGW(3, "(addba)not found child %02x:%02x:%02x:%02x:%02x:%02x, tid:%d", mac[0], mac[1], mac[2], mac[3],
                  mac[4], mac[5], tid);
        return -1;
    }

    tap = ni->ni_tx_ampdu[tid];
    if (tap && (tap->txa_flags & IEEE80211_AGGR_RUNNING))
        return 0;

    ret = ieee80211_ampdu_request(ni, tid);
    if (ret)
        TEST_LOGW(4, "(addba)child %02x:%02x:%02x:%02x:%02x:%02x, tid:%d, ret:%d", mac[0], mac[1], mac[2], mac[3],
                  mac[4], mac[5], tid, ret);

    return 0;
}
