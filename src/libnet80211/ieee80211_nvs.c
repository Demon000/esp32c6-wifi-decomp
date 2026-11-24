#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "net80211_api.h"
#include "net80211_types.h"
#include "wdev_types.h"
#include "wifi_log.h"
#include "wifi_osi.h"

#define NVS_LOGW(n, format, ...) \
    WIFI_LOGW(n, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1), format, ##__VA_ARGS__)

/* The item IDs that wifi_nvs_cfg_init() gives the NVS keys. */
#define WIFI_NVS_AP_CHAN 0x1a
#define WIFI_NVS_AP_SNDCHAN 0x21

struct wifi_nvs s_wifi_nvs;

struct wifi_nvs *g_wifi_nvs = &s_wifi_nvs;

int wifi_nvs_set(int id, uint32_t value, bool commit);
uint8_t chm_get_snd_chan_mode(uint8_t chan);
int ieee80211_regdomain_check_ap_channel(uint8_t chan);
uint8_t ieee80211_regdomain_ap_min_chan(uint8_t band);

int wifi_nvs_sta_restore(void)
{
    NVS_LOGW(6, "sta restore TBC\n");

    return 0;
}

int wifi_nvs_ap_restore(void)
{
    NVS_LOGW(7, "ap restore TBC\n");

    return 0;
}

struct wifi_nvs *wifi_nvs_get(void)
{
    return g_wifi_nvs;
}

int ieee80211_adjust_2nd_chan(void)
{
    uint8_t mode = chm_get_snd_chan_mode(g_wifi_nvs->ap_channel);
    struct wifi_nvs *nvs = g_wifi_nvs;

    if (nvs->ap_second_chan == WIFI_SECOND_CHAN_ABOVE) {
        if (!(mode & 1))
            nvs->ap_second_chan = WIFI_SECOND_CHAN_BELOW;
    } else if (nvs->ap_second_chan == WIFI_SECOND_CHAN_BELOW) {
        if (!(mode & 2))
            nvs->ap_second_chan = WIFI_SECOND_CHAN_ABOVE;
    }

    return wifi_nvs_set(WIFI_NVS_AP_SNDCHAN, nvs->ap_second_chan, g_ic.ic_storage == WIFI_STORAGE_FLASH);
}

int wifi_nvs_validate_ap_password(void)
{
    uint8_t erased[64];
    uint8_t *password;

    memset(erased, 0xff, sizeof(erased));
    password = g_wifi_nvs->ap_password;
    if (!memcmp(password, erased, sizeof(erased)))
        memset(password, 0, sizeof(erased));

    return 0;
}

int wifi_nvs_validate_sta_password(void)
{
    struct wifi_nvs *nvs;
    uint8_t erased[64];

    memset(erased, 0xff, sizeof(erased));
    nvs = g_wifi_nvs;
    if (!memcmp(nvs->sta_password, erased, sizeof(erased))) {
        memset(nvs->sta_password, 0, sizeof(erased));
        nvs->sta_password[64] = 0;
    }

    return 0;
}

int wifi_nvs_validate_sta_sae_identifier(void)
{
    uint8_t erased[32];
    uint8_t *id;

    memset(erased, 0xff, sizeof(erased));
    id = g_wifi_nvs->sta_sae_h2e_id;
    if (!memcmp(id, erased, sizeof(erased)))
        memset(id, 0, sizeof(erased));

    return 0;
}

int wifi_nvs_validate_country(void)
{
    wifi_country_t *country = &g_wifi_nvs->country;

    if (country->schan < 1 || country->schan > 14 || country->nchan < 1 || country->nchan > 14 ||
        country->policy > WIFI_COUNTRY_POLICY_MANUAL) {
        country->cc[0] = '0';
        country->cc[1] = '1';
        country->cc[2] = ' ';
        country->schan = 1;
        country->nchan = 11;
        country->max_tx_power = 20;
        country->policy = WIFI_COUNTRY_POLICY_AUTO;
    }

    return 0;
}

int wifi_nvs_validate_ap_chan(void)
{
    if (!ieee80211_regdomain_check_ap_channel(g_wifi_nvs->ap_channel))
        wifi_nvs_set(WIFI_NVS_AP_CHAN, ieee80211_regdomain_ap_min_chan(WIFI_BAND_2G),
                     g_ic.ic_storage == WIFI_STORAGE_FLASH);

    return 0;
}

int wifi_nvs_validate_ap_num(void)
{
    if (g_wifi_nvs->sta_apsw[0] > 5)
        g_wifi_nvs->sta_apsw[0] = 5;

    return 0;
}

int wifi_nvs_validate_sta_listen_interval(void)
{
    if (!g_wifi_nvs->sta_listen_interval)
        g_wifi_nvs->sta_listen_interval = 3;

    return 0;
}

uint16_t wifi_nvs_get_sta_listen_interval(void)
{
    return g_wifi_nvs->sta_listen_interval;
}

void wifi_nvs_set_sta_listen_interval(uint16_t interval)
{
    g_wifi_nvs->sta_listen_interval = interval;
}

uint8_t wifi_nvs_get_low_rate_enable(int ifidx)
{
    if (ifidx == NET80211_IF_STA)
        return g_wifi_nvs->sta_lowrate;

    return g_wifi_nvs->ap_lowrate;
}

int wifi_nvs_validate_lr_info(void)
{
    struct wifi_nvs *nvs = g_wifi_nvs;

    if (nvs->lorate == 1 && !nvs->ap_lowrate && !nvs->sta_lowrate) {
        nvs->sta_lowrate = 1;
        nvs->ap_lowrate = 1;
        nvs->lorate = 0;
    }

    return 0;
}
