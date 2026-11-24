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

struct wifi_nvs_cfg_item {
    char key[32];
    uint8_t index;
    uint8_t type;
    uint16_t len;
    int32_t min;
    uint16_t max;
    uint8_t pad42[2];
    uint32_t default_value;
    void *data;
};

_Static_assert(sizeof(struct wifi_nvs_cfg_item) == 52, "wifi_nvs_cfg_item");

struct wifi_nvs s_wifi_nvs;
static struct wifi_nvs_cfg_item *g_wifi_nvs_cfg;

struct wifi_nvs *g_wifi_nvs = &s_wifi_nvs;

uint8_t chm_get_snd_chan_mode(uint8_t chan);
int ieee80211_regdomain_check_ap_channel(uint8_t chan);
uint8_t ieee80211_regdomain_ap_min_chan(uint8_t band);

int wifi_nvs_cfg_item_init(const char *key, unsigned index, unsigned type, unsigned len,
                          int min, int max, uint32_t default_value, void *data)
{
    struct wifi_nvs_cfg_item *item;

    if (index > 88) {
        WIFI_LOGE(2, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0), "invalid wifi nvs key index %d", index);
        return ESP_ERR_INVALID_ARG;
    }

    if (min > max) {
        WIFI_LOGE(3, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0), "nvs invalid min %d max %d", min, max);
        return ESP_ERR_INVALID_ARG;
    }

    item = &g_wifi_nvs_cfg[index];
    memcpy(item->key, key, sizeof(item->key));
    item->index = index;
    item->type = type;
    item->len = len;
    item->min = min;
    item->max = max;
    item->default_value = default_value;
    item->data = data;

    return 0;
}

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

int wifi_nvs_set(int id, uint32_t value, bool commit)
{
    struct wifi_nvs_cfg_item *item;
    int ret = 0;

    if (id < 0 || id > 88) {
        WIFI_LOGW(8, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1) | WIFI_LOG_SUBMODULE(8),
                  "wifi_nvs_set: wrong index\n");
        return ESP_ERR_INVALID_ARG;
    }

    if (!g_wifi_menuconfig.nvs_enable)
        commit = false;

    item = &g_wifi_nvs_cfg[id];
    switch (item->type) {
    case 1:
        *(int8_t *)item->data = value;
        if (commit)
            ret = g_osi_funcs_p->_nvs_set_i8(g_wifi_nvs->nvs_handle, item->key, *(int8_t *)item->data);
        break;
    case 0:
        *(uint8_t *)item->data = value;
        if (commit)
            ret = g_osi_funcs_p->_nvs_set_u8(g_wifi_nvs->nvs_handle, item->key, *(uint8_t *)item->data);
        break;
    case 2:
        *(uint16_t *)item->data = value;
        if (commit)
            ret = g_osi_funcs_p->_nvs_set_u16(g_wifi_nvs->nvs_handle, item->key, *(uint16_t *)item->data);
        break;
    case 6:
        if (!value) {
            WIFI_LOGW(9, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1) | WIFI_LOG_SUBMODULE(8),
                      "wifi_nvs_set: wrong value\n");
            return ESP_ERR_INVALID_ARG;
        }

        strncpy(item->data, (const char *)(uintptr_t)value, item->len);
        ((char *)item->data)[item->len - 1] = 0;
        if (commit)
            ret = g_osi_funcs_p->_nvs_set_blob(g_wifi_nvs->nvs_handle, item->key, item->data, item->len);
        break;
    case 7:
        if (!value) {
            WIFI_LOGW(10, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1) | WIFI_LOG_SUBMODULE(8),
                      "wifi_nvs_set: wrong value\n");
            return ESP_ERR_INVALID_ARG;
        }

        memcpy(item->data, (const void *)(uintptr_t)value, item->len);
        if (commit)
            ret = g_osi_funcs_p->_nvs_set_blob(g_wifi_nvs->nvs_handle, item->key, item->data, item->len);
        break;
    default:
        WIFI_LOGW(11, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1) | WIFI_LOG_SUBMODULE(8),
                  "wifi_nvs_set: unknow type=%d index=%d\n", item->type, item->index);
        return ESP_ERR_WIFI_NVS;
    }

    if (ret)
        WIFI_LOGW(12, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1) | WIFI_LOG_SUBMODULE(8),
                  "wifi_nvs_set fail, index=%d ret=%d\n", id, ret);

    return ret;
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

int wifi_nvs_validate_phymode(void)
{
    if (g_osi_funcs_p->_wifi_disable_ac_ax()) {
        if (g_wifi_nvs->sta_phymode == IEEE80211_PHYMODE_11AX) {
            wifi_nvs_set(10, IEEE80211_PHYMODE_11BGN, g_ic.ic_storage == WIFI_STORAGE_FLASH);
            wifi_nvs_set(11, WIFI_BW40, g_ic.ic_storage == WIFI_STORAGE_FLASH);
        }

        if (g_wifi_nvs->ap_phymode == IEEE80211_PHYMODE_11AX) {
            wifi_nvs_set(31, IEEE80211_PHYMODE_11BGN, g_ic.ic_storage == WIFI_STORAGE_FLASH);
            wifi_nvs_set(32, WIFI_BW40, g_ic.ic_storage == WIFI_STORAGE_FLASH);
        }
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

int wifi_nvs_reset_current_ap_info(void)
{
    int offset = g_wifi_nvs->sta_apsw[1] * 140;
    int ret;

    memset(&g_wifi_nvs->sta_apinfo[offset], 0, 140);
    memset(&g_wifi_nvs->sta_apinfo[offset + 107], 0xff, 32);
    g_ic.sta_reset_nvs_pmk = 1;
    ret = wifi_nvs_set(13, (uintptr_t)g_wifi_nvs->sta_apinfo, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (!ret)
        return wifi_nvs_commit();

    return ret;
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

void wifi_nvs_deinit(void)
{
    if (g_wifi_nvs_cfg) {
        if (g_wifi_menuconfig.nvs_enable && g_wifi_nvs->nvs_handle) {
            g_osi_funcs_p->_nvs_close(g_wifi_nvs->nvs_handle);
            g_wifi_nvs->nvs_handle = 0;
        }

        g_osi_funcs_p->_free(g_wifi_nvs_cfg);
    }

    g_wifi_nvs_cfg = NULL;
}
