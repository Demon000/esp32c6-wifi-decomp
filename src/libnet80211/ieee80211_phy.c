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

#define RATE_LOGE(n, format, ...) \
    WIFI_LOGE(n, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(14), format, ##__VA_ARGS__)

#define IEEE80211_RATES_ALL 0xfff

#define IEEE80211_T_CCK 0
#define IEEE80211_T_OFDM 1

/* A rate table, as in BSD net80211 with a shorter rate code map and a rate
 * code of Espressif's in each entry. */
struct ieee80211_rate_table {
    int rateCount;
    uint8_t rateCodeToIndex[16];
    struct {
        uint8_t phy;
        uint32_t rateKbps;
        uint8_t shortPreamble;
        uint8_t rateCode;
        uint8_t dot11Rate;
        uint8_t ctlRateIndex;
        uint16_t lpAckDuration;
        uint16_t spAckDuration;
    } info[12];
};

static const struct ieee80211_rate_table ieee80211_11b_table = {
    .rateCount = 4,
    .info = {
        { IEEE80211_T_CCK, 5500, 4, 2, 0x8b, 1, 223, 127 },
        { IEEE80211_T_CCK, 11000, 4, 3, 0x96, 1, 213, 117 },
        { IEEE80211_T_CCK, 1000, 0, 0, 0x82, 0, 314, 314 },
        { IEEE80211_T_CCK, 2000, 4, 1, 0x84, 1, 258, 162 },
    },
};

static const struct ieee80211_rate_table ieee80211_11g_table = {
    .rateCount = 12,
    .info = {
        { IEEE80211_T_CCK, 5500, 4, 2, 0x8b, 2, 223, 127 },
        { IEEE80211_T_CCK, 11000, 4, 3, 0x96, 3, 213, 117 },
        { IEEE80211_T_CCK, 1000, 0, 0, 0x82, 0, 314, 314 },
        { IEEE80211_T_CCK, 2000, 4, 1, 0x84, 1, 258, 162 },
        { IEEE80211_T_OFDM, 6000, 0, 11, 0x0c, 4, 60, 60 },
        { IEEE80211_T_OFDM, 12000, 0, 10, 0x18, 6, 48, 48 },
        { IEEE80211_T_OFDM, 24000, 0, 9, 0x30, 8, 44, 44 },
        { IEEE80211_T_OFDM, 48000, 0, 8, 0x60, 8, 44, 44 },
        { IEEE80211_T_OFDM, 54000, 0, 12, 0x6c, 8, 44, 44 },
        { IEEE80211_T_OFDM, 9000, 0, 15, 0x12, 4, 60, 60 },
        { IEEE80211_T_OFDM, 18000, 0, 14, 0x24, 6, 48, 48 },
        { IEEE80211_T_OFDM, 36000, 0, 13, 0x48, 8, 44, 44 },
    },
};

static struct ieee80211_rate_table ieee80211_11a_table = {
    .rateCount = 12,
    .info = {
        [4] = { IEEE80211_T_OFDM, 6000, 0, 11, 0x0c, 4, 60, 60 },
        { IEEE80211_T_OFDM, 12000, 0, 10, 0x18, 6, 48, 48 },
        { IEEE80211_T_OFDM, 24000, 0, 9, 0x30, 8, 44, 44 },
        { IEEE80211_T_OFDM, 48000, 0, 8, 0x60, 8, 44, 44 },
        { IEEE80211_T_OFDM, 54000, 0, 12, 0x6c, 8, 44, 44 },
        { IEEE80211_T_OFDM, 9000, 0, 15, 0x12, 4, 60, 60 },
        { IEEE80211_T_OFDM, 18000, 0, 14, 0x24, 6, 48, 48 },
        { IEEE80211_T_OFDM, 36000, 0, 13, 0x48, 8, 44, 44 },
    },
};

int chm_get_current_band(void);
int esp_wifi_vnd_lora_disable(uint8_t ifidx);
int esp_wifi_vnd_lora_enable(uint8_t ifidx);
void wDev_enable_low_rate(void);
void wDev_disable_low_rate(void);

const char *phymode2str(int mode, int band)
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
        if ((ni->ni_channel.second == WIFI_SECOND_CHAN_ABOVE && ni->ni_channel.chan >= 1 && ni->ni_channel.chan <= 9) ||
            (ni->ni_channel.second == WIFI_SECOND_CHAN_BELOW && ni->ni_channel.chan >= 5 && ni->ni_channel.chan <= 13))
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

int ieee80211_setup_ratetable(struct ieee80211vap *vap, uint8_t band, uint32_t phymode)
{
    struct ieee80211_rate_table *rt = g_osi_funcs_p->_wifi_zalloc(sizeof(*rt));
    static const uint8_t lr_rates[] = { 0x20, 0x21 };
    uint32_t rates;

    if (!rt) {
        RATE_LOGE(5, "setup rate: out of memory!");
        return ESP_ERR_NO_MEM;
    }

    NET80211_ASSERT(6, vap, "ieee80211_phy.c", 415);

    vap->iv_lr_nrates = sizeof(lr_rates);
    memcpy(vap->iv_lr_rates, lr_rates, sizeof(lr_rates));
    if (phymode == IEEE80211_PHYMODE_LR)
        vap->byte405 = 1;

    if (phymode == IEEE80211_PHYMODE_11B) {
        memcpy(rt, &ieee80211_11b_table, sizeof(*rt));
        rates = 0xf;
    } else if (band == WIFI_BAND_5G) {
        memcpy(rt, &ieee80211_11a_table, sizeof(*rt));
        rates = 0xff0;
    } else {
        memcpy(rt, &ieee80211_11g_table, sizeof(*rt));
        rates = 0xfff;
    }

    if (vap->iv_user_rates)
        rates &= vap->iv_user_rates;

    vap->iv_nrates = 0;
    while (rates) {
        int i = __builtin_ctz(rates);

        vap->iv_rates[vap->iv_nrates++] = rt->info[i].dot11Rate;
        rates &= ~(1 << i);
    }

    if (vap == g_ic.ic_vap[NET80211_IF_AP])
        g_ic.byte540 = 1;

    g_osi_funcs_p->_free(rt);

    return 0;
}

int ieee80211_phy_init(struct ieee80211vap *vap, uint8_t band, uint32_t phymode)
{
    struct ieee80211vap *sta = g_ic.ic_vap[NET80211_IF_STA];
    int ret;

    NET80211_ASSERT(3, vap, "ieee80211_phy.c", 202);

    ret = ieee80211_setup_ratetable(vap, band, phymode);
    if (ret)
        return ret;

    if (phymode == IEEE80211_PHYMODE_LR)
        ic_trc_update_ifx_phy_mode(vap != sta, 6);
    else
        ic_trc_update_ifx_phy_mode(vap != sta, 0);

    if (phymode >= IEEE80211_PHYMODE_11BG && phymode != IEEE80211_PHYMODE_LR)
        vap->iv_flags |= BIT(13);
    else
        vap->iv_flags &= ~BIT(13);

    if (band == WIFI_BAND_2G) {
        if (g_wifi_nvs->sta_lowrate || g_wifi_nvs->ap_lowrate)
            wDev_enable_low_rate();
        else
            wDev_disable_low_rate();

        if (vap == sta) {
            if (g_wifi_nvs->sta_lowrate)
                esp_wifi_vnd_lora_enable(NET80211_IF_STA);
            else
                esp_wifi_vnd_lora_disable(NET80211_IF_STA);
        }

        if (vap != sta) {
            if (g_wifi_nvs->ap_lowrate)
                esp_wifi_vnd_lora_enable(NET80211_IF_AP);
            else
                esp_wifi_vnd_lora_disable(NET80211_IF_AP);
        }
    }

    return 0;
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
