#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "net80211_api.h"
#include "net80211_types.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"
#include "wifi_osi.h"

#define PHY_LOGW(n, format, ...) \
    WIFI_LOGW(n, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), format, ##__VA_ARGS__)

#define RATE_LOGW(n, format, ...) \
    WIFI_LOGW(n, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(14), format, ##__VA_ARGS__)

#define IEEE80211_RATES_ALL 0xfff

int chm_get_current_band(void);
int ieee80211_setup_ratetable(struct ieee80211vap *vap, uint8_t band, uint8_t phymode);
int esp_wifi_vnd_lora_disable(uint8_t ifidx);

const char *phymode2str(int mode)
{
    switch (mode) {
    case IEEE80211_PHYMODE_AUTO:
        return "Auto";
    case IEEE80211_PHYMODE_11B:
        return "11b";
    case IEEE80211_PHYMODE_11BG:
        return "11bg";
    case IEEE80211_PHYMODE_11BGN:
        return "11bgn";
    case IEEE80211_PHYMODE_LR:
        return "lr";
    case IEEE80211_PHYMODE_11AX:
        return "11ax";
    default:
        PHY_LOGW(2, "unknown phymode:%d", mode);
        return "unknown";
    }
}

int ieee80211_phy_deinit(void)
{
    esp_wifi_vnd_lora_disable(NET80211_IF_STA);
    esp_wifi_vnd_lora_disable(NET80211_IF_AP);

    return 0;
}

int ieee80211_phy_type_get(struct ieee80211_node *ni)
{
    switch (ni->ni_phymode) {
    case IEEE80211_PHYMODE_LR:
        return 6;
    case IEEE80211_PHYMODE_11B:
        return 0;
    case IEEE80211_PHYMODE_11BGN:
    case IEEE80211_PHYMODE_11AX:
        if ((ni->ni_second_chan == WIFI_SECOND_CHAN_ABOVE && ni->ni_chan >= 1 && ni->ni_chan <= 9) ||
            (ni->ni_second_chan == WIFI_SECOND_CHAN_BELOW && ni->ni_chan >= 5 && ni->ni_chan <= 13))
            return ((ni->ni_flags >> 15) & 1) + 4;
        return ((ni->ni_flags >> 15) & 1) + 2;
    default:
        return 1;
    }
}

void ieee80211_phy_mode_show(struct ieee80211_node *ni, char *buf)
{
    switch (ni->ni_phymode) {
    case IEEE80211_PHYMODE_11B:
        if (ni->ni_lr)
            strcpy(buf, "lrb");
        else
            strcpy(buf, "b");
        break;
    case IEEE80211_PHYMODE_11BG:
        if (ni->ni_lr)
            strcpy(buf, "lrbg");
        else
            strcpy(buf, "bg");
        break;
    case IEEE80211_PHYMODE_11BGN:
        if (ni->ni_lr)
            strcpy(buf, "lrbgn");
        else
            strcpy(buf, "bgn");
        break;
    case IEEE80211_PHYMODE_11AX:
        if (ni->ni_lr)
            strcpy(buf, "lrax");
        else
            strcpy(buf, "ax");
        break;
    case IEEE80211_PHYMODE_LR:
        strcpy(buf, "lr");
        break;
    }
}

bool ieee80211_set_user_sup_rate(struct ieee80211vap *vap, uint32_t rates)
{
    if (!(rates & IEEE80211_RATES_ALL)) {
        RATE_LOGW(4, "wrong rate bitmap=0%x, bitmap:0x%x\n", rates, IEEE80211_RATES_ALL);
        return false;
    }

    vap->iv_user_rates = rates;
    ieee80211_setup_ratetable(vap, chm_get_current_band(), vap->iv_phymode);

    return true;
}
