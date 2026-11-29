#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "esp_wifi.h"

#include "chm_types.h"
#include "misc_nvs.h"
#include "net80211_api.h"
#include "net80211_types.h"
#include "scan_types.h"
#include "wdev_types.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"
#include "wifi_osi.h"
#include "wifi_phy_rate.h"

#define LOG_INIT WIFI_LOG_SUBMODULE(0)
#define LOG_IOCTL WIFI_LOG_SUBMODULE(1)
#define LOG_CONN WIFI_LOG_SUBMODULE(2)
#define LOG_SCAN WIFI_LOG_SUBMODULE(3)

#define IOCTL_LOGE(n, sub, format, ...) WIFI_LOGE(n, WIFI_LOG_MODULE_WIFI, sub, format, ##__VA_ARGS__)
#define IOCTL_LOGW(n, sub, format, ...) WIFI_LOGW(n, WIFI_LOG_MODULE_WIFI, sub, format, ##__VA_ARGS__)
#define IOCTL_LOGI(n, sub, format, ...) WIFI_LOGI(n, WIFI_LOG_MODULE_WIFI, sub, format, ##__VA_ARGS__)
#define IOCTL_LOGD(n, sub, format, ...) WIFI_LOGD(n, WIFI_LOG_MODULE_WIFI, sub, format, ##__VA_ARGS__)
#define IOCTL_LOGV(n, sub, format, ...) WIFI_LOGV(n, WIFI_LOG_MODULE_WIFI, sub, format, ##__VA_ARGS__)

/* The vendor's assertion: it logs the file and its line in the vendor source,
 * then stops. */
#define IOCTL_ASSERT(n, line)                                                                     \
    do {                                                                                          \
        IOCTL_LOGE(n, WIFI_LOG_SUBMODULE(11), "%s %d\n", "ieee80211_ioctl.c", line);              \
        while (1)                                                                                 \
            ;                                                                                     \
    } while (0)

/* g_ic.word580 bit set while the station runs HT 20/40 coexistence. */
#define IC_HT2040_COEX BIT(0)

#define WIFI_IOCTL_MAX 3

/* ipc requests that esp_wifi_ipc_internal() posts without waiting carry a
 * copy of the configuration, which wifi_ipc_process() frees. */
#define WIFI_IPC_ASYNC 2

#define WIFI_NVS_MODE 0
#define WIFI_NVS_STA_CHANNEL 5
#define WIFI_NVS_STA_AUTO_CONNECT 6
#define WIFI_NVS_STA_PHYMODE 10
#define WIFI_NVS_STA_BW 11
#define WIFI_NVS_STA_AP_INFO 13
#define WIFI_NVS_AP_CHANNEL 26
#define WIFI_NVS_AP_BEACON_INTERVAL 30
#define WIFI_NVS_AP_PHYMODE 31
#define WIFI_NVS_AP_BW 32
#define WIFI_NVS_AP_SECOND_CHAN 33
#define WIFI_NVS_STA_LOWRATE 71
#define WIFI_NVS_AP_LOWRATE 72
#define WIFI_NVS_COUNTRY 38
#define WIFI_NVS_BAND_MODE 62
#define WIFI_NVS_STA_PHYMODE_5G 63
#define WIFI_NVS_AP_PHYMODE_5G 64
#define WIFI_NVS_STA_BW_5G 65
#define WIFI_NVS_AP_BW_5G 66

#define IEEE80211_NODE_AUTH 0x0001

/* Each of the stored APs in wifi_nvs.sta_apinfo takes this many bytes. */
#define WIFI_NVS_AP_INFO_LEN 140
#define WIFI_NVS_AP_INFO_PMK 107
#define WIFI_NVS_AP_INFO_CHANNEL 139

/* The phymode values of wifi_nvs. */
#define WIFI_NVS_PHYMODE_11B 1
#define WIFI_NVS_PHYMODE_11BG 2
#define WIFI_NVS_PHYMODE_11BGN 3
#define WIFI_NVS_PHYMODE_LR 4
#define WIFI_NVS_PHYMODE_11BGNAX 7

/* The sae_pwe values of the supplicant. */
#define SAE_PWE_HUNT_AND_PECK 0
#define SAE_PWE_HASH_TO_ELEMENT 1
#define SAE_PWE_BOTH 2

#define FEATURE_WPA3_SAE BIT(0)
#define FEATURE_CACHE_TX_BUF BIT(1)

struct wpa2_funcs;
struct wps_funcs;

struct ieee80211_ioctl_entry {
    int cmd;
    int (*fn)(void *cfg);
};

/* The argument of the mesh roots IE requests. */
struct mesh_roots_ie {
    uint32_t bit0 : 1;
    uint32_t type : 7;
    uint32_t len : 8;
    uint32_t : 16;
    void *ie;
};

struct mesh_ie_crypto_config {
    uint8_t key[32];
    void *funcs;
};

extern uint32_t g_wifi_event_mask;
extern wifi_scan_default_params_t app_scan_params;
extern bool s_wifi_stop_in_progress;
extern volatile bool g_mesh_is_root;
extern uint32_t g_log_mod[6];
extern void *g_wifi_global_lock;
extern uint16_t scannum;
extern bool *g_wdev_last_desc_reset_ptr;
extern uint32_t esp_wifi_cert_tx_mcs;
extern uint32_t esp_wifi_cert_tx_bcc;
extern uint32_t esp_wifi_cert_tx_ltf;
extern uint32_t esp_wifi_cert_tx_gi;
extern uint32_t esp_wifi_cert_tx_nss;
extern uint32_t esp_wifi_cert_tx_ersu;
extern bool g_bss_color_collision_detection_enabled[2];

int ieee80211_timer_process(uint32_t type, uint32_t sig, uint32_t par);
bool pp_post(uint32_t sig, uint32_t par);
void wifi_set_rx_policy(uint8_t policy);
int cnx_start_obss_scan(void);
void cnx_stop_obss_scan(void);
int cnx_sta_scan_cmd(void *arg0, void *arg1, void *bss_queue);
void ieee80211_ifdetach(void);
void hal_mac_rx_disable(void);
int wpa_crypto_funcs_init(void *funcs);
bool ieee80211_set_appie(uint8_t type, void *ie, uint16_t len, uint8_t flag);
int wifi_deinit(void);
int wifi_mesh_sta_disassoc(struct ieee80211_ioctl_req *req);
void pm_set_sleep_type(uint8_t type);
int wifi_sta_reg_rxcb(void *fn);
int wifi_ap_reg_rxcb(void *fn);
void misc_nvs_restore(void);
void wifi_nvs_restore(void);
void phy_set_most_tpw(int8_t power);
void hal_init_tx_pwr(void);
int esp_wifi_ipc_internal(wifi_ipc_config_t *cfg, bool sync);
void hal_mac_get_csi_filter(void *config);
void wifi_set_bss_color(int ifidx, bool enable, uint8_t color);
void hal_he_reset_muedca_timer(uint8_t ac);
void bss_color_set_collision_detection(uint8_t arg0, uint8_t arg1);
void bss_color_clear_collision_detection(void);
int ieee80211_itwt_setup(struct ieee80211_node *ni, void *config);
int ieee80211_itwt_teardown(struct ieee80211_node *ni, uint8_t flow_id);
int ieee80211_itwt_get_flow_id_status(void *status);
void pm_twt_set_config(void *config);
int ieee80211_btwt_teardown(struct ieee80211_node *ni, uint8_t id);
int ieee80211_get_btwt_info(uint8_t num, void *info);
int wifi_set_htc_omc(void *config);
int hal_enable_rx_statistics(bool enable, bool mu);
int esp_test_get_rx_statistics(uint8_t rate, void *stats);
int esp_test_clr_rx_statistics(uint8_t rate);
int esp_test_get_rx_mu_statistics(void *stats);
int esp_test_clr_rx_mu_statistics(void);
int hal_enable_tx_statistics(uint8_t aci, bool enable);
int esp_test_get_tx_tb_statistics(uint8_t aci, void *stats);
int esp_test_clr_tx_tb_statistics(uint8_t aci);
int esp_test_get_tx_statistics(uint8_t aci, void *stats, void *arg2);
int esp_test_clr_tx_statistics(uint8_t aci);
int ftm_start_initiator_local(void *config);
int offchan_action_tx_req(void *req, uint8_t arg1);
void pm_register_connectionless_wake_window(void *config);
void pm_unregister_connectionless_wake_window(void *config);
void pm_connectionless_module_set_wake_interval(uint16_t interval);
void pm_wake_up(void);
void pm_wake_done(void);
int pm_coex_pwr_configure(bool enable);
void pm_on_coex_start(void);
void pm_coex_schm_process(void);
void pm_on_sample_beacon(void);
void pm_tbtt_quick_wake_configure(bool enable);
int ieee80211_vnd_mesh_quick_set(void *arg0, void *arg1);
int ieee80211_vnd_mesh_quick_get(void *arg0, void *arg1);
int ieee80211_mesh_quick_init(void *arg0, void *arg1, bool arg2);
int esf_buf_setup_for_mesh(void);
int ieee80211_mesh_quick_deinit(void *arg0);
void mesh_set_parent_monitor_config(void *config);
void mesh_get_parent_monitor_config(void *config);
void mesh_set_parent_candidate(void *arg0, uint32_t arg1, uint32_t arg2);
void mesh_clear_parent_candidate(void);
void mesh_get_parent_candidate(void *candidate);
void mesh_set_rssi_threshold(void *threshold);
void mesh_get_rssi_threshold(void *threshold);
int ieee80211_vnd_mesh_roots_set(uint32_t type, void *ie, uint8_t len);
int ieee80211_vnd_mesh_roots_get(uint32_t type, void *ie, uint8_t len);
void mesh_set_ie_crypto_config(struct mesh_ie_crypto_config *config);
struct chm_chan *chm_get_current_channel(void);
struct chm_chan *chm_get_home_channel(void);
void chm_set_home_channel(struct chm_chan *chan);
void chm_set_current_channel(const struct chm_chan *chan);
int cnx_softap_csa(struct chm_chan *chan, int arg);
extern struct scan_ctx gScanStruct;
void chm_set_snd_chan(struct chm_chan *chan);
uint8_t chm_get_current_band(void);
bool wifi_check_chan_param(uint8_t primary, wifi_second_chan_t second);
int ieee80211_ifattach(void);
void ieee80211_output_init(void);
void ieee80211_cnx_attach(void);
bool ieee80211_pm_tx_null_process(bool sleep, bool mcs, uint32_t arg2);
void ieee80211_timer_do_process(void *arg);
int ieee80211_public_action_send_mesh_awake(uint32_t arg1, uint32_t arg2, uint32_t arg3);
int hostap_ht_operation_update(struct ieee80211vap *vap);
void ieee80211_empty_txq(int ifx);
void scan_flush_all_tx_buf(int arg);
static void wifi_set_rmac_timer(uint8_t hours);
int wifi_sta_change_mac_internal(const uint8_t *mac, bool clear_pmk);
int ieee80211_sta_connect(void);
static bool is_valid_sta_mac(const uint8_t *mac);
void wifi_get_rand_macaddr(uint8_t *mac);
void wifi_check_and_handle_rmac_timer_pending(void);
static void wifi_sta_set_random_macaddr(void);
bool ieee80211_phy_2nd_chan_is_valid(wifi_second_chan_t second);
int _do_wifi_stop(uint8_t mode);
int _do_wifi_start(uint8_t mode);
void clear_bss_queue(void);
void *ieee80211_regdomain_get_country(void);
int ieee80211_btwt_setup(struct ieee80211_node *ni, void *config);
static int _do_wifi_disconnect(void);
void wifi_hw_start(uint8_t mode);
void wifi_hw_stop(uint8_t mode);
void wifi_reset_mac(void);
void chm_init(struct ieee80211com *ic);
void chm_deinit(void);
void pm_noise_check_disable(void);
bool pm_is_sleeping(void);
void pm_disconnected_stop(void);
int wifi_api_lock(void);
int wifi_api_unlock(void);
int wifi_get_init_state(void);
bool wifi_is_stop_in_progress(void);
void cnx_clear_blacklist(void);
void cnx_remove_all_rc(void);
int cnx_get_authtype_strength(uint8_t authmode);
bool sta_is_wpa3_enabled(void);
int hexstr2bin(const char *hex, uint8_t *buf, size_t len);
uint8_t ieee80211_regdomain_ap_max_chan(int arg);
const char *band2str(int band);
void wifi_set_default_ssid(void);
bool is_off_channel(void);
struct esf_buf *ieee80211_getmgtframe(uint8_t **frm, int headroom, int pktlen);
int ieee80211_mgmt_output(struct ieee80211_node *ni, struct esf_buf *eb, int type);
void ieee80211_scan_deattach(void);
void ieee80211_scan_attach(struct ieee80211com *ic);
int ieee80211_regdomain_get_country_info(const char *cc, wifi_country_t *country, uint8_t *max_chan);
void pm_noise_check_enable(void);
void pm_disconnected_start(void);
int esp_wifi_get_mode(wifi_mode_t *mode);
int wifi_copy_ap_record(wifi_ap_record_t *record, struct scan_bss *bss);
uint16_t scan_get_apnum(void);
void wifi_nvs_reset_current_ap_info(void);
bool ieee80211_regdomain_check_ap_channel(uint8_t chan);
bool ieee80211_regdomain_check_channel(uint8_t chan);
uint8_t ieee80211_regdomain_ap_min_chan(int arg);
void ieee80211_adjust_2nd_chan(void);
void pm_mac_wakeup(void);
void pm_mac_sleep(void);
bool ieee80211_is_40mhz_valid_bw(int arg);
void scan_reset_default_app_params(void);
int wifi_sta_set_scan_default_params(void *params);
void ieee80211_ht_attach(struct ieee80211vap *vap);
void ieee80211_ht_deattach(struct ieee80211vap *vap);
void ieee80211_he_attach(struct ieee80211vap *vap);
void ieee80211_he_deattach(struct ieee80211vap *vap);
int ieee80211_set_phy_bw(uint8_t ifx, wifi_bandwidth_t bw, int band);
void ieee80211_protocol_attach(struct ieee80211vap *vap, int band, uint32_t phymode);
int itwt_probe_timeout_fn(void *arg);
int ieee80211_send_probereq(struct ieee80211_node *ni, const uint8_t *source, const uint8_t *destination,
                            const uint8_t *bssid, const uint8_t *ssid, uint8_t ssid_len, uint32_t tx_cb_id,
                            uint32_t arg7);
int wifi_station_start(const uint8_t *mac);
int wifi_mode_set(uint8_t mode);
void ieee80211_update_phy_country(void);
bool wifi_nvs_compare_cfg_diff(unsigned index, const void *value);
void ieee80211_action_vendor_reset_seq_state(void);
bool ieee80211_espnow_get_init_flag(void);
void ant_dft_cfg(bool ant1);
void ant_wifitx_cfg(uint8_t ant0, uint8_t ant1);
void ant_wifirx_cfg(bool enable_auto, uint8_t ant0, uint8_t ant1);
void itwt_stop_process(void);
int cnx_sta_connect_cmd(uint8_t channel);
int ieee80211_set_phy_mode(uint8_t ifx, wifi_band_t band, uint32_t phymode, uint8_t lowrate);
void wDev_Set_Beacon_Int(uint32_t interval);
static int wifi_station_set_config_local_2(wifi_sta_config_t *sta, uint8_t idx, bool commit);
static int wifi_sta_config_check(wifi_sta_config_t *sta);

static bool s_wps_start;
static bool s_wpa2_start;
static bool s_rmac_was_enabled;
void *s_wifi_task_hdl;
void *mac_list_lock;
struct wifi_menuconfig g_wifi_menuconfig;
int map_assoc_expire = 10;
bool g_mesh_root_conflicts_allowed = true;
static uint8_t mesh_router_bssid[6];
int wifi_ioctl_ht2040_get(uint8_t *enable);
int wifi_ioctl_ht2040_set(const bool *cfg);

struct ieee80211_ioctl_entry s_ioctl_table[WIFI_IOCTL_MAX] = {
    { 1, (int (*)(void *))wifi_ioctl_ht2040_set },
    { 2, (int (*)(void *))wifi_ioctl_ht2040_get },
    { 3, NULL },
};
bool g_mac_sleep_en;
bool g_rmac_scan_saved;
uint8_t g_rmac_scan_saved_mac[6];
ETSTimer itwt_probe_timer;
static void (*g_rmac_original_scan_cb)(void *arg, int status);

int ieee80211_ioctl_process(struct ieee80211_ioctl_req *req);

static int wifi_wps_stop(void *arg)
{
    s_wps_start = false;
    return 0;
}

static int wifi_wps_start(void *arg)
{
    s_wps_start = true;
    return 0;
}

int wifi_ioctl_ht2040_get(uint8_t *enable)
{
    *enable = g_ic.word580 & IC_HT2040_COEX;
    return 0;
}

static bool wifi_pmk_is_valid(const uint8_t *pmk)
{
    uint8_t invalid[32];

    memset(invalid, 0xff, sizeof(invalid));
    return memcmp(invalid, pmk, sizeof(invalid)) != 0;
}

int ieee80211_ioctl_process(struct ieee80211_ioctl_req *req)
{
    int ret;

    if (!req) {
        IOCTL_LOGE(168, LOG_IOCTL, "ioctl_process: invalid arg");
        ret = ESP_ERR_INVALID_ARG;
        goto done;
    }

    ret = -1;
    if (req->cmd > WIFI_IOCTL_GET_PARTIAL_RU_MAX_TXPWR || !req->process)
        goto done;

    if (!g_ic.ic_mesh || g_mesh_is_root ||
        ((req->cmd < 52 || req->cmd > 54) && (req->cmd < 57 || req->cmd > 81)))
        pm_wake_up();

    ret = req->process(req);

    if (!g_ic.ic_mesh || g_mesh_is_root ||
        ((req->cmd < 52 || req->cmd > 54) && (req->cmd < 57 || req->cmd > 81)))
        pm_wake_done();

done:
    req->arg.ret = ret;
    if (!(req->flags & 2)) {
        g_osi_funcs_p->_free(req);
    } else if ((req->flags & 3) == 3) {
        if (req->sem)
            g_osi_funcs_p->_semphr_give(req->sem);
        else
            IOCTL_LOGW(169, LOG_IOCTL, "ioctl_process: wifi thread sem NULL, potential bug, type=%d", req->cmd);
    }

    return ret;
}

void sta_set_rmac_restart(void *arg)
{
    ieee80211_timer_process(7, 34, 0);
}

static void wifi_set_rmac_timer(uint8_t hours)
{
    if (hours) {
        g_osi_funcs_p->_timer_disarm(g_ic.rmac_timer);
        g_osi_funcs_p->_timer_done(g_ic.rmac_timer);
        g_osi_funcs_p->_timer_setfn(g_ic.rmac_timer, sta_set_rmac_restart, NULL);
        g_osi_funcs_p->_timer_arm(g_ic.rmac_timer, hours * 3600000, false);
    } else {
        g_osi_funcs_p->_timer_disarm(g_ic.rmac_timer);
        g_osi_funcs_p->_timer_done(g_ic.rmac_timer);
    }
}

static bool wifi_phy_bw_is_valid(uint8_t ifx, wifi_bandwidth_t bw, wifi_band_t band)
{
    bool valid;

    if (ifx > WIFI_IF_AP)
        return false;

    if (bw != WIFI_BW20 && bw != WIFI_BW40)
        return false;

    if (ifx == WIFI_IF_STA) {
        if (g_wifi_nvs->mode != WIFI_MODE_STA && g_wifi_nvs->mode != WIFI_MODE_APSTA)
            return false;
    } else if (g_wifi_nvs->mode != WIFI_MODE_AP && g_wifi_nvs->mode != WIFI_MODE_APSTA) {
        return false;
    }

    switch (band) {
    case WIFI_BAND_2G:
        switch (ifx) {
        case WIFI_IF_AP:
            if (g_wifi_nvs->ap_phymode != WIFI_NVS_PHYMODE_11BGN && bw != WIFI_BW20)
                return false;
            break;
        default:
            if (g_wifi_nvs->sta_phymode != WIFI_NVS_PHYMODE_11BGN && bw != WIFI_BW20)
                return false;
            break;
        }
        break;
    default:
        switch (ifx) {
        case WIFI_IF_AP:
            if (g_wifi_nvs->ap_phymode_5g != WIFI_NVS_PHYMODE_11BGN && bw != WIFI_BW20)
                return false;
            break;
        default:
            if (g_wifi_nvs->sta_phymode_5g != WIFI_NVS_PHYMODE_11BGN && bw != WIFI_BW20)
                return false;
            break;
        }
        break;
    }

    valid = ieee80211_is_40mhz_valid_bw(1);
    if (valid)
        return valid;

    if (bw == WIFI_BW40) {
        IOCTL_LOGW(12, LOG_IOCTL, "bandwidth is not valid according to country");
        return false;
    }

    return true;
}

int wifi_ioctl_ht2040_set(const bool *cfg)
{
    bool enable = *cfg;

    if (enable) {
        IOCTL_LOGI(144, LOG_INIT, "enable ht2040 coex");
        g_ic.word580 |= IC_HT2040_COEX;
        cnx_start_obss_scan();
    } else {
        IOCTL_LOGI(145, LOG_INIT, "disable ht2040 coex");
        g_ic.word580 &= ~IC_HT2040_COEX;
        cnx_stop_obss_scan();
    }

    return 0;
}

static bool is_valid_sta_mac(const uint8_t *mac)
{
    int i;
    bool all_zero = true;
    bool all_ff = true;

    for (i = 0; i < 6; i++) {
        if (mac[i] != 0xff)
            all_ff = false;
        if (mac[i] != 0)
            all_zero = false;
    }

    if (all_ff || all_zero)
        return false;

    return !(mac[0] & 1);
}

void wifi_check_and_handle_rmac_timer_pending(void)
{
    int i;

    if (!g_ic.rmac_timer_pending)
        return;

    IOCTL_LOGD(2, LOG_CONN, "Handling deferred RMAC timer reset, invalidating all cached per-SSID MACs");
    for (i = 0; i < 5; i++)
        g_ic.rmac_valid[i] = false;
    wifi_set_rmac_timer(g_wifi_menuconfig.rmac_auto_reset_int);
    g_ic.rmac_timer_pending = false;
}

bool current_task_is_wifi_task(void)
{
    return g_osi_funcs_p->_task_get_current_task() == s_wifi_task_hdl;
}

__attribute__((weak)) int adc2_wifi_acquire(void)
{
    return 0;
}

__attribute__((weak)) int adc2_wifi_release(void)
{
    return 0;
}

int _do_wifi_start(uint8_t mode)
{
    struct wifi_nvs *nvs;
    uint8_t index;
    int ret;

    if (g_ic.byte498 != 1)
        return 0;

    ret = 0;
    if (mode == WIFI_MODE_STA || mode == WIFI_MODE_APSTA) {
        nvs = wifi_nvs_get();
        if (nvs->sta_ssid.len != 0 && nvs->sta_ssid.len != 0xffffffff) {
            index = nvs->sta_apsw[1];
            if (!wifi_pmk_is_valid(&nvs->sta_apinfo[index * WIFI_NVS_AP_INFO_LEN + WIFI_NVS_AP_INFO_PMK]))
                g_ic.sta_reset_nvs_pmk = 1;
            else
                g_ic.sta_reset_nvs_pmk = 0;
        }

        ret = wifi_station_start(g_ic.sta_macaddr);
        if (ret)
            IOCTL_LOGD(8, LOG_IOCTL, "sta start fail\n");
    }

    if (mode == WIFI_MODE_AP || mode == WIFI_MODE_APSTA) {
        if (net80211_funcs->_wifi_softap_start)
            ret = ((int (*)(void))net80211_funcs->_wifi_softap_start)();
        else
            ret = ESP_ERR_INVALID_ARG;

        if (ret)
            IOCTL_LOGD(9, LOG_IOCTL, "ap start fail\n");
    }

    return ret;
}

bool ieee80211_set_phy_2nd_chan(wifi_second_chan_t second)
{
    struct ieee80211vap *vap;

    g_wifi_nvs->ap_second_chan = second;
    vap = g_ic.ic_vap[NET80211_IF_AP];
    vap->iv_channel.second = second == WIFI_SECOND_CHAN_ABOVE ? 1 : 2;
    g_ic.byte540 = 1;
    return true;
}

bool ieee80211_phy_2nd_chan_is_valid(wifi_second_chan_t second)
{
    struct ieee80211vap *vap;
    struct ieee80211_node *ni;

    if (second != WIFI_SECOND_CHAN_ABOVE && second != WIFI_SECOND_CHAN_BELOW)
        return false;

    if (g_wifi_nvs->mode == WIFI_MODE_STA)
        return false;

    if (g_ic.ap_phymode != 3 || g_ic.ap_bandwidth == 1)
        return false;

    if (g_wifi_nvs->mode == WIFI_MODE_APSTA) {
        vap = g_ic.ic_vap[NET80211_IF_STA];
        if (vap && (ni = vap->iv_bss)) {
            if ((ni->ni_channel.second == WIFI_SECOND_CHAN_ABOVE && ni->ni_channel.chan >= 1 &&
                 ni->ni_channel.chan <= 9) ||
                (ni->ni_channel.second == WIFI_SECOND_CHAN_BELOW && ni->ni_channel.chan >= 5 &&
                 ni->ni_channel.chan <= 13)) {
                if (ni->ni_channel.second == WIFI_SECOND_CHAN_ABOVE && second == WIFI_SECOND_CHAN_BELOW)
                    return false;

                if (ni->ni_channel.second == WIFI_SECOND_CHAN_BELOW && second == WIFI_SECOND_CHAN_ABOVE)
                    return false;
            }
        }
    }

    return wifi_check_chan_param(g_wifi_nvs->ap_channel, second);
}

int ieee80211_set_phy_bw(uint8_t ifx, wifi_bandwidth_t bw, int band)
{
    struct ieee80211vap *ap = g_ic.ic_vap[NET80211_IF_AP];
    struct ieee80211vap *sta = g_ic.ic_vap[NET80211_IF_STA];
    uint8_t cur_band = chm_get_current_band();
    int ret;

    if (ifx == WIFI_IF_STA) {
        if (g_ic.sta_bandwidth != bw) {
            g_ic.sta_bandwidth = bw;
            if (cur_band == band)
                ieee80211_protocol_attach(sta, cur_band, g_ic.sta_phymode);
        }
    } else if (ifx == WIFI_IF_AP && g_ic.ap_bandwidth != bw) {
        g_ic.ap_bandwidth = bw;
        if (ap && cur_band == band) {
            if (bw == WIFI_BW40) {
                ieee80211_protocol_attach(ap, cur_band, g_ic.ap_phymode);
                if (sta && ((sta->iv_channel.second == WIFI_SECOND_CHAN_ABOVE &&
                             sta->iv_channel.chan >= 1 && sta->iv_channel.chan <= 9) ||
                            (sta->iv_channel.second == WIFI_SECOND_CHAN_BELOW &&
                             sta->iv_channel.chan >= 5 && sta->iv_channel.chan <= 13)))
                    ap->iv_channel.second = sta->iv_channel.second;
                else
                    chm_set_snd_chan(&ap->iv_channel);
            } else if (bw == WIFI_BW20) {
                ap->iv_channel.second = WIFI_SECOND_CHAN_NONE;
            }

            g_wifi_nvs->ap_second_chan = ap->iv_channel.second;
            ret = wifi_nvs_set(WIFI_NVS_AP_SECOND_CHAN, ap->iv_channel.second, g_ic.ic_storage == WIFI_STORAGE_FLASH);
            if (ret)
                return ret;

            ret = wifi_nvs_commit();
            if (ret)
                return ret;
        }
    }

    g_ic.byte540 = 1;
    return 0;
}

void ieee80211_protocol_attach(struct ieee80211vap *vap, int band, uint32_t phymode)
{
    if (!vap)
        return;

    ieee80211_phy_init(vap, band, phymode);
    if (phymode == WIFI_NVS_PHYMODE_11BGN) {
        ieee80211_ht_attach(vap);
        ieee80211_he_deattach(vap);
    } else if (phymode == WIFI_NVS_PHYMODE_11BGNAX) {
        ieee80211_ht_attach(vap);
        ieee80211_he_attach(vap);
    } else {
        ieee80211_ht_deattach(vap);
        ieee80211_he_deattach(vap);
        if (vap == g_ic.ic_vap[NET80211_IF_STA])
            ieee80211_set_phy_bw(WIFI_IF_STA, WIFI_BW20, band);
        else
            ieee80211_set_phy_bw(WIFI_IF_AP, WIFI_BW20, band);
    }
}

int ieee80211_set_phy_mode(uint8_t ifx, wifi_band_t band, uint32_t phymode, uint8_t lowrate)
{
    struct wifi_nvs *nvs = wifi_nvs_get();
    struct ieee80211vap *sta = g_ic.ic_vap[NET80211_IF_STA];
    struct ieee80211vap *ap = g_ic.ic_vap[NET80211_IF_AP];
    bool is_2g = band == WIFI_BAND_2G;
    wifi_band_t cur_band = chm_get_current_band();
    bool lowrate_changed = false;
    int ret;

    if (is_2g) {
        if (ifx == WIFI_IF_STA) {
            if (g_wifi_nvs->sta_lowrate != lowrate) {
                nvs->sta_lowrate = lowrate;
                wifi_nvs_set(WIFI_NVS_STA_LOWRATE, lowrate, g_ic.ic_storage == WIFI_STORAGE_FLASH);
                lowrate_changed = true;
            }
        } else if (ifx == WIFI_IF_AP && g_wifi_nvs->ap_lowrate != lowrate) {
            nvs->ap_lowrate = lowrate;
            wifi_nvs_set(WIFI_NVS_AP_LOWRATE, lowrate, g_ic.ic_storage == WIFI_STORAGE_FLASH);
            lowrate_changed = true;
        }
    }

    IOCTL_LOGI(13, LOG_INIT, "ifx:%d, phymode(new:%d, sta nvs: %d ap nvs: %d)", ifx, phymode,
               g_wifi_nvs->sta_phymode, g_wifi_nvs->ap_phymode);
    if (ifx == WIFI_IF_STA &&
        (g_wifi_nvs->sta_phymode != phymode || g_ic.sta_phymode != phymode || lowrate_changed)) {
        nvs->sta_phymode = phymode;
        g_ic.sta_phymode = phymode;
        if (sta)
            sta->iv_phymode = phymode;
        if (band == cur_band)
            ieee80211_protocol_attach(sta, band, phymode);
        ret = wifi_nvs_set(WIFI_NVS_STA_PHYMODE, nvs->sta_phymode, g_ic.ic_storage == WIFI_STORAGE_FLASH);
        if (ret)
            return ret;
    } else if (ifx == WIFI_IF_AP &&
               (g_wifi_nvs->ap_phymode != phymode || g_ic.ap_phymode != phymode || lowrate_changed)) {
        nvs->ap_phymode = phymode;
        g_ic.ap_phymode = phymode;
        if (ap)
            ap->iv_phymode = phymode;
        if (band == cur_band)
            ieee80211_protocol_attach(ap, band, phymode);
        ret = wifi_nvs_set(WIFI_NVS_AP_PHYMODE, nvs->ap_phymode, g_ic.ic_storage == WIFI_STORAGE_FLASH);
        if (ret)
            return ret;
    } else if (ifx == WIFI_IF_STA && wifi_nvs_compare_cfg_diff(WIFI_NVS_STA_PHYMODE, &phymode)) {
        nvs->sta_phymode = phymode;
        ret = wifi_nvs_set(WIFI_NVS_STA_PHYMODE, phymode, g_ic.ic_storage == WIFI_STORAGE_FLASH);
        if (ret)
            return ret;
    } else if (ifx == WIFI_IF_AP && wifi_nvs_compare_cfg_diff(WIFI_NVS_AP_PHYMODE, &phymode)) {
        nvs->ap_phymode = phymode;
        ret = wifi_nvs_set(WIFI_NVS_AP_PHYMODE, phymode, g_ic.ic_storage == WIFI_STORAGE_FLASH);
        if (ret)
            return ret;
    } else if (ifx == WIFI_IF_STA && wifi_nvs_compare_cfg_diff(WIFI_NVS_STA_LOWRATE, &lowrate)) {
        nvs->sta_lowrate = lowrate;
        wifi_nvs_set(WIFI_NVS_STA_LOWRATE, lowrate, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    } else if (ifx == WIFI_IF_AP && wifi_nvs_compare_cfg_diff(WIFI_NVS_AP_LOWRATE, &lowrate)) {
        nvs->ap_lowrate = lowrate;
        wifi_nvs_set(WIFI_NVS_AP_LOWRATE, lowrate, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    }

    g_ic.byte540 = 1;
    return wifi_nvs_commit();
}

int wifi_station_save_ap_channel(uint8_t channel)
{
    struct wifi_nvs *nvs = wifi_nvs_get();
    uint8_t index;
    int ret;

    nvs->sta_channel = channel;
    index = nvs->sta_apsw[1];
    ret = wifi_nvs_set(WIFI_NVS_STA_CHANNEL, channel, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;

    nvs->sta_apinfo[index * WIFI_NVS_AP_INFO_LEN + WIFI_NVS_AP_INFO_CHANNEL] = channel;
    ret = wifi_nvs_set(WIFI_NVS_STA_AP_INFO, (uint32_t)nvs->sta_apinfo, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;

    return wifi_nvs_commit();
}

__attribute__((weak)) int map_wifi_config_sae_pwe_to_supp(wifi_sae_pwe_method_t method)
{
    switch (method) {
    case WPA3_SAE_PWE_UNSPECIFIED:
        return SAE_PWE_BOTH;
    case WPA3_SAE_PWE_HUNT_AND_PECK:
        return SAE_PWE_HUNT_AND_PECK;
    case WPA3_SAE_PWE_HASH_TO_ELEMENT:
        return SAE_PWE_HASH_TO_ELEMENT;
    case WPA3_SAE_PWE_BOTH:
        return SAE_PWE_BOTH;
    default:
        return -1;
    }
}

static int wifi_sta_config_check(wifi_sta_config_t *sta)
{
    if (map_wifi_config_sae_pwe_to_supp(sta->sae_pwe_h2e) == -1) {
        IOCTL_LOGE(30, WIFI_LOG_SUBMODULE(0) | WIFI_LOG_SUBMODULE(1), "Config sae_pwe value is invalid , %d",
                   sta->sae_pwe_h2e);
        return ESP_ERR_INVALID_ARG;
    }

    if (sta->threshold.rssi >= 0)
        sta->threshold.rssi = -127;
    if (!sta->listen_interval)
        sta->listen_interval = 3;
    if (!sta->he_dcm_set) {
        sta->he_dcm_max_constellation_tx = 3;
        sta->he_dcm_max_constellation_rx = 3;
    }

    if (sta->threshold.authmode > WIFI_AUTH_WPA_ENTERPRISE || sta->threshold.authmode == WIFI_AUTH_DUMMY_1 ||
        sta->threshold.authmode == WIFI_AUTH_DUMMY_2) {
        IOCTL_LOGE(31, WIFI_LOG_SUBMODULE(0) | WIFI_LOG_SUBMODULE(1),
                   "Config authmode threshold is invalid or reserved, %d", sta->threshold.authmode);
        return ESP_ERR_INVALID_ARG;
    }

    if (strlen((char *)sta->password) >= 8 && sta->threshold.authmode == WIFI_AUTH_OPEN) {
        IOCTL_LOGW(32, LOG_IOCTL,
                   "Password length matches WPA2 standards, authmode threshold changes from OPEN to WPA2");
        sta->threshold.authmode = WIFI_AUTH_WPA2_PSK;
    }

    if (!sta->password[0] && sta->threshold.authmode != WIFI_AUTH_OPEN && sta->threshold.authmode != WIFI_AUTH_OWE &&
        sta->threshold.authmode != WIFI_AUTH_DPP)
        IOCTL_LOGW(33, LOG_IOCTL,
                   "Password length is zero, but authmode threshold is %d, making it impossible to connect to an AP "
                   "with authmode OPEN",
                   sta->threshold.authmode);

    if (sta->owe_enabled && (sta->password[0] || cnx_get_authtype_strength(sta->threshold.authmode) >
                                                     cnx_get_authtype_strength(WIFI_AUTH_OWE)))
        IOCTL_LOGW(34, LOG_IOCTL,
                   "OWE is enabled, but authmode threshold is %d or password length is %d, making it impossible to "
                   "connect to an AP with authmode OWE",
                   sta->threshold.authmode, strlen((char *)sta->password));

    if (sta->mbo_enabled) {
        sta->rm_enabled = 1;
        sta->btm_enabled = 1;
    }
    if (!sta->pmf_cfg.capable)
        sta->pmf_cfg.capable = true;

    if (!sta_is_wpa3_enabled() && !sta->disable_wpa3_compatible_mode) {
        sta->disable_wpa3_compatible_mode = 1;
        IOCTL_LOGD(35, LOG_CONN, "WPA3 Disabled for station, disabling wpa3 compatible mode");
    }

    return 0;
}

static int wifi_station_set_config_local_2(wifi_sta_config_t *sta, uint8_t idx, bool commit)
{
    struct wifi_nvs *nvs = wifi_nvs_get();
    struct wifi_stored_ap *rec;
    size_t len = strnlen((char *)sta->ssid, sizeof(sta->ssid));
    int ret;

    if (len > sizeof(sta->ssid))
        len = sizeof(sta->ssid);
    nvs->sta_ssid.len = len;
    memcpy(nvs->sta_ssid.ssid, sta->ssid, sizeof(sta->ssid));
    memcpy(nvs->sta_password, sta->password, sizeof(sta->password));
    nvs->sta_password[64] = 0;
    ret = wifi_nvs_set(1, (uint32_t)&nvs->sta_ssid, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;

    ret = wifi_nvs_set(3, (uint32_t)nvs->sta_password, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;

    if (sta->bssid_set) {
        nvs->sta_bssid_set = 1;
        memcpy(nvs->sta_bssid, sta->bssid, sizeof(sta->bssid));
        ret = wifi_nvs_set(7, 1, g_ic.ic_storage == WIFI_STORAGE_FLASH);
        if (ret)
            return ret;
        ret = wifi_nvs_set(8, (uint32_t)nvs->sta_bssid, g_ic.ic_storage == WIFI_STORAGE_FLASH);
        if (ret)
            return ret;
    } else {
        nvs->sta_bssid_set = 0;
        ret = wifi_nvs_set(7, 0, g_ic.ic_storage == WIFI_STORAGE_FLASH);
        if (ret)
            return ret;
    }

    nvs->sta_listen_interval = sta->listen_interval;
    ret = wifi_nvs_set(9, nvs->sta_listen_interval, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;
    nvs->sta_channel = sta->channel;
    ret = wifi_nvs_set(WIFI_NVS_STA_CHANNEL, nvs->sta_channel, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;
    nvs->sta_scan_method = sta->scan_method != WIFI_FAST_SCAN;
    ret = wifi_nvs_set(14, nvs->sta_scan_method, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;
    nvs->sta_sort_method = sta->sort_method != WIFI_CONNECT_AP_BY_SIGNAL;
    ret = wifi_nvs_set(15, nvs->sta_sort_method, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;
    nvs->sta_minrssi = sta->threshold.rssi;
    ret = wifi_nvs_set(16, nvs->sta_minrssi, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;
    if (!sta->owe_enabled && sta->threshold.authmode == WIFI_AUTH_OWE)
        IOCTL_LOGW(14, LOG_IOCTL, "OWE is not enabled but threshold is set as WIFI_AUTH_OWE");
    if (sta->threshold.authmode == WIFI_AUTH_DUMMY_1 || sta->threshold.authmode == WIFI_AUTH_DUMMY_2)
        sta->threshold.authmode = WIFI_AUTH_WPA3_PSK;
    nvs->sta_minauth = sta->threshold.authmode;
    ret = wifi_nvs_set(17, nvs->sta_minauth, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;
    nvs->sta_apsw[1] = idx;
    ret = wifi_nvs_set(12, (uint32_t)nvs->sta_apsw, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;
    nvs->sta_pmf_capable = 1;
    ret = wifi_nvs_set(18, nvs->sta_pmf_capable, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;
    nvs->sta_pmf_required = sta->pmf_cfg.required;
    ret = wifi_nvs_set(19, nvs->sta_pmf_required, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;
    nvs->sta_rrm_enabled = sta->rm_enabled;
    ret = wifi_nvs_set(21, nvs->sta_rrm_enabled, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;
    nvs->sta_btm_enabled = sta->btm_enabled;
    ret = wifi_nvs_set(20, nvs->sta_btm_enabled, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;
    nvs->sta_mbo_enabled = sta->mbo_enabled;
    ret = wifi_nvs_set(22, nvs->sta_mbo_enabled, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;
    nvs->sta_ft = sta->ft_enabled;
    ret = wifi_nvs_set(40, nvs->sta_ft, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;
    nvs->sta_owe = sta->owe_enabled;
    ret = wifi_nvs_set(41, nvs->sta_owe, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;
    nvs->sta_bss_retry = sta->failure_retry_cnt;
    ret = wifi_nvs_set(45, nvs->sta_bss_retry, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;
    nvs->sta_transition_disable = sta->transition_disable;
    ret = wifi_nvs_set(42, nvs->sta_transition_disable, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;
    nvs->sta_wpa3_com_d = sta->disable_wpa3_compatible_mode;
    ret = wifi_nvs_set(87, nvs->sta_wpa3_com_d, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;
    nvs->sta_sae_h2e = map_wifi_config_sae_pwe_to_supp(sta->sae_pwe_h2e);
    ret = wifi_nvs_set(43, nvs->sta_sae_h2e, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;
    nvs->sta_sae_pk_mode = sta->sae_pk_mode;
    ret = wifi_nvs_set(44, nvs->sta_sae_pk_mode, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;
    memcpy(nvs->sta_sae_h2e_id, sta->sae_h2e_identifier, sizeof(nvs->sta_sae_h2e_id));
    ret = wifi_nvs_set(55, (uint32_t)nvs->sta_sae_h2e_id, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;

    nvs->sta_he_dcm = sta->he_dcm_set;
    nvs->byte1098 = sta->he_dcm_max_constellation_tx;
    nvs->byte1099 = sta->he_dcm_max_constellation_rx;
    nvs->he_mcs9 = sta->he_mcs9_enabled;
    nvs->su_bmfmee_disabled = sta->he_su_beamformee_disabled;
    nvs->byte1102 = sta->he_trig_su_bmforming_feedback_disabled;
    nvs->byte1103 = sta->he_trig_mu_bmforming_partial_feedback_disabled;
    nvs->byte1104 = sta->he_trig_cqi_feedback_disabled;
    if ((ret = wifi_nvs_set(47, nvs->sta_he_dcm, g_ic.ic_storage == WIFI_STORAGE_FLASH)) ||
        (ret = wifi_nvs_set(48, nvs->byte1098, g_ic.ic_storage == WIFI_STORAGE_FLASH)) ||
        (ret = wifi_nvs_set(49, nvs->byte1099, g_ic.ic_storage == WIFI_STORAGE_FLASH)) ||
        (ret = wifi_nvs_set(50, nvs->he_mcs9, g_ic.ic_storage == WIFI_STORAGE_FLASH)) ||
        (ret = wifi_nvs_set(51, nvs->su_bmfmee_disabled, g_ic.ic_storage == WIFI_STORAGE_FLASH)) ||
        (ret = wifi_nvs_set(52, nvs->byte1102, g_ic.ic_storage == WIFI_STORAGE_FLASH)) ||
        (ret = wifi_nvs_set(53, nvs->byte1103, g_ic.ic_storage == WIFI_STORAGE_FLASH)) ||
        (ret = wifi_nvs_set(54, nvs->byte1104, g_ic.ic_storage == WIFI_STORAGE_FLASH)))
        return ret;

    if (sta->owe_enabled && sta->threshold.authmode == WIFI_AUTH_OPEN) {
        nvs->sta_scan_method = 1;
        ret = wifi_nvs_set(14, nvs->sta_scan_method, g_ic.ic_storage == WIFI_STORAGE_FLASH);
        if (ret)
            return ret;
    }

    rec = &nvs->sta_ap_records[idx];
    if (rec->ssid.len > 0 &&
        (rec->ssid.len != nvs->sta_ssid.len || memcmp(rec->ssid.ssid, nvs->sta_ssid.ssid, rec->ssid.len))) {
        g_ic.rmac_valid[idx] = false;
        IOCTL_LOGD(15, LOG_IOCTL, "Invalidating rmac at slot %d (SSID changed)", idx);
    }
    memcpy(rec->ssid.ssid, nvs->sta_ssid.ssid, sizeof(rec->ssid.ssid));
    rec->ssid.len = nvs->sta_ssid.len;
    memcpy(rec->password, nvs->sta_password, sizeof(rec->password));
    if (nvs->sta_bssid_set) {
        rec->bssid_set = 1;
        memcpy(rec->bssid, nvs->sta_bssid, sizeof(rec->bssid));
    } else {
        rec->bssid_set = 0;
    }
    if (g_ic.sta_reset_nvs_pmk == 1)
        memset(rec->pmk, 0xff, sizeof(rec->pmk));
    ret = wifi_nvs_set(13, (uint32_t)nvs->sta_ap_records, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;

    if (commit)
        return wifi_nvs_commit();

    return 0;
}

int wifi_sta_change_mac_internal(const uint8_t *mac, bool clear_pmk)
{
    struct cnx_word5216 *cur;
    int i;

    if (!mac)
        return ESP_ERR_INVALID_ARG;

    if (clear_pmk) {
        cur = g_cnxMgr.word5216;
        g_ic.sta_reset_nvs_pmk = 1;
        ieee80211_action_vendor_reset_seq_state();
        if (cur) {
            for (i = 0; i < 18; i++)
                cur->half174[i] = g_osi_funcs_p->_rand();
        }
        IOCTL_LOGD(26, LOG_CONN, "Cleared driver PMK due to MAC change");
    }

    if (g_ic.ic_wifi_state > WIFI_STATE_INIT) {
        memcpy(g_ic.sta_macaddr, mac, 6);
        ic_set_mac(WIFI_IF_STA, g_ic.sta_macaddr);
        IOCTL_LOGD(27, LOG_CONN, "Changed STA MAC to %02x:%02x:%02x:%02x:%02x:%02x", mac[0], mac[1], mac[2], mac[3],
                   mac[4], mac[5]);
    } else {
        memcpy(g_ic.sta_macaddr, mac, 6);
        IOCTL_LOGD(28, LOG_CONN, "Set STA MAC (not started yet): %02x:%02x:%02x:%02x:%02x:%02x", mac[0], mac[1],
                   mac[2], mac[3], mac[4], mac[5]);
    }

    return 0;
}

void wifi_scan_restore_random_mac(void)
{
    struct ieee80211vap *vap;

    if (!g_rmac_scan_saved)
        return;

    vap = g_ic.ic_vap[NET80211_IF_STA];
    if (vap && (ieee80211_sta_is_connected() || vap->byte320 == 1 || vap->iv_state)) {
        IOCTL_LOGD(3, LOG_CONN, "Scan done but connection active (state=%d, status=%d), skip MAC restore",
                   vap->iv_state, vap->byte320);
        return;
    }

    wifi_sta_change_mac_internal(g_rmac_scan_saved_mac, false);
    IOCTL_LOGD(4, LOG_CONN, "Restored MAC after scan: %02x:%02x:%02x:%02x:%02x:%02x", g_rmac_scan_saved_mac[0],
               g_rmac_scan_saved_mac[1], g_rmac_scan_saved_mac[2], g_rmac_scan_saved_mac[3], g_rmac_scan_saved_mac[4],
               g_rmac_scan_saved_mac[5]);
    if (g_wifi_menuconfig.privacy_enhancements && !g_ic.ic_mesh)
        wifi_check_and_handle_rmac_timer_pending();
    g_rmac_scan_saved = false;
}

static void scan_done_restore_mac_wrapper(void *arg, int status)
{
    void (*cb)(void *arg, int status);

    wifi_scan_restore_random_mac();
    cb = g_rmac_original_scan_cb;
    if (cb) {
        g_rmac_original_scan_cb = NULL;
        cb(arg, status);
    }
}

int _do_wifi_stop(uint8_t mode)
{
    int ret = 0;
    int i;

    if (g_ic.byte498 != 1)
        return 0;

    if (mode == WIFI_MODE_STA || mode == WIFI_MODE_APSTA) {
        if (g_wifi_menuconfig.privacy_enhancements && !g_ic.ic_mesh) {
            g_osi_funcs_p->_timer_disarm(g_ic.rmac_timer);
            g_osi_funcs_p->_timer_done(g_ic.rmac_timer);
            if (g_rmac_scan_saved && g_rmac_original_scan_cb) {
                IOCTL_LOGD(5, LOG_SCAN, "Stop during scan, firing user callback with FAIL");
                wifi_sta_change_mac_internal(g_rmac_scan_saved_mac, false);
                g_rmac_original_scan_cb(NULL, 1);
            }
            g_rmac_scan_saved = false;
            g_rmac_original_scan_cb = NULL;
            ieee80211_action_vendor_reset_seq_state();
            for (i = 0; i < 5; i++) {
                memset(g_ic.rmac_macaddr[i], 0, sizeof(g_ic.rmac_macaddr[i]));
                g_ic.rmac_valid[i] = false;
            }
            g_ic.rmac_timer_pending = false;
        }

        ret = wifi_station_stop();
        if (ret)
            IOCTL_LOGD(6, LOG_IOCTL, "sta stop fail\n");
    }

    if (mode == WIFI_MODE_AP || mode == WIFI_MODE_APSTA) {
        if (net80211_funcs->_wifi_softap_stop)
            ret = ((int (*)(void))net80211_funcs->_wifi_softap_stop)();
        else
            ret = ESP_ERR_INVALID_ARG;

        if (ret)
            IOCTL_LOGD(7, LOG_IOCTL, "ap stop fail\n");
    }

    return ret;
}

int wifi_set_phy_2nd_chan_process(struct ieee80211_ioctl_req *req)
{
    wifi_second_chan_t second = req->byte8;
    bool ret = ieee80211_phy_2nd_chan_is_valid(second);

    if (ret) {
        wifi_second_chan_t cur = g_wifi_nvs->ap_second_chan;

        if (cur != second) {
            _do_wifi_stop(WIFI_MODE_AP);
            ret = ieee80211_set_phy_2nd_chan(second);
            _do_wifi_start(WIFI_MODE_AP);
        }
    }

    return ret;
}

static void wifi_stop_old_mode(uint8_t old_mode, uint8_t new_mode)
{
    s_wifi_stop_in_progress = true;

    if ((old_mode == WIFI_MODE_STA || old_mode == WIFI_MODE_APSTA) &&
        !(new_mode == WIFI_MODE_STA || new_mode == WIFI_MODE_APSTA))
        _do_wifi_stop(WIFI_MODE_STA);

    if ((old_mode == WIFI_MODE_AP || old_mode == WIFI_MODE_APSTA) &&
        !(new_mode == WIFI_MODE_AP || new_mode == WIFI_MODE_APSTA))
        _do_wifi_stop(WIFI_MODE_AP);

    s_wifi_stop_in_progress = false;
}

int wifi_sta_restore_default_mac(void)
{
    uint8_t mac[6];
    int i;

    if (g_wifi_nvs->mode != WIFI_MODE_STA && g_wifi_nvs->mode != WIFI_MODE_APSTA) {
        IOCTL_LOGE(18, LOG_CONN, "Reset random mac address is only possible in station mode.");
        return ESP_ERR_WIFI_MODE;
    }

    g_osi_funcs_p->_read_mac(mac, 0);
    wifi_sta_change_mac_internal(mac, true);
    wifi_nvs_reset_current_ap_info();
    for (i = 0; i < 5; i++)
        g_ic.rmac_valid[i] = false;
    IOCTL_LOGI(19, LOG_SCAN, "Restored default MAC: %02x:%02x:%02x:%02x:%02x:%02x", mac[0], mac[1], mac[2], mac[3],
               mac[4], mac[5]);
    return 0;
}

int ieee80211_sta_connect(void)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_STA];
    struct wifi_nvs *nvs;
    int ret;

    if (!vap) {
        IOCTL_LOGD(36, LOG_CONN, "sta is null");
        return ESP_ERR_WIFI_CONN;
    }

    if (vap->byte320 == 1) {
        IOCTL_LOGE(37, LOG_CONN, "sta is connecting, return error");
        return ESP_ERR_WIFI_CONN;
    }

    if (vap->byte320 == 5) {
        IOCTL_LOGW(38, LOG_CONN, "sta is connected, disconnect before connecting to new ap");
        return 0;
    }

    pm_wake_up();
    IOCTL_LOGD(39, LOG_CONN, "connect status %d -> %d", g_ic.ic_vap[NET80211_IF_STA]->byte320, 0);
    g_ic.ic_vap[NET80211_IF_STA]->byte320 = 0;

    nvs = g_wifi_nvs;
    if (nvs->sta_ssid.len != 0 && nvs->sta_ssid.len != 0xffffffff) {
        if (!g_ic.ic_mesh || g_mesh_is_root || nvs->sta_channel > 14)
            ret = cnx_sta_connect_cmd(0);
        else
            ret = cnx_sta_connect_cmd(nvs->sta_channel);

        if (ret)
            pm_wake_done();

        return ret;
    }

    pm_wake_done();
    IOCTL_LOGD(40, LOG_CONN, "sta_connect: invalid ssid");
    return ESP_ERR_WIFI_SSID;
}

int ieee80211_sta_disconnect(void)
{
    if (!g_ic.ic_vap[NET80211_IF_STA])
        return ESP_ERR_WIFI_CONN;

    if (g_wifi_menuconfig.privacy_enhancements && !g_ic.ic_mesh)
        wifi_check_and_handle_rmac_timer_pending();

    pm_wake_up();
    scan_cancel();
    if (g_ic.ic_vap[NET80211_IF_STA]->iv_state) {
        ieee80211_sta_new_state(&g_ic, 0, 0);
        pm_wake_done();
        return 0;
    }

    g_osi_funcs_p->_timer_disarm(&g_ic.ic_vap[NET80211_IF_STA]->iv_mgt_timer);
    g_osi_funcs_p->_timer_done(&g_ic.ic_vap[NET80211_IF_STA]->iv_mgt_timer);
    g_osi_funcs_p->_timer_disarm(g_ic.ic_vap[NET80211_IF_STA]->timer24);
    g_osi_funcs_p->_timer_done(g_ic.ic_vap[NET80211_IF_STA]->timer24);
    g_osi_funcs_p->_timer_disarm(g_cnxMgr.timer5236);
    g_osi_funcs_p->_timer_done(g_cnxMgr.timer5236);
    itwt_stop_process();
    pm_wake_done();
    return g_ic.ic_mesh ? -1 : 0;
}

static int _do_wifi_disconnect(void)
{
    struct wifi_nvs *nvs = g_wifi_nvs;
    wifi_event_sta_disconnected_t event;
    struct ieee80211vap *vap;
    void *mesh = g_ic.ic_mesh;
    int ret;

    if (nvs->mode != WIFI_MODE_STA && nvs->mode != WIFI_MODE_APSTA)
        return mesh ? ESP_FAIL : ESP_OK;

    ieee80211_empty_txq(NET80211_IF_STA);
    vap = g_ic.ic_vap[NET80211_IF_STA];
    if (!vap->iv_state && vap->byte320) {
        IOCTL_LOGD(41, LOG_CONN, "connect status %d -> %d", vap->byte320, 0);
        g_ic.ic_vap[NET80211_IF_STA]->byte320 = 0;
        if (!g_ic.ic_mesh) {
            event.rssi = -128;
            memset(event.bssid, 0, sizeof(event.bssid));
            memcpy(event.ssid, nvs->sta_ssid.ssid, sizeof(event.ssid));
            event.ssid_len = nvs->sta_ssid.len;
            event.reason = WIFI_REASON_STA_LEAVING;
            IOCTL_LOGD(42, LOG_INIT | LOG_CONN, "Send disconnect event, disconnect during connect, reason=%d",
                       WIFI_REASON_STA_LEAVING);
            wifi_event_post(WIFI_EVENT_STA_DISCONNECTED, &event, sizeof(event));
        }
    }

    ret = ieee80211_sta_disconnect();
    IOCTL_LOGD(43, LOG_CONN | LOG_SCAN, "filter: set rx policy=%d", 7);
    wifi_set_rx_policy(7);
    if (g_ic.ic_mesh)
        return ret ? ESP_FAIL : ESP_OK;

    return 0;
}

int ieee80211_sta_scan(void *arg0, void *arg1)
{
    if (!g_ic.ic_vap[NET80211_IF_STA])
        return -1;

    scannum = 0;
    return cnx_sta_scan_cmd(arg0, arg1, &g_ic.bss_queue);
}

int wifi_set_vnd_ie_process(struct ieee80211_ioctl_req *req)
{
    uint8_t type = req->byte9;
    uint8_t enable = req->byte8;
    uint8_t index = req->byte10;
    const vendor_ie_data_t *data = req->arg.ptr;

    if (type > WIFI_VND_IE_TYPE_ASSOC_RESP || index > 1)
        return ESP_ERR_INVALID_ARG;

    if (enable) {
        struct wifi_vendor_ie **entry;
        size_t len;

        if (!data || data->element_id != WIFI_VENDOR_IE_ELEMENT_ID || data->length < 4)
            return ESP_ERR_INVALID_ARG;

        entry = &g_ic.ic_vendor_ie[type][index];
        if (*entry) {
            IOCTL_LOGE(130, LOG_IOCTL, "the vendor ie has been setted, clear it before setting again");
            return ESP_ERR_INVALID_ARG;
        }

        *entry = g_osi_funcs_p->_wifi_malloc(sizeof(**entry));
        if (!*entry)
            return ESP_ERR_INVALID_ARG;

        (*entry)->type = type;
        len = data->length + 2;
        (*entry)->data = g_osi_funcs_p->_wifi_malloc(len);
        if (!(*entry)->data) {
            g_osi_funcs_p->_free(*entry);
            *entry = NULL;
            return ESP_ERR_NO_MEM;
        }
        memcpy((*entry)->data, data, len);
        (*entry)->len = len;
    } else {
        if (!g_ic.ic_vendor_ie[type][index])
            return ESP_OK;

        if (g_ic.ic_vendor_ie[type][index]->data)
            g_osi_funcs_p->_free(g_ic.ic_vendor_ie[type][index]->data);
        g_osi_funcs_p->_free(g_ic.ic_vendor_ie[type][index]);
        g_ic.ic_vendor_ie[type][index] = NULL;
    }

    if (type == WIFI_VND_IE_TYPE_BEACON)
        g_ic.byte540 = 1;
    return ESP_OK;
}

int wifi_set_mac_process(struct ieee80211_ioctl_req *req)
{
    uint8_t ifx = req->byte8;
    const uint8_t *mac = req->extra.data;
    wifi_mode_t mode;

    if (ifx > WIFI_IF_AP)
        return ESP_ERR_INVALID_ARG;

    if (mac[0] & 1)
        return ESP_ERR_WIFI_MAC;

    mode = g_wifi_nvs->mode;
    if (ifx == WIFI_IF_STA) {
        if (mode != WIFI_MODE_STA && mode != WIFI_MODE_APSTA)
            return ESP_ERR_WIFI_MODE;

        if (!memcmp(g_ic.sta_macaddr, mac, 6))
            return 0;

        if (!memcmp(g_ic.ap_macaddr, mac, 6))
            return ESP_ERR_WIFI_MAC;

        _do_wifi_stop(WIFI_MODE_STA);
        memcpy(g_ic.sta_macaddr, mac, 6);
        _do_wifi_start(WIFI_MODE_STA);
    } else {
        if (mode != WIFI_MODE_AP && mode != WIFI_MODE_APSTA)
            return ESP_ERR_WIFI_MODE;

        if (!memcmp(g_ic.ap_macaddr, mac, 6))
            return 0;

        if (!memcmp(g_ic.sta_macaddr, mac, 6))
            return ESP_ERR_WIFI_MAC;

        _do_wifi_stop(WIFI_MODE_AP);
        memcpy(g_ic.ap_macaddr, mac, 6);
        _do_wifi_start(WIFI_MODE_AP);
    }

    return 0;
}

int wifi_set_promis_filter_process(struct ieee80211_ioctl_req *req)
{
    ic_set_promis_filter(req->arg.ptr);
    return 0;
}

int wifi_set_promis_ctrl_filter_process(struct ieee80211_ioctl_req *req)
{
    ic_set_promis_ctrl_filter(req->arg.ptr);
    return 0;
}

int wifi_set_auto_connect_process(struct ieee80211_ioctl_req *req)
{
    struct wifi_nvs *nvs = wifi_nvs_get();
    bool enable = req->byte8;
    int ret = 0;

    if (g_wifi_nvs->mode != WIFI_MODE_STA && g_wifi_nvs->mode != WIFI_MODE_APSTA)
        return ESP_ERR_WIFI_MODE;

    if (nvs->auto_connect != enable) {
        nvs->auto_connect = enable;
        ret = wifi_nvs_set(WIFI_NVS_STA_AUTO_CONNECT, enable, g_ic.ic_storage == WIFI_STORAGE_FLASH);
        if (!ret)
            return wifi_nvs_commit();
    }

    return ret;
}

int wifi_softap_max_support_num(void)
{
    int num;

    if (g_wifi_menuconfig.espnow_max_encrypt_num > 16)
        return 0;

    num = 17 - g_wifi_menuconfig.espnow_max_encrypt_num;
    if (num < 15)
        return num;

    return 15;
}

static inline int wifi_softap_authmode_valid(wifi_auth_mode_t authmode)
{
    switch (authmode) {
    case WIFI_AUTH_OPEN:
        return 1;
    case WIFI_AUTH_WEP:
        return 0;
    case WIFI_AUTH_WPA_PSK:
        return 1;
    case WIFI_AUTH_WPA2_PSK:
        return 1;
    case WIFI_AUTH_WPA_WPA2_PSK:
        return 1;
    case WIFI_AUTH_WPA2_ENTERPRISE:
        return 0;
    case WIFI_AUTH_WPA3_PSK:
        return 1;
    case WIFI_AUTH_WPA2_WPA3_PSK:
        return 1;
    case WIFI_AUTH_WAPI_PSK:
        return 0;
    case WIFI_AUTH_OWE:
        return 1;
    default:
        return 0;
    }
}

static bool wifi_softap_config_changed(const struct wifi_nvs *nvs, const wifi_ap_config_t *ap, uint8_t sae_h2e)
{
    if (nvs->ap_channel != ap->channel)
        return true;
    if (nvs->ap_max_connection != ap->max_connection)
        return true;
    if (nvs->ap_hidden != ap->ssid_hidden)
        return true;
    if (nvs->ap_pmf_required != ap->pmf_cfg.required)
        return true;
    if (nvs->beacon_interval != ap->beacon_interval)
        return true;
    if (nvs->ap_sae_h2e != sae_h2e)
        return true;
    if (nvs->ap_transition_disable != ap->transition_disable)
        return true;
    if (nvs->ap_sae_ext != ap->sae_ext)
        return true;
    if (nvs->ap_gtk_rekey != ap->gtk_rekey_interval)
        return true;
    if (nvs->ap_wpa3_com != ap->wpa3_compatible_mode)
        return true;

    return false;
}

int wifi_softap_set_config(wifi_ap_config_t *ap, bool commit)
{
    struct wifi_nvs *nvs;
    bool pmk_dirty;
    bool changed;
    bool pmk_from_hex;
    uint8_t sae_h2e;
    uint8_t chan;
    uint8_t chan_is_set;
    struct wifi_ssid *ssid;
    int len;
    int max_connection;
    wifi_mode_t mode = g_wifi_nvs->mode;
    int ret;

    if (!ap)
        return ESP_ERR_INVALID_ARG;

    if (mode != WIFI_MODE_AP && mode != WIFI_MODE_APSTA)
        return ESP_ERR_WIFI_MODE;

    nvs = wifi_nvs_get();
    sae_h2e = map_wifi_config_sae_pwe_to_supp(ap->sae_pwe_h2e);
    if (ap->authmode == WIFI_AUTH_DUMMY_1 || ap->authmode == WIFI_AUTH_DUMMY_2)
        ap->authmode = WIFI_AUTH_WPA3_PSK;
    if (ap->authmode == WIFI_AUTH_OWE && !(g_wifi_menuconfig.feature_caps & CONFIG_FEATURE_OWE_SOFTAP_BIT)) {
        IOCTL_LOGE(45, WIFI_LOG_SUBMODULE(1), "Config option for OWE Softap is not set");
        return ESP_ERR_INVALID_ARG;
    }

    if (memcmp(nvs->ap_ssid.ssid, ap->ssid, sizeof(ap->ssid)) ||
        memcmp(nvs->ap_pmk_record.ssid.ssid, ap->ssid, sizeof(ap->ssid)) ||
        memcmp(nvs->ap_password, ap->password, sizeof(ap->password)) ||
        memcmp(nvs->ap_pmk_record.password, ap->password, sizeof(ap->password))) {
        changed = true;
        pmk_dirty = true;
    } else if (ap->authmode != nvs->ap_authmode) {
        changed = true;
        if (!nvs->ap_authmode && wifi_softap_authmode_valid(ap->authmode))
            pmk_dirty = true;
        else
            pmk_dirty = false;
    } else if (!wifi_softap_config_changed(nvs, ap, sae_h2e)) {
        if (ap->authmode > WIFI_AUTH_WEP && !wifi_pmk_is_valid(nvs->ap_pmk_record.pmk)) {
            changed = false;
            pmk_dirty = false;
        } else {
            struct wifi_ssid cfg_ssid;
            uint8_t chan_set_flag = 1;

            cfg_ssid.len = strnlen((char *)ap->ssid, sizeof(ap->ssid));
            memcpy(cfg_ssid.ssid, ap->ssid, sizeof(ap->ssid));
            if (!wifi_nvs_compare_cfg_diff(23, &cfg_ssid) && !wifi_nvs_compare_cfg_diff(34, &chan_set_flag))
                return 0;
            changed = true;
            pmk_dirty = false;
        }
    } else {
        changed = true;
        pmk_dirty = false;
    }

    if (ap->authmode == WIFI_AUTH_WPA3_PSK || ap->authmode == WIFI_AUTH_WPA2_WPA3_PSK || ap->wpa3_compatible_mode) {
        if (!(g_wifi_menuconfig.feature_caps & CONFIG_FEATURE_WPA3_SAE_BIT) || !g_ic.wpa_cb->wpa3_hostap_handle_auth) {
            IOCTL_LOGE(46, WIFI_LOG_SUBMODULE(0) | WIFI_LOG_SUBMODULE(1),
                       "Invalid authmode ENABLE WPA3 and/or SOFTAP SAE support in config for WPA3_PSK authmode\n");
            return ESP_ERR_INVALID_ARG;
        }
        if (ap->wpa3_compatible_mode) {
            ap->authmode = WIFI_AUTH_WPA2_PSK;
            ap->pairwise_cipher = WIFI_CIPHER_TYPE_CCMP;
            if (sae_h2e != 1)
                sae_h2e = 2;
            IOCTL_LOGI(47, WIFI_LOG_SUBMODULE(0) | WIFI_LOG_SUBMODULE(1),
                       "WPA3 compatible mode requires RSN as WPA2 and pairwise as CCMP128 and H2E enabled configuring it");
        }
    }

    if (!wifi_softap_authmode_valid(ap->authmode)) {
        IOCTL_LOGE(48, WIFI_LOG_SUBMODULE(0) | WIFI_LOG_SUBMODULE(1), "Invalid authmode %d configured for softAP\n",
                   ap->authmode);
        return ESP_ERR_INVALID_ARG;
    }

    nvs->ap_authmode = ap->authmode;
    ret = wifi_nvs_set(27, ap->authmode, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;

    nvs->ap_owe = ap->authmode == WIFI_AUTH_OWE;
    ret = wifi_nvs_set(84, ap->authmode == WIFI_AUTH_OWE, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;

    if (ap->authmode != WIFI_AUTH_WPA3_PSK && ap->authmode != WIFI_AUTH_WPA2_WPA3_PSK && !ap->wpa3_compatible_mode)
        sae_h2e = 4;
    nvs->ap_sae_h2e = sae_h2e;
    ret = wifi_nvs_set(56, sae_h2e, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;

    pmk_from_hex = false;
    if (ap->authmode > WIFI_AUTH_WEP && ap->authmode != WIFI_AUTH_OWE) {
        len = strnlen((char *)ap->password, sizeof(ap->password));
        if (len < 8) {
            IOCTL_LOGW(49, LOG_IOCTL, "password less than 8\n");
            return ESP_ERR_WIFI_PASSWORD;
        }
        if (len >= 64) {
            pmk_from_hex = true;
            if (hexstr2bin((char *)ap->password, nvs->ap_pmk_record.pmk, 32) == -1) {
                IOCTL_LOGW(50, LOG_IOCTL, "password convert fail\n");
                return ESP_ERR_WIFI_PASSWORD;
            }
        }
    }

    if (!ap->channel) {
        chan = ieee80211_regdomain_ap_min_chan(1);
        chan_is_set = 0;
    } else {
        if (!ieee80211_regdomain_check_ap_channel(ap->channel)) {
            const wifi_country_t *country = &g_wifi_nvs->country;

            if (g_ic.ic_vap[NET80211_IF_STA] && g_ic.ic_vap[NET80211_IF_STA]->iv_bss) {
                uint8_t sta_chan = g_ic.ic_vap[NET80211_IF_STA]->iv_bss->ni_channel.chan;
                uint8_t band = chm_get_band_from_chan(sta_chan);

                IOCTL_LOGE(51, WIFI_LOG_SUBMODULE(0) | WIFI_LOG_SUBMODULE(1),
                           "Sta has connected to AP in channel %d(%s), channel number %d is out of supported %s "
                           "channel range of AP",
                           sta_chan, band2str(band), ap->channel, band2str(band));
                return ESP_ERR_INVALID_ARG;
            }
            if (chm_get_band_from_chan(ap->channel) == WIFI_BAND_2G)
                IOCTL_LOGE(52, WIFI_LOG_SUBMODULE(0) | WIFI_LOG_SUBMODULE(1),
                           "(2G)Channel number %d is out of range from %d to %d in country code cc=%c%c%c.",
                           ap->channel, ieee80211_regdomain_ap_min_chan(1), ieee80211_regdomain_ap_max_chan(1),
                           country->cc[0], country->cc[1], country->cc[2]);
            return ESP_ERR_INVALID_ARG;
        }
        chan = ap->channel;
        chan_is_set = 1;
    }

    nvs->ap_channel = chan;
    nvs->ap_chan_is_set = chan_is_set;
    ret = wifi_nvs_set(69, chan_is_set, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;

    ret = wifi_nvs_set(WIFI_NVS_AP_CHANNEL, nvs->ap_channel, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;

    ieee80211_adjust_2nd_chan();
    if (g_ic.ic_vap[NET80211_IF_AP]) {
        if (!net80211_funcs->_wifi_softap_stop)
            return ESP_ERR_INVALID_ARG;
        ((int (*)(void))net80211_funcs->_wifi_softap_stop)();
    }

    if (!changed) {
        if (wpa_crypto_funcs.pbkdf2_sha1) {
            if (memcmp(nvs->ap_ssid.ssid, nvs->ap_pmk_record.ssid.ssid, sizeof(nvs->ap_ssid.ssid)) ||
                memcmp(nvs->ap_password, nvs->ap_pmk_record.password, sizeof(nvs->ap_pmk_record.password))) {
                nvs->ap_pmk_record.ssid.len = nvs->ap_ssid.len;
                memcpy(nvs->ap_pmk_record.ssid.ssid, nvs->ap_ssid.ssid, sizeof(nvs->ap_ssid.ssid));
                memcpy(nvs->ap_pmk_record.password, nvs->ap_password, sizeof(nvs->ap_pmk_record.password));
            }
            wpa_crypto_funcs.pbkdf2_sha1((char *)nvs->ap_pmk_record.password, (char *)nvs->ap_pmk_record.ssid.ssid,
                                         nvs->ap_pmk_record.ssid.len, 4096, nvs->ap_pmk_record.pmk, 32);
            ret = wifi_nvs_set(57, (uint32_t)&nvs->ap_pmk_record, g_ic.ic_storage == WIFI_STORAGE_FLASH);
            if (ret)
                return ret;
            ret = wifi_nvs_commit();
            if (ret)
                return ret;
        }
        if (g_ic.ic_vap[NET80211_IF_AP]) {
            if (!net80211_funcs->_wifi_softap_start)
                return ESP_ERR_INVALID_ARG;
            ((int (*)(void))net80211_funcs->_wifi_softap_start)();
        }
        return 0;
    }

    ssid = &nvs->ap_ssid;
    if (ap->ssid[0] == 0xff && ap->ssid[1] == 0xff) {
        wifi_set_default_ssid();
        memcpy(ssid->ssid, g_wifi_nvs->ap_ssid.ssid, sizeof(ssid->ssid));
    } else {
        uint8_t ssid_len = ap->ssid_len;

        if (!ssid_len)
            ssid_len = strnlen((char *)ap->ssid, sizeof(ap->ssid));
        if (ssid_len > 32)
            ssid_len = 32;
        ssid->len = ssid_len;
        memcpy(ssid->ssid, ap->ssid, sizeof(ssid->ssid));
    }
    ret = wifi_nvs_set(23, (uint32_t)ssid, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;

    memcpy(nvs->ap_password, ap->password, sizeof(ap->password));
    nvs->ap_password[64] = 0;
    ret = wifi_nvs_set(24, (uint32_t)nvs->ap_password, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;

    nvs->ap_hidden = ap->ssid_hidden > 1 ? 0 : ap->ssid_hidden;
    ret = wifi_nvs_set(28, nvs->ap_hidden, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;

    if (ap->max_connection > (max_connection = wifi_softap_max_support_num())) {
        nvs->ap_max_connection = max_connection;
        IOCTL_LOGW(53, WIFI_LOG_SUBMODULE(0) | WIFI_LOG_SUBMODULE(1),
                   "Affected by the ESP-NOW encrypt num, set the max connection num to %d", nvs->ap_max_connection);
    } else {
        nvs->ap_max_connection = ap->max_connection;
    }
    ret = wifi_nvs_set(29, nvs->ap_max_connection, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;

    nvs->beacon_interval = ap->beacon_interval < 100 || ap->beacon_interval > 60000 ? 100 : ap->beacon_interval;
    ret = wifi_nvs_set(WIFI_NVS_AP_BEACON_INTERVAL, nvs->beacon_interval, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;

    nvs->ap_sae_ext = ap->authmode == WIFI_AUTH_WPA3_PSK && ap->pairwise_cipher == WIFI_CIPHER_TYPE_GCMP256 &&
                      (g_wifi_menuconfig.feature_caps & CONFIG_FEATURE_GCMP_BIT) ? ap->sae_ext : 0;
    ret = wifi_nvs_set(77, nvs->ap_sae_ext, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;

    nvs->ap_gtk_rekey = ap->gtk_rekey_interval;
    ret = wifi_nvs_set(80, ap->gtk_rekey_interval, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;

    if (ap->authmode > WIFI_AUTH_WEP) {
        if (ap->authmode == WIFI_AUTH_WPA2_PSK || ap->authmode == WIFI_AUTH_WPA3_PSK ||
            ap->authmode == WIFI_AUTH_WPA2_WPA3_PSK || ap->authmode == WIFI_AUTH_OWE)
            nvs->ap_pairwise_cipher = WIFI_CIPHER_TYPE_CCMP;
        else if (ap->pairwise_cipher >= WIFI_CIPHER_TYPE_TKIP && ap->pairwise_cipher <= WIFI_CIPHER_TYPE_TKIP_CCMP)
            nvs->ap_pairwise_cipher = ap->pairwise_cipher;
        else
            nvs->ap_pairwise_cipher = WIFI_CIPHER_TYPE_TKIP_CCMP;
        if (ap->authmode == WIFI_AUTH_WPA3_PSK &&
            (ap->pairwise_cipher == WIFI_CIPHER_TYPE_GCMP || ap->pairwise_cipher == WIFI_CIPHER_TYPE_GCMP256) &&
            (g_wifi_menuconfig.feature_caps & CONFIG_FEATURE_GCMP_BIT))
            nvs->ap_pairwise_cipher = ap->pairwise_cipher;
    } else {
        nvs->ap_pairwise_cipher = WIFI_CIPHER_TYPE_NONE;
    }
    ret = wifi_nvs_set(36, nvs->ap_pairwise_cipher, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;

    nvs->ap_transition_disable = ap->transition_disable;
    ret = wifi_nvs_set(76, ap->transition_disable, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;

    nvs->ap_wpa3_com = ap->wpa3_compatible_mode;
    ret = wifi_nvs_set(88, ap->wpa3_compatible_mode, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;

    nvs->ap_ftm_responder = ap->ftm_responder;
    ret = wifi_nvs_set(39, ap->ftm_responder, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;

    wDev_Set_Beacon_Int(nvs->beacon_interval / 100 * 102400);
    if (ap->authmode > WIFI_AUTH_WEP && ap->authmode != WIFI_AUTH_OWE) {
        if (!wifi_pmk_is_valid(nvs->ap_pmk_record.pmk))
            pmk_dirty = true;
        if (strnlen((char *)nvs->ap_password, 64) < 64 && pmk_dirty && wpa_crypto_funcs.pbkdf2_sha1) {
            memcpy(nvs->ap_pmk_record.ssid.ssid, nvs->ap_ssid.ssid, sizeof(nvs->ap_ssid.ssid));
            memcpy(nvs->ap_pmk_record.password, nvs->ap_password, sizeof(nvs->ap_pmk_record.password));
            nvs->ap_pmk_record.ssid.len = nvs->ap_ssid.len;
            wpa_crypto_funcs.pbkdf2_sha1((char *)nvs->ap_pmk_record.password, (char *)nvs->ap_pmk_record.ssid.ssid,
                                         nvs->ap_ssid.len, 4096, nvs->ap_pmk_record.pmk, 32);
        }
    }

    if (ap->authmode >= WIFI_AUTH_WPA2_PSK) {
        nvs->ap_pmf_capable = 1;
        nvs->ap_pmf_required = ap->pmf_cfg.required;
        if (ap->authmode == WIFI_AUTH_WPA_WPA2_PSK) {
            if (ap->pmf_cfg.required) {
                nvs->ap_pmf_required = 0;
                IOCTL_LOGW(54, LOG_INIT,
                           "Cannot set PMF to required when in WIFI_AUTH_WPA_WPA2_PSK! Setting PMF to optional.");
            }
        } else if ((ap->authmode == WIFI_AUTH_WPA3_PSK || ap->authmode == WIFI_AUTH_OWE) && !ap->pmf_cfg.required) {
            nvs->ap_pmf_required = 1;
            IOCTL_LOGW(55, LOG_INIT,
                       "Cannot set PMF to optional when in WIFI_AUTH_WPA3_PSK or WIFI_AUTH_OWE! Setting PMF to required.");
        }
    } else if (ap->authmode == WIFI_AUTH_OPEN) {
        nvs->ap_pmf_capable = 0;
        nvs->ap_pmf_required = 0;
    }
    ret = wifi_nvs_set(34, nvs->ap_pmf_capable, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;

    ret = wifi_nvs_set(35, nvs->ap_pmf_required, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;

    if (pmk_dirty || pmk_from_hex) {
        memcpy(nvs->ap_pmk_record.ssid.ssid, nvs->ap_ssid.ssid, sizeof(nvs->ap_ssid.ssid));
        memcpy(nvs->ap_pmk_record.password, nvs->ap_password, sizeof(nvs->ap_pmk_record.password));
        nvs->ap_pmk_record.ssid.len = nvs->ap_ssid.len;
        ret = wifi_nvs_set(57, (uint32_t)&nvs->ap_pmk_record, g_ic.ic_storage == WIFI_STORAGE_FLASH);
        if (ret)
            return ret;
    }

    g_ic.byte540 = 1;
    nvs->ap_csa_count = ap->csa_count;
    if (!nvs->ap_csa_count)
        nvs->ap_csa_count = 3;
    ret = wifi_nvs_set(74, nvs->ap_csa_count, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;

    nvs->ap_dtim_period = ap->dtim_period ? ap->dtim_period : 1;
    ret = wifi_nvs_set(75, nvs->ap_dtim_period, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;

    if (!ap->bss_max_idle_cfg.period) {
        nvs->ap_bss_max_idle = 0;
    } else if (ap->bss_max_idle_cfg.period < 10) {
        nvs->ap_bss_max_idle = 10;
        IOCTL_LOGD(56, WIFI_LOG_SUBMODULE(0) | WIFI_LOG_SUBMODULE(1),
                   "BSS Max idle period smaller than 10. Idle period changed to 10 (1000TUs)");
    } else {
        nvs->ap_bss_max_idle = ap->bss_max_idle_cfg.period;
    }
    ret = wifi_nvs_set(78, nvs->ap_bss_max_idle, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;

    nvs->ap_protected_keep_alive = ap->bss_max_idle_cfg.period ? ap->bss_max_idle_cfg.protected_keep_alive : 0;
    ret = wifi_nvs_set(79, nvs->ap_protected_keep_alive, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;

    ret = wifi_nvs_commit();
    if (ret)
        return ret;

    if (!g_ic.ic_vap[NET80211_IF_AP])
        return 0;
    if (!net80211_funcs->_wifi_softap_start)
        return ESP_ERR_INVALID_ARG;
    return ((int (*)(void))net80211_funcs->_wifi_softap_start)();
}

int wifi_get_macaddr(uint8_t ifx, uint8_t *mac)
{
    if (ifx > WIFI_IF_AP)
        return false;

    if (!mac)
        return false;

    memcpy(mac, ifx == WIFI_IF_STA ? g_ic.sta_macaddr : g_ic.ap_macaddr, 6);
    return true;
}

void chip_post_deinit(void)
{
    ic_deinit();
    ieee80211_ifdetach();
}

void chip_enable(void)
{
    IOCTL_LOGD(57, WIFI_LOG_SUBMODULE(2) | WIFI_LOG_SUBMODULE(3), "filter: set rx policy=%d", 0);
    wifi_set_rx_policy(0);
    ic_enable_rx();
}

void chip_disable(void)
{
    ic_disable_rx();
    IOCTL_LOGD(58, WIFI_LOG_SUBMODULE(2) | WIFI_LOG_SUBMODULE(3), "filter: set rx policy=%d", 0);
    wifi_set_rx_policy(0);
}

void wifi_reset_mac(void)
{
    g_osi_funcs_p->_wifi_reset_mac();
    *g_wdev_last_desc_reset_ptr = true;
    hal_mac_rx_disable();
}

void wifi_hw_start(uint8_t user)
{
    uint32_t active = g_ic.byte589;
    uint32_t phy;

    if ((active >> user) & 1)
        IOCTL_ASSERT(63, 2688);
    phy = g_ic.rf_phy_mask;
    if ((phy >> user) & 1)
        IOCTL_ASSERT(64, 2689);

    if (!g_ic.byte589) {
        ieee80211_set_hmac_stop(false);
        g_osi_funcs_p->_wifi_pm_sleep_lock_acquire();
        g_osi_funcs_p->_wifi_clock_enable();
        if (g_mac_sleep_en)
            g_osi_funcs_p->_wifi_rtc_disable_iso();
        g_osi_funcs_p->_phy_enable();
        g_osi_funcs_p->_coex_enable();
        wifi_reset_mac();
        ic_mac_init();
        chm_init(&g_ic);
        ic_set_interrupt_handler();
        chip_enable();
        pm_noise_check_enable();
        g_osi_funcs_p->_wifi_bb_sleep_retention_attach();
        g_osi_funcs_p->_wifi_mac_sleep_retention_attach();
    } else if (!g_ic.rf_phy_mask) {
        g_osi_funcs_p->_wifi_pm_sleep_lock_acquire();
        g_osi_funcs_p->_wifi_clock_enable();
        if (g_mac_sleep_en)
            pm_mac_wakeup();
        if (g_osi_funcs_p->_env_is_chip())
            g_osi_funcs_p->_phy_enable();
        ic_mac_init();
    }

    g_ic.byte589 |= 1 << user;
    g_ic.rf_phy_mask |= 1 << user;
    if (user == 0)
        pm_disconnected_start();
}

int wifi_txq_empty(void)
{
    int ret;

    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    ret = ic_txq_empty();
    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
    return ret;
}

int wifi_stop_sw_txq(void)
{
    IOCTL_LOGI(65, LOG_INIT, "flush txq");
    ieee80211_empty_txq(NET80211_IF_STA);
    ieee80211_empty_txq(NET80211_IF_AP);
    scan_flush_all_tx_buf(0);
    ic_stop_sw_txq();
    return 0;
}

void wifi_hw_stop(uint8_t user)
{
    uint32_t active = g_ic.byte589;
    struct ieee80211vap *sta;

    if (!((active >> user) & 1))
        IOCTL_ASSERT(66, 2759);

    sta = g_ic.ic_vap[NET80211_IF_STA];
    if (!(sta && sta->iv_bss && sta->iv_bss->byte908 && pm_is_sleeping())) {
        uint32_t phy = g_ic.rf_phy_mask;

        if (!((phy >> user) & 1))
            IOCTL_ASSERT(67, 2764);
    }

    g_ic.byte589 &= ~(1 << user);
    g_ic.rf_phy_mask &= ~(1 << user);
    if (!g_ic.byte589) {
        ieee80211_set_hmac_stop(true);
        g_osi_funcs_p->_wifi_bb_sleep_retention_detach();
        g_osi_funcs_p->_wifi_mac_sleep_retention_detach();
        pm_noise_check_disable();
        wifi_stop_sw_txq();
        ic_stop_hw_txq();
        chip_disable();
        chm_deinit();
        ic_mac_deinit();
        ic_clear_interrupt_handler();
        g_osi_funcs_p->_coex_disable();
        g_osi_funcs_p->_phy_disable();
        if (g_mac_sleep_en)
            g_osi_funcs_p->_wifi_rtc_enable_iso();
        g_osi_funcs_p->_wifi_clock_disable();
        g_osi_funcs_p->_wifi_pm_sleep_lock_release();
    } else if (!g_ic.rf_phy_mask) {
        ic_mac_deinit();
        if (g_osi_funcs_p->_env_is_chip())
            g_osi_funcs_p->_phy_disable();
        if (g_mac_sleep_en)
            pm_mac_sleep();
        g_osi_funcs_p->_wifi_clock_disable();
        g_osi_funcs_p->_wifi_pm_sleep_lock_release();
    }

    if (user == 0)
        pm_disconnected_stop();
}

int wifi_set_promis_process(struct ieee80211_ioctl_req *req)
{
    uint8_t bcast[6] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };

    if (req->byte8) {
        if (g_ic.ic_promis != 1) {
            wifi_hw_start(2);
            ic_set_vif(3, 0, bcast, 3, false, g_ic.espnow_init_flag);
            g_ic.ic_promis = 1;
        }
    } else if (g_ic.ic_promis) {
        ic_set_vif(3, 1, NULL, 3, false, g_ic.espnow_init_flag);
        g_ic.ic_promis = 0;
        wifi_hw_stop(2);
    }

    return 0;
}

static void wifi_hw_mode_switch(uint8_t old_mode, uint8_t new_mode)
{
    switch (new_mode) {
    case WIFI_MODE_NULL:
        wifi_hw_start(3);
        switch (old_mode) {
        case WIFI_MODE_STA:
            wifi_hw_stop(0);
            break;
        case WIFI_MODE_AP:
            wifi_hw_stop(1);
            break;
        case WIFI_MODE_APSTA:
            wifi_hw_stop(0);
            wifi_hw_stop(1);
            break;
        }
        break;
    case WIFI_MODE_STA:
        switch (old_mode) {
        case WIFI_MODE_NULL:
            wifi_hw_start(0);
            wifi_hw_stop(3);
            break;
        case WIFI_MODE_AP:
            wifi_hw_start(0);
            wifi_hw_stop(1);
            break;
        case WIFI_MODE_APSTA:
            wifi_hw_stop(1);
            break;
        }
        break;
    case WIFI_MODE_AP:
        switch (old_mode) {
        case WIFI_MODE_NULL:
            wifi_hw_start(1);
            wifi_hw_stop(3);
            break;
        case WIFI_MODE_STA:
            wifi_hw_start(1);
            wifi_hw_stop(0);
            break;
        case WIFI_MODE_APSTA:
            wifi_hw_stop(0);
            break;
        }
        break;
    case WIFI_MODE_APSTA:
        switch (old_mode) {
        case WIFI_MODE_NULL:
            wifi_hw_start(0);
            wifi_hw_start(1);
            wifi_hw_stop(3);
            break;
        case WIFI_MODE_STA:
            wifi_hw_start(1);
            break;
        case WIFI_MODE_AP:
            wifi_hw_start(0);
            break;
        }
        break;
    }
}

static int wifi_switch_started_mode(uint8_t old_mode, uint8_t mode)
{
    int ret;

    if (g_ic.ic_wifi_state == WIFI_STATE_START)
        wifi_stop_old_mode(old_mode, mode);

    ret = wifi_mode_set(mode);
    if (ret) {
        wifi_mode_set(old_mode);
        _do_wifi_start(old_mode);
        IOCTL_LOGE(10, LOG_INIT | LOG_IOCTL, "Set mode failed with error %d. Restored old mode %d", ret, old_mode);
        return ret;
    }

    wifi_hw_mode_switch(old_mode, mode);
    if ((mode == WIFI_MODE_STA || mode == WIFI_MODE_APSTA) &&
        !(old_mode == WIFI_MODE_STA || old_mode == WIFI_MODE_APSTA)) {
        ret = _do_wifi_start(WIFI_MODE_STA);
        if (ret)
            goto fail;
    }

    if ((mode == WIFI_MODE_AP || mode == WIFI_MODE_APSTA) &&
        !(old_mode == WIFI_MODE_AP || old_mode == WIFI_MODE_APSTA)) {
        ret = _do_wifi_start(WIFI_MODE_AP);
        if (ret)
            goto fail;
    }

    return 0;

fail:
    wifi_stop_old_mode(mode, old_mode);
    wifi_mode_set(old_mode);
    wifi_hw_mode_switch(mode, old_mode);
    _do_wifi_start(old_mode);
    IOCTL_LOGE(11, LOG_INIT | LOG_IOCTL, "Set mode failed with error %d. Restored old mode %d", ret, old_mode);
    return ret;
}

int wifi_set_mode_process(struct ieee80211_ioctl_req *req)
{
    uint8_t mode = req->byte8;
    uint8_t value = mode;
    uint8_t old_mode;
    int ret;

    if (mode >= WIFI_MODE_MAX)
        return ESP_ERR_INVALID_ARG;

    old_mode = g_wifi_nvs->mode;
    if (mode != old_mode) {
        if (g_ic.ic_wifi_state > WIFI_STATE_INIT) {
            ret = wifi_switch_started_mode(old_mode, mode);
            if (ret)
                return ret;
        }

        g_wifi_nvs->mode = value;
        ret = wifi_nvs_set(WIFI_NVS_MODE, value, g_ic.ic_storage == WIFI_STORAGE_FLASH);
        if (ret)
            return ret;
    } else if (wifi_nvs_compare_cfg_diff(WIFI_NVS_MODE, &value)) {
        g_wifi_nvs->mode = value;
        ret = wifi_nvs_set(WIFI_NVS_MODE, value, g_ic.ic_storage == WIFI_STORAGE_FLASH);
        if (ret)
            return ret;
    }

    return wifi_nvs_commit();
}

int esp_wifi_internal_set_baw(int rx_ba_win, int tx_ba_win)
{
    g_wifi_menuconfig.tx_ba_win = tx_ba_win;
    g_wifi_menuconfig.rx_ba_win = rx_ba_win;
    IOCTL_LOGI(68, LOG_INIT, "rx_ba_win=%d tx_ba_win=%d", rx_ba_win, tx_ba_win);
    return 0;
}

int wifi_menuconfig_init(wifi_init_config_t *config)
{
    memset(&g_wifi_menuconfig, 0, sizeof(g_wifi_menuconfig));
    if (!config) {
        IOCTL_LOGE(69, LOG_INIT, "parameter config should not be NULL");
        return ESP_ERR_INVALID_ARG;
    }

    if (config->magic != WIFI_INIT_CONFIG_MAGIC) {
        IOCTL_LOGE(70, LOG_INIT, "invalid magic number %x, call WIFI_INIT_CONFIG_DEFAULT to init config", config->magic);
        return ESP_ERR_INVALID_ARG;
    }

    if (config->wpa_crypto_funcs.size != sizeof(wpa_crypto_funcs_t) ||
        config->wpa_crypto_funcs.version != ESP_WIFI_CRYPTO_VERSION) {
        IOCTL_LOGE(71, LOG_INIT, "wpa crypto funcs expected size=%d version=%d, actual size=%d version=%d",
                   sizeof(wpa_crypto_funcs_t), ESP_WIFI_CRYPTO_VERSION, config->wpa_crypto_funcs.size,
                   config->wpa_crypto_funcs.version);
        return ESP_ERR_INVALID_ARG;
    }

    if (config->static_rx_buf_num < 2 || config->static_rx_buf_num > 128) {
        IOCTL_LOGE(72, LOG_INIT, "static rx buf number %d is out of range", config->static_rx_buf_num);
        return ESP_ERR_INVALID_ARG;
    }
    if (config->dynamic_rx_buf_num > 1024) {
        IOCTL_LOGE(73, LOG_INIT, "dynamic rx buf number %d is out of range", config->dynamic_rx_buf_num);
        return ESP_ERR_INVALID_ARG;
    }
    if (config->tx_buf_type == 0) {
        if (config->static_tx_buf_num < 1 || config->static_tx_buf_num > 64) {
            IOCTL_LOGE(74, LOG_INIT, "static tx buf number %d is out of range", config->static_tx_buf_num);
            return ESP_ERR_INVALID_ARG;
        }
    } else if (config->tx_buf_type == 1) {
        if (config->dynamic_tx_buf_num < 1 || config->dynamic_tx_buf_num > 128) {
            IOCTL_LOGE(75, LOG_INIT, "dynamic tx buf number %d is out of range", config->dynamic_tx_buf_num);
            return ESP_ERR_INVALID_ARG;
        }
    } else {
        IOCTL_LOGE(76, LOG_INIT, "tx buf type %d error", config->tx_buf_type);
        return ESP_ERR_INVALID_ARG;
    }
    if (config->mgmt_sbuf_num < 6 || config->mgmt_sbuf_num > 32) {
        IOCTL_LOGE(77, LOG_INIT, "management short buf number %d is out of range", config->mgmt_sbuf_num);
        return ESP_ERR_INVALID_ARG;
    }
    if (config->ampdu_rx_enable && (config->rx_ba_win < 2 || config->rx_ba_win > 64)) {
        IOCTL_LOGE(78, LOG_INIT, "rx ba window %d error", config->rx_ba_win);
        return ESP_ERR_INVALID_ARG;
    }
    if (config->wifi_task_core_id < 0 || config->wifi_task_core_id > 1) {
        IOCTL_LOGE(79, LOG_INIT, "invalid core id %d", config->wifi_task_core_id);
        return ESP_ERR_INVALID_ARG;
    }

    g_wifi_menuconfig.rx_ba_win = config->rx_ba_win;
    g_wifi_menuconfig.wifi_task_core_id = config->wifi_task_core_id;
    g_wifi_menuconfig.static_rx_buf_num = config->static_rx_buf_num;
    g_wifi_menuconfig.dynamic_rx_buf_num = config->dynamic_rx_buf_num;
    g_wifi_menuconfig.tx_buf_type = config->tx_buf_type;
    g_wifi_menuconfig.static_tx_buf_num = config->static_tx_buf_num;
    g_wifi_menuconfig.dynamic_tx_buf_num = config->dynamic_tx_buf_num;
    g_wifi_menuconfig.rx_mgmt_buf_type = config->rx_mgmt_buf_type;
    g_wifi_menuconfig.rx_mgmt_buf_num = config->rx_mgmt_buf_num;
    g_wifi_menuconfig.cache_tx_buf_num = config->cache_tx_buf_num;
    g_wifi_menuconfig.csi_enable = config->csi_enable;
    g_wifi_menuconfig.ampdu_rx_enable = config->ampdu_rx_enable;
    g_wifi_menuconfig.ampdu_tx_enable = config->ampdu_tx_enable;
    g_wifi_menuconfig.amsdu_tx_enable = config->amsdu_tx_enable;
    g_wifi_menuconfig.nvs_enable = config->nvs_enable != 0;
    g_wifi_menuconfig.nano_enable = config->nano_enable != 0;
    g_wifi_menuconfig.beacon_max_len = config->beacon_max_len;
    g_wifi_menuconfig.mgmt_sbuf_num = config->mgmt_sbuf_num;
    g_wifi_menuconfig.feature_caps = config->feature_caps;
    g_wifi_menuconfig.sta_disconnected_pm = config->sta_disconnected_pm;
    g_wifi_menuconfig.espnow_max_encrypt_num = config->espnow_max_encrypt_num;
    g_wifi_menuconfig.tx_hetb_queue_num = config->tx_hetb_queue_num;
    g_wifi_menuconfig.dump_hesigb_enable = config->dump_hesigb_enable;
    if (config->dump_hesigb_enable)
        IOCTL_LOGW(80, LOG_INIT, "Enable dump HE-SIGB");

    return 0;
}

WIFI_SLP_RX_IRAM_SECTION(59) void wifi_rf_phy_enable(uint8_t ifx)
{
    uint32_t mask = g_ic.rf_phy_mask;

    if ((mask >> ifx) & 1)
        IOCTL_ASSERT(60, 2640);

    if (!g_ic.rf_phy_mask) {
        g_osi_funcs_p->_wifi_pm_sleep_lock_acquire();
        g_osi_funcs_p->_wifi_clock_enable();
        if (g_mac_sleep_en)
            pm_mac_wakeup();
        if (g_osi_funcs_p->_env_is_chip())
            g_osi_funcs_p->_phy_enable();
        ic_mac_init();
    }

    g_ic.rf_phy_mask |= 1 << ifx;
}

WIFI_SLP_RX_IRAM_SECTION(61) void wifi_rf_phy_disable(uint8_t ifx)
{
    uint32_t mask = g_ic.rf_phy_mask;

    if (!((mask >> ifx) & 1))
        IOCTL_ASSERT(62, 2664);

    g_ic.rf_phy_mask &= ~(1 << ifx);
    if (g_ic.rf_phy_mask)
        return;

    ic_mac_deinit();
    if (g_osi_funcs_p->_env_is_chip())
        g_osi_funcs_p->_phy_disable();
    if (g_mac_sleep_en)
        pm_mac_sleep();
    g_osi_funcs_p->_wifi_clock_disable();
    g_osi_funcs_p->_wifi_pm_sleep_lock_release();
}

void wifi_get_rand_macaddr(uint8_t *mac)
{
    g_osi_funcs_p->_get_random(mac, 6);
    mac[0] &= ~1;
    mac[0] |= 2;
}

static void wifi_sta_set_random_macaddr(void)
{
    uint8_t mac[6];

    wifi_get_rand_macaddr(mac);
    wifi_sta_change_mac_internal(mac, true);
    IOCTL_LOGI(29, LOG_SCAN, "Generated random MAC: %02x:%02x:%02x:%02x:%02x:%02x", mac[0], mac[1], mac[2], mac[3],
               mac[4], mac[5]);
}

int wifi_crypto_deinit(void)
{
    return 0;
}

int wpa_crypto_funcs_init(void *funcs)
{
    if (funcs) {
        memcpy(&wpa_crypto_funcs, funcs, sizeof(wpa_crypto_funcs));
        return 0;
    }

    IOCTL_LOGE(81, LOG_INIT, "In function %s, fail to register function!\r\n", __FUNCTION__);
    return ESP_ERR_INVALID_ARG;
}

int wifi_crypto_init(wifi_init_config_t *config)
{
    int ret = wpa_crypto_funcs_init(&config->wpa_crypto_funcs);

    if (ret)
        return ret;

    return 0;
}

int wifi_hmac_deinit(void)
{
    ieee80211_ifdetach();
    return 0;
}

int wifi_hmac_init(void)
{
    int ret = ieee80211_ifattach();

    if (!ret) {
        ieee80211_output_init();
        ic_register_pm_tx_null_cb(ieee80211_pm_tx_null_process);
        ic_register_timer_cb(ieee80211_timer_do_process);
        ieee80211_cnx_attach();
    }

    return ret;
}

int wifi_lmac_deinit(void)
{
    ic_deinit();
    return 0;
}

int wifi_lmac_init(wifi_init_config_t *config)
{
    int rx_buf_num = g_wifi_menuconfig.static_rx_buf_num;
    int tx_buf_num;
    int ret;

    if (rx_buf_num < 2 || rx_buf_num > 128) {
        IOCTL_LOGW(82, LOG_INIT, "init rx buffer number=%d, change to default %d\n", rx_buf_num, 10);
        rx_buf_num = 10;
    }

    tx_buf_num = g_wifi_menuconfig.tx_buf_type == 0 ? g_wifi_menuconfig.static_tx_buf_num : 0;
    IOCTL_LOGI(83, LOG_INIT, "wifi firmware version: %s", "0c344e0");
    IOCTL_LOGI(84, LOG_INIT, "wifi certification version: v%d.%d", 7, 0);
    IOCTL_LOGI(85, LOG_INIT, "config NVS flash: %s", config->nvs_enable ? "enabled" : "disabled");
    IOCTL_LOGI(86, LOG_INIT, "config nano formatting: %s", config->nano_enable ? "enabled" : "disabled");
    IOCTL_LOGI(87, LOG_INIT, "%s, band mode:0x%x", "mac_version:HAL_MAC_ESP32AX_761,ut_version:N",
               (uint8_t)g_wifi_nvs->band_mode);
    ic_set_beacon_int(g_wifi_nvs->beacon_interval / 100 * 102400);
    ret = ic_init(rx_buf_num, tx_buf_num, 1);
    if (ret)
        ic_deinit();

    return ret;
}

int wifi_deinit(void)
{
    ieee80211_ifdetach();
    ic_deinit();
    wifi_nvs_deinit();
    if (s_rmac_was_enabled) {
        g_osi_funcs_p->_timer_disarm(g_ic.rmac_timer);
        g_osi_funcs_p->_timer_done(g_ic.rmac_timer);
        g_ic.rmac_timer_pending = false;
    }
    g_ic.ic_wifi_state = WIFI_STATE_DEINIT;
    return 0;
}

void esp_sta_reset_rmac_process(struct ieee80211_ioctl_req *req)
{
    struct ieee80211vap *vap;
    int i;

    if (!g_ic.ic_wifi_state || s_wifi_stop_in_progress || !g_wifi_menuconfig.privacy_enhancements || g_ic.ic_mesh)
        return;

    vap = g_ic.ic_vap[NET80211_IF_STA];
    if (ieee80211_espnow_get_init_flag()) {
        IOCTL_LOGD(88, LOG_CONN, "ESP-NOW active, skip MAC reset");
        wifi_set_rmac_timer(g_wifi_menuconfig.rmac_auto_reset_int);
        return;
    }

    if (g_rmac_scan_saved) {
        IOCTL_LOGD(89, LOG_SCAN, "Scan with random MAC in progress, defer MAC reset and set pending flag");
        g_ic.rmac_timer_pending = true;
        return;
    }

    if (vap && (ieee80211_sta_is_connected() || vap->byte320 == 1 || vap->iv_state)) {
        IOCTL_LOGD(90, LOG_CONN, "Connection active (state=%d, status=%d), defer MAC reset and set pending flag",
                   vap->iv_state, vap->byte320);
        g_ic.rmac_timer_pending = true;
        return;
    }

    wifi_sta_set_random_macaddr();
    for (i = 0; i < 5; i++)
        g_ic.rmac_valid[i] = false;
    g_ic.rmac_timer_pending = false;
    wifi_set_rmac_timer(g_wifi_menuconfig.rmac_auto_reset_int);
}

int wifi_init_process(struct ieee80211_ioctl_req *req)
{
    wifi_init_config_t *config = req->arg.ptr;
    int ret;
    uint8_t hours;

    if (!config) {
        IOCTL_LOGW(92, LOG_INIT, "wifi init: invalid config");
        return ESP_ERR_INVALID_ARG;
    }

    memset(&g_ic, 0, sizeof(g_ic));
    g_ic.byte498 = 1;
    g_ic.byte540 = 1;
    g_ic.ic_hmac_stop = true;
    g_ic.ic_storage = !config->nvs_enable;
    g_ic.sta_reset_nvs_pmk = 1;
    g_ic.spp_attr[0] = 1024;
    g_osi_funcs_p->_read_mac(g_ic.sta_macaddr, WIFI_IF_STA);
    g_osi_funcs_p->_read_mac(g_ic.ap_macaddr, WIFI_IF_AP);

    ret = wifi_nvs_init();
    if (ret)
        goto fail;

    ret = wifi_lmac_init(config);
    if (ret)
        goto fail;

    ret = wifi_hmac_init();
    if (ret)
        goto fail;

    ret = wifi_crypto_init(config);
    if (ret)
        goto fail;

    if (config->privacy_enhancements) {
        wifi_sta_set_random_macaddr();
        hours = config->rmac_auto_reset_int;
        if (hours < 1 || hours > 24) {
            IOCTL_LOGW(91, LOG_INIT, "Invalid rmac_auto_reset_int=%d, using default 12 hours", hours);
            hours = 12;
        }
        wifi_set_rmac_timer(hours);
        g_wifi_menuconfig.privacy_enhancements = config->privacy_enhancements;
        g_wifi_menuconfig.rmac_auto_reset_int = hours;
        s_rmac_was_enabled = true;
    } else {
        if (s_rmac_was_enabled)
            wifi_sta_restore_default_mac();
        wifi_set_rmac_timer(0);
        g_wifi_menuconfig.privacy_enhancements = config->privacy_enhancements;
        g_wifi_menuconfig.rmac_auto_reset_int = 0;
        s_rmac_was_enabled = false;
        g_ic.rmac_timer_pending = false;
    }

    g_ic.ic_wifi_state = WIFI_STATE_INIT;
    return ret;

fail:
    wifi_deinit();
    return ret;
}

int wifi_deinit_process(struct ieee80211_ioctl_req *req)
{
    return wifi_deinit();
}

int wifi_start_process(struct ieee80211_ioctl_req *req)
{
    uint8_t mode;
    int ret = 0;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT) {
        ret = adc2_wifi_acquire();
        if (ret)
            return ret;

        ieee80211_set_hmac_stop(false);
        mode = g_wifi_nvs->mode;
        if (mode == WIFI_MODE_NULL) {
            wifi_hw_start(3);
        } else if (mode == WIFI_MODE_STA) {
            wifi_hw_start(0);
        } else if (mode == WIFI_MODE_AP) {
            wifi_hw_start(1);
        } else if (mode == WIFI_MODE_APSTA) {
            wifi_hw_start(0);
            wifi_hw_start(1);
        }

        ret = wifi_mode_set(mode);
        if (!ret) {
            ret = _do_wifi_start(mode);
            if (!ret) {
                g_ic.ic_wifi_state = WIFI_STATE_START;
                ieee80211_update_phy_country();
            }
        }
    }

    return ret;
}

int wifi_stop_process(struct ieee80211_ioctl_req *req)
{
    uint8_t stage = req->byte8;
    uint8_t mode;
    int ret;

    if (stage == 0) {
        if (g_ic.ic_wifi_state < WIFI_STATE_START)
            return ESP_ERR_WIFI_NOT_STARTED;

        ieee80211_set_hmac_stop(true);
        ret = _do_wifi_stop(WIFI_MODE_APSTA);
        wifi_destroy_sta();
        if (net80211_funcs->_wifi_destroy_softap)
            net80211_funcs->_wifi_destroy_softap();
        pm_wake_up();
        g_ic.ic_wifi_state = WIFI_STATE_INIT;
        if (g_ic.ic_promis == 1)
            ic_set_vif(3, 1, NULL, 3, false, g_ic.espnow_init_flag);

        return ret;
    }

    if (stage == 1) {
        if (!wifi_txq_empty())
            return -1;

        ieee80211_set_hmac_stop(true);
        return 0;
    }

    if (stage == 2) {
        mode = g_wifi_nvs->mode;
        if (g_ic.ic_promis == 1) {
            g_ic.ic_promis = 0;
            g_ic.byte589 &= ~BIT(2);
            g_ic.rf_phy_mask &= ~BIT(2);
        }

        if (mode == WIFI_MODE_NULL) {
            wifi_hw_stop(3);
        } else if (mode == WIFI_MODE_STA) {
            wifi_hw_stop(0);
        } else if (mode == WIFI_MODE_AP) {
            wifi_hw_stop(1);
        } else if (mode == WIFI_MODE_APSTA) {
            wifi_hw_stop(0);
            wifi_hw_stop(1);
        }

        adc2_wifi_release();
        return 0;
    }

    IOCTL_LOGE(93, LOG_IOCTL, "wifi stop stage error, stage=%d\n", stage);
    return -1;
}

static int wifi_sta_set_rmac(uint8_t idx, const struct wifi_ssid *ssid, const uint8_t *mac)
{
    struct wifi_nvs *nvs = wifi_nvs_get();

    if (ssid->len == 0 || ssid->len > 32 || !is_valid_sta_mac(mac))
        return ESP_ERR_INVALID_ARG;

    memcpy(&nvs->sta_ap_records[idx].ssid, ssid, sizeof(*ssid));
    memcpy(g_ic.rmac_macaddr[idx], mac, 6);
    g_ic.rmac_valid[idx] = true;
    IOCTL_LOGD(21, LOG_CONN, "Stored MAC %02x:%02x:%02x:%02x:%02x:%02x for SSID (index %d)", mac[0], mac[1], mac[2],
               mac[3], mac[4], mac[5], idx);
    return 0;
}

static bool wifi_sta_find_rmac_slot(const struct wifi_ssid *ssid, uint8_t *idx)
{
    struct wifi_nvs *nvs = wifi_nvs_get();
    int i;

    if (!g_wifi_menuconfig.privacy_enhancements || g_ic.ic_mesh)
        return false;

    if (ssid->len == 0 || ssid->len > 32)
        return false;

    for (i = 0; i < 5; i++) {
        if (ssid->len == nvs->sta_ap_records[i].ssid.len && ssid->len > 0 &&
            !memcmp(nvs->sta_ap_records[i].ssid.ssid, ssid->ssid, ssid->len)) {
            *idx = i;
            return true;
        }
    }

    IOCTL_LOGW(22, LOG_CONN, "SSID not in save_ap_info (set_config not called?), searching for empty slot");
    for (i = 0; i < 5; i++) {
        if (nvs->sta_ap_records[i].ssid.len == 0)
            break;
    }

    if (i == 5) {
        IOCTL_LOGE(23, LOG_CONN, "Cannot allocate rmac: cache full and SSID not in save_ap_info");
        return false;
    }

    *idx = i;
    return true;
}

static int wifi_sta_get_rmac(uint8_t idx, const struct wifi_ssid *ssid, uint8_t *mac)
{
    int ret;

    if (g_ic.rmac_valid[idx] && is_valid_sta_mac(g_ic.rmac_macaddr[idx])) {
        memcpy(mac, g_ic.rmac_macaddr[idx], 6);
        IOCTL_LOGD(24, LOG_CONN, "Reusing rmac for SSID at slot %d: %02x:%02x:%02x:%02x:%02x:%02x", idx, mac[0],
                   mac[1], mac[2], mac[3], mac[4], mac[5]);
        return 0;
    }

    wifi_get_rand_macaddr(mac);
    ret = wifi_sta_set_rmac(idx, ssid, mac);
    IOCTL_LOGD(25, LOG_CONN, "Created new rmac for SSID at slot %d: %02x:%02x:%02x:%02x:%02x:%02x", idx, mac[0],
               mac[1], mac[2], mac[3], mac[4], mac[5]);
    return ret;
}

int wifi_connect_process(struct ieee80211_ioctl_req *req)
{
    struct wifi_nvs *cfg = g_wifi_nvs;

    if (cfg->mode == WIFI_MODE_STA || cfg->mode == WIFI_MODE_APSTA) {
        if (g_wifi_menuconfig.privacy_enhancements && !g_ic.ic_mesh && !s_wps_start) {
            if (ieee80211_espnow_get_init_flag()) {
                IOCTL_LOGW(95, LOG_CONN, "ESP-NOW active, disabling random MAC to preserve peer communication");
            } else {
                uint8_t mac[6];
                uint8_t idx;

                wifi_check_and_handle_rmac_timer_pending();
                if (g_rmac_scan_saved) {
                    IOCTL_LOGD(96, LOG_CONN, "Clearing scan MAC state before connect (connect takes priority)");
                    g_rmac_scan_saved = false;
                }

                if (cfg->sta_ssid.len != 0 && cfg->sta_ssid.len != -1 && wifi_sta_find_rmac_slot(&cfg->sta_ssid, &idx) &&
                    !wifi_sta_get_rmac(idx, &cfg->sta_ssid, mac)) {
                    wifi_sta_change_mac_internal(mac, false);
                    IOCTL_LOGI(97, LOG_CONN, "Using per-SSID MAC [idx:%d]: %02x:%02x:%02x:%02x:%02x:%02x", idx, mac[0],
                               mac[1], mac[2], mac[3], mac[4], mac[5]);
                    wifi_nvs_get()->sta_apsw[1] = idx;
                } else {
                    wifi_sta_set_random_macaddr();
                    IOCTL_LOGI(98, LOG_CONN, "Using fallback random MAC: %02x:%02x:%02x:%02x:%02x:%02x",
                               g_ic.sta_macaddr[0], g_ic.sta_macaddr[1], g_ic.sta_macaddr[2], g_ic.sta_macaddr[3],
                               g_ic.sta_macaddr[4], g_ic.sta_macaddr[5]);
                }
                wifi_set_rmac_timer(g_wifi_menuconfig.rmac_auto_reset_int);
            }
        }

        IOCTL_LOGD(99, LOG_CONN, "Start wifi connect");
        return ieee80211_sta_connect();
    }

    IOCTL_LOGD(94, WIFI_LOG_SUBMODULE(1) | WIFI_LOG_SUBMODULE(2), "not in right mode, opmode=%d sniffer=%d",
               cfg->mode, g_ic.ic_promis);
    return ESP_ERR_WIFI_MODE;
}

int wifi_sta_disconnect(void)
{
    return 0;
}

int wifi_disconnect_process(struct ieee80211_ioctl_req *req)
{
    uint8_t mode = g_wifi_nvs->mode;

    g_ic.ic_wifi_state = WIFI_STATE_START;
    if (mode != WIFI_MODE_STA && mode != WIFI_MODE_APSTA) {
        IOCTL_LOGD(100, LOG_INIT | LOG_IOCTL, "not sta mode, return true\n");
        return -1;
    }

    if (g_ic.ic_mesh)
        return _do_wifi_disconnect();

    IOCTL_LOGD(101, LOG_CONN, "Start wifi disconnect");
    _do_wifi_disconnect();
    return 0;
}

int wifi_scan_start_process(struct ieee80211_ioctl_req *req)
{
    void (*cb)(void *arg, int status) = req->arg.ptr;
    uint8_t use_default = req->byte8;
    wifi_scan_config_t *config;
    struct ieee80211vap *sta;
    bool sta_idle = false;
    bool active;
    uint8_t mac[6];
    void (*done)(void *arg, int status);
    int ret;

    if (g_wifi_nvs->mode != WIFI_MODE_STA && g_wifi_nvs->mode != WIFI_MODE_APSTA) {
        IOCTL_LOGV(102, WIFI_LOG_SUBMODULE(0) | WIFI_LOG_SUBMODULE(1) | WIFI_LOG_SUBMODULE(3),
                   "currently not support AP scan");
        return -1;
    }

    config = use_default ? NULL : req->extra.scan_config;
    sta = g_ic.ic_vap[NET80211_IF_STA];
    if (sta && !sta->iv_state)
        sta_idle = sta->byte320 != 1;

    active = true;
    if (!use_default) {
        active = false;
        if (config)
            active = config->scan_type == WIFI_SCAN_TYPE_ACTIVE;
    }

    reset_cs_thres();
    IOCTL_LOGD(103, LOG_CONN, "Start wifi scan");
    if (active && g_wifi_menuconfig.privacy_enhancements && !g_ic.ic_mesh && sta_idle && !s_wps_start &&
        !ieee80211_espnow_get_init_flag()) {
        if (g_rmac_scan_saved) {
            IOCTL_LOGD(104, LOG_SCAN, "Cancelling previous scan to apply new random MAC");
            scan_cancel();
        }
        memcpy(g_rmac_scan_saved_mac, g_ic.sta_macaddr, sizeof(g_rmac_scan_saved_mac));
        g_rmac_scan_saved = true;
        wifi_get_rand_macaddr(mac);
        wifi_sta_change_mac_internal(mac, false);
        IOCTL_LOGD(105, LOG_CONN, "Scan using random MAC %02x:%02x:%02x:%02x:%02x:%02x", mac[0], mac[1], mac[2],
                   mac[3], mac[4], mac[5]);
        done = NULL;
        if (cb)
            done = scan_done_restore_mac_wrapper;
        ret = ieee80211_sta_scan(config, done);
        if (!ret) {
            g_rmac_original_scan_cb = cb;
        } else {
            IOCTL_LOGW(106, LOG_SCAN, "Scan failed to start (ret=%d), restoring MAC", ret);
            wifi_sta_change_mac_internal(g_rmac_scan_saved_mac, false);
            g_rmac_scan_saved = false;
            g_rmac_original_scan_cb = NULL;
        }
    } else {
        ret = ieee80211_sta_scan(config, cb);
    }

    if (g_ic.ic_mesh)
        ret = ret ? -1 : 0;

    return ret;
}

int wifi_scan_stop_process(struct ieee80211_ioctl_req *req)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_STA];
    int ret;

    if (vap && vap->byte320 == 1) {
        IOCTL_LOGE(107, LOG_INIT | LOG_IOCTL | LOG_SCAN, "sta is connecting, cannot stop scan process");
        return ESP_ERR_WIFI_STATE;
    }

    if (g_rmac_scan_saved) {
        IOCTL_LOGD(108, LOG_SCAN, "Scan stop during random MAC scan, restoring MAC");
        wifi_sta_change_mac_internal(g_rmac_scan_saved_mac, false);
    }

    g_rmac_scan_saved = false;
    ret = scan_cancel();
    g_rmac_original_scan_cb = NULL;
    IOCTL_LOGD(109, LOG_INIT | LOG_IOCTL | LOG_SCAN, "stop scan");
    if (!g_ic.ic_mesh)
        ret = 0;

    return ret;
}

int wifi_ant_to_ant_type(uint32_t ant)
{
    if (ant == 0)
        return 0;

    if (ant == 1)
        return 1;

    return 2;
}

int wifi_set_scan_params_process(struct ieee80211_ioctl_req *req)
{
    uint8_t reset = req->byte8;

    if (g_wifi_nvs->mode != WIFI_MODE_STA && g_wifi_nvs->mode != WIFI_MODE_APSTA) {
        IOCTL_LOGE(110, LOG_INIT | LOG_IOCTL | LOG_SCAN, "Currently, we do not not support AP mode scan");
        return ESP_ERR_NOT_SUPPORTED;
    }

    if (!g_ic.ic_vap[NET80211_IF_STA]) {
        IOCTL_LOGE(111, LOG_IOCTL | LOG_SCAN, "Station not started yet");
        return -1;
    }

    IOCTL_LOGD(112, LOG_IOCTL | LOG_SCAN, "Start wifi set scan parameters process");
    if (reset) {
        scan_reset_default_app_params();
        return 0;
    }

    return wifi_sta_set_scan_default_params(req->extra.data);
}

int wifi_get_scan_params_process(struct ieee80211_ioctl_req *req)
{
    wifi_scan_default_params_t *params = req->extra.ptr;

    if (__predict_false(!g_ic.ic_vap[NET80211_IF_STA]))
        return ESP_ERR_WIFI_CONN;

    memcpy(params, &app_scan_params, sizeof(app_scan_params));
    IOCTL_LOGD(113, LOG_SCAN, "Get scan duration defaults (in ms): min,max,passive,chan_dwell :(%u,%u,%u,%u)",
               app_scan_params.scan_time.active.min, app_scan_params.scan_time.active.max,
               app_scan_params.scan_time.passive, app_scan_params.home_chan_dwell_time);
    return 0;
}

int cipher_map_net80211_to_public_cipher(uint32_t cipher)
{
    switch (cipher) {
    case 0:
        return WIFI_CIPHER_TYPE_NONE;
    case 1:
        return WIFI_CIPHER_TYPE_TKIP;
    case 3:
        return WIFI_CIPHER_TYPE_CCMP;
    case 7:
        return WIFI_CIPHER_TYPE_WEP40;
    case 8:
        return WIFI_CIPHER_TYPE_WEP104;
    case 10:
        return WIFI_CIPHER_TYPE_SMS4;
    default:
        return WIFI_CIPHER_TYPE_UNKNOWN;
    }
}

int wifi_clear_ap_list_process(struct ieee80211_ioctl_req *req)
{
    if (g_wifi_nvs->mode != WIFI_MODE_STA && g_wifi_nvs->mode != WIFI_MODE_APSTA) {
        IOCTL_LOGD(114, LOG_INIT | LOG_IOCTL | LOG_CONN, "not sta mode, return true\n");
        return ESP_ERR_WIFI_MODE;
    }

    IOCTL_LOGD(115, LOG_CONN, "Clear wifi bss info");
    clear_bss_queue();
    return 0;
}

int wifi_copy_ap_record(wifi_ap_record_t *record, struct scan_bss *bss)
{
    uint8_t authmode;
    uint8_t second;

    if (!record || !bss)
        return ESP_ERR_INVALID_ARG;

    memset(record, 0, sizeof(*record));
    memcpy(record->ssid, bss->ssid, bss->ssid_len);
    memcpy(record->bssid, bss->bssid, sizeof(record->bssid));
    record->primary = bss->primary;
    second = bss->second;
    record->second = second;
    record->rssi = bss->rssi;
    authmode = bss->authmode;
    if (authmode == SCAN_AUTH_WPA3_PSK_DPP)
        record->authmode = WIFI_AUTH_WPA3_PSK;
    else if (authmode == SCAN_AUTH_WPA2_WPA3_PSK_DPP)
        record->authmode = WIFI_AUTH_WPA2_WPA3_PSK;
    else if (authmode == SCAN_AUTH_WPA2_PSK_DPP)
        record->authmode = WIFI_AUTH_WPA2_PSK;
    else
        record->authmode = authmode;
    record->pairwise_cipher = bss->pairwise_cipher;
    record->group_cipher = bss->group_cipher;
    record->ant = wifi_ant_to_ant_type(bss->ant);
    record->bandwidth = second ? WIFI_BW40 : WIFI_BW20;
    record->he_ap.bss_color = bss->he_ap.bss_color;
    record->he_ap.partial_bss_color = bss->he_ap.partial_bss_color;
    record->he_ap.bss_color_disabled = bss->he_ap.bss_color_disabled;
    record->he_ap.bssid_index = bss->he_ap.bssid_index;
    record->phy_11b = bss->phy_flags & BIT(0);
    record->phy_11g = (bss->phy_flags & BIT(1)) >> 1;
    record->phy_11n = (bss->phy_flags & BIT(2)) >> 2;
    record->phy_lr = bss->byte60 & 1;
    record->phy_11ax = (bss->phy_flags & BIT(6)) >> 6;
    record->wps = bss->wps;
    record->ftm_responder = bss->ftm_responder;
    record->akm_dpp = authmode == WIFI_AUTH_DPP || authmode == SCAN_AUTH_WPA2_PSK_DPP ||
                      authmode == SCAN_AUTH_WPA3_PSK_DPP || authmode == SCAN_AUTH_WPA2_WPA3_PSK_DPP;
    memcpy(&record->country, &bss->country, sizeof(record->country));
    return 0;
}

int wifi_get_ap_list_process(struct ieee80211_ioctl_req *req)
{
    uint16_t *number = req->arg.ptr;
    wifi_ap_record_t *ap_records = req->extra.ptr;
    uint16_t apnum = scan_get_apnum();
    struct scan_bss **list;
    struct scan_bss *bss;
    uint16_t expected;
    uint16_t count;
    uint16_t i;
    uint16_t j;

    if (!number || !ap_records) {
        IOCTL_LOGV(116, LOG_IOCTL | LOG_SCAN, "invalid param: number or ap_list is NULL");
        return ESP_ERR_INVALID_ARG;
    }

    if (!apnum) {
        *number = 0;
        IOCTL_LOGV(117, LOG_IOCTL | LOG_SCAN, "scan number 0");
        return 0;
    }

    expected = *number;
    *number = 0;
    list = g_osi_funcs_p->_wifi_malloc(apnum * sizeof(*list));
    if (!list) {
        IOCTL_LOGW(118, LOG_IOCTL, "no mem\n");
        return ESP_ERR_NO_MEM;
    }

    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    count = 0;
    while ((bss = g_ic.bss_queue.stqh_first)) {
        g_ic.bss_queue.stqh_first = bss->next;
        if (!g_ic.bss_queue.stqh_first)
            g_ic.bss_queue.stqh_last = &g_ic.bss_queue.stqh_first;

        for (i = 0; i < count; i++) {
            if (bss->rssi > list[i]->rssi)
                break;
        }

        for (j = count; j > i; j--)
            list[j] = list[j - 1];

        list[i] = bss;
        count++;
    }

    memset(ap_records, 0, expected * sizeof(*ap_records));
    for (i = 0; i < expected && i < count; i++) {
        wifi_copy_ap_record(&ap_records[i], list[i]);
        free_bss_info(list[i]);
    }

    while (i < count)
        free_bss_info(list[i++]);

    g_osi_funcs_p->_free(list);
    scannum = 0;
    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
    *number = count < expected ? count : expected;
    IOCTL_LOGV(119, LOG_IOCTL | LOG_SCAN, "real_num=%d, expected_num=%d, scan_num=%d\n", count, expected, apnum);
    return 0;
}

int wifi_get_ap_record_process(struct ieee80211_ioctl_req *req)
{
    wifi_ap_record_t *record = req->extra.ptr;
    struct scan_bss *bss;

    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    bss = g_ic.bss_queue.stqh_first;
    if (!bss) {
        g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
        return -1;
    }

    g_ic.bss_queue.stqh_first = bss->next;
    if (!g_ic.bss_queue.stqh_first)
        g_ic.bss_queue.stqh_last = &g_ic.bss_queue.stqh_first;

    if (record)
        wifi_copy_ap_record(record, bss);
    free_bss_info(bss);
    scannum--;
    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
    return 0;
}

int wifi_get_ap_info_process(struct ieee80211_ioctl_req *req)
{
    wifi_ap_record_t *record = req->extra.ptr;
    struct ieee80211vap *sta = g_ic.ic_vap[NET80211_IF_STA];
    struct ieee80211_node *ni;
    uint8_t second;

    if (__predict_false(!sta))
        return ESP_ERR_WIFI_CONN;

    ni = sta->iv_bss;
    memset(record, 0, sizeof(*record));
    if (ni) {
        memcpy(record->ssid, ni->ni_ssid, sizeof(ni->ni_ssid));
        memcpy(record->bssid, ni->ni_macaddr, sizeof(record->bssid));
        record->primary = ni->ni_channel.chan;
        second = ni->ni_channel.second;
        record->second = second;
        record->rssi = ni->ni_rssi;
        record->authmode = ni->byte651;
        record->pairwise_cipher = cipher_map_net80211_to_public_cipher(g_ic.sta_pairwise_cipher);
        record->group_cipher = cipher_map_net80211_to_public_cipher(g_ic.sta_group_cipher);
        record->ftm_responder = ni->ni_ftm_responder;
        record->ant = wifi_ant_to_ant_type(ni->ni_ant);
        record->wps = ni->ni_wps;
        record->he_ap.bss_color = ni->ni_heopr_bss_color;
        record->he_ap.bssid_index = ni->ni_mbssid_index;
        record->bandwidth = second ? WIFI_BW40 : WIFI_BW20;
        switch (ni->ni_phymode) {
        case IEEE80211_PHYMODE_11B:
            record->phy_11b = 1;
            if (ni->ni_lr)
                record->phy_lr = 1;
            break;
        case IEEE80211_PHYMODE_11BG:
            record->phy_11b = 1;
            record->phy_11g = 1;
            if (ni->ni_lr)
                record->phy_lr = 1;
            break;
        case IEEE80211_PHYMODE_11BGN:
            record->phy_11b = 1;
            record->phy_11g = 1;
            record->phy_11n = 1;
            if (ni->ni_lr)
                record->phy_lr = 1;
            break;
        case IEEE80211_PHYMODE_LR:
            record->phy_lr = 1;
            break;
        case IEEE80211_PHYMODE_11AX:
            record->phy_11b = 1;
            record->phy_11g = 1;
            record->phy_11n = 1;
            record->phy_11ax = 1;
            if (ni->ni_lr)
                record->phy_lr = 1;
            break;
        default:
            break;
        }

        if (ni->ni_country.schan)
            memcpy(&record->country, &ni->ni_country, sizeof(record->country));

        return 0;
    }

    IOCTL_LOGW(120, LOG_IOCTL, "Haven't to connect to a suitable AP now!");
    return ESP_ERR_WIFI_NOT_CONNECT;
}

int wifi_get_sta_list_process(struct ieee80211_ioctl_req *req)
{
    wifi_sta_list_t *list = req->extra.ptr;
    struct ieee80211vap *ap;
    struct ieee80211_node *ni;
    wifi_mode_t mode;
    uint8_t i;
    int n;

    if (!list)
        return ESP_ERR_INVALID_ARG;

    mode = g_wifi_nvs->mode;
    memset(list, 0, sizeof(*list));
    ap = g_ic.ic_vap[NET80211_IF_AP];
    if (mode != WIFI_MODE_AP && mode != WIFI_MODE_APSTA)
        return ESP_ERR_WIFI_MODE;

    if (!ap)
        return ESP_ERR_WIFI_CONN;

    for (i = 1; i <= g_wifi_nvs->ap_max_connection; i++) {
        ni = i <= IEEE80211_AID_NODE_MAX ? ap->iv_aid_node[i] : ap->iv_aid_node_ext[i - IEEE80211_AID_NODE_MAX - 1];
        if (ni && ni->ni_associd) {
            memcpy(list->sta[list->num].mac, ni->ni_macaddr, sizeof(list->sta[0].mac));
            n = list->num;
            list->sta[n].rssi = ni->ni_rc_rssi;
            list->sta[n].is_mesh_child = ni->byte762;
            switch (ni->ni_phymode) {
            case IEEE80211_PHYMODE_11B:
                list->sta[n].phy_11b = 1;
                if (ni->ni_lr)
                    list->sta[n].phy_lr = 1;
                break;
            case IEEE80211_PHYMODE_11BG:
                list->sta[n].phy_11b = 1;
                list->sta[n].phy_11g = 1;
                if (ni->ni_lr)
                    list->sta[n].phy_lr = 1;
                break;
            case IEEE80211_PHYMODE_11BGN:
                list->sta[n].phy_11b = 1;
                list->sta[n].phy_11g = 1;
                list->sta[n].phy_11n = 1;
                if (ni->ni_lr)
                    list->sta[n].phy_lr = 1;
                break;
            case IEEE80211_PHYMODE_11AX:
                list->sta[n].phy_11b = 1;
                list->sta[n].phy_11g = 1;
                list->sta[n].phy_11n = 1;
                list->sta[n].phy_11ax = 1;
                if (ni->ni_lr)
                    list->sta[n].phy_lr = 1;
                break;
            case IEEE80211_PHYMODE_LR:
                list->sta[n].phy_lr = 1;
                break;
            default:
                break;
            }
            list->num = n + 1;
        }
        if (g_wifi_nvs->ap_max_connection < list->num)
            break;
    }

    return 0;
}

int wifi_set_config_process(struct ieee80211_ioctl_req *req)
{
    static uint8_t overwrite_save_ap_id;
    wifi_sta_config_t *sta;
    struct wifi_nvs *nvs;
    struct wifi_nvs *cur;
    wifi_mode_t mode;
    uint8_t sae_pwe;
    bool changed = false;
    uint8_t i;
    int ret;

    if (req->byte8 == WIFI_IF_STA) {
        if (g_ic.ic_vap[NET80211_IF_STA] && g_ic.ic_vap[NET80211_IF_STA]->byte320 == 1) {
            IOCTL_LOGE(121, WIFI_LOG_SUBMODULE(0) | WIFI_LOG_SUBMODULE(1) | WIFI_LOG_SUBMODULE(3),
                       "sta is connecting, cannot set config");
            return ESP_ERR_WIFI_STATE;
        }

        cnx_clear_blacklist();
        sta = &req->extra.config->sta;
        if (g_ic.ic_mesh && !strnlen((char *)sta->ssid, sizeof(sta->ssid)) && g_ic.ic_vap[NET80211_IF_STA] &&
            g_ic.ic_vap[NET80211_IF_STA]->iv_state != 5) {
            cnx_remove_all_rc();
            g_cnxMgr.word5216 = NULL;
        }

        mode = g_wifi_nvs->mode;
        nvs = wifi_nvs_get();
        if (mode != WIFI_MODE_STA && mode != WIFI_MODE_APSTA)
            return ESP_ERR_WIFI_MODE;

        wifi_nvs_get();
        ret = wifi_sta_config_check(sta);
        if (ret)
            return ret;

        cur = wifi_nvs_get();
        sae_pwe = map_wifi_config_sae_pwe_to_supp(sta->sae_pwe_h2e);
        if (memcmp(cur->sta_ssid.ssid, sta->ssid, sizeof(sta->ssid)) ||
            memcmp(cur->sta_password, sta->password, sizeof(sta->password)) ||
            (sta->bssid_set && memcmp(cur->sta_bssid, sta->bssid, sizeof(sta->bssid))) ||
            cur->sta_bssid_set != sta->bssid_set || (sta->channel && cur->sta_channel != sta->channel) ||
            cur->sta_scan_method != sta->scan_method || cur->sta_sort_method != sta->sort_method ||
            cur->sta_minauth != sta->threshold.authmode || cur->sta_minrssi != sta->threshold.rssi ||
            cur->sta_listen_interval != sta->listen_interval || cur->sta_pmf_capable != sta->pmf_cfg.capable ||
            cur->sta_pmf_required != sta->pmf_cfg.required || cur->sta_rrm_enabled != sta->rm_enabled ||
            cur->sta_mbo_enabled != sta->mbo_enabled || cur->sta_ft != sta->ft_enabled ||
            cur->sta_owe != sta->owe_enabled || cur->sta_transition_disable != sta->transition_disable ||
            cur->sta_bss_retry != sta->failure_retry_cnt ||
            cur->sta_sae_h2e != sae_pwe ||
            cur->sta_sae_pk_mode != sta->sae_pk_mode ||
            memcmp(cur->sta_sae_h2e_id, sta->sae_h2e_identifier, sizeof(cur->sta_sae_h2e_id)) ||
            cur->sta_he_dcm != sta->he_dcm_set || cur->byte1098 != sta->he_dcm_max_constellation_tx ||
            cur->byte1099 != sta->he_dcm_max_constellation_rx || cur->he_mcs9 != sta->he_mcs9_enabled ||
            cur->su_bmfmee_disabled != sta->he_su_beamformee_disabled ||
            cur->byte1102 != sta->he_trig_su_bmforming_feedback_disabled ||
            cur->byte1103 != sta->he_trig_mu_bmforming_partial_feedback_disabled ||
            cur->byte1104 != sta->he_trig_cqi_feedback_disabled ||
            cur->sta_wpa3_com_d != sta->disable_wpa3_compatible_mode || cur->sta_btm_enabled != sta->btm_enabled) {
            g_ic.sta_owe_trans_disabled = 0;
            g_ic.sta_sae_pk_only = 0;
            g_ic.sta_wpa2_authmode_disabled = 0;
            changed = true;
        }

        for (i = 0; i < 5; i++) {
            if (!memcmp(nvs->sta_ap_records[i].ssid.ssid, sta->ssid, sizeof(sta->ssid))) {
                sae_pwe = map_wifi_config_sae_pwe_to_supp(sta->sae_pwe_h2e);
                if (!memcmp(nvs->sta_ap_records[i].password, sta->password, sizeof(sta->password)) &&
                    !memcmp(nvs->sta_sae_h2e_id, sta->sae_h2e_identifier, sizeof(nvs->sta_sae_h2e_id)) &&
                    nvs->sta_sae_h2e == sae_pwe &&
                    nvs->sta_sae_pk_mode == sta->sae_pk_mode && nvs->sta_ft == sta->ft_enabled &&
                    nvs->sta_owe == sta->owe_enabled) {
                    g_ic.byte616 = true;
                    if (!wifi_pmk_is_valid(nvs->sta_ap_records[i].pmk))
                        g_ic.sta_reset_nvs_pmk = 1;
                    else
                        g_ic.sta_reset_nvs_pmk = 0;
                } else {
                    if (g_ic.wpa_cb->wpa_config_reload)
                        g_ic.wpa_cb->wpa_config_reload();
                    g_ic.sta_reset_nvs_pmk = 1;
                    g_ic.byte616 = false;
                }

                if (changed) {
                    ret = wifi_station_set_config_local_2(sta, i, true);
                    goto done;
                }
                goto config_done;
            }
        }

        g_ic.byte616 = false;
        g_ic.sta_reset_nvs_pmk = 1;
        for (i = 0; i < 5; i++) {
            if (nvs->sta_ap_records[i].ssid.len == 0 || nvs->sta_ap_records[i].ssid.len == -1) {
                ret = wifi_station_set_config_local_2(sta, i, true);
                goto done;
            }
        }

        if (overwrite_save_ap_id == 5)
            overwrite_save_ap_id = 0;
        ret = wifi_station_set_config_local_2(sta, overwrite_save_ap_id, true);
        overwrite_save_ap_id++;
    } else {
        if (req->byte8 != WIFI_IF_AP || !net80211_funcs->_wifi_softap_set_config)
            return ESP_ERR_INVALID_ARG;
        ret = net80211_funcs->_wifi_softap_set_config(&req->extra.config->ap, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    }

done:
    if (ret)
        return ret;

config_done:
    if (g_ic.wpa_cb)
        g_ic.wpa_cb->wpa_config_done();
    return 0;
}

static bool wifi_phy_mode_is_valid(uint8_t ifx, uint32_t phymode, wifi_band_t band)
{
    wifi_mode_t mode;

    if (band == WIFI_BAND_2G) {
        if (phymode < WIFI_NVS_PHYMODE_11B || phymode > WIFI_NVS_PHYMODE_11BGNAX)
            return false;
    } else if (phymode < WIFI_NVS_PHYMODE_11BGN || phymode > WIFI_NVS_PHYMODE_11BGNAX) {
        return false;
    }

    mode = g_wifi_nvs->mode;
    if (ifx == WIFI_IF_AP)
        return mode == WIFI_MODE_AP || mode == WIFI_MODE_APSTA;
    if (ifx == WIFI_IF_STA)
        return mode == WIFI_MODE_STA || mode == WIFI_MODE_APSTA;

    return false;
}

static bool wifi_phy_mode_is_modified(uint8_t ifx, uint32_t phymode, uint8_t lowrate, wifi_band_t band)
{
    uint32_t current;

    if (band == WIFI_BAND_2G)
        current = ifx == WIFI_IF_AP ? g_wifi_nvs->ap_phymode : g_wifi_nvs->sta_phymode;
    else
        current = ifx == WIFI_IF_AP ? g_wifi_nvs->ap_phymode_5g : g_wifi_nvs->sta_phymode_5g;

    if (phymode != current)
        return true;

    if (ifx == WIFI_IF_STA) {
        if (g_wifi_nvs->sta_lowrate != lowrate)
            return true;
        if (wifi_nvs_compare_cfg_diff(band != WIFI_BAND_5G ? WIFI_NVS_STA_PHYMODE : WIFI_NVS_STA_PHYMODE_5G, &phymode) ||
            wifi_nvs_compare_cfg_diff(WIFI_NVS_STA_LOWRATE, &lowrate))
            return true;
    }

    if (ifx == WIFI_IF_AP) {
        if (g_wifi_nvs->ap_lowrate != lowrate)
            return true;
        if (wifi_nvs_compare_cfg_diff(band == WIFI_BAND_5G ? WIFI_NVS_AP_PHYMODE_5G : WIFI_NVS_AP_PHYMODE, &phymode) ||
            wifi_nvs_compare_cfg_diff(WIFI_NVS_AP_LOWRATE, &lowrate))
            return true;
    }

    return false;
}

int wifi_set_protocol_process(struct ieee80211_ioctl_req *req)
{
    uint8_t ifx = req->byte8;
    uint8_t phymode = req->byte9;
    uint8_t lowrate = req->byte10;
    uint8_t mode = ifx == WIFI_IF_STA ? WIFI_MODE_STA : WIFI_MODE_AP;
    bool modified = false;
    int ret;

    if (phymode) {
        if (!wifi_phy_mode_is_valid(ifx, phymode, WIFI_BAND_2G))
            return ESP_ERR_INVALID_ARG;

        modified = wifi_phy_mode_is_modified(ifx, phymode, lowrate, WIFI_BAND_2G);
    }

    if (!modified)
        return 0;

    _do_wifi_stop(mode);
    ret = ieee80211_set_phy_mode(ifx, WIFI_BAND_2G, phymode, lowrate);
    _do_wifi_start(mode);

    return ret != 0;
}

int wifi_get_protocol_process(struct ieee80211_ioctl_req *req)
{
    uint8_t *protocol = req->arg.ptr;
    uint8_t phymode;
    bool lr;

    if (req->byte8 == WIFI_IF_AP) {
        phymode = g_wifi_nvs->ap_phymode;
        lr = g_wifi_nvs->ap_lowrate != 0;
    } else if (req->byte8 == WIFI_IF_STA) {
        phymode = g_wifi_nvs->sta_phymode;
        lr = g_wifi_nvs->sta_lowrate != 0;
    } else {
        return ESP_ERR_INVALID_ARG;
    }

    if (!protocol)
        return 0;

    if (phymode == WIFI_NVS_PHYMODE_LR && lr)
        *protocol = WIFI_PROTOCOL_LR;
    else if (phymode == WIFI_NVS_PHYMODE_11B)
        *protocol = lr ? WIFI_PROTOCOL_11B | WIFI_PROTOCOL_LR : WIFI_PROTOCOL_11B;
    else if (phymode == WIFI_NVS_PHYMODE_11BG)
        *protocol = lr ? WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_LR :
                         WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G;
    else if (phymode == WIFI_NVS_PHYMODE_11BGN)
        *protocol = lr ? WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N | WIFI_PROTOCOL_LR :
                         WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N;
    else if (phymode == WIFI_NVS_PHYMODE_11BGNAX)
        *protocol = lr ? WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N | WIFI_PROTOCOL_11AX |
                             WIFI_PROTOCOL_LR :
                         WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N | WIFI_PROTOCOL_11AX;
    else
        *protocol = 0;

    return 0;
}

int wifi_get_protocols_process(struct ieee80211_ioctl_req *req)
{
    uint16_t *protocols = req->arg.ptr;
    uint8_t phymode;
    bool lr;

    if (req->byte8 == WIFI_IF_AP) {
        phymode = g_wifi_nvs->ap_phymode;
        lr = g_wifi_nvs->ap_lowrate != 0;
    } else if (req->byte8 == WIFI_IF_STA) {
        phymode = g_wifi_nvs->sta_phymode;
        lr = g_wifi_nvs->sta_lowrate != 0;
    } else {
        return ESP_ERR_INVALID_ARG;
    }

    if (!protocols)
        return 0;

    if (phymode == WIFI_NVS_PHYMODE_LR && lr)
        *protocols = WIFI_PROTOCOL_LR;
    else if (phymode == WIFI_NVS_PHYMODE_11B)
        *protocols = lr ? WIFI_PROTOCOL_11B | WIFI_PROTOCOL_LR : WIFI_PROTOCOL_11B;
    else if (phymode == WIFI_NVS_PHYMODE_11BG)
        *protocols = lr ? WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_LR :
                          WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G;
    else if (phymode == WIFI_NVS_PHYMODE_11BGN)
        *protocols = lr ? WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N | WIFI_PROTOCOL_LR :
                          WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N;
    else if (phymode == WIFI_NVS_PHYMODE_11BGNAX)
        *protocols = lr ? WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N | WIFI_PROTOCOL_11AX |
                              WIFI_PROTOCOL_LR :
                          WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N | WIFI_PROTOCOL_11AX;
    else
        *protocols = 0;

    return 0;
}

int wifi_set_bw_nvs(uint8_t ifx, wifi_bandwidth_t bw, wifi_band_t band)
{
    int ret;

    if (ifx == WIFI_IF_STA && g_wifi_nvs->sta_bandwidth != bw) {
        g_wifi_nvs->sta_bandwidth = bw;
        ret = wifi_nvs_set(WIFI_NVS_STA_BW, g_wifi_nvs->sta_bandwidth, g_ic.ic_storage == WIFI_STORAGE_FLASH);
        if (ret)
            return ret;
    } else if (ifx == WIFI_IF_AP && g_wifi_nvs->ap_bandwidth != bw) {
        g_wifi_nvs->ap_bandwidth = bw;
        ret = wifi_nvs_set(WIFI_NVS_AP_BW, g_wifi_nvs->ap_bandwidth, g_ic.ic_storage == WIFI_STORAGE_FLASH);
        if (ret)
            return ret;
    } else if (ifx == WIFI_IF_STA && wifi_nvs_compare_cfg_diff(WIFI_NVS_STA_BW, &bw)) {
        g_wifi_nvs->sta_bandwidth = bw;
        ret = wifi_nvs_set(WIFI_NVS_STA_BW, bw, g_ic.ic_storage == WIFI_STORAGE_FLASH);
        if (ret)
            return ret;
    } else if (ifx == WIFI_IF_AP && wifi_nvs_compare_cfg_diff(WIFI_NVS_AP_BW, &bw)) {
        g_wifi_nvs->ap_bandwidth = bw;
        ret = wifi_nvs_set(WIFI_NVS_AP_BW, bw, g_ic.ic_storage == WIFI_STORAGE_FLASH);
        if (ret)
            return ret;
    }

    return wifi_nvs_commit();
}

static bool wifi_phy_bw_is_modified(uint8_t ifx, uint32_t bw, wifi_band_t band)
{
    uint32_t current;

    if (band == WIFI_BAND_2G)
        current = ifx == WIFI_IF_AP ? g_wifi_nvs->ap_bandwidth : g_wifi_nvs->sta_bandwidth;
    else
        current = ifx == WIFI_IF_AP ? g_wifi_nvs->ap_bandwidth_5g : g_wifi_nvs->sta_bandwidth_5g;

    if (bw != current)
        return true;

    if (ifx == WIFI_IF_STA) {
        if (wifi_nvs_compare_cfg_diff(band != WIFI_BAND_5G ? WIFI_NVS_STA_BW : WIFI_NVS_STA_BW_5G, &bw))
            return true;
    }

    if (ifx == WIFI_IF_AP) {
        if (wifi_nvs_compare_cfg_diff(band == WIFI_BAND_5G ? WIFI_NVS_AP_BW_5G : WIFI_NVS_AP_BW, &bw))
            return true;
    }

    return false;
}

int wifi_set_bw_process(struct ieee80211_ioctl_req *req)
{
    uint8_t ifx = req->byte8;
    uint8_t bw = req->byte9;
    uint8_t bw_5g = req->byte10;
    uint8_t mode = ifx == WIFI_IF_STA ? WIFI_MODE_STA : WIFI_MODE_AP;
    bool modified = false;
    bool modified_5g = false;

    if (bw) {
        if (!wifi_phy_bw_is_valid(ifx, bw, WIFI_BAND_2G))
            return ESP_ERR_INVALID_ARG;

        if (wifi_phy_bw_is_modified(ifx, bw, WIFI_BAND_2G))
            modified = true;
    }

    if (bw_5g) {
        if (!wifi_phy_bw_is_valid(ifx, bw_5g, WIFI_BAND_5G))
            return ESP_ERR_INVALID_ARG;

        if (wifi_phy_bw_is_modified(ifx, bw_5g, WIFI_BAND_5G))
            modified_5g = true;
    }

    if (!modified && !modified_5g)
        return 0;

    _do_wifi_stop(mode);
    if (modified) {
        if (!wifi_set_bw_nvs(ifx, bw, WIFI_BAND_2G))
            ieee80211_set_phy_bw(ifx, bw, WIFI_BAND_2G);
    }
    _do_wifi_start(mode);

    return 0;
}

int wifi_get_bw_process(struct ieee80211_ioctl_req *req)
{
    uint32_t *bw = req->arg.ptr;

    if (req->byte8 == WIFI_IF_AP) {
        if (bw)
            *bw = g_wifi_nvs->ap_bandwidth;
    } else if (bw) {
        *bw = g_wifi_nvs->sta_bandwidth;
    }

    return 0;
}

int wifi_set_home_channel_process(struct ieee80211_ioctl_req *req)
{
    uint8_t primary = req->byte8;
    uint8_t second = req->byte9;
    struct chm_chan chan;

    if (!wifi_check_chan_param(primary, second))
        return ESP_ERR_INVALID_ARG;

    chan.chan = primary;
    chan.second = second;
    chm_set_home_channel(&chan);
    return 0;
}

int wifi_get_channel_process(struct ieee80211_ioctl_req *req)
{
    uint8_t *primary = req->arg.ptr;
    uint8_t *second;
    struct chm_chan *chan;

    if (!primary)
        return ESP_ERR_INVALID_ARG;

    second = req->extra.ptr;
    if (!second)
        return ESP_ERR_INVALID_ARG;

    chan = chm_get_current_channel();
    *primary = chan->chan;
    *second = chan->second;
    return 0;
}

int wifi_get_home_channel_process(struct ieee80211_ioctl_req *req)
{
    uint8_t *primary = req->arg.ptr;
    uint8_t *second;
    struct chm_chan *chan;

    if (!primary)
        return ESP_ERR_INVALID_ARG;

    second = req->extra.ptr;
    if (!second)
        return ESP_ERR_INVALID_ARG;

    chan = chm_get_home_channel();
    *primary = chan->chan;
    *second = chan->second;
    return 0;
}

int wifi_check_home_channel(void)
{
    struct chm_chan *chan = chm_get_home_channel();
    uint8_t mode = g_wifi_nvs->mode;

    chm_get_band_from_chan(chan->chan);
    if (mode == WIFI_MODE_AP || mode == WIFI_MODE_APSTA) {
        if (ieee80211_regdomain_check_ap_channel(chan->chan))
            goto adjust;
    } else if (ieee80211_regdomain_check_channel(chan->chan) || mode < WIFI_MODE_STA || mode > WIFI_MODE_NAN) {
        goto adjust;
    }

    _do_wifi_stop(mode);
    wifi_nvs_set(WIFI_NVS_AP_CHANNEL, ieee80211_regdomain_ap_min_chan(1), g_ic.ic_storage == WIFI_STORAGE_FLASH);
    ieee80211_adjust_2nd_chan();
    _do_wifi_start(mode);
    return wifi_nvs_commit();

adjust:
    ieee80211_adjust_2nd_chan();
    return wifi_nvs_commit();
}

int wifi_set_ps_process(struct ieee80211_ioctl_req *req)
{
    pm_set_sleep_type(req->byte8);
    return 0;
}

int wifi_set_country(struct ieee80211_ioctl_req *req)
{
    const wifi_country_t *country = req->arg.ptr;
    struct wifi_nvs *nvs = g_wifi_nvs;
    wifi_country_t info = { 0 };
    uint8_t max_chan;
    int ret;

    if (!country)
        return ESP_ERR_INVALID_ARG;

    if (ieee80211_regdomain_get_country_info(country->cc, &info, &max_chan) < 0) {
        IOCTL_LOGI(123, LOG_IOCTL, "invalid country code string cc=%c%c%c\n", country->cc[0], country->cc[1],
                   country->cc[2]);
        return ESP_ERR_INVALID_ARG;
    }

    if (country->schan < info.schan || country->schan > max_chan) {
        IOCTL_LOGI(124, LOG_IOCTL, "invalid schan: %d\n", country->schan);
        return ESP_ERR_INVALID_ARG;
    }

    if (!country->nchan || country->nchan + country->schan > 15) {
        IOCTL_LOGI(125, LOG_IOCTL, "invalid nchan: schan=%d nchan=%d\n", country->schan, country->nchan);
        return ESP_ERR_INVALID_ARG;
    }

    IOCTL_LOGI(126, LOG_IOCTL, "(2.4G)set country: cc=%c%c%c schan=%d nchan=%d policy=%d", country->cc[0],
               country->cc[1], country->cc[2], country->schan, country->nchan, country->policy);
    if (nvs->country.cc[0] == country->cc[0] && nvs->country.cc[1] == country->cc[1] &&
        nvs->country.cc[2] == country->cc[2] && nvs->country.schan == country->schan &&
        nvs->country.nchan == country->nchan && nvs->country.policy == country->policy)
        return 0;

    memcpy(&nvs->country, country, sizeof(nvs->country));
    if (nvs->country.cc[2] != ' ' && nvs->country.cc[2] != 'I' && nvs->country.cc[2] != 'O' &&
        nvs->country.cc[2] != 'X')
        nvs->country.cc[2] = ' ';
    nvs->country.max_tx_power = info.max_tx_power;
    ret = wifi_nvs_set(WIFI_NVS_COUNTRY, (uint32_t)&nvs->country, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;

    ret = wifi_nvs_commit();
    if (ret)
        return ret;

    ieee80211_update_phy_country();
    g_ic.byte540 = 1;
    if (g_ic.ic_wifi_state > WIFI_STATE_INIT)
        return wifi_check_home_channel() ? -1 : 0;

    return 0;
}

int wifi_get_country(struct ieee80211_ioctl_req *req)
{
    wifi_country_t *country = req->arg.ptr;
    const wifi_country_t *current = ieee80211_regdomain_get_country();

    if (!country)
        return ESP_ERR_INVALID_ARG;

    memcpy(country, current, sizeof(*country));
    switch (country->cc[2]) {
    case ' ':
    case 'I':
    case 'O':
    case 'X':
        break;
    default:
        country->cc[2] = ' ';
        break;
    }

    return 0;
}

static uint8_t wifi_ap_band_channel(uint8_t band)
{
    if (band == WIFI_BAND_2G)
        return g_wifi_nvs->ap_channel;
    return g_wifi_nvs->ap_channel_5g;
}

static void wifi_ap_band_second(struct chm_chan *chan, uint8_t band)
{
    if (band == WIFI_BAND_2G) {
        if (g_wifi_nvs->ap_phymode != WIFI_NVS_PHYMODE_11BGN)
            goto no_secondary;
        if (g_wifi_nvs->ap_bandwidth != WIFI_BW40)
            goto no_secondary;
        chan->second = g_wifi_nvs->ap_second_chan;
        return;
    }
    if (g_wifi_nvs->ap_phymode_5g != WIFI_NVS_PHYMODE_11BGN)
        goto no_secondary;
    if (g_wifi_nvs->ap_bandwidth_5g != WIFI_BW40)
        goto no_secondary;
    chan->second = g_wifi_nvs->ap_second_chan_5g;
    return;

no_secondary:
    chan->second = WIFI_SECOND_CHAN_NONE;
}

int wifi_set_band_process(struct ieee80211_ioctl_req *req)
{
    uint8_t band = req->byte8;
    wifi_mode_t mode = g_wifi_nvs->mode;
    struct ieee80211vap *sta = g_ic.ic_vap[NET80211_IF_STA];
    struct ieee80211vap *ap = g_ic.ic_vap[NET80211_IF_AP];
    uint8_t scan_state = gScanStruct.byte70;
    bool sta_idle = false;
    bool ap_idle;
    bool allowed;
    int i;

    if (chm_get_current_band() == band)
        return 0;

    if (mode == WIFI_MODE_STA || mode == WIFI_MODE_APSTA) {
        if (!sta)
            sta_idle = true;
        else if (!sta->iv_state)
            sta_idle = !(scan_state & 1);
    }

    if (mode == WIFI_MODE_AP || mode == WIFI_MODE_APSTA) {
        int busy = 0;

        for (i = 1; i <= g_wifi_nvs->ap_max_connection; i++) {
            if (ap && (i <= IEEE80211_AID_NODE_MAX ? ap->iv_aid_node[i] :
                                                    ap->iv_aid_node_ext[i - IEEE80211_AID_NODE_MAX - 1]))
                busy = true;
        }
        ap_idle = !busy;
    } else {
        ap_idle = false;
    }

    if (mode == WIFI_MODE_STA)
        allowed = sta_idle;
    else if (mode == WIFI_MODE_AP)
        allowed = ap_idle;
    else if (mode == WIFI_MODE_APSTA)
        allowed = sta_idle && ap_idle;
    else
        allowed = mode == WIFI_MODE_NULL;

    if (!allowed) {
        IOCTL_LOGW(128, LOG_IOCTL,
                   "STA is scanning or connecting, or AP has connected with external STAs, cannot set band\n");
        return -1;
    }

    {
        struct chm_chan chan;

        chan.chan = 0;
        chan.second = 0;
        IOCTL_LOGI(127, LOG_IOCTL, "wifi set band, new band %d, old band %d", band, chm_get_current_band());
        if (mode == WIFI_MODE_AP || mode == WIFI_MODE_APSTA) {
            chan.chan = wifi_ap_band_channel(band);
            wifi_ap_band_second(&chan, band);
        } else if (band == WIFI_BAND_5G) {
            chan.chan = 36;
        } else {
            chan.chan = 1;
        }

        chm_set_home_channel(&chan);
        chm_set_current_channel(&chan);
        if (ap)
            ap->iv_channel = chan;
    }

    return 0;
}

int wifi_set_band_mode_process(struct ieee80211_ioctl_req *req)
{
    wifi_band_mode_t band_mode = req->byte8;
    wifi_band_mode_t old = g_wifi_nvs->band_mode;
    wifi_mode_t mode = g_wifi_nvs->mode;
    struct ieee80211vap *sta;
    struct ieee80211vap *ap;
    bool busy = false;
    bool restart = true;
    int ret;
    int i;

    g_ic.ic_band_mode = band_mode;
    if (band_mode == old) {
        if (wifi_nvs_compare_cfg_diff(WIFI_NVS_BAND_MODE, &band_mode)) {
            g_wifi_nvs->band_mode = band_mode;
            ret = wifi_nvs_set(WIFI_NVS_BAND_MODE, band_mode, g_ic.ic_storage == WIFI_STORAGE_FLASH);
            if (ret)
                return ret;
        }
    } else {
        g_wifi_nvs->band_mode = band_mode;
        ret = wifi_nvs_set(WIFI_NVS_BAND_MODE, band_mode, g_ic.ic_storage == WIFI_STORAGE_FLASH);
        if (ret)
            return ret;

        IOCTL_LOGI(129, LOG_IOCTL, "wifi set band mode, new band mode %d, old band mode %d", band_mode, old);
        sta = g_ic.ic_vap[NET80211_IF_STA];
        ap = g_ic.ic_vap[NET80211_IF_AP];
        if ((mode == WIFI_MODE_STA || mode == WIFI_MODE_APSTA) && sta)
            busy = sta->iv_state != 0;

        if (mode == WIFI_MODE_AP || mode == WIFI_MODE_APSTA) {
            for (i = 1; i <= g_wifi_nvs->ap_max_connection; i++) {
                if (ap && (i <= IEEE80211_AID_NODE_MAX ? ap->iv_aid_node[i] :
                                                        ap->iv_aid_node_ext[i - IEEE80211_AID_NODE_MAX - 1])) {
                    busy = true;
                    break;
                }
            }
        }

        if (busy) {
            if (old == WIFI_BAND_MODE_2G_ONLY) {
                if (band_mode & WIFI_BAND_MODE_2G_ONLY)
                    restart = false;
            } else if (old == WIFI_BAND_MODE_5G_ONLY) {
                if (band_mode & WIFI_BAND_MODE_5G_ONLY)
                    restart = false;
            } else {
                uint8_t home = chm_get_band_from_chan(chm_get_home_channel()->chan);
                wifi_band_t current = chm_get_band_from_chan(chm_get_current_channel()->chan);

                if (((band_mode == WIFI_BAND_MODE_2G_ONLY && home == WIFI_BAND_2G) ||
                     (band_mode == WIFI_BAND_MODE_5G_ONLY && home == WIFI_BAND_5G)) &&
                    !(gScanStruct.byte70 & 1) && (!is_off_channel() || current == home))
                    restart = false;
            }
        }

        if (restart) {
            _do_wifi_stop(mode);
            ieee80211_scan_deattach();
            chm_init(&g_ic);
            ieee80211_scan_attach(&g_ic);
            _do_wifi_start(mode);
        }

        g_ic.byte540 = 1;
    }

    return wifi_nvs_commit();
}

int wifi_restart_process(struct ieee80211_ioctl_req *req)
{
    wifi_mode_t mode = g_wifi_nvs->mode;

    if (mode == WIFI_MODE_STA || mode == WIFI_MODE_APSTA)
        wifi_station_stop();

    if ((mode == WIFI_MODE_AP || mode == WIFI_MODE_APSTA) && net80211_funcs->_wifi_softap_stop)
        ((void (*)(void))net80211_funcs->_wifi_softap_stop)();

    return true;
}

int wifi_set_rxcb_process(struct ieee80211_ioctl_req *req)
{
    void *fn = req->arg.ptr;
    int ret = 0;

    if (req->byte8 == WIFI_IF_STA)
        wifi_sta_reg_rxcb(fn);
    else if (req->byte8 == WIFI_IF_AP)
        wifi_ap_reg_rxcb(fn);
    else
        ret = ESP_ERR_INVALID_ARG;

    return ret;
}

int wifi_restore_process(struct ieee80211_ioctl_req *req)
{
    misc_nvs_restore();
    wifi_nvs_restore();
    return 0;
}

int wifi_set_vnd_ie_cb_process(struct ieee80211_ioctl_req *req)
{
    g_ic.vnd_ie_cb = req->arg.ptr;
    g_ic.vnd_ie_cb_ctx = &req->extra;
    return 0;
}

int wifi_set_vnd_ie_cb_with_ret_process(struct ieee80211_ioctl_req *req)
{
    g_ic.vnd_ie_cb_with_ret = req->arg.ptr;
    g_ic.vnd_ie_cb_with_ret_ctx = &req->extra;
    return 0;
}

int wifi_set_max_tpw(struct ieee80211_ioctl_req *req)
{
    phy_set_most_tpw((int8_t)req->byte8);
    hal_init_tx_pwr();
    return 0;
}

int wifi_set_event_mask(struct ieee80211_ioctl_req *req)
{
    g_wifi_event_mask = req->arg.value;
    return 0;
}

int wifi_set_csi(struct ieee80211_ioctl_req *req)
{
    return ic_set_csi(req->byte8 != 0);
}

int wifi_csi_set_config(struct ieee80211_ioctl_req *req)
{
    return ic_csi_set_config(&req->extra.csi_config);
}

int wifi_ant_config_check(const wifi_ant_config_t *config)
{
    if (config->rx_ant_mode >= WIFI_ANT_MODE_MAX || config->tx_ant_mode >= WIFI_ANT_MODE_MAX ||
        config->rx_ant_default >= WIFI_ANT_MAX) {
        IOCTL_LOGE(131, LOG_IOCTL, "invalid wifi antenna: rx=%d, tx=%d default=%d\n", config->rx_ant_mode,
                   config->tx_ant_mode, config->rx_ant_default);
        return ESP_ERR_INVALID_ARG;
    }

    if (config->rx_ant_mode != WIFI_ANT_MODE_AUTO && config->tx_ant_mode == WIFI_ANT_MODE_AUTO) {
        IOCTL_LOGE(132, LOG_IOCTL, "If tx ant is WIFI_ANT_AUTO, also need to set rx ant to WIFI_ANT_AUTO");
        return ESP_ERR_INVALID_ARG;
    }

    return 0;
}

WIFI_RX_IRAM_SECTION(133) int wifi_ant_update(void)
{
    wifi_ant_config_t *config = &g_ic.ant_config;
    uint8_t ant0 = config->enabled_ant0;
    uint8_t ant1 = config->enabled_ant1;
    uint8_t rx_ant0, rx_ant1, tx_ant0, tx_ant1;
    bool rx_auto;
    int ret;

    ret = wifi_ant_config_check(config);
    if (ret)
        return ESP_ERR_INVALID_ARG;

    switch (config->rx_ant_mode) {
    case WIFI_ANT_MODE_ANT1:
        rx_auto = false;
        rx_ant0 = ant1;
        rx_ant1 = ant1;
        break;
    case WIFI_ANT_MODE_AUTO:
        rx_auto = true;
        rx_ant0 = ant0;
        rx_ant1 = ant1;
        break;
    default:
        rx_auto = false;
        rx_ant0 = ant0;
        rx_ant1 = ant0;
        break;
    }

    switch (config->tx_ant_mode) {
    case WIFI_ANT_MODE_ANT1:
        tx_ant0 = ant1;
        tx_ant1 = ant1;
        break;
    case WIFI_ANT_MODE_AUTO:
        tx_ant0 = ant0;
        tx_ant1 = ant1;
        break;
    default:
        tx_ant0 = ant0;
        tx_ant1 = ant0;
        break;
    }

    ant_dft_cfg(config->rx_ant_default == WIFI_ANT_ANT1);
    ant_wifitx_cfg(tx_ant0, tx_ant1);
    ant_wifirx_cfg(rx_auto, rx_ant0, rx_ant1);
    return ret;
}

int wifi_set_fix_rate_process(struct ieee80211_ioctl_req *req)
{
    uint8_t ifx = req->byte8;
    uint8_t enable;
    uint32_t rate;

    if (ifx > 2)
        return ESP_ERR_INVALID_ARG;

    enable = req->byte9;
    rate = req->arg.value;
    if (enable) {
        if (rate >= WIFI_PHY_RATE_MAX) {
            IOCTL_LOGE(134, LOG_IOCTL, "invalid rate: %d", rate);
            return ESP_ERR_INVALID_ARG;
        }

        if (g_wifi_menuconfig.ampdu_tx_enable) {
            IOCTL_LOGE(135, LOG_IOCTL, "can't set fix rate when tx ampdu is enabled");
            return ESP_ERR_NOT_SUPPORTED;
        }
    }

    return ic_set_fix_rate(ifx, enable != 0, rate);
}

int wifi_deauth_sta_process(struct ieee80211_ioctl_req *req)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_AP];
    struct ieee80211_node *ni;
    uint16_t aid = req->arg.value;
    uint32_t mode;
    int max_conn;
    uint8_t i;
    int disassoc_ret;
    int deauth_ret;

    if (!vap)
        return ESP_ERR_INVALID_ARG;

    mode = g_wifi_nvs->mode;
    if (mode != WIFI_MODE_AP && mode != WIFI_MODE_APSTA)
        return ESP_ERR_WIFI_MODE;

    if (!(vap->byte321 & BIT(0)))
        return ESP_ERR_WIFI_NOT_STARTED;

    max_conn = g_wifi_nvs->ap_max_connection;
    if (aid > max_conn)
        return ESP_ERR_INVALID_ARG;

    if (!aid) {
        for (i = 1; i <= g_wifi_nvs->ap_max_connection; i++) {
            ni = i <= IEEE80211_AID_NODE_MAX ? vap->iv_aid_node[i] :
                                             vap->iv_aid_node_ext[i - IEEE80211_AID_NODE_MAX - 1];
            if (ni) {
                disassoc_ret = ieee80211_send_mgmt(ni, 0xa0, WIFI_REASON_AUTH_EXPIRE);
                deauth_ret = ieee80211_send_mgmt(ni, 0xc0, WIFI_REASON_AUTH_EXPIRE);
                ni->half1260 = WIFI_REASON_AUTH_EXPIRE;
                if (deauth_ret && disassoc_ret)
                    cnx_node_leave(ni);
            }
        }
    } else {
        ni = aid <= IEEE80211_AID_NODE_MAX ? vap->iv_aid_node[aid] :
                                           vap->iv_aid_node_ext[aid - IEEE80211_AID_NODE_MAX - 1];
        if (ni) {
            disassoc_ret = ieee80211_send_mgmt(ni, 0xa0, WIFI_REASON_AUTH_EXPIRE);
            deauth_ret = ieee80211_send_mgmt(ni, 0xc0, WIFI_REASON_AUTH_EXPIRE);
            ni->half1260 = WIFI_REASON_AUTH_EXPIRE;
            if (deauth_ret && disassoc_ret)
                cnx_node_leave(ni);
        }
    }

    return 0;
}

bool wifi_wps_is_started(void)
{
    return s_wps_start;
}

int wifi_set_wps_start_flag(bool start)
{
    wifi_ipc_config_t cfg;

    if (start)
        cfg.fn = wifi_wps_start;
    else
        cfg.fn = wifi_wps_stop;
    cfg.arg = NULL;
    cfg.arg_size = 0;
    return esp_wifi_ipc_internal(&cfg, true);
}

bool wifi_wpa2_is_started(void)
{
    return s_wpa2_start;
}

int wifi_wpa2_ent_enable_process(struct ieee80211_ioctl_req *req)
{
    wifi_wpa2_param_t *param = req->arg.ptr;

    if (!param || !param->fn) {
        IOCTL_LOGE(136, LOG_IOCTL, "wpa2 ent enable, invalid param(%p)", param);
        return ESP_ERR_INVALID_ARG;
    }

    s_wpa2_start = true;
    return param->fn(param->param);
}

int wifi_wpa2_ent_disable_process(struct ieee80211_ioctl_req *req)
{
    wifi_wpa2_param_t *param = req->arg.ptr;

    if (!param || !param->fn) {
        IOCTL_LOGE(137, LOG_IOCTL, "wpa2 ent enable, invalid param(%p)", param);
        return ESP_ERR_INVALID_ARG;
    }

    s_wpa2_start = false;
    return param->fn(param->param);
}

int wifi_set_log_mod_process(struct ieee80211_ioctl_req *req)
{
    uint8_t module = req->byte8;
    uint8_t submodule;
    uint8_t enable;
    uint8_t index;
    uint32_t *mod;
    int i;

    if (module > 6)
        return ESP_ERR_INVALID_ARG;

    submodule = req->byte9;
    enable = req->byte10;
    if (module == 0) {
        if (enable) {
            for (i = 0; i < 6; i++)
                g_log_mod[i] = 0xffffffff;
        } else {
            for (i = 0; i < 6; i++)
                g_log_mod[i] = 0;
        }
        return 0;
    }

    index = module - 1;
    mod = &g_log_mod[index];
    if (!submodule) {
        if (enable)
            *mod = 0xffffffff;
        else
            *mod = 0;
    } else if (enable) {
        *mod |= submodule;
    } else {
        *mod &= ~submodule;
    }

    return 0;
}

int wifi_set_wps_type_process(struct ieee80211_ioctl_req *req)
{
    if (req->byte8 >= 9) {
        IOCTL_LOGE(138, LOG_IOCTL, "invalid wps type %d", req->byte8);
        return ESP_ERR_INVALID_ARG;
    }

    g_misc_nvs->wps_type = req->byte8;
    return 0;
}

int wifi_set_wps_status_process(struct ieee80211_ioctl_req *req)
{
    if (req->byte8 >= 4) {
        IOCTL_LOGE(139, LOG_IOCTL, "invalid wps status %d", req->byte8);
        return ESP_ERR_INVALID_ARG;
    }

    g_misc_nvs->wps_status = req->byte8;
    return 0;
}

int wifi_ipc_process(struct ieee80211_ioctl_req *req)
{
    wifi_ipc_config_t *cfg = req->arg.ptr;
    int ret;

    if (!cfg || !cfg->fn) {
        IOCTL_LOGE(140, LOG_IOCTL, "invalid ipc cfg");
        return ESP_ERR_INVALID_ARG;
    }

    ret = cfg->fn(cfg->arg);
    if (req->byte8 == WIFI_IPC_ASYNC) {
        if (cfg->arg && cfg->arg_size)
            g_osi_funcs_p->_free(cfg->arg);
        g_osi_funcs_p->_free(cfg);
        req->arg.ptr = NULL;
    }

    return ret;
}

bool ieee80211_set_appie(uint8_t type, void *ie, uint16_t len, uint8_t flag)
{
    bool ret = false;
    uint8_t i;

    if (type >= WIFI_APPIE_MAX) {
        if (type < WIFI_APPIE_RAM_MAX) {
            i = type - WIFI_APPIE_RAM_BEACON;
            if (i == 0)
                g_ic.byte540 = 1;

            if (!g_ic.ic_appie_ram_nocopy[i] && g_ic.ic_appie_ram[i]) {
                g_osi_funcs_p->_free(g_ic.ic_appie_ram[i]);
                g_ic.ic_appie_ram[i] = NULL;
            }

            if (!ie && !len) {
                g_ic.ic_appie_ram[i] = NULL;
                return 0;
            }

            g_ic.ic_appie_ram_nocopy[i] = flag;
            if (flag) {
                g_ic.ic_appie_ram[i] = ie;
                g_ic.ic_appie_ram[i]->ie_len = len;
            } else {
                g_ic.ic_appie_ram[i] = g_osi_funcs_p->_wifi_malloc(len + sizeof(struct wifi_appie));
                if (!g_ic.ic_appie_ram[i]) {
                    IOCTL_LOGW(142, LOG_IOCTL, "appie a f\n");
                    return 1;
                }
                memcpy(g_ic.ic_appie_ram[i]->ie_data, ie, len);
                g_ic.ic_appie_ram[i]->ie_len = len;
            }
        } else if (type > WIFI_APPIE_RAM_MAX + 1) {
            ret = true;
        } else {
            i = type - WIFI_APPIE_RAM_MAX;
            g_ic.byte540 = 1;

            if (!g_ic.ic_appie_beacon_probe_nocopy[i] && g_ic.ic_appie_beacon_probe[i]) {
                g_osi_funcs_p->_free(g_ic.ic_appie_beacon_probe[i]);
                g_ic.ic_appie_beacon_probe[i] = NULL;
            }

            if (!ie && !len) {
                g_ic.ic_appie_beacon_probe[i] = NULL;
                return 0;
            }

            g_ic.ic_appie_beacon_probe_nocopy[i] = flag;
            if (flag) {
                g_ic.ic_appie_beacon_probe[i] = ie;
                g_ic.ic_appie_beacon_probe[i]->ie_len = len;
            } else {
                g_ic.ic_appie_beacon_probe[i] = g_osi_funcs_p->_wifi_malloc(len + sizeof(struct wifi_appie));
                if (!g_ic.ic_appie_beacon_probe[i]) {
                    IOCTL_LOGW(141, LOG_IOCTL, "appie a f\n");
                    return 1;
                }
                memcpy(g_ic.ic_appie_beacon_probe[i]->ie_data, ie, len);
                g_ic.ic_appie_beacon_probe[i]->ie_len = len;
            }
        }
    } else {
        if (!g_ic.ic_appie_nocopy[type] && g_ic.ic_appie[type]) {
            g_osi_funcs_p->_free(g_ic.ic_appie[type]);
            g_ic.ic_appie[type] = NULL;
        }

        if (!ie && !len) {
            g_ic.ic_appie[type] = NULL;
            return 0;
        }

        g_ic.ic_appie_nocopy[type] = flag;
        if (flag) {
            g_ic.ic_appie[type] = ie;
            g_ic.ic_appie[type]->ie_len = len;
        } else {
            g_ic.ic_appie[type] = g_osi_funcs_p->_wifi_malloc(len + sizeof(struct wifi_appie));
            if (!g_ic.ic_appie[type]) {
                IOCTL_LOGW(143, LOG_IOCTL, "appie a f\n");
                return 1;
            }
            memcpy(g_ic.ic_appie[type]->ie_data, ie, len);
            g_ic.ic_appie[type]->ie_len = len;
        }
    }

    return ret;
}

int wifi_set_appie_process(struct ieee80211_ioctl_req *req)
{
    return ieee80211_set_appie(req->byte8, req->extra.ptr, (uint16_t)req->arg.value, req->byte9);
}

int wifi_set_wps_cb_process(struct ieee80211_ioctl_req *req)
{
    if (g_ic.wps_cb)
        g_osi_funcs_p->_free(g_ic.wps_cb);
    g_ic.wps_cb = req->arg.ptr;
    return 0;
}

int wifi_internal_ioctl_process(struct ieee80211_ioctl_req *req)
{
    void *cfg = req->extra.ptr;
    uint32_t cmd = req->arg.value;
    int i;

    if (!cfg) {
        IOCTL_LOGE(146, LOG_IOCTL, "ioctl: null param");
        return ESP_ERR_INVALID_ARG;
    }

    if (cmd >= WIFI_IOCTL_MAX) {
        IOCTL_LOGE(147, LOG_IOCTL, "ioctl: invalid cmd(%d)", cmd);
        return ESP_ERR_INVALID_ARG;
    }

    for (i = 0; i < WIFI_IOCTL_MAX; i++) {
        if (s_ioctl_table[i].cmd == cmd && s_ioctl_table[i].fn)
            return s_ioctl_table[i].fn(cfg);
    }

    IOCTL_LOGE(148, LOG_IOCTL, "ioctl: unsupported ioctl cmd=%d", cmd);
    return ESP_ERR_INVALID_ARG;
}

int wifi_get_tsf_time_process(struct ieee80211_ioctl_req *req)
{
    uint64_t *tsf = req->extra.ptr;
    wifi_mode_t mode;
    struct ieee80211vap *vap;
    uint8_t ifx;
    int ret;

    if (!tsf)
        return ESP_ERR_INVALID_ARG;

    ifx = req->byte8;
    mode = WIFI_MODE_NULL;
    ret = esp_wifi_get_mode(&mode);
    if (ret || mode < WIFI_MODE_STA || mode > WIFI_MODE_APSTA)
        return -1;

    vap = ifx == WIFI_IF_STA ? g_ic.ic_vap[NET80211_IF_STA] : g_ic.ic_vap[NET80211_IF_AP];
    if (ifx == WIFI_IF_STA) {
        if (!vap || !vap->iv_bss || !vap->iv_bss->byte759)
            return -1;

        *tsf = hal_get_tsf_time(0);
    } else if (ifx == WIFI_IF_AP) {
        if (!vap)
            return -1;

        *tsf = hal_get_tsf_time(1);
    } else {
        *tsf = hal_get_tsf_time(1);
    }

    return ret;
}

int wifi_cert_set_tx_mcs_process(struct ieee80211_ioctl_req *req)
{
    esp_wifi_cert_tx_mcs = req->byte8;
    return 0;
}

int wifi_cert_set_tx_bcc_process(struct ieee80211_ioctl_req *req)
{
    esp_wifi_cert_tx_bcc = req->byte8;
    return 0;
}

int wifi_cert_set_tx_ltf_process(struct ieee80211_ioctl_req *req)
{
    esp_wifi_cert_tx_ltf = req->byte8 >> 5;
    return 0;
}

int wifi_cert_set_tx_gi_process(struct ieee80211_ioctl_req *req)
{
    esp_wifi_cert_tx_gi = req->byte8 >> 3;
    return 0;
}

int wifi_cert_set_tx_nss_process(struct ieee80211_ioctl_req *req)
{
    esp_wifi_cert_tx_nss = req->byte8;
    return 0;
}

int wifi_cert_set_tx_ersu_process(struct ieee80211_ioctl_req *req)
{
    esp_wifi_cert_tx_ersu = req->byte8;
    return 0;
}

int wifi_cert_set_power_save_process(struct ieee80211_ioctl_req *req)
{
    ieee80211_pm_tx_null_process(req->byte8 != 0, 1, 1);
    ieee80211_pm_tx_null_process(req->byte8 != 0, 1, 1);
    ieee80211_pm_tx_null_process(req->byte8 != 0, 1, 1);
    return ieee80211_pm_tx_null_process(req->byte8 != 0, 1, 1) ? ESP_OK : ESP_FAIL;
}

int wifi_csi_get_config(struct ieee80211_ioctl_req *req)
{
    hal_mac_get_csi_filter(req->extra.ptr);
    return 0;
}

int wifi_softap_add_color_change_announcement_process(struct ieee80211_ioctl_req *req)
{
    wifi_set_bss_color(1, 1, req->byte8);
    return 0;
}

int wifi_sta_reset_muedca_timer_process(struct ieee80211_ioctl_req *req)
{
    hal_he_reset_muedca_timer(req->byte8);
    return 0;
}

int wifi_sta_set_bss_color_collision_detection_process(struct ieee80211_ioctl_req *req)
{
    bss_color_set_collision_detection(req->byte8, req->byte9);
    return 0;
}

int wifi_enable_bss_color_collision_detection_process(struct ieee80211_ioctl_req *req)
{
    g_bss_color_collision_detection_enabled[req->byte8] = req->byte9 ? true : false;
    bss_color_clear_collision_detection();
    hal_mac_color_clr_bitmap();
    return 0;
}

int wifi_sta_itwt_setup_process(struct ieee80211_ioctl_req *req)
{
    struct ieee80211_node *ni = g_ic.ic_vap[NET80211_IF_STA]->iv_bss;

    if (!ni)
        return ESP_ERR_WIFI_NOT_ASSOC;

    return ieee80211_itwt_setup(ni, req->arg.ptr);
}

int wifi_sta_itwt_teardown_process(struct ieee80211_ioctl_req *req)
{
    struct ieee80211_node *ni = g_ic.ic_vap[NET80211_IF_STA]->iv_bss;

    if (!ni)
        return ESP_ERR_WIFI_NOT_ASSOC;

    return ieee80211_itwt_teardown(ni, req->byte8);
}

int wifi_sta_itwt_get_flow_id_status_process(struct ieee80211_ioctl_req *req)
{
    if (!g_ic.ic_vap[NET80211_IF_STA]->iv_bss)
        return ESP_ERR_WIFI_NOT_ASSOC;

    return ieee80211_itwt_get_flow_id_status(req->arg.ptr);
}

int wifi_sta_itwt_send_probe_req_process(struct ieee80211_ioctl_req *req)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_STA];
    struct ieee80211_node *ni = vap->iv_bss;
    struct wifi_nvs *nvs;
    uint32_t timeout;
    uint8_t mac[6];
    int ret;

    if (!ni)
        return ESP_ERR_WIFI_NOT_ASSOC;

    timeout = req->arg.value;
    nvs = g_wifi_nvs;
    wifi_get_macaddr(WIFI_IF_STA, mac);
    if (vap->iv_state != IEEE80211_S_RUN)
        return 0;

    ni->ni_itwt_probe_pending = 0;
    ni->byte993 = 0;
    pm_wake_up();
    ret = ieee80211_send_probereq(ni, mac, ni->ni_macaddr, ni->ni_macaddr, nvs->sta_ssid.ssid,
                                  nvs->sta_ssid.len, 0, 0);
    if (ret) {
        wifi_event_sta_itwt_probe_t event;

        IOCTL_LOGW(149, LOG_IOCTL, "(itwt)failed to send probe req");
        event = (wifi_event_sta_itwt_probe_t){ .status = ITWT_PROBE_FAIL };
        wifi_event_post(WIFI_EVENT_ITWT_PROBE, &event, sizeof(event));
        pm_wake_done();
        return -1;
    }

    IOCTL_LOGW(150, LOG_IOCTL, "(itwt)set timeout for probe to %d ms", timeout);
    ni->ni_itwt_probe_pending = 1;
    ni->byte993 = 1;
    g_ic.ic_vap[NET80211_IF_STA]->iv_itwt_probe_timeout = timeout;
    g_osi_funcs_p->_timer_disarm(&itwt_probe_timer);
    g_osi_funcs_p->_timer_done(&itwt_probe_timer);
    g_osi_funcs_p->_timer_setfn(&itwt_probe_timer, itwt_probe_timeout_fn, &ni->byte993);
    g_osi_funcs_p->_timer_arm(&itwt_probe_timer, timeout, false);
    return 0;
}

int wifi_sta_itwt_set_target_wake_time_offset_process(struct ieee80211_ioctl_req *req)
{
    struct ieee80211_node *ni = g_ic.ic_vap[NET80211_IF_STA]->iv_bss;

    if (!ni)
        return ESP_ERR_WIFI_NOT_ASSOC;

    ni->ni_itwt_target_wake_time_offset = req->arg.value;
    return 0;
}

int wifi_sta_itwt_suspend_process(struct ieee80211_ioctl_req *req)
{
    struct ieee80211_node *ni = g_ic.ic_vap[NET80211_IF_STA]->iv_bss;
    uint8_t flow_id;
    uint8_t arg;
    bool all;
    uint32_t next_twt;
    int ret;

    if (!ni)
        return ESP_ERR_WIFI_NOT_ASSOC;

    all = req->byte10 != 0;
    flow_id = req->byte8;
    arg = req->byte9;
    next_twt = req->arg.value;
    if (!all) {
        ret = 0;
        if (!is_fid_setup(flow_id)) {
            IOCTL_LOGE(151, LOG_IOCTL, "(itwt)flow_id:%d is not setup", flow_id);
            ret = ESP_ERR_INVALID_ARG;
        }
        if (!next_twt && is_fid_suspended(flow_id)) {
            IOCTL_LOGE(152, LOG_IOCTL, "(itwt)flow_id:%d is already suspended", flow_id);
            ret = ESP_ERR_INVALID_ARG;
        }
        if (is_fid_resumed(flow_id)) {
            IOCTL_LOGE(153, LOG_IOCTL, "(itwt)flow_id:%d is already resumed", flow_id);
            ret = ESP_ERR_INVALID_ARG;
        }
        if (ret) {
            he_twt_information_event_post(ESP_ERR_INVALID_ARG, 0, 0);
            return ESP_ERR_INVALID_ARG;
        }
    }

    return ieee80211_itwt_information(ni, flow_id, arg, all, next_twt);
}

int wifi_sta_twt_config_process(struct ieee80211_ioctl_req *req)
{
    pm_twt_set_config(req->arg.ptr);
    return 0;
}

int wifi_sta_btwt_setup_process(struct ieee80211_ioctl_req *req)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_STA];
    struct ieee80211_node *ni;

    if (!vap)
        return ESP_ERR_WIFI_CONN;

    ni = vap->iv_bss;
    if (!ni)
        return ESP_ERR_WIFI_NOT_ASSOC;

    if (!(ni->ni_hecap_word4 & BIT(12))) {
        IOCTL_LOGE(154, LOG_IOCTL, "Connected AP does not support setup broadcast TWT agreement\n");
        return ESP_ERR_NOT_SUPPORTED;
    }

    return ieee80211_btwt_setup(ni, req->arg.ptr);
}

int wifi_sta_btwt_teardown_process(struct ieee80211_ioctl_req *req)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_STA];

    if (!vap)
        return ESP_ERR_WIFI_CONN;

    if (!vap->iv_bss)
        return ESP_ERR_WIFI_NOT_ASSOC;

    return ieee80211_btwt_teardown(vap->iv_bss, req->byte8);
}

int wifi_sta_btwt_get_info_process(struct ieee80211_ioctl_req *req)
{
    void *info = req->arg.ptr;

    if (__predict_false(!g_ic.ic_vap[NET80211_IF_STA]))
        return ESP_ERR_WIFI_CONN;

    return ieee80211_get_btwt_info(req->byte10, info);
}

int wifi_set_htc_omc_process(struct ieee80211_ioctl_req *req)
{
    return wifi_set_htc_omc(req->extra.data);
}

int wifi_set_rx_statistics_process(struct ieee80211_ioctl_req *req)
{
    return hal_enable_rx_statistics(req->byte8 != 0, req->byte9 != 0);
}

int wifi_get_rx_statistics_process(struct ieee80211_ioctl_req *req)
{
    return esp_test_get_rx_statistics(req->byte8, req->arg.ptr);
}

int wifi_clr_rx_statistics_process(struct ieee80211_ioctl_req *req)
{
    return esp_test_clr_rx_statistics(req->byte8);
}

int wifi_get_rx_mu_statistics_process(struct ieee80211_ioctl_req *req)
{
    return esp_test_get_rx_mu_statistics(req->arg.ptr);
}

int wifi_clr_rx_mu_statistics_process(struct ieee80211_ioctl_req *req)
{
    return esp_test_clr_rx_mu_statistics();
}

int wifi_set_tx_statistics_process(struct ieee80211_ioctl_req *req)
{
    return hal_enable_tx_statistics(req->byte8, req->byte9 != 0);
}

int wifi_get_tx_tb_statistics_process(struct ieee80211_ioctl_req *req)
{
    return esp_test_get_tx_tb_statistics(req->byte8, req->arg.ptr);
}

int wifi_clr_tx_tb_statistics_process(struct ieee80211_ioctl_req *req)
{
    return esp_test_clr_tx_tb_statistics(req->byte8);
}

int wifi_get_tx_statistics_process(struct ieee80211_ioctl_req *req)
{
    return esp_test_get_tx_statistics(req->byte8, req->arg.ptr, req->extra.ptr);
}

int wifi_clr_tx_statistics_process(struct ieee80211_ioctl_req *req)
{
    return esp_test_clr_tx_statistics(req->byte8);
}

int wifi_ftm_start_initiator_process(struct ieee80211_ioctl_req *req)
{
    return ftm_start_initiator_local(req->arg.ptr);
}

int wifi_send_mgmt_frame(struct ieee80211_ioctl_req *req)
{
    const wifi_mgmt_frm_req_t *frm = (const void *)&req->extra;
    struct ieee80211vap *vap;
    struct ieee80211_node *ni;
    struct esf_buf *eb;
    uint8_t *data;

    vap = frm->ifx == WIFI_IF_STA ? g_ic.ic_vap[NET80211_IF_STA] : g_ic.ic_vap[NET80211_IF_AP];
    if (!vap)
        IOCTL_ASSERT(155, 5928);

    if (frm->ifx == WIFI_IF_AP)
        ni = cnx_node_search(frm->da);
    else
        ni = vap->iv_bss;
    if (!ni) {
        IOCTL_LOGE(156, LOG_IOCTL, "failed to find bss node (ifx=%d)", frm->ifx);
        return ESP_ERR_NOT_FOUND;
    }

    if (frm->ifx == WIFI_IF_AP &&
        (frm->subtype == IEEE80211_FC0_SUBTYPE_ASSOC_RESP || frm->subtype == IEEE80211_FC0_SUBTYPE_REASSOC_RESP)) {
        if (!frm->data[0])
            IOCTL_LOGD(157, LOG_CONN, "join success bss=%p, ap send assoc response", ni);
        return ieee80211_send_mgmt(ni, frm->subtype, frm->data[0]);
    }

    if (ni->byte764 && (ni->ni_flags & IEEE80211_NODE_AUTH) &&
        ieee80211_is_robust_mgmt_frm(frm->subtype, frm->subtype == IEEE80211_FC0_SUBTYPE_ACTION ? frm->data[0] : 0)) {
        eb = ieee80211_get_robustmgtframe(&data, sizeof(struct ieee80211_frame), frm->data_len, ni);
        if (!eb)
            goto nomem;
        eb->txinfo->flags |= 1;
    } else {
        eb = ieee80211_getmgtframe(&data, sizeof(struct ieee80211_frame), frm->data_len);
        if (!eb)
            goto nomem;
    }

    eb->prefix_len = sizeof(struct ieee80211_frame);
    if (frm->data_len)
        memcpy(data, frm->data, frm->data_len);
    eb->payload_len = frm->data_len;
    ieee80211_set_tx_desc(ni, eb, 7, 0, 0);
    return ieee80211_mgmt_output(ni, eb, frm->subtype);

nomem:
    IOCTL_LOGW(158, WIFI_LOG_SUBMODULE(6), "packet allocation failed\n");
    return ESP_ERR_NO_MEM;
}

int wifi_set_rssi_threshold(struct ieee80211_ioctl_req *req)
{
    g_ic.rssi_threshold = req->arg.value;
    return 0;
}

int wifi_register_mgmt_frame(struct ieee80211_ioctl_req *req)
{
    uint32_t type = req->arg.value;
    uint32_t subtype = req->extra.value;

    g_ic.mgmt_frame_type = type;
    g_ic.mgmt_frame_subtype = subtype;
    return 0;
}

int wifi_roc_process(struct ieee80211_ioctl_req *req)
{
    return offchan_roc_req(req->extra.ptr, req->byte8);
}

int wifi_action_tx_process(struct ieee80211_ioctl_req *req)
{
    return offchan_action_tx_req(req->extra.ptr, req->byte8);
}

int wifi_configure_wake_window_process(struct ieee80211_ioctl_req *req)
{
    if (req->byte8)
        pm_register_connectionless_wake_window(req->extra.ptr);
    else
        pm_unregister_connectionless_wake_window(req->extra.ptr);

    return 0;
}

int wifi_configure_wake_interval_process(struct ieee80211_ioctl_req *req)
{
    pm_connectionless_module_set_wake_interval((uint16_t)req->arg.value);
    return 0;
}

int wifi_disable_pmf_config_process(struct ieee80211_ioctl_req *req)
{
    uint8_t ifx = req->byte8;
    struct wifi_nvs *nvs = wifi_nvs_get();
    int ret;

    if (ifx == WIFI_IF_STA) {
        if (g_wifi_nvs->sta_minauth == WIFI_AUTH_WPA3_PSK ||
            g_wifi_nvs->sta_minauth == WIFI_AUTH_WPA2_WPA3_PSK || g_wifi_nvs->sta_minauth == WIFI_AUTH_OWE ||
            (g_wifi_nvs->sta_minauth >= WIFI_AUTH_WPA2_PSK && !g_wifi_nvs->sta_wpa3_com_d)) {
            IOCTL_LOGE(159, LOG_IOCTL,
                       "PMF cannot be disabled for STA when authmode threshold is WPA3, WPA2/WPA3(mixed mode), "
                       "OWE or WPA3 compatible mode is enabled");
            return ESP_ERR_INVALID_ARG;
        }

        nvs->sta_pmf_capable = 0;
        ret = wifi_nvs_set(18, 0, g_ic.ic_storage == WIFI_STORAGE_FLASH);
        if (ret)
            return ret;
        nvs->sta_pmf_required = 0;
        ret = wifi_nvs_set(19, 0, g_ic.ic_storage == WIFI_STORAGE_FLASH);
        if (ret)
            return ret;
        ret = wifi_nvs_commit();
        if (ret)
            return ret;
        IOCTL_LOGI(160, LOG_IOCTL, "Disabled PMF config for STA", WIFI_IF_STA);
        return 0;
    }

    if (ifx != WIFI_IF_AP)
        return -1;

    if (nvs->ap_authmode == WIFI_AUTH_WPA3_PSK || nvs->ap_authmode == WIFI_AUTH_WPA2_WPA3_PSK ||
        nvs->ap_authmode == WIFI_AUTH_OWE || g_wifi_nvs->ap_wpa3_com) {
        IOCTL_LOGE(161, LOG_IOCTL,
                   "PMF cannot be disabled for softAP when authmode is WPA3, WPA2/WPA3(mixed mode), "
                   "OWE or WPA3_COMPATIBLE_MODE");
        return ESP_ERR_INVALID_ARG;
    }

    if (g_ic.ic_vap[NET80211_IF_AP]) {
        if (!net80211_funcs->_wifi_softap_stop)
            return ESP_ERR_INVALID_ARG;
        ((void (*)(void))net80211_funcs->_wifi_softap_stop)();
    }

    nvs->ap_pmf_capable = 0;
    ret = wifi_nvs_set(34, 0, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;
    nvs->ap_pmf_required = 0;
    ret = wifi_nvs_set(35, 0, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    if (ret)
        return ret;
    ret = wifi_nvs_commit();
    if (ret)
        return ret;
    IOCTL_LOGI(162, LOG_IOCTL, "Disabled PMF config for SoftAP", WIFI_IF_AP);
    if (!g_ic.ic_vap[NET80211_IF_AP])
        return 0;

    if (!net80211_funcs->_wifi_softap_start)
        return ESP_ERR_INVALID_ARG;

    return ((int (*)(void))net80211_funcs->_wifi_softap_start)();
}

int wifi_ap_remove_sta_node_process(struct ieee80211_ioctl_req *req)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_AP];
    const uint8_t *mac;
    struct ieee80211_node *ni;
    uint8_t reason;
    int i;
    int ret;

    if (!req)
        return ESP_ERR_INVALID_ARG;

    mac = req->arg.ptr;
    if (!mac)
        return ESP_ERR_INVALID_ARG;

    reason = req->byte10;
    ni = cnx_node_search(mac);
    if (ni) {
        if (ni == vap->iv_aid_node[0]) {
            IOCTL_LOGD(163, LOG_CONN, "Removing nodes for all stations ");
            ret = ieee80211_send_mgmt(ni, 0xc0, reason);
            for (i = 1; i <= g_wifi_nvs->ap_max_connection; i++) {
                ni = i <= IEEE80211_AID_NODE_MAX ? vap->iv_aid_node[i] :
                                                 vap->iv_aid_node_ext[i - IEEE80211_AID_NODE_MAX - 1];
                if (ni) {
                    ni->half1260 = reason;
                    if (ret)
                        cnx_node_leave(ni);
                }
            }
        } else {
            IOCTL_LOGD(164, LOG_CONN, "Removing node for station %02x:%02x:%02x:%02x:%02x:%02x", mac[0], mac[1], mac[2],
                       mac[3], mac[4], mac[5]);
            ret = ieee80211_send_mgmt(ni, 0xc0, reason);
            ni->half1260 = reason;
            if (ret)
                cnx_node_leave(ni);
        }

        return 0;
    }

    IOCTL_LOGD(165, LOG_CONN, "station %02x:%02x:%02x:%02x:%02x:%02x not found", mac[0], mac[1], mac[2],
               mac[3], mac[4], mac[5]);
    return ESP_ERR_NOT_FOUND;
}

int wifi_ap_sta_sae_auth_done_process(struct ieee80211_ioctl_req *req)
{
    const uint8_t *mac;
    struct ieee80211_node *ni;
    wifi_event_ap_stadisconnected_t event;

    if (!req)
        return ESP_ERR_INVALID_ARG;

    mac = req->arg.ptr;
    if (!mac)
        return ESP_ERR_INVALID_ARG;

    ni = cnx_node_search(mac);
    if (ni) {
        if (ni->ni_flags & BIT(23)) {
            if (ni->ni_flags & BIT(0)) {
                memcpy(event.mac, ni->ni_macaddr, sizeof(event.mac));
                event.aid = ni->ni_associd;
                event.reason = WIFI_REASON_AUTH_EXPIRE;
                wifi_event_post(WIFI_EVENT_AP_STADISCONNECTED, &event, sizeof(event));
            }
            ni->ni_flags |= BIT(24);
        } else {
            ni->ni_flags |= BIT(23);
            ieee80211_psq_init(&ni->ni_psq, NULL);
        }

        IOCTL_LOGD(166, LOG_CONN, "Setting flags:%d for station %02x:%02x:%02x:%02x:%02x:%02x", ni->ni_flags,
                   mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
        return 0;
    }

    IOCTL_LOGD(167, LOG_CONN, "station %02x:%02x:%02x:%02x:%02x:%02x not found", mac[0], mac[1], mac[2], mac[3],
               mac[4], mac[5]);
    return ESP_ERR_NOT_FOUND;
}

void wifi_force_wakeup_process(struct ieee80211_ioctl_req *req)
{
    if (req->byte8)
        pm_wake_up();
    else
        pm_wake_done();
}

int wifi_update_listen_interval_process(struct ieee80211_ioctl_req *req)
{
    return ic_update_listen_interval((uint16_t)req->arg.value);
}

int wifi_coex_pwr_process(struct ieee80211_ioctl_req *req)
{
    return pm_coex_pwr_configure(req->byte8 != 0);
}

int wifi_on_coex_start_process(struct ieee80211_ioctl_req *req)
{
    if (g_wifi_nvs->mode != WIFI_MODE_STA && g_wifi_nvs->mode != WIFI_MODE_APSTA)
        return ESP_ERR_WIFI_MODE;

    pm_on_coex_start();
    return 0;
}

int wifi_on_coex_schm_phase_process(struct ieee80211_ioctl_req *req)
{
    pm_coex_schm_process();
    return 0;
}

int wifi_update_tsf_tick_interval_process(struct ieee80211_ioctl_req *req)
{
    ic_update_tsf_tick_interval();
    return 0;
}

int wifi_sample_beacon_process(struct ieee80211_ioctl_req *req)
{
    pm_on_sample_beacon();
    return 0;
}

int wifi_tbtt_quick_wake_configure_process(struct ieee80211_ioctl_req *req)
{
    pm_tbtt_quick_wake_configure(req->byte8 != 0);
    return 0;
}

int wifi_mesh_ie_set_progress(struct ieee80211_ioctl_req *req)
{
    if (!req || !req->arg.ptr)
        return ESP_ERR_INVALID_ARG;

    return ieee80211_vnd_mesh_quick_set(req->arg.ptr, req->extra.ptr);
}

int wifi_mesh_ie_get_progress(struct ieee80211_ioctl_req *req)
{
    if (!req || !req->arg.ptr)
        return ESP_ERR_INVALID_ARG;

    return ieee80211_vnd_mesh_quick_get(req->arg.ptr, req->extra.ptr);
}

int wifi_mesh_roots_ie_set_progress(struct ieee80211_ioctl_req *req)
{
    struct mesh_roots_ie *roots;

    if (!req)
        return ESP_ERR_INVALID_ARG;

    roots = req->arg.ptr;
    if (!roots || roots->type > 3 || !roots->ie || !roots->len)
        return ESP_ERR_INVALID_ARG;

    return ieee80211_vnd_mesh_roots_set(roots->type, roots->ie, roots->len);
}

int wifi_mesh_roots_ie_get_progress(struct ieee80211_ioctl_req *req)
{
    struct mesh_roots_ie *roots;

    if (!req)
        return ESP_ERR_INVALID_ARG;

    roots = req->arg.ptr;
    if (!roots || roots->type > 4 || !roots->ie || !roots->len)
        return ESP_ERR_INVALID_ARG;

    return ieee80211_vnd_mesh_roots_get(roots->type, roots->ie, roots->len);
}

int wifi_mesh_ie_init_progress(struct ieee80211_ioctl_req *req)
{
    int ret;

    if (!req)
        return ESP_ERR_INVALID_ARG;

    ret = ieee80211_mesh_quick_init(req->arg.ptr, req->extra.ptr, req->byte8 != 0);
    if (ret)
        return ret;

    return esf_buf_setup_for_mesh();
}

int wifi_mesh_ie_deinit_progress(struct ieee80211_ioctl_req *req)
{
    if (!req)
        return ESP_ERR_INVALID_ARG;

    return ieee80211_mesh_quick_deinit(req->arg.ptr);
}

int wifi_mesh_sta_disassoc(struct ieee80211_ioctl_req *req)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_STA];
    struct ieee80211_node *ni;
    wifi_config_t config;

    if (!vap)
        return -1;

    ni = vap->iv_bss;
    if (!ni)
        ni = vap->node232;

    memset(&config, 0, sizeof(config));
    esp_wifi_get_config(WIFI_IF_STA, &config);
    memcpy(ni->ni_macaddr, config.sta.bssid, sizeof(ni->ni_macaddr));
    ieee80211_send_mgmt(ni, 0xa0, WIFI_REASON_ASSOC_LEAVE);
    return 0;
}

int wifi_mesh_map_deauth_progress(struct ieee80211_ioctl_req *req)
{
    return ESP_ERR_NOT_SUPPORTED;
}

int wifi_mesh_sta_disassoc_progress(struct ieee80211_ioctl_req *req)
{
    return wifi_mesh_sta_disassoc(req);
}

int wifi_mesh_set_beacon_interval_progress(struct ieee80211_ioctl_req *req)
{
    struct wifi_nvs *nvs;
    int interval;

    if (!req)
        return ESP_ERR_INVALID_ARG;

    nvs = wifi_nvs_get();
    if (!nvs)
        return ESP_ERR_INVALID_ARG;

    interval = req->arg.value;
    if (interval < 100 || interval > 60000)
        interval = 100;

    nvs->beacon_interval = interval;
    wifi_nvs_set(WIFI_NVS_AP_BEACON_INTERVAL, interval, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    wifi_nvs_commit();
    ic_set_beacon_int(interval / 100 * 102400);
    g_ic.byte540 = 1;
    return 0;
}

int wifi_mesh_assoc_expire_set_progress(struct ieee80211_ioctl_req *req)
{
    if (!req || !req->arg.value)
        return ESP_ERR_INVALID_ARG;

    map_assoc_expire = req->arg.value;
    return 0;
}

int wifi_mesh_router_bssid_set_progress(struct ieee80211_ioctl_req *req)
{
    if (!req)
        return ESP_ERR_INVALID_ARG;

    if (!req->arg.ptr)
        return ESP_ERR_INVALID_ARG;

    memcpy(mesh_router_bssid, req->arg.ptr, 6);
    return 0;
}

int wifi_mesh_router_bssid_get_progress(struct ieee80211_ioctl_req *req)
{
    if (!req || !req->arg.ptr)
        return ESP_ERR_INVALID_ARG;

    memcpy(req->arg.ptr, mesh_router_bssid, 6);
    return 0;
}

int wifi_mesh_root_conflicts_set_progress(struct ieee80211_ioctl_req *req)
{
    if (!req)
        return ESP_ERR_INVALID_ARG;

    g_mesh_root_conflicts_allowed = req->byte8 != 0;
    return 0;
}

int wifi_mesh_ie_crypto_funcs_set_progress(struct ieee80211_ioctl_req *req)
{
    struct mesh_ie_crypto_config config;
    void *funcs;

    if (!req)
        return ESP_ERR_INVALID_ARG;

    funcs = req->arg.ptr;
    memset(config.key, 0, sizeof(config.key));
    config.funcs = funcs;
    mesh_set_ie_crypto_config(&config);
    return 0;
}

int wifi_mesh_ie_crypto_key_set_progress(struct ieee80211_ioctl_req *req)
{
    struct mesh_ie_crypto_config config;
    const uint8_t *key;

    if (!req)
        return ESP_ERR_INVALID_ARG;

    key = req->arg.ptr;
    if (!key)
        return ESP_ERR_INVALID_ARG;

    memset(&config, 0, sizeof(config));
    memcpy(config.key, key, req->byte10);
    mesh_set_ie_crypto_config(&config);
    return 0;
}

int wifi_mesh_parent_monitor_set_progress(struct ieee80211_ioctl_req *req)
{
    if (!req)
        return ESP_ERR_INVALID_ARG;

    mesh_set_parent_monitor_config(req->arg.ptr);
    return 0;
}

int wifi_mesh_parent_monitor_get_progress(struct ieee80211_ioctl_req *req)
{
    if (!req)
        return ESP_ERR_INVALID_ARG;

    mesh_get_parent_monitor_config(req->arg.ptr);
    return 0;
}

int wifi_mesh_parent_candidate_set_progress(struct ieee80211_ioctl_req *req)
{
    uint32_t *candidate;

    if (!req || !req->arg.ptr)
        return ESP_ERR_INVALID_ARG;

    candidate = req->extra.ptr;
    if (!candidate)
        return ESP_ERR_INVALID_ARG;

    mesh_set_parent_candidate(req->arg.ptr, candidate[0], candidate[1]);
    return 0;
}

int wifi_mesh_parent_candidate_clear_progress(struct ieee80211_ioctl_req *req)
{
    mesh_clear_parent_candidate();
    return 0;
}

int wifi_mesh_parent_candidate_get_progress(struct ieee80211_ioctl_req *req)
{
    if (!req)
        return ESP_ERR_INVALID_ARG;

    mesh_get_parent_candidate(req->arg.ptr);
    return 0;
}

int wifi_mesh_rssi_threshold_set_progress(struct ieee80211_ioctl_req *req)
{
    if (!req)
        return ESP_ERR_INVALID_ARG;

    mesh_set_rssi_threshold(req->arg.ptr);
    return 0;
}

int wifi_mesh_rssi_threshold_get_progress(struct ieee80211_ioctl_req *req)
{
    if (!req)
        return ESP_ERR_INVALID_ARG;

    mesh_get_rssi_threshold(req->arg.ptr);
    return 0;
}

int wifi_mesh_is_roots_found_progress(struct ieee80211_ioctl_req *req)
{
    uint8_t found = 0;
    uint8_t *result;

    if (!req)
        return ESP_ERR_INVALID_ARG;

    if (esp_mesh_quick_funcs.is_roots_found)
        found = esp_mesh_quick_funcs.is_roots_found(0) != 0;
    result = req->arg.ptr;
    *result = found;
    return 0;
}

int wifi_mesh_switch_channel_progress(struct ieee80211_ioctl_req *req)
{
    struct ieee80211_csa_ie csa;

    if (!req)
        return ESP_ERR_INVALID_ARG;

    csa.csa_ie = 0;
    csa.csa_len = 0;
    csa.csa_mode = 0;
    csa.csa_newchan = req->byte8;
    csa.csa_count = req->byte9;
    return sta_rx_csa(NULL, &csa);
}

int wifi_mesh_ps_duty_cycle_set_process(struct ieee80211_ioctl_req *req)
{
    if (!g_ic.ic_mesh || !esp_mesh_quick_funcs.ps_duty_cycle_set)
        return -1;

    if (!req)
        return ESP_ERR_INVALID_ARG;

    return esp_mesh_quick_funcs.ps_duty_cycle_set(req->byte8 != 0, req->byte9 != 0, req->byte10 != 0, req->arg.ptr,
                                                  req->extra.ptr);
}

int wifi_mesh_ps_duty_cycle_get_process(struct ieee80211_ioctl_req *req)
{
    if (!g_ic.ic_mesh || !esp_mesh_quick_funcs.ps_duty_cycle_get)
        return -1;

    if (!req)
        return ESP_ERR_INVALID_ARG;

    return esp_mesh_quick_funcs.ps_duty_cycle_get(req->arg.ptr, req->extra.ptr);
}

int wifi_mesh_ps_duty_ext_get_process(struct ieee80211_ioctl_req *req)
{
    if (!g_ic.ic_mesh || !esp_mesh_quick_funcs.ps_duty_ext_get)
        return -1;

    if (!req || !req->arg.ptr)
        return ESP_ERR_INVALID_ARG;

    return esp_mesh_quick_funcs.ps_duty_ext_get(req->arg.ptr);
}

int wifi_mesh_act_duty_signaling_process(struct ieee80211_ioctl_req *req)
{
    if (!g_ic.ic_mesh || !g_ic.ic_vap[NET80211_IF_STA])
        return -1;

    if (!req)
        return ESP_ERR_INVALID_ARG;

    ieee80211_public_action_send_mesh_awake(req->arg.value, req->byte10, 0);
    return 0;
}

int ieee80211_ioctl_init(void)
{
    ic_register_config_cb(ieee80211_ioctl_process);
    ic_register_timer_post_cb(ieee80211_timer_process);
    s_wifi_task_hdl = ic_get_pp_hdl();
    return 0;
}

int ieee80211_ioctl_deinit(void)
{
    s_wifi_task_hdl = NULL;
    return 0;
}

int ieee80211_ioctl(struct ieee80211_ioctl_req *req)
{
    uint8_t flags;
    int ret;

    if (!req)
        return ESP_ERR_INVALID_ARG;

    if (req->cmd > WIFI_IOCTL_GET_PARTIAL_RU_MAX_TXPWR) {
        g_osi_funcs_p->_free(req);
        return ESP_ERR_INVALID_ARG;
    }

    req->flags = 0;
    if (!current_task_is_wifi_task())
        req->flags |= 1;
    if (req->cmd != WIFI_IOCTL_IPC || req->byte8 != WIFI_IPC_ASYNC)
        req->flags |= 2;

    if ((req->flags & 3) == 3) {
        req->sem = g_osi_funcs_p->_wifi_thread_semphr_get();
        if (!req->sem) {
            g_osi_funcs_p->_free(req);
            IOCTL_LOGW(170, LOG_IOCTL, "ioctl: failed to get wifi thread sem");
            return ESP_ERR_NO_MEM;
        }
    }

    flags = req->flags;
    if (flags & 1) {
        ret = wifi_api_lock();
        if (ret) {
            g_osi_funcs_p->_free(req);
            return ret;
        }

        if (wifi_get_init_state() != WIFI_INIT_STATE_DONE && req->cmd != WIFI_IOCTL_INIT &&
            req->cmd != WIFI_IOCTL_DEINIT) {
            wifi_api_unlock();
            g_osi_funcs_p->_free(req);
            return ESP_ERR_WIFI_NOT_INIT;
        }

        if (wifi_is_stop_in_progress() && req->cmd != WIFI_IOCTL_STOP && req->cmd != WIFI_IOCTL_SET_RXCB) {
            wifi_api_unlock();
            g_osi_funcs_p->_free(req);
            return ESP_ERR_WIFI_STOP_STATE;
        }

        if (pp_post(6, (uint32_t)req)) {
            IOCTL_LOGW(171, LOG_IOCTL, "ioctl: failed to post WiFi task %d", req->cmd);
            wifi_api_unlock();
            g_osi_funcs_p->_free(req);
            return ESP_ERR_WIFI_POST;
        }

        wifi_api_unlock();
        if (!(flags & 2))
            return 0;

        if (g_osi_funcs_p->_semphr_take(req->sem, OSI_FUNCS_TIME_BLOCKING) == 1)
            ret = req->arg.ret;

        g_osi_funcs_p->_free(req);
        return ret;
    } else {
        ret = ieee80211_ioctl_process(req);
        if (flags & 2) {
            g_osi_funcs_p->_free(req);
            return ret;
        }
    }

    return 0;
}

int wifi_set_dynamic_cs_process(struct ieee80211_ioctl_req *req)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_AP];
    uint8_t enable = req->byte8;

    if ((vap && (vap->byte321 & 1)) || g_ic.ic_promis == 1) {
        IOCTL_LOGE(172, LOG_IOCTL, "ioctl: dynamic CS algorithm only work for STA!");
        return -1;
    }

    if (enable) {
        IOCTL_LOGI(173, LOG_IOCTL, "ioctl: enable dynamic CS algorithm");
        g_ic.dynamic_cs = 1;
    } else {
        reset_cs_thres();
        g_ic.dynamic_cs = 0;
        IOCTL_LOGI(174, LOG_IOCTL, "ioctl: disable dynamic CS algorithm");
    }

    return 0;
}

bool config_is_cache_tx_buf_enabled(void)
{
    return (g_wifi_menuconfig.feature_caps & FEATURE_CACHE_TX_BUF) != 0;
}

int config_get_wifi_task_stack_size(void)
{
    int size;

    if (!(g_wifi_menuconfig.feature_caps & FEATURE_WPA3_SAE))
        size = 3072;
    else
        size = 6144;

    if (!g_wifi_menuconfig.nano_enable)
        size += 512;

    return size;
}

int wifi_softap_set_obss_overlap_process(uint8_t overlap)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_AP];
    int ret = -1;

    if (vap && g_ic.byte680) {
        vap->byte574 = overlap;
        ret = 0;
        if (hostap_ht_operation_update(vap) > 0)
            g_ic.byte540 = 1;
    }

    return ret;
}

int wifi_set_partial_ru_max_txpwr_process(struct ieee80211_ioctl_req *req)
{
    return 0;
}

int wifi_get_partial_ru_max_txpwr_process(struct ieee80211_ioctl_req *req)
{
    if (!req || !req->byte8 || !req->arg.ptr)
        return ESP_ERR_INVALID_ARG;

    return 0;
}

_Static_assert(sizeof(struct wifi_stored_ap) == 140, "wifi_stored_ap");

void print_sta_pmk(const uint8_t *ssid)
{
    struct wifi_nvs *nvs = wifi_nvs_get();
    uint8_t *stored_ssid = nvs->sta_apinfo + offsetof(struct wifi_stored_ap, ssid.ssid);

    for (int index = 0; index < 5; index++, stored_ssid += sizeof(struct wifi_stored_ap)) {
        struct wifi_stored_ap *ap = (struct wifi_stored_ap *)(stored_ssid - offsetof(struct wifi_stored_ap, ssid.ssid));
        if (memcmp(stored_ssid, ssid, 32))
            continue;
        IOCTL_LOGW(16, LOG_IOCTL, "[idx:%d]SSID:[%d]%s, PWD:%s", index, ap->ssid.len, stored_ssid, ap->password);
        IOCTL_LOGW(17, LOG_IOCTL, "[idx:%d]PMK:%02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x",
                   index, ap->pmk[0], ap->pmk[1], ap->pmk[2], ap->pmk[3],
                   ap->pmk[4], ap->pmk[5], ap->pmk[6], ap->pmk[7],
                   ap->pmk[8], ap->pmk[9], ap->pmk[10], ap->pmk[11],
                   ap->pmk[12], ap->pmk[13], ap->pmk[14], ap->pmk[15],
                   ap->pmk[16], ap->pmk[17], ap->pmk[18], ap->pmk[19],
                   ap->pmk[20], ap->pmk[21], ap->pmk[22], ap->pmk[23],
                   ap->pmk[24], ap->pmk[25], ap->pmk[26], ap->pmk[27],
                   ap->pmk[28], ap->pmk[29], ap->pmk[30], ap->pmk[31]);
    }
}

static int wifi_apply_permitted_channel(uint8_t primary, uint8_t second, struct ieee80211vap *ap, bool allowed)
{
    if (!allowed) {
        IOCTL_LOGW(122, LOG_IOCTL,
                   "STA is scanning or connecting, or AP has connected with external STAs, cannot set channel\n");
        return -1;
    }
    {
        struct chm_chan chan;
        chan.chan = primary;
        chan.second = second;
        chm_set_home_channel(&chan);
        chan.chan = primary;
        chan.second = second;
        chm_set_current_channel(&chan);
        if (!ap)
            return 0;
        ap->iv_channel.chan = primary;
        ap->iv_channel.second = second;
    }
    return 0;
}

int wifi_set_channel_process(struct ieee80211_ioctl_req *req)
{
    uint8_t primary = req->byte8;
    uint8_t second = req->byte9;
    wifi_mode_t mode = g_wifi_nvs->mode;
    struct ieee80211vap *sta = g_ic.ic_vap[NET80211_IF_STA];
    struct ieee80211vap *ap = g_ic.ic_vap[NET80211_IF_AP];
    uint8_t scan_state = gScanStruct.byte70;
    bool sta_idle = false;
    bool ap_idle = false;
    bool allowed;

    if (!wifi_check_chan_param(primary, second))
        return ESP_ERR_INVALID_ARG;
    /* Keep four empty edges so GCC 11.2 threads APSTA before STA. */
    __asm__ goto ("" : : : : codegen_anchor_0);
codegen_anchor_0: ;
    __asm__ goto ("" : : : : codegen_anchor_1);
codegen_anchor_1: ;
    __asm__ goto ("" : : : : codegen_anchor_2);
codegen_anchor_2: ;
    __asm__ goto ("" : : : : codegen_anchor_3);
codegen_anchor_3: ;
    if ((mode == WIFI_MODE_AP || mode == WIFI_MODE_APSTA) && !ieee80211_regdomain_check_ap_channel(primary))
        return ESP_ERR_INVALID_ARG;
    if (mode == WIFI_MODE_STA || mode == WIFI_MODE_APSTA) {
        if (!sta)
            sta_idle = true;
        else if (!sta->iv_state)
            sta_idle = !(scan_state & 1);
    }
    if (mode == WIFI_MODE_AP || mode == WIFI_MODE_APSTA) {
        ap_idle = true;
        for (int i = 1; i <= g_wifi_nvs->ap_max_connection; i++) {
            if (!ap)
                continue;
            if (i <= IEEE80211_AID_NODE_MAX ? ap->iv_aid_node[i] : ap->iv_aid_node_ext[i - IEEE80211_AID_NODE_MAX - 1]) {
                ap_idle = false;
                break;
            }
        }
    }
    if (mode == WIFI_MODE_STA)
        allowed = sta_idle;
    else if (mode == WIFI_MODE_AP)
        allowed = ap_idle;
    else if (mode == WIFI_MODE_APSTA)
        allowed = sta_idle && ap_idle;
    else {
        if (mode != WIFI_MODE_NULL)
            goto busy;
        allowed = true;
        goto apply;
    }
    if (mode == WIFI_MODE_AP && !allowed) {
        if (chm_get_current_band() == chm_get_band_from_chan(primary)) {
            struct chm_chan chan;
            chan.chan = primary;
            chan.second = second;
            return cnx_softap_csa(&chan, 0);
        }
        goto busy;
    }

apply:
    return wifi_apply_permitted_channel(primary, second, ap, allowed);

busy:
    return wifi_apply_permitted_channel(primary, second, ap, false);
}
