#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "net80211_api.h"
#include "net80211_types.h"
#include "wdev_types.h"
#include "wifi_log.h"
#include "wifi_osi.h"

#define NVS_LOGW(n, format, ...) \
    WIFI_LOGW(n, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1), format, ##__VA_ARGS__)

#define WIFI_NVS_DEFAULT_SSID_LEN 10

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
    union {
        void *data;
        uint8_t *data_u8;
        int8_t *data_i8;
        uint16_t *data_u16;
    };
};

_Static_assert(sizeof(struct wifi_nvs_cfg_item) == 52, "wifi_nvs_cfg_item");

struct wifi_nvs s_wifi_nvs;
static struct wifi_nvs_cfg_item *g_wifi_nvs_cfg;

struct wifi_nvs *g_wifi_nvs = &s_wifi_nvs;

uint8_t chm_get_snd_chan_mode(uint8_t chan);
int ieee80211_regdomain_check_ap_channel(uint8_t chan);
uint8_t ieee80211_regdomain_ap_min_chan(uint8_t band);
static int wifi_nvs_load(int restore);
int wifi_nvs_validate_ap_ssid(void);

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

int wifi_nvs_cfg_init(void)
{
    int ret;

    if (g_wifi_nvs_cfg) {
        WIFI_LOGW(4, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0), "wifi nvs cfg already init");
        return 0;
    }

    g_wifi_nvs_cfg = g_osi_funcs_p->_wifi_zalloc(89 * sizeof(*g_wifi_nvs_cfg));
    if (!g_wifi_nvs_cfg) {
        WIFI_LOGE(5, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0), "wifi nvs cfg alloc out of memory");
        return ESP_ERR_NO_MEM;
    }

    memset(g_wifi_nvs, 0, sizeof(*g_wifi_nvs));

    ret = wifi_nvs_cfg_item_init("opmode", 0, 0, 1, 0, 4, 2, &s_wifi_nvs.mode);
    if (ret)
        return ret;

    if (!net80211_funcs->_hostap_input) {
        ret = wifi_nvs_cfg_item_init("opmode", 0, 0, 1, 0, 4, 1, &s_wifi_nvs.mode);
        if (ret)
            return ret;
    }

    ret = wifi_nvs_cfg_item_init("sta.ssid", 1, 7, 36, 0, 0, 0, &s_wifi_nvs.sta_ssid);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.authmode", 2, 0, 1, 0, 17, 0, &s_wifi_nvs.sta_authmode);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.pswd", 3, 6, 65, 0, 0, 0, &s_wifi_nvs.sta_password);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.pmk", 4, 7, 32, 0, 0, 0, &s_wifi_nvs.sta_pmk);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.chan", 5, 0, 1, 0, 14, 0, &s_wifi_nvs.sta_channel);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("auto.conn", 6, 0, 1, 0, 1, 1, &s_wifi_nvs.auto_connect);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("bssid.set", 7, 0, 1, 0, 1, 0, &s_wifi_nvs.sta_bssid_set);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.bssid", 8, 7, 6, 0, 0, 0, &s_wifi_nvs.sta_bssid);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.lis_intval", 9, 2, 2, 1, 65535, 3, &s_wifi_nvs.sta_listen_interval);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.phym", 10, 0, 1, 1, 7, 7, &s_wifi_nvs.sta_phymode);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.phybw", 11, 0, 1, 1, 2, 1, &s_wifi_nvs.sta_bandwidth);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.apsw", 12, 7, 2, 0, 0, 0, &s_wifi_nvs.sta_apsw);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.apinfo", 13, 7, 700, 0, 0, 0, &s_wifi_nvs.sta_apinfo);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.scan_method", 14, 0, 1, 0, 1, 0, &s_wifi_nvs.sta_scan_method);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.sort_method", 15, 0, 1, 0, 1, 0, &s_wifi_nvs.sta_sort_method);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.minrssi", 16, 1, 1, -127, 0, -127, &s_wifi_nvs.sta_minrssi);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.minauth", 17, 0, 1, 0, 17, 0, &s_wifi_nvs.sta_minauth);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.pmf_e", 18, 0, 1, 0, 1, 1, &s_wifi_nvs.sta_pmf_capable);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.pmf_r", 19, 0, 1, 0, 1, 0, &s_wifi_nvs.sta_pmf_required);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.btm_e", 20, 0, 1, 0, 1, 0, &s_wifi_nvs.sta_btm_enabled);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.rrm_e", 21, 0, 1, 0, 1, 0, &s_wifi_nvs.sta_rrm_enabled);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.mbo_e", 22, 0, 1, 0, 1, 0, &s_wifi_nvs.sta_mbo_enabled);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.phym5g", 63, 0, 1, 3, 7, 7, &s_wifi_nvs.sta_phymode_5g);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.phybw5g", 65, 0, 1, 1, 2, 1, &s_wifi_nvs.sta_bandwidth_5g);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.lowrate", 71, 0, 1, 0, 1, 0, &s_wifi_nvs.sta_lowrate);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("ap.ssid", 23, 7, 36, 0, 0, 0, &s_wifi_nvs.ap_ssid);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("ap.passwd", 24, 6, 65, 0, 0, 0, &s_wifi_nvs.ap_password);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("ap.pmk", 25, 7, 32, 0, 0, 0, &s_wifi_nvs.ap_pmk);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("ap.chan", 26, 0, 1, 1, 14, 1, &s_wifi_nvs.ap_channel);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("ap.authmode", 27, 0, 1, 0, 17, 0, &s_wifi_nvs.ap_authmode);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("ap.hidden", 28, 0, 1, 0, 1, 0, &s_wifi_nvs.ap_hidden);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("ap.max.conn", 29, 0, 1, 1, 15, 10, &s_wifi_nvs.ap_max_connection);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("bcn.interval", 30, 2, 2, 10, 65535, 100, &s_wifi_nvs.beacon_interval);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("ap.phym", 31, 0, 1, 1, 7, 3, &s_wifi_nvs.ap_phymode);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("ap.phybw", 32, 0, 1, 1, 2, 2, &s_wifi_nvs.ap_bandwidth);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("ap.sndchan", 33, 0, 1, 1, 2, 1, &s_wifi_nvs.ap_second_chan);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("ap.pmf_e", 34, 0, 1, 0, 1, 1, &s_wifi_nvs.ap_pmf_capable);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("ap.pmf_r", 35, 0, 1, 0, 1, 0, &s_wifi_nvs.ap_pmf_required);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("ap.p_cipher", 36, 0, 1, 0, 11, 0, &s_wifi_nvs.ap_pairwise_cipher);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("ap.phym5g", 64, 0, 1, 3, 7, 3, &s_wifi_nvs.ap_phymode_5g);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("ap.phybw5g", 66, 0, 1, 1, 2, 2, &s_wifi_nvs.ap_bandwidth_5g);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("ap.chan5g", 68, 0, 1, 36, 177, 36, &s_wifi_nvs.ap_channel_5g);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("ap.sndchan5g", 67, 0, 1, 1, 2, 1, &s_wifi_nvs.ap_second_chan_5g);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("ap.chanisset", 69, 0, 1, 0, 1, 0, &s_wifi_nvs.ap_chan_is_set);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("ap.chan5gisset", 70, 0, 1, 0, 1, 0, &s_wifi_nvs.ap_chan_5g_is_set);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("ap.csa_count", 74, 0, 1, 1, 30, 3, &s_wifi_nvs.ap_csa_count);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("ap.dtim_period", 75, 0, 1, 1, 10, 1, &s_wifi_nvs.ap_dtim_period);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("ap.trans_d", 76, 0, 1, 0, 1, 0, &s_wifi_nvs.ap_transition_disable);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("ap.bssmaxidle", 78, 2, 1, 1, 10000, 0, &s_wifi_nvs.ap_bss_max_idle);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("ap.pro_keep_a", 79, 0, 1, 1, 1, 0, &s_wifi_nvs.ap_protected_keep_alive);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("ap.lowrate", 72, 0, 1, 0, 1, 0, &s_wifi_nvs.ap_lowrate);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("lorate", 37, 0, 1, 0, 1, 0, &s_wifi_nvs.lorate);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("country", 38, 7, 12, 0, 0, 0, &s_wifi_nvs.country);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("band_mode", 62, 0, 1, 1, 1, 1, &s_wifi_nvs.band_mode);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.rssi_5g_adj", 73, 0, 1, 0, 255, 10, &s_wifi_nvs.sta_rssi_5g_adj);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("ap.ftm_r", 39, 0, 1, 0, 1, 0, &s_wifi_nvs.ap_ftm_responder);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.ft", 40, 0, 1, 0, 1, 0, &s_wifi_nvs.sta_ft);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.owe", 41, 0, 1, 0, 1, 0, &s_wifi_nvs.sta_owe);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.trans_d", 42, 0, 1, 0, 1, 0, &s_wifi_nvs.sta_transition_disable);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.sae_h2e", 43, 0, 1, 0, 4, 2, &s_wifi_nvs.sta_sae_h2e);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.sae_pk_mode", 44, 0, 1, 0, 2, 0, &s_wifi_nvs.sta_sae_pk_mode);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.bss_retry", 45, 0, 1, 0, 255, 0, &s_wifi_nvs.sta_bss_retry);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.owe_data", 46, 7, 44, 0, 0, 0, &s_wifi_nvs.sta_owe_data);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.he_dcm", 47, 0, 1, 0, 1, 0, &s_wifi_nvs.sta_he_dcm);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.he_dcm_c_tx", 48, 0, 1, 0, 3, 3, &s_wifi_nvs.byte1098);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.he_dcm_c_rx", 49, 0, 1, 0, 3, 3, &s_wifi_nvs.byte1099);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.he_mcs9_d", 50, 0, 1, 0, 1, 0, &s_wifi_nvs.he_mcs9);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.he_su_b_d", 51, 0, 1, 0, 1, 0, &s_wifi_nvs.su_bmfmee_disabled);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.he_su_b_f_d", 52, 0, 1, 0, 1, 0, &s_wifi_nvs.byte1102);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.he_mu_b_f_d", 53, 0, 1, 0, 1, 0, &s_wifi_nvs.byte1103);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.he_cqi_f_d", 54, 0, 1, 0, 1, 0, &s_wifi_nvs.byte1104);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("ap.sae_h2e", 56, 0, 1, 0, 4, 2, &s_wifi_nvs.ap_sae_h2e);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.sae_h2e_id", 55, 7, 32, 0, 0, 0, &s_wifi_nvs.sta_sae_h2e_id);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("ap.pmk_info", 57, 7, 132, 0, 0, 0, &s_wifi_nvs.ap_pmk_info);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("nan.phym", 58, 0, 1, 1, 4, 3, &s_wifi_nvs.nan_phymode);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("nan.own_nik", 59, 7, 16, 0, 0, 0, &s_wifi_nvs.nan_own_nik);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("nan.peer_creds", 60, 7, 108, 0, 0, 0, &s_wifi_nvs.nan_peer_creds);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.pwr_reset", 61, 0, 1, 0, 1, 0, &s_wifi_nvs.sta_pwr_reset);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("ap.sae_ext", 77, 0, 1, 0, 1, 0, &s_wifi_nvs.ap_sae_ext);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.vht_su_b_d", 81, 0, 1, 0, 1, 0, &s_wifi_nvs.sta_vht_su_b_d);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.vht_mu_b_d", 82, 0, 1, 0, 1, 0, &s_wifi_nvs.sta_vht_mu_b_d);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.vht_mcs8_e", 83, 0, 1, 0, 1, 0, &s_wifi_nvs.sta_vht_mcs8_e);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("ap.gtk_rekey", 80, 2, 2, 0, 65535, 0, &s_wifi_nvs.ap_gtk_rekey);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.ina_time", 85, 2, 2, 0, 65535, 6, &s_wifi_nvs.sta_inactive_time);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("ap.ina_time", 86, 2, 2, 0, 65535, 300, &s_wifi_nvs.ap_inactive_time);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("ap.wpa3_com", 88, 0, 1, 0, 1, 0, &s_wifi_nvs.ap_wpa3_com);
    if (ret)
        return ret;

    ret = wifi_nvs_cfg_item_init("sta.wpa3_com_d", 87, 0, 1, 0, 1, 0, &s_wifi_nvs.sta_wpa3_com_d);
    if (ret)
        return ret;

    return wifi_nvs_cfg_item_init("ap.owe_enabled", 84, 0, 1, 0, 1, 0, &s_wifi_nvs.ap_owe);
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

void ieee80211_nvs_set_default_ssid(const uint8_t *mac)
{
    struct wifi_nvs *nvs;

    if (!mac)
        return;

    nvs = g_wifi_nvs;
    if (nvs->ap_ssid.len != 0 && nvs->ap_ssid.len != UINT32_MAX)
        return;

    memset(&nvs->ap_ssid, 0, sizeof(nvs->ap_ssid));
    sprintf((char *)nvs->ap_ssid.ssid, "ESP_%02X%02X%02X", mac[3], mac[4], mac[5]);
    g_wifi_nvs->ap_ssid.len = WIFI_NVS_DEFAULT_SSID_LEN;
}

int wifi_nvs_commit(void)
{
    if (g_wifi_menuconfig.nvs_enable && g_ic.ic_storage == WIFI_STORAGE_FLASH) {
        if (!g_wifi_nvs || !g_wifi_nvs->nvs_handle)
            return -1;

        return g_osi_funcs_p->_nvs_commit(g_wifi_nvs->nvs_handle);
    }

    return 0;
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
        *item->data_i8 = value;
        if (commit)
            ret = g_osi_funcs_p->_nvs_set_i8(g_wifi_nvs->nvs_handle, item->key, *item->data_i8);
        break;
    case 0:
        *item->data_u8 = value;
        if (commit)
            ret = g_osi_funcs_p->_nvs_set_u8(g_wifi_nvs->nvs_handle, item->key, *item->data_u8);
        break;
    case 2:
        *item->data_u16 = value;
        if (commit)
            ret = g_osi_funcs_p->_nvs_set_u16(g_wifi_nvs->nvs_handle, item->key, *item->data_u16);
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

void wifi_set_default_ssid(void)
{
    struct wifi_nvs *nvs = g_wifi_nvs;

    memset(&nvs->ap_ssid, 0, sizeof(nvs->ap_ssid));
    sprintf((char *)nvs->ap_ssid.ssid, "ESP_%02X%02X%02X", g_ic.ap_macaddr[3], g_ic.ap_macaddr[4],
            g_ic.ap_macaddr[5]);
    g_wifi_nvs->ap_ssid.len = WIFI_NVS_DEFAULT_SSID_LEN;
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

static int wifi_nvs_load(int restore)
{
    uint8_t u8;
    int8_t i8;
    uint16_t u16;
    size_t len;
    uint32_t value;
    uint8_t *buf = g_osi_funcs_p->_malloc_internal(1024);

    if (!buf) {
        WIFI_LOGW(13, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0) | WIFI_LOG_SUBMODULE(8), "wifi_nvs_load: no mem");
        return ESP_ERR_NO_MEM;
    }
    memset(buf, 0xff, 1024);

    for (unsigned i = 0; i < 89; i++) {
        struct wifi_nvs_cfg_item *item = &g_wifi_nvs_cfg[i];

        if (item->index != i) {
            WIFI_LOGW(14, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1) | WIFI_LOG_SUBMODULE(8),
                      "wifi_nvs_load: index mismatch, i=%d index=%d\n", i, item->index);
            g_osi_funcs_p->_free(buf);

            return -1;
        }

        switch (item->type) {
        case 1:
            if (g_wifi_menuconfig.nvs_enable && !restore &&
                g_osi_funcs_p->_nvs_get_i8(g_wifi_nvs->nvs_handle, item->key, &i8) == ESP_OK) {
                *item->data_i8 = i8;
                if (i8 >= item->min && i8 <= item->max)
                    continue;
            }

            if (restore) {
                value = item->default_value;
                if (g_wifi_menuconfig.nvs_enable && g_osi_funcs_p->_nvs_set_i8(g_wifi_nvs->nvs_handle, item->key, value)) {
                    g_osi_funcs_p->_free(buf);

                    return -1;
                }
            }

            *item->data_i8 = item->default_value;
            break;
        case 0:
            if (g_wifi_menuconfig.nvs_enable && !restore &&
                g_osi_funcs_p->_nvs_get_u8(g_wifi_nvs->nvs_handle, item->key, &u8) == ESP_OK) {
                *item->data_u8 = u8;
                if (u8 >= item->min && u8 <= item->max)
                    continue;
            }

            if (restore) {
                value = item->default_value;
                if (g_wifi_menuconfig.nvs_enable && g_osi_funcs_p->_nvs_set_u8(g_wifi_nvs->nvs_handle, item->key, value)) {
                    g_osi_funcs_p->_free(buf);

                    return -1;
                }
            }

            *item->data_u8 = item->default_value;
            break;
        case 2:
            if (g_wifi_menuconfig.nvs_enable && !restore &&
                g_osi_funcs_p->_nvs_get_u16(g_wifi_nvs->nvs_handle, item->key, &u16) == ESP_OK) {
                *item->data_u16 = u16;
                if (u16 >= item->min && u16 <= item->max)
                    continue;
            }

            if (restore) {
                value = item->default_value;
                if (g_wifi_menuconfig.nvs_enable && g_osi_funcs_p->_nvs_set_u16(g_wifi_nvs->nvs_handle, item->key, value)) {
                    g_osi_funcs_p->_free(buf);

                    return -1;
                }
            }

            *item->data_u16 = item->default_value;
            break;
        case 6:
        case 7:
            len = item->len;
            if (g_wifi_menuconfig.nvs_enable && !restore &&
                g_osi_funcs_p->_nvs_get_blob(g_wifi_nvs->nvs_handle, item->key, item->data, &len) == ESP_OK)
                continue;

            if (restore && g_wifi_menuconfig.nvs_enable &&
                g_osi_funcs_p->_nvs_set_blob(g_wifi_nvs->nvs_handle, item->key, buf, len)) {
                g_osi_funcs_p->_free(buf);

                return -1;
            }

            memcpy(item->data, buf, item->len);
            break;
        }
    }

    wifi_nvs_validate_sta_sae_identifier();
    wifi_nvs_validate_sta_password();
    wifi_nvs_validate_sta_listen_interval();
    wifi_nvs_validate_country();
    wifi_nvs_validate_phymode();
    wifi_nvs_validate_ap_ssid();
    wifi_nvs_validate_ap_password();
    wifi_nvs_validate_ap_chan();
    wifi_nvs_validate_ap_num();

    struct wifi_nvs *nvs = g_wifi_nvs;

    if (nvs->sta_minauth == WIFI_AUTH_DUMMY_1 || nvs->sta_minauth == WIFI_AUTH_DUMMY_2)
        nvs->sta_minauth = WIFI_AUTH_WPA3_PSK;

    if (nvs->ap_authmode == WIFI_AUTH_DUMMY_1 || nvs->ap_authmode == WIFI_AUTH_DUMMY_2)
        nvs->ap_authmode = WIFI_AUTH_WPA3_PSK;

    if (nvs->ap_authmode > WIFI_AUTH_WEP) {
        if (!(nvs->ap_pairwise_cipher >= WIFI_CIPHER_TYPE_TKIP && nvs->ap_pairwise_cipher <= WIFI_CIPHER_TYPE_TKIP_CCMP) &&
               nvs->ap_pairwise_cipher != WIFI_CIPHER_TYPE_GCMP && nvs->ap_pairwise_cipher != WIFI_CIPHER_TYPE_GCMP256)
            nvs->ap_pairwise_cipher = WIFI_CIPHER_TYPE_TKIP_CCMP;
    } else {
        nvs->ap_pairwise_cipher = WIFI_CIPHER_TYPE_NONE;
    }

    ieee80211_adjust_2nd_chan();
    wifi_nvs_validate_lr_info();
    if (g_wifi_menuconfig.nvs_enable)
        wifi_nvs_commit();
    g_osi_funcs_p->_free(buf);

    return 0;
}

int wifi_nvs_restore(void)
{
    wifi_nvs_load(1);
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

int wifi_nvs_init(void)
{
    int ret;

    ret = wifi_nvs_cfg_init();
    if (ret)
        goto fail;

    if (g_wifi_menuconfig.nvs_enable) {
        ret = g_osi_funcs_p->_nvs_open("nvs.net80211", 1, &g_wifi_nvs->nvs_handle);
        if (ret == ESP_OK)
            ret = wifi_nvs_load(0);
        else
            WIFI_LOGW(15, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1) | WIFI_LOG_SUBMODULE(8),
                      "wifi osi_nvs_open fail ret=%d\n", ret);
    } else {
        ret = wifi_nvs_load(0);
    }

    if (ret)
        goto fail;

    return ret;

fail:
    WIFI_LOGE(16, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0), "init nvs: failed, ret=%x", ret);
    wifi_nvs_deinit();

    return ret;
}

bool wifi_nvs_compare_cfg_diff(unsigned index, const void *value)
{
    struct wifi_nvs_cfg_item *item;
    uint8_t *buffer;
    bool different = false;

    if (g_ic.ic_storage != WIFI_STORAGE_FLASH)
        return 0;

    item = &g_wifi_nvs_cfg[index];
    uint16_t u16 = 0;
    uint8_t u8 = 0;
    int8_t i8 = 0;
    size_t len = 0;

    switch (item->type) {
    case 1:
        if (g_osi_funcs_p->_nvs_get_i8(g_wifi_nvs->nvs_handle, item->key, &i8) || i8 < item->min || i8 > item->max)
            i8 = item->default_value;
        return *(const int8_t *)value != i8;
    case 0:
        if (g_osi_funcs_p->_nvs_get_u8(g_wifi_nvs->nvs_handle, item->key, &u8) || u8 < item->min || u8 > item->max)
            u8 = item->default_value;
        return *(const uint8_t *)value != u8;
    case 2:
        if (g_osi_funcs_p->_nvs_get_u16(g_wifi_nvs->nvs_handle, item->key, &u16) || u16 < item->min || u16 > item->max)
            u16 = item->default_value;
        return *(const uint16_t *)value != u16;
    case 6:
    case 7:
        len = item->len;
        different = true;
        buffer = g_osi_funcs_p->_wifi_zalloc(len);
        if (!buffer)
            break;

        if (g_osi_funcs_p->_nvs_get_blob(g_wifi_nvs->nvs_handle, item->key, buffer, &len))
            memcpy(buffer, &item->default_value, len);

        different = memcmp(buffer, value, len) != 0;
        g_osi_funcs_p->_free(buffer);
        break;
    default:
        different = true;
        break;
    }

    return different;
}

int wifi_nvs_validate_ap_ssid(void)
{
    if (g_wifi_nvs->ap_ssid.len == 0 || g_wifi_nvs->ap_ssid.len == UINT32_MAX)
        wifi_set_default_ssid();

    return 0;
}
