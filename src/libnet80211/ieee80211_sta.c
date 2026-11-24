#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "coex_internal.h"
#include "esp_wifi_api.h"
#include "esp_wifi_driver.h"
#include "ieee80211.h"
#include "net80211_types.h"
#include "pp_types.h"
#include "wdev_types.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"
#include "wifi_osi.h"

/* Feature bits of wifi_init_config_t.feature_caps, ESP-IDF esp_wifi.h. */
#define LE_READ_2(p) ((uint16_t)((p)[0] | ((p)[1] << 8)))

#define WIFI_EVENT_STA_DISCONNECTED 5

/* Action categories, IEEE 802.11-2020 table 9-51. */
#define IEEE80211_ACTION_CAT_PUBLIC 4
#define IEEE80211_ACTION_CAT_HT 7
#define IEEE80211_ACTION_CAT_UNPROT_WNM 11
#define IEEE80211_ACTION_CAT_SELF_PROT 15
#define IEEE80211_ACTION_CAT_VHT 21
#define IEEE80211_ACTION_CAT_UNPROT_S1G 22
#define IEEE80211_ACTION_CAT_VENDOR 127

#define CONFIG_FEATURE_11R_BIT (1 << 6)
#define CONFIG_FEATURE_WIFI_ENT_BIT (1 << 7)
#define CONFIG_FEATURE_BSS_MAX_IDLE_BIT (1 << 8)
#define CONFIG_FEATURE_WIFI_PASSIVE_HIDDEN_AP_BIT (1 << 9)

/* The carrier sense threshold state of the dynamic carrier sense algorithm. */
struct dynamic_cs {
    int8_t byte0;
    int8_t byte1;
    uint8_t byte2;
    uint8_t byte3;
    uint8_t pad4[4];
    int8_t byte8;
    uint8_t pad9[3];
};

int ieee80211_timer_process(uint32_t sig, uint8_t type, void *arg);
int sta_input(struct ieee80211vap *vap, struct esf_buf *eb, void *rx_ctrl, void *arg);
void sta_eapol_txdone_cb(struct esf_buf *eb);
void ic_register_tx_cb(void *cb, uint32_t id, uint32_t arg2);
bool is_off_channel(void);
void pm_enable_send_wake_null_on_channel(void);
void pm_send_nullfunc(void);
void set_rx_sense(int8_t threshold);
int wifi_event_post(int32_t event_id, void *event_data, size_t event_data_size);
void ieee80211_sta_new_state(struct ieee80211com *ic, int nstate, int arg);

extern void *sta_rxcb;

uint8_t esp_test_dump_htc;
uint8_t in_rssi_adjust;
uint8_t rssi_index;
int8_t rssi_saved[8];
static uint8_t s_disconnect_evt_pending;
void *s_eapol_txdone_cb;
static uint8_t s_pending_disconnect_evt[41];
ETSTimer send_wake_null_timer;
ETSTimer sta_csa_timer;
struct dynamic_cs g_dynamic_cs = {
    .byte0 = -99,
    .byte1 = -65,
    .byte3 = 15,
    .byte8 = -99,
};
uint8_t send_deauth = 1;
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

int send_wake_null_timeout(void *arg)
{
    return ieee80211_timer_process(7, 33, NULL);
}

int sta_assoc_comeback(void *arg)
{
    return ieee80211_timer_process(7, 16, NULL);
}

int sta_try_sa_query(void *arg)
{
    return ieee80211_timer_process(7, 14, NULL);
}

int sta_sa_query_timeout(void *arg)
{
    return ieee80211_timer_process(7, 15, NULL);
}

void send_wake_null_timeout_process(void)
{
    if (is_off_channel())
        pm_enable_send_wake_null_on_channel();
    else
        pm_send_nullfunc();
}

void wifi_sta_reg_eapol_txdone_cb(void *cb)
{
    s_eapol_txdone_cb = cb;
    ic_register_tx_cb(sta_eapol_txdone_cb, 3, 1);
}

void ieee80211_sta_tx_disconnect_cb(struct esf_buf *eb)
{
    if (s_disconnect_evt_pending) {
        wifi_event_post(WIFI_EVENT_STA_DISCONNECTED, s_pending_disconnect_evt, sizeof(s_pending_disconnect_evt));
        s_disconnect_evt_pending = 0;
    }
}

void wifi_sta_reg_rxcb(void *cb)
{
    sta_rxcb = cb;
}

int sta_michael_mic_failure(uint16_t is_unicast)
{
    if (g_ic.wpa_cb && g_ic.wpa_cb->wpa_michael_mic_failure)
        return g_ic.wpa_cb->wpa_michael_mic_failure(is_unicast);

    WIFI_LOGE(63, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5), "wpa michael mic failure cb empty");

    return -1;
}

uint32_t ieee80211_wme_standard_ac_to_esp_ac(uint32_t ac)
{
    const uint8_t esp_ac[4] = { 2, 3, 1, 0 };

    if (ac > 3) {
        WIFI_LOGE(70, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5), "invalid ac=%d", ac);
        return ac;
    }

    return esp_ac[ac];
}

void reset_cs_thres(void)
{
    if (g_ic.dynamic_cs) {
        g_dynamic_cs.byte2 = 0;
        g_dynamic_cs.byte8 = -99;
        set_rx_sense(-99);
    }
}

void ieee80211_parse_obss_scan_param(struct ieee80211_node *ni, const uint8_t *param)
{
    if (ni && param)
        memcpy(ni->ni_obss_scan_param, param, sizeof(ni->ni_obss_scan_param));
}

bool sta_is_11r_enabled(void)
{
    return (g_wifi_menuconfig.feature_caps & CONFIG_FEATURE_11R_BIT) != 0;
}

bool sta_is_wifi_ent_enabled(void)
{
    return (g_wifi_menuconfig.feature_caps & CONFIG_FEATURE_WIFI_ENT_BIT) != 0;
}

bool sta_is_bss_max_idle_enabled(void)
{
    return (g_wifi_menuconfig.feature_caps & CONFIG_FEATURE_BSS_MAX_IDLE_BIT) != 0;
}

bool sta_support_auto_mode_connect_passive_channel_hidden_ap(void)
{
    return (g_wifi_menuconfig.feature_caps & CONFIG_FEATURE_WIFI_PASSIVE_HIDDEN_AP_BIT) != 0;
}

uint8_t *sta_get_owe_data(void)
{
    return g_wifi_nvs->sta_owe_data;
}

WIFI_RX_IRAM_SECTION(62) int sta_rx_cb(struct esf_buf *eb, void *rx_ctrl, void *arg)
{
    return sta_input(g_ic.ic_vap[WIFI_IF_STA], eb, rx_ctrl, arg);
}
