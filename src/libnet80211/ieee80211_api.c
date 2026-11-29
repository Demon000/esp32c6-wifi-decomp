#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "esp_private/wifi.h"
#include "esp_wifi.h"
#include "esp_mesh_decls.h"
#include "esp_mesh_quick.h"
#include "esp_now.h"

#include "chm_types.h"
#include "ieee80211.h"
#include "net80211_api.h"
#include "pp_types.h"
#include "scan_types.h"
#include "net80211_types.h"
#include "wdev_types.h"
#include "wifi_mac_reg.h"
#include "wifi_pwr_reg.h"
#include "wifi_phy_rate.h"
#include "wifi_log.h"
#include "wifi_osi.h"

enum { MESH_PS_NETWORK_DUTY_MASTER = 0x80 };

/* The argument of the channel queries that run in the Wi-Fi task. */
struct wifi_chan_query {
    wifi_interface_t ifx;
    uint8_t aid;
    uint8_t *bw;
    uint8_t *primary;
    uint8_t *second;
};

struct wifi_band_chan_query {
    wifi_interface_t ifx;
    wifi_band_t band;
    uint8_t *primary;
    uint8_t *second;
};

struct wifi_sta_aid_query {
    const uint8_t *mac;
    uint16_t *aid;
};

struct mesh_parent_candidate {
    uint32_t word0;
    uint32_t word4;
};

/* The duty cycle of a mesh device as the Wi-Fi task exchanges it, 16 bytes. */
struct mesh_ps_duty_cycle {
    uint8_t type;
    uint8_t duty;
    uint8_t network_duty;
    uint32_t duration_mins __attribute__((packed));
    uint8_t pad7[8];
    uint8_t applied_rule;
};

struct wifi_ftm_report_query {
    void *report;
    uint8_t num_entries;
};

struct wifi_netstack_buf_cb {
    wifi_netstack_buf_ref_cb_t ref;
    wifi_netstack_buf_free_cb_t free;
};

struct wifi_inactive_time {
    wifi_interface_t ifx;
    uint16_t *sec;
};

struct wifi_send_auth_req {
    uint8_t ifx;
    uint8_t *bssid;
    unsigned int algo : 8;
    unsigned int seq : 8;
    uint32_t status;
};

struct wifi_send_assoc_req {
    uint8_t ifx;
    uint8_t *bssid;
    uint8_t type;
    uint8_t status;
    uint32_t word12;
};

/* byte8 of a WIFI_IOCTL_IPC request. ieee80211_ioctl() returns at once for
 * WIFI_IPC_ASYNC and the Wi-Fi task frees the copied configuration. */
enum {
    WIFI_IPC_SYNC = 1,
    WIFI_IPC_ASYNC = 2,
};

#define WLAN_AUTH_FT 2
#define WLAN_AUTH_SAE 3

#define IEEE80211_FC0_SUBTYPE_AUTH 0xb0

/* The phymode of the stored configuration that selects the long range mode. */
#define WIFI_NVS_PHYMODE_LR 4

/* Bits of g_ic.byte476 that esp_wifi_config_11b_rate() sets. */
#define IC_STA_11B_RATE_DISABLED 0x10
#define IC_AP_11B_RATE_DISABLED 0x20

/* iv_phymode values up to this one are 11b, 11g and 11n. */
#define IEEE80211_PHYMODE_MAX_LEGACY_HT 4

#define WIFI_STA_MIN_INACTIVE_TIME 3
#define WIFI_AP_MIN_INACTIVE_TIME 10

#define WIFI_NVS_STA_INACTIVE_TIME 85
#define WIFI_NVS_AP_INACTIVE_TIME 86

static int s_wifi_init_state = WIFI_INIT_STATE_DEINIT;
bool s_wifi_stop_in_progress;
void *s_wifi_api_lock;

const char *g_wifi_osi_funcs_md5 = "25e898e";
const char *g_wifi_crypto_funcs_md5 = "233f839";
const char *g_wifi_type_md5 = "56b5fed";
const char *g_wifi_types_generic_md5 = "bfc4e85";
const char *g_wifi_types_native_md5 = "7933619";
const char *g_esp_wifi_md5 = "3fe89fd";
const char *g_wifi_he_type_md5 = "47fd1b7";
const char *g_esp_wifi_he_md5 = "6253add";
const char *g_wifi_coex_basic_md5 = "7d9bf44";

uint32_t g_wifi_event_mask = 1;
int esp_wifi_cert_tx_ltf = -1;
int esp_wifi_cert_tx_gi = -1;
int esp_wifi_cert_tx_ersu;
bool g_esp_wifi_cmw500_stbc_rx_test_enabled;
const char *WIFI_MESH_EVENT = "WIFI_MESH_EVENT";

extern volatile bool g_mesh_is_root;
extern void *g_intr_lock_mux;
extern void *g_wifi_global_lock;
extern void *mac_list_lock;

int wifi_get_macaddr(uint8_t ifx, uint8_t *mac);
static int wifi_station_get_config_local(wifi_sta_config_t *config);
esp_err_t wifi_softap_get_config(wifi_ap_config_t *config);
bool ieee80211_regdomain_check_channel(uint8_t chan);
uint8_t chm_get_snd_chan_mode(uint8_t chan);
int ieee80211_ioctl_init(void);
void ieee80211_ioctl_deinit(void);
int misc_nvs_init(void);
int misc_nvs_deinit(void);
int wifi_menuconfig_init(const wifi_init_config_t *config);

bool current_task_is_wifi_task(void);
void cnx_assoc_timeout(void *arg);

static bool s_net80211_data_init;
static struct scan_bss **s_mesh_sort_bss;
static uint16_t s_mesh_sort_num;
static uint16_t s_mesh_fetch_num;

extern struct wifi_nvs s_wifi_nvs;
extern uint8_t gScanStruct[];
extern void *g_scan;
extern struct chm_context gChmCxt;
extern struct chm_context *g_chm;
extern struct ieee80211com *g_ic_ptr;
extern struct hmac_cnt *g_hmac_cnt_ptr;
extern uint8_t s_tx_cacheq[];
extern void *g_tx_cacheq_ptr;
extern bool g_mac_sleep_en;
extern bool *g_mac_sleep_en_ptr;
extern void *g_esp_mesh_quick_funcs_ptr;
extern int g_mesh_init_ps_type;
extern int *g_mesh_init_ps_type_ptr;
extern bool g_mesh_is_started;
extern bool *g_mesh_is_started_ptr;
extern volatile bool *g_mesh_is_root_ptr;
extern esp_mesh_topology_t g_mesh_topology;
extern esp_mesh_topology_t *g_mesh_topology_ptr;

const char *esp_net80211_rom_version_get(void);
void ieee80211_register_hostap_timer(void);
int pm_funcs_init(void);
void pm_funcs_deinit(void);
int wdev_funcs_init(uint64_t feature_caps);
void wdev_funcs_deinit(void);
int wifi_init_process(struct ieee80211_ioctl_req *req);
int wifi_deinit_process(struct ieee80211_ioctl_req *req);
int wifi_set_mode_process(struct ieee80211_ioctl_req *req);
int wifi_ftm_start_initiator_process(struct ieee80211_ioctl_req *req);
int wifi_restart_process(struct ieee80211_ioctl_req *req);
int wifi_start_process(struct ieee80211_ioctl_req *req);
int wifi_connect_process(struct ieee80211_ioctl_req *req);
int wifi_disconnect_process(struct ieee80211_ioctl_req *req);
int wifi_deauth_sta_process(struct ieee80211_ioctl_req *req);
int wifi_scan_start_process(struct ieee80211_ioctl_req *req);
int wifi_scan_stop_process(struct ieee80211_ioctl_req *req);
int wifi_set_scan_params_process(struct ieee80211_ioctl_req *req);
int wifi_get_scan_params_process(struct ieee80211_ioctl_req *req);
uint16_t scan_get_apnum(void);
int get_total_scan_time(const wifi_scan_config_t *config);
int wifi_get_ap_list_process(struct ieee80211_ioctl_req *req);
int wifi_get_ap_record_process(struct ieee80211_ioctl_req *req);
int wifi_clear_ap_list_process(struct ieee80211_ioctl_req *req);
int wifi_set_config_process(struct ieee80211_ioctl_req *req);
int wifi_get_sta_list_process(struct ieee80211_ioctl_req *req);
int wifi_configure_wake_interval_process(struct ieee80211_ioctl_req *req);
int wifi_set_ps_process(struct ieee80211_ioctl_req *req);
int pm_get_sleep_type(void);
int wifi_get_protocol_process(struct ieee80211_ioctl_req *req);
int wifi_get_protocols_process(struct ieee80211_ioctl_req *req);
int wifi_set_bw_process(struct ieee80211_ioctl_req *req);
int wifi_get_bw_process(struct ieee80211_ioctl_req *req);
int wifi_set_channel_process(struct ieee80211_ioctl_req *req);
int wifi_set_home_channel_process(struct ieee80211_ioctl_req *req);
int wifi_get_channel_process(struct ieee80211_ioctl_req *req);
int wifi_get_home_channel_process(struct ieee80211_ioctl_req *req);
int wifi_set_country(struct ieee80211_ioctl_req *req);
int wifi_get_country(struct ieee80211_ioctl_req *req);
int wifi_set_mac_process(struct ieee80211_ioctl_req *req);
int wifi_softap_set_obss_overlap_process(struct ieee80211_ioctl_req *req);
int wifi_get_ap_info_process(struct ieee80211_ioctl_req *req);
int wifi_set_promis_filter_process(struct ieee80211_ioctl_req *req);
int wifi_set_promis_ctrl_filter_process(struct ieee80211_ioctl_req *req);
int wifi_set_promis_process(struct ieee80211_ioctl_req *req);
int wifi_set_rxcb_process(struct ieee80211_ioctl_req *req);
int wifi_set_auto_connect_process(struct ieee80211_ioctl_req *req);
int wifi_restore_process(struct ieee80211_ioctl_req *req);
int wifi_set_vnd_ie_process(struct ieee80211_ioctl_req *req);
int wifi_set_vnd_ie_cb_process(struct ieee80211_ioctl_req *req);
int wifi_set_vnd_ie_cb_with_ret_process(struct ieee80211_ioctl_req *req);
int wifi_set_max_tpw(struct ieee80211_ioctl_req *req);
int wifi_set_event_mask(struct ieee80211_ioctl_req *req);
int8_t phy_get_most_tpw(void);
int wifi_set_csi(struct ieee80211_ioctl_req *req);
int wifi_csi_set_config(struct ieee80211_ioctl_req *req);
int wifi_set_fix_rate_process(struct ieee80211_ioctl_req *req);

extern void *wifi_sta_rx_probe_req;

int wifi_ipc_process(struct ieee80211_ioctl_req *req);
static int wifi_send_auth_internal_process(struct wifi_send_auth_req *req);
int wifi_set_log_mod_process(struct ieee80211_ioctl_req *req);
void pm_mac_sleep_init(void);
void pm_mac_sleep_deinit(void);

int wifi_internal_ioctl_process(struct ieee80211_ioctl_req *req);
int wifi_configure_wake_window_process(struct ieee80211_ioctl_req *req);
void wifi_force_wakeup_process(struct ieee80211_ioctl_req *req);
int wifi_on_coex_start_process(void *arg);
int wifi_on_coex_schm_phase_process(void *arg);
int wifi_coex_pwr_process(struct ieee80211_ioctl_req *req);

int wifi_sample_beacon_process(struct ieee80211_ioctl_req *req);
int wifi_tbtt_quick_wake_configure_process(struct ieee80211_ioctl_req *req);
int wifi_update_tsf_tick_interval_process(struct ieee80211_ioctl_req *req);
int wifi_update_listen_interval_process(struct ieee80211_ioctl_req *req);

int esp_wifi_get_negotiated_bw_local(struct wifi_chan_query *query);
int esp_wifi_ap_get_sta_aid_local(struct wifi_sta_aid_query *query);

int wifi_get_tsf_time_process(struct ieee80211_ioctl_req *req);
int wifi_disable_pmf_config_process(struct ieee80211_ioctl_req *req);
int esp_wifi_get_inactive_time_local(struct wifi_inactive_time *arg);
void dbg_lmac_statis_dump(uint32_t modules);
void dbg_hmac_statis_dump(uint32_t modules);
struct chm_chan *chm_get_current_channel(void);
void register_chipv7_phy_init_param(uint8_t *init_data);
void chip_v7_set_chan_misc(int8_t chan);

int wifi_mesh_assoc_expire_set_progress(struct ieee80211_ioctl_req *req);
int wifi_mesh_router_bssid_set_progress(struct ieee80211_ioctl_req *req);
int wifi_mesh_router_bssid_get_progress(struct ieee80211_ioctl_req *req);
int wifi_mesh_set_beacon_interval_progress(struct ieee80211_ioctl_req *req);

int wifi_ap_remove_sta_node_process(struct ieee80211_ioctl_req *req);
int wifi_mesh_sta_disassoc_progress(struct ieee80211_ioctl_req *req);
int wifi_mesh_ie_init_progress(struct ieee80211_ioctl_req *req);
int wifi_mesh_ie_deinit_progress(struct ieee80211_ioctl_req *req);
esp_err_t esp_wifi_scan_get_cur_ap_info(int type, void *info);
esp_err_t esp_wifi_scan_get_cur_ap_record(int type, void *arg1, void *arg2);

extern const uint8_t ieee80211_ethbroadcast[IEEE80211_ADDR_LEN];
int wifi_mesh_ie_set_progress(struct ieee80211_ioctl_req *req);
int wifi_mesh_ie_get_progress(struct ieee80211_ioctl_req *req);
int wifi_mesh_roots_ie_set_progress(struct ieee80211_ioctl_req *req);
int wifi_mesh_roots_ie_get_progress(struct ieee80211_ioctl_req *req);
int wifi_mesh_root_conflicts_set_progress(struct ieee80211_ioctl_req *req);

int wifi_mesh_parent_monitor_set_progress(struct ieee80211_ioctl_req *req);
int wifi_mesh_parent_monitor_get_progress(struct ieee80211_ioctl_req *req);
int wifi_mesh_ie_crypto_funcs_set_progress(struct ieee80211_ioctl_req *req);
int wifi_mesh_ie_crypto_key_set_progress(struct ieee80211_ioctl_req *req);
int wifi_mesh_parent_candidate_set_progress(struct ieee80211_ioctl_req *req);
int wifi_mesh_parent_candidate_clear_progress(struct ieee80211_ioctl_req *req);

int wifi_mesh_parent_candidate_get_progress(struct ieee80211_ioctl_req *req);
int wifi_mesh_rssi_threshold_set_progress(struct ieee80211_ioctl_req *req);
int wifi_mesh_rssi_threshold_get_progress(struct ieee80211_ioctl_req *req);
int wifi_mesh_is_roots_found_progress(struct ieee80211_ioctl_req *req);
int wifi_mesh_switch_channel_progress(struct ieee80211_ioctl_req *req);

int wifi_mesh_ps_duty_cycle_set_process(struct ieee80211_ioctl_req *req);
int wifi_mesh_ps_duty_cycle_get_process(struct ieee80211_ioctl_req *req);
int wifi_mesh_ps_duty_ext_get_process(struct ieee80211_ioctl_req *req);
int wifi_mesh_act_duty_signaling_process(struct ieee80211_ioctl_req *req);

int wifi_set_band_process(struct ieee80211_ioctl_req *req);
int wifi_set_band_mode_process(struct ieee80211_ioctl_req *req);
int wifi_enable_bss_color_collision_detection_process(struct ieee80211_ioctl_req *req);
int wifi_csi_get_config(struct ieee80211_ioctl_req *req);
uint8_t chm_get_current_band(void);

int wifi_cert_set_tx_mcs_process(struct ieee80211_ioctl_req *req);
int wifi_cert_set_tx_bcc_process(struct ieee80211_ioctl_req *req);
int wifi_cert_set_tx_ltf_process(struct ieee80211_ioctl_req *req);
int wifi_cert_set_tx_gi_process(struct ieee80211_ioctl_req *req);
int wifi_cert_set_tx_nss_process(struct ieee80211_ioctl_req *req);
int wifi_cert_set_tx_ersu_process(struct ieee80211_ioctl_req *req);
int wifi_cert_set_power_save_process(struct ieee80211_ioctl_req *req);

int wifi_set_rx_statistics_process(struct ieee80211_ioctl_req *req);
int wifi_get_rx_statistics_process(struct ieee80211_ioctl_req *req);
int wifi_clr_rx_statistics_process(struct ieee80211_ioctl_req *req);
int wifi_get_rx_mu_statistics_process(struct ieee80211_ioctl_req *req);
int wifi_clr_rx_mu_statistics_process(struct ieee80211_ioctl_req *req);
int wifi_set_tx_statistics_process(struct ieee80211_ioctl_req *req);
int wifi_get_tx_tb_statistics_process(struct ieee80211_ioctl_req *req);
int wifi_clr_tx_tb_statistics_process(struct ieee80211_ioctl_req *req);
int wifi_get_tx_statistics_process(struct ieee80211_ioctl_req *req);
int wifi_clr_tx_statistics_process(struct ieee80211_ioctl_req *req);

extern uint8_t esp_test_tx_statistics_aci_bitmap;
int wifi_sta_twt_config_process(struct ieee80211_ioctl_req *req);
int wifi_set_dynamic_cs_process(struct ieee80211_ioctl_req *req);
int wifi_set_partial_ru_max_txpwr_process(struct ieee80211_ioctl_req *req);
int wifi_get_partial_ru_max_txpwr_process(struct ieee80211_ioctl_req *req);

int wifi_sta_itwt_teardown_process(struct ieee80211_ioctl_req *req);
int wifi_sta_itwt_get_flow_id_status_process(struct ieee80211_ioctl_req *req);
int wifi_sta_itwt_suspend_process(struct ieee80211_ioctl_req *req);
int wifi_sta_itwt_send_probe_req_process(struct ieee80211_ioctl_req *req);
int wifi_sta_itwt_set_target_wake_time_offset_process(struct ieee80211_ioctl_req *req);
int wifi_set_protocol_process(struct ieee80211_ioctl_req *req);
uint8_t *ieee80211_add_ie_vendor_esp_head(uint8_t *frm, uint32_t type, uint32_t version, uint32_t len);
void sta_sae_send_auth(struct ieee80211_node *ni, int sequence, int status);
int esp_wifi_sta_get_negotiated_phymode_local(wifi_phy_mode_t *phymode);
int wifi_sta_btwt_setup_process(struct ieee80211_ioctl_req *req);
int wifi_sta_btwt_teardown_process(struct ieee80211_ioctl_req *req);
int wifi_sta_btwt_get_info_process(struct ieee80211_ioctl_req *req);
uint8_t wifi_sta_get_btwt_num(void);
int wifi_set_htc_omc_process(struct ieee80211_ioctl_req *req);
int wifi_softap_add_color_change_announcement_process(struct ieee80211_ioctl_req *req);
int wifi_sta_reset_muedca_timer_process(struct ieee80211_ioctl_req *req);
int wifi_sta_set_bss_color_collision_detection_process(struct ieee80211_ioctl_req *req);

extern int esp_wifi_cert_tx_mcs;
extern int esp_wifi_cert_tx_bcc;
extern int esp_wifi_cert_tx_nss;
extern bool g_mesh_root_conflicts_allowed;
extern bool g_wifi_improve_contention_ability;
extern void *mesh_rxcb;
extern int map_assoc_expire;
extern uint32_t g_log_level;
extern uint32_t g_log_mod[6];
esp_err_t esp_wifi_stop(void);
int ieee80211_regdomain_get_country_info(const char *country, wifi_country_t *info, uint8_t *max_chan);
bool ftm_is_initiator_supported(void);
esp_err_t ftm_validate_initiator_config(wifi_ftm_initiator_cfg_t *cfg);
void cnx_node_is_existing(void);
void chm_is_at_home_channel(void);
void ieee80211_copy_eb_header(void);
void ieee80211_output_process(void);
void ieee80211_output_pending_eb(void);
void wifi_is_started(void);
void ieee80211_search_node(void);
void ieee80211_recycle_cache_eb(void);
void ieee80211_classify(void);
void ieee80211_output_raw_process(void);
void ieee80211_encap_esfbuf(void);
void ieee80211_pwrsave(void);
void ieee80211_is_tx_allowed(void);
void ieee80211_crypto_encap(void);
void ieee80211_align_eb(void);
void sta_input(void);
void ieee80211_ampdu_reorder(void);
void ieee80211_crypto_decap(void);
void ieee80211_decap(void);
void sta_rx_eapol(void);
void ieee80211_decap_amsdu(void);
void sta_bip_check(void);
void sta_recv_mgmt(void);
void sta_recv_ctl(void);
void ampdu_dispatch(void);
void hostap_input(void);
void ampdu_dispatch_as_many_as_possible(void);
void ampdu_dispatch_movement(void);
void ampdu_dispatch_all(void);
void ampdu_dispatch_upto(void);
void ieee80211_ampdu_start_age_timer(void);
void ieee80211_set_tx_pti(void);
void wifi_rf_phy_enable(void);
void wifi_softap_cur_max_ap_bss_num(void);
void ieee80211_gettid(void);
void ieee80211_encap_esfbuf_htc(void);
void hal_he_set_ersu(bool disable);
void sta_reset_beacon_timeout(void);
void wifi_process_bsscolor_collision(void);
int wifi_create_softap(void);
void wifi_destroy_softap(void);
void wifi_softap_start(void);
void wifi_softap_stop(void);
int wifi_softap_set_config(wifi_ap_config_t *ap, bool commit);

/* Functions of this object that are not decompiled yet. */
esp_err_t esp_wifi_set_protocol(wifi_interface_t ifx, uint8_t protocol_bitmap);
esp_err_t esp_wifi_vnd_lora_enable(wifi_interface_t ifx);
static int wifi_send_auth_internal_process(struct wifi_send_auth_req *req);
int64_t esp_wifi_get_tsf_time(wifi_interface_t interface);
esp_err_t esp_wifi_send_assoc_internal(uint8_t ifx, uint8_t *bssid, uint8_t type, uint8_t status);
int esp_wifi_band_get_config_channel_local(struct wifi_band_chan_query *query);
esp_err_t esp_wifi_get_bandwidth(wifi_interface_t ifx, wifi_bandwidth_t *bw);
esp_err_t esp_wifi_get_bandwidths(wifi_interface_t ifx, wifi_bandwidths_t *bw);
int esp_wifi_get_config_channel_local(struct wifi_chan_query *query);
int esp_wifi_get_negotiated_channel_local(struct wifi_chan_query *query);
esp_err_t esp_wifi_get_protocol(wifi_interface_t ifx, uint8_t *protocol_bitmap);
esp_err_t esp_wifi_get_protocols(wifi_interface_t ifx, wifi_protocols_t *protocols);
esp_err_t esp_wifi_scan_get_ap_records(uint16_t *number, wifi_ap_record_t *ap_records);
int esp_wifi_set_inactive_time_local(struct wifi_inactive_time *arg);
int wifi_send_assoc_internal_process(struct wifi_send_assoc_req *req);
int wifi_softap_get_station_num(uint16_t *num);
bool wifi_station_ap_check(uint8_t n);

#define WIFI_MODE_HAS_STA(mode) ((mode) == WIFI_MODE_STA || (mode) == WIFI_MODE_APSTA)
#define WIFI_MODE_HAS_AP(mode) ((mode) == WIFI_MODE_AP || (mode) == WIFI_MODE_APSTA)

void ftm_initiator_end_session_local(void);
int ftm_initiator_get_report_local(void *report, uint8_t num_entries);
int ftm_responder_set_offset(int16_t offset);
int ieee80211_reg_netstack_buf_cb(wifi_netstack_buf_ref_cb_t ref, wifi_netstack_buf_free_cb_t free);
void esp_wifi_deauthenticate_internal(uint8_t reason_code);

static struct ieee80211_node *wifi_ap_node_by_aid(struct ieee80211vap *vap, uint8_t aid)
{
    if (aid <= IEEE80211_AID_NODE_MAX)
        return vap->iv_aid_node[aid];

    return vap->iv_aid_node_ext[aid - IEEE80211_AID_NODE_MAX - 1];
}

int esp_wifi_get_config_channel_local(struct wifi_chan_query *query)
{
    wifi_interface_t ifx = query->ifx;
    uint8_t *primary;
    uint8_t *second;
    wifi_mode_t mode;

    if (ifx >= WIFI_IF_MAX)
        return ESP_ERR_INVALID_ARG;

    primary = query->primary;
    if (!primary)
        return ESP_ERR_INVALID_ARG;

    second = query->second;
    if (!second)
        return ESP_ERR_INVALID_ARG;

    mode = g_wifi_nvs->mode;
    if (ifx == WIFI_IF_STA && WIFI_MODE_HAS_STA(mode)) {
        *primary = g_wifi_nvs->sta_channel;
        *second = 0;
    }

    if (ifx == WIFI_IF_AP && WIFI_MODE_HAS_AP(mode)) {
        *primary = g_wifi_nvs->ap_channel;
        *second = g_wifi_nvs->ap_second_chan;
    }

    return ESP_OK;
}

int esp_wifi_band_get_config_channel_local(struct wifi_band_chan_query *query)
{
    wifi_interface_t ifx = query->ifx;
    uint8_t *primary;
    uint8_t *second;
    wifi_band_t band;
    wifi_mode_t mode;

    if (ifx >= WIFI_IF_MAX)
        return ESP_ERR_INVALID_ARG;

    primary = query->primary;
    if (!primary)
        return ESP_ERR_INVALID_ARG;

    second = query->second;
    if (!second)
        return ESP_ERR_INVALID_ARG;

    band = query->band;
    mode = g_wifi_nvs->mode;
    if (ifx == WIFI_IF_STA && WIFI_MODE_HAS_STA(mode)) {
        *primary = g_wifi_nvs->sta_channel;
        *second = 0;
    }

    if (ifx == WIFI_IF_AP && WIFI_MODE_HAS_AP(mode)) {
        *primary = band == WIFI_BAND_2G ? g_wifi_nvs->ap_channel : g_wifi_nvs->ap_channel_5g;
        *second = band == WIFI_BAND_2G ? g_wifi_nvs->ap_second_chan : g_wifi_nvs->ap_second_chan_5g;
    }

    return ESP_OK;
}

int esp_wifi_get_negotiated_channel_local(struct wifi_chan_query *query)
{
    wifi_interface_t ifx = query->ifx;
    struct ieee80211vap *vap;
    struct ieee80211_node *ni;
    uint8_t *primary;
    uint8_t *second;
    struct wifi_nvs *nvs;
    wifi_mode_t mode;
    uint8_t aid;

    if (ifx >= WIFI_IF_MAX)
        return ESP_ERR_INVALID_ARG;

    aid = query->aid;
    nvs = g_wifi_nvs;
    if (!aid || aid > nvs->ap_max_connection)
        return ESP_ERR_INVALID_ARG;

    primary = query->primary;
    second = query->second;
    mode = nvs->mode;
    if (ifx == WIFI_IF_STA) {
        if (!WIFI_MODE_HAS_STA(mode))
            return ESP_ERR_INVALID_ARG;

        vap = g_ic.ic_vap[WIFI_IF_STA];
        if (!vap)
            return ESP_ERR_WIFI_NOT_STARTED;

        if (!vap->iv_bss)
            return ESP_ERR_WIFI_NOT_CONNECT;

        *primary = vap->iv_bss->ni_channel.chan;
        *second = vap->iv_bss->ni_channel.second;

        return ESP_OK;
    }

    if (ifx != WIFI_IF_AP || !WIFI_MODE_HAS_AP(mode))
        return ESP_ERR_INVALID_ARG;

    vap = g_ic.ic_vap[WIFI_IF_AP];
    if (!vap)
        return ESP_ERR_WIFI_NOT_STARTED;

    ni = wifi_ap_node_by_aid(vap, aid);
    if (!ni || !ni->ni_associd)
        return ESP_ERR_WIFI_NOT_CONNECT;

    *primary = ni->ni_channel.chan;
    *second = ni->ni_channel.second;

    return ESP_OK;
}

int esp_wifi_get_negotiated_bw_local(struct wifi_chan_query *query)
{
    uint8_t *bw = query->bw;
    wifi_interface_t ifx = query->ifx;
    struct ieee80211vap *vap;
    struct ieee80211_node *ni;
    struct wifi_nvs *nvs;
    wifi_mode_t mode;
    uint8_t second;
    uint8_t chan;
    uint8_t aid;

    if (!bw)
        return ESP_ERR_INVALID_ARG;

    if (ifx >= WIFI_IF_MAX)
        return ESP_ERR_INVALID_ARG;

    aid = query->aid;
    nvs = g_wifi_nvs;
    if (!aid || aid > nvs->ap_max_connection)
        return ESP_ERR_INVALID_ARG;

    mode = nvs->mode;
    if (ifx == WIFI_IF_STA) {
        if (!WIFI_MODE_HAS_STA(mode))
            return ESP_ERR_INVALID_ARG;

        vap = g_ic.ic_vap[WIFI_IF_STA];
        if (!vap)
            return ESP_ERR_WIFI_NOT_STARTED;

        ni = vap->iv_bss;
        if (!ni)
            return ESP_ERR_WIFI_NOT_CONNECT;

        chan = ni->ni_channel.chan;
        second = ni->ni_channel.second;
        if (second == WIFI_SECOND_CHAN_NONE)
            *bw = WIFI_BW20;
        else if ((second == WIFI_SECOND_CHAN_ABOVE && chan >= 1 && chan <= 9) ||
                 (second == WIFI_SECOND_CHAN_BELOW && chan >= 5 && chan <= 13))
            *bw = WIFI_BW40;
    } else {
        if (ifx != WIFI_IF_AP || !WIFI_MODE_HAS_AP(mode))
            return ESP_ERR_INVALID_ARG;

        vap = g_ic.ic_vap[WIFI_IF_AP];
        if (!vap)
            return ESP_ERR_WIFI_NOT_STARTED;

        ni = wifi_ap_node_by_aid(vap, aid);
        if (!ni || !ni->ni_associd)
            return ESP_ERR_WIFI_NOT_CONNECT;

        chan = ni->ni_channel.chan;
        second = ni->ni_channel.second;
        if (second == WIFI_SECOND_CHAN_NONE)
            *bw = WIFI_BW20;
        else if ((second == WIFI_SECOND_CHAN_ABOVE && chan >= 1 && chan <= 9) ||
                 (second == WIFI_SECOND_CHAN_BELOW && chan >= 5 && chan <= 13))
            *bw = WIFI_BW40;
    }

    return ESP_OK;
}

int esp_wifi_sta_get_aid_local(uint16_t *aid)
{
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_STA];

    if (vap) {
        if (vap->iv_bss)
            *aid = IEEE80211_AID(vap->iv_bss->ni_associd);
    } else {
        *aid = 0;
    }

    return ESP_OK;
}

int esp_wifi_sta_get_negotiated_phymode_local(wifi_phy_mode_t *phymode)
{
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_STA];
    struct ieee80211_node *ni;

    if (!vap)
        return ESP_ERR_WIFI_NOT_STARTED;

    ni = vap->iv_bss;
    if (!ni)
        return ESP_ERR_WIFI_NOT_CONNECT;

    switch (ni->ni_phymode) {
    case 4:
        *phymode = WIFI_PHY_MODE_LR;
        break;
    case 1:
        *phymode = WIFI_PHY_MODE_11B;
        break;
    case 2:
        *phymode = WIFI_PHY_MODE_11G;
        break;
    case 3:
        if ((ni->ni_channel.second == WIFI_SECOND_CHAN_ABOVE && ni->ni_channel.chan >= 1 && ni->ni_channel.chan <= 9) ||
            (ni->ni_channel.second == WIFI_SECOND_CHAN_BELOW && ni->ni_channel.chan >= 5 && ni->ni_channel.chan <= 13))
            *phymode = WIFI_PHY_MODE_HT40;
        else
            *phymode = WIFI_PHY_MODE_HT20;
        break;
    case 7:
        *phymode = WIFI_PHY_MODE_HE20;
        break;
    default:
        break;
    }

    return ESP_OK;
}

void esp_wifi_ftm_end_session_local(void)
{
    ftm_initiator_end_session_local();
}

int esp_wifi_ftm_get_report_local(struct wifi_ftm_report_query *query)
{
    return ftm_initiator_get_report_local(query->report, query->num_entries);
}

int esp_wifi_ftm_resp_set_offset_local(int16_t *offset_cm)
{
    return ftm_responder_set_offset(*offset_cm);
}

static int wifi_send_auth_internal_process(struct wifi_send_auth_req *req)
{
    struct ieee80211vap *vap;
    struct ieee80211_node *ni;
    uint8_t algo;
    uint8_t seq;
    uint32_t status;

    if (req->ifx != WIFI_IF_STA)
        return ESP_OK;

    vap = g_ic.ic_vap[WIFI_IF_STA];
    if (!vap || !vap->iv_bss)
        return ESP_FAIL;

    if (vap->iv_state != IEEE80211_S_AUTH)
        return ESP_ERR_INVALID_STATE;

    ni = vap->iv_bss;
    algo = req->algo;
    seq = req->seq;
    status = req->status;
    if (algo == WLAN_AUTH_SAE) {
        if (!g_ic.ic_appie_auth && !status) {
            WIFI_LOGE(17, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                      "send_auth SAE seq=%d: no SAE payload set (appie RAM_STA_AUTH is NULL), refusing to send open auth",
                      seq);
            return ESP_ERR_INVALID_STATE;
        }

        ni->ni_auth_alg = WLAN_AUTH_SAE;
        sta_sae_send_auth(ni, seq, status);
    } else if (algo == WLAN_AUTH_FT) {
        ni->ni_auth_alg = WLAN_AUTH_FT;
        ieee80211_send_mgmt(ni, IEEE80211_FC0_SUBTYPE_AUTH, status << 16 | seq);
    } else {
        WIFI_LOGD(18, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "unsupported hosted auth algo=%d", algo);
        return ESP_ERR_INVALID_ARG;
    }

    return ESP_OK;
}

int esp_wifi_internal_reg_netstack_buf_cb_local(struct wifi_netstack_buf_cb *cb)
{
    ieee80211_reg_netstack_buf_cb(cb->ref, cb->free);

    return ESP_OK;
}

int esp_wifi_send_deauth_local(uint8_t *reason)
{
    esp_wifi_deauthenticate_internal(*reason);

    return ESP_OK;
}

int esp_wifi_ap_get_sta_aid_local(struct wifi_sta_aid_query *query)
{
    struct wifi_nvs *nvs = g_wifi_nvs;
    struct ieee80211_node *ni;
    struct ieee80211vap *vap;
    wifi_mode_t mode = nvs->mode;
    uint8_t aid;

    if (!WIFI_MODE_HAS_AP(mode))
        return ESP_ERR_WIFI_MODE;

    vap = g_ic.ic_vap[WIFI_IF_AP];
    if (!vap)
        return ESP_ERR_WIFI_CONN;

    for (aid = 1; aid <= nvs->ap_max_connection; aid++) {
        if (aid <= IEEE80211_AID_NODE_MAX)
            ni = vap->iv_aid_node[aid];
        else
            ni = vap->iv_aid_node_ext[aid - IEEE80211_AID_NODE_MAX - 1];
        if (ni && ni->ni_associd && !memcmp(query->mac, ni->ni_macaddr, IEEE80211_ADDR_LEN)) {
            *query->aid = aid;
            break;
        }
    }

    if (aid == nvs->ap_max_connection + 1)
        return ESP_ERR_NOT_FOUND;

    return ESP_OK;
}

int esp_wifi_set_inactive_time_local(struct wifi_inactive_time *arg)
{
    wifi_interface_t ifx = arg->ifx;
    wifi_mode_t mode;
    uint16_t sec;

    if (ifx >= WIFI_IF_MAX)
        return ESP_ERR_INVALID_ARG;

    sec = *arg->sec;
    if (ifx == WIFI_IF_STA && sec < WIFI_STA_MIN_INACTIVE_TIME)
        return ESP_ERR_INVALID_ARG;

    if (ifx == WIFI_IF_AP && sec < WIFI_AP_MIN_INACTIVE_TIME)
        return ESP_ERR_INVALID_ARG;

    mode = g_wifi_nvs->mode;
    if (ifx == WIFI_IF_STA) {
        if (!WIFI_MODE_HAS_STA(mode))
            return ESP_ERR_INVALID_ARG;

        g_ic.ic_vap[WIFI_IF_STA]->iv_inactive_time = sec;
        g_wifi_nvs->sta_inactive_time = sec;

        return wifi_nvs_set(WIFI_NVS_STA_INACTIVE_TIME, sec, g_ic.ic_storage == WIFI_STORAGE_FLASH);
    }

    if (ifx != WIFI_IF_AP || !WIFI_MODE_HAS_AP(mode))
        return ESP_ERR_INVALID_ARG;

    g_ic.ic_vap[WIFI_IF_AP]->iv_inactive_time = sec;
    g_wifi_nvs->ap_inactive_time = sec;

    return wifi_nvs_set(WIFI_NVS_AP_INACTIVE_TIME, sec, g_ic.ic_storage == WIFI_STORAGE_FLASH);
}

int wifi_send_assoc_internal_process(struct wifi_send_assoc_req *req)
{
    struct ieee80211vap *vap;
    void *timer;

    if (req->ifx != WIFI_IF_STA)
        return ESP_OK;

    vap = g_ic.ic_vap[WIFI_IF_STA];
    if (!vap || !vap->iv_bss)
        return ESP_FAIL;

    if (vap->iv_state != IEEE80211_S_AUTH) {
        WIFI_LOGD(19, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "not auth state, ignore");
        return ESP_ERR_INVALID_STATE;
    }

    ieee80211_sta_new_state(&g_ic, IEEE80211_S_ASSOC, 0);

    timer = &vap->iv_mgt_timer;
    g_osi_funcs_p->_timer_disarm(timer);
    g_osi_funcs_p->_timer_done(timer);
    g_osi_funcs_p->_timer_setfn(timer, cnx_assoc_timeout, NULL);
    if (!g_ic.ic_mesh || !g_mesh_is_root)
        g_osi_funcs_p->_timer_arm(timer, 1000, false);
    else if (!g_mesh_is_root)
        g_osi_funcs_p->_timer_arm(timer, 1000, false);

    return ESP_OK;
}

int wifi_get_init_state(void)
{
    return s_wifi_init_state;
}

bool wifi_is_stop_in_progress(void)
{
    return s_wifi_stop_in_progress;
}

int wifi_api_lock(void)
{
    if (!s_wifi_api_lock) {
        if (!g_osi_funcs_p)
            return ESP_ERR_WIFI_NOT_INIT;

        s_wifi_api_lock = g_osi_funcs_p->_recursive_mutex_create();
        if (!s_wifi_api_lock)
            return ESP_ERR_NO_MEM;
    }

    if (!current_task_is_wifi_task())
        g_osi_funcs_p->_mutex_lock(s_wifi_api_lock);

    return ESP_OK;
}

int wifi_api_unlock(void)
{
    if (!current_task_is_wifi_task() && s_wifi_api_lock)
        g_osi_funcs_p->_mutex_unlock(s_wifi_api_lock);

    return ESP_OK;
}

bool wifi_init_completed(void)
{
    if (wifi_api_lock())
        return false;

    if (s_wifi_init_state != WIFI_INIT_STATE_DONE) {
        wifi_api_unlock();
        return false;
    }

    wifi_api_unlock();

    return true;
}

int esp_wifi_get_inactive_time_local(struct wifi_inactive_time *arg)
{
    wifi_interface_t ifx;
    uint16_t *sec;
    struct wifi_nvs *nvs;
    wifi_mode_t mode;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    ifx = arg->ifx;
    if (ifx >= WIFI_IF_MAX)
        return ESP_ERR_INVALID_ARG;

    nvs = g_wifi_nvs;
    sec = arg->sec;
    mode = nvs->mode;
    if (ifx == WIFI_IF_STA && WIFI_MODE_HAS_STA(mode))
        *sec = nvs->sta_inactive_time;
    else if (ifx == WIFI_IF_AP && WIFI_MODE_HAS_AP(mode))
        *sec = nvs->ap_inactive_time;
    else
        return ESP_ERR_INVALID_ARG;

    return ESP_OK;
}

esp_err_t esp_wifi_get_mode(wifi_mode_t *mode)
{
    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (!mode)
        return ESP_ERR_INVALID_ARG;

    wifi_api_lock();
    *mode = g_wifi_nvs->mode;
    wifi_api_unlock();

    return ESP_OK;
}

esp_err_t esp_wifi_get_mac(wifi_interface_t ifx, uint8_t mac[6])
{
    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (ifx >= WIFI_IF_MAX)
        return ESP_ERR_WIFI_IF;

    if (!mac)
        return ESP_ERR_INVALID_ARG;

    wifi_api_lock();
    wifi_get_macaddr(ifx, mac);
    wifi_api_unlock();

    return ESP_OK;
}

int wifi_station_get_config(wifi_sta_config_t *config)
{
    return wifi_station_get_config_local(config);
}

bool wifi_station_ap_check(uint8_t n)
{
    struct wifi_stored_ap *ap = wifi_nvs_get()->sta_ap_records;
    int i;

    for (i = 0; i < n; i += 2) {
        if (ap[i].ssid.len != 0 && ap[i].ssid.len != 0xffffffff)
            return true;
    }

    return i != n;
}

bool wifi_softap_cacl_mac(uint8_t *ap_mac, const uint8_t *sta_mac)
{
    if (!ap_mac || !sta_mac)
        return false;

    memcpy(ap_mac, sta_mac, 5);
    ap_mac[5] = sta_mac[5] + 1;

    return true;
}

esp_err_t esp_wifi_sta_get_rssi(int *rssi)
{
    struct ieee80211vap *vap;

    if (!rssi)
        return ESP_ERR_INVALID_ARG;

    wifi_api_lock();
    vap = g_ic.ic_vap[WIFI_IF_STA];
    if (vap && vap->iv_bss) {
        *rssi = vap->iv_bss->ni_rssi;
        wifi_api_unlock();
        return ESP_OK;
    }

    wifi_api_unlock();

    return ESP_FAIL;
}

static bool wifi_ap_aid_in_use(struct ieee80211vap *vap, uint8_t aid)
{
    if (aid <= IEEE80211_AID_NODE_MAX)
        return vap->iv_aid_node[aid] != NULL;

    return vap->iv_aid_node_ext[aid - IEEE80211_AID_NODE_MAX - 1] != NULL;
}

int wifi_softap_get_station_num(uint16_t *num)
{
    wifi_mode_t mode = g_wifi_nvs->mode;
    struct ieee80211vap *vap;
    uint8_t aid;

    if (!WIFI_MODE_HAS_AP(mode))
        return ESP_ERR_WIFI_MODE;

    vap = g_ic.ic_vap[WIFI_IF_AP];
    if (!num)
        return ESP_ERR_INVALID_ARG;

    if (!vap)
        return ESP_ERR_WIFI_CONN;

    for (aid = 1; aid <= g_wifi_nvs->ap_max_connection; aid++) {
        if (wifi_ap_aid_in_use(vap, aid))
            (*num)++;
    }

    return ESP_OK;
}

int wifi_register_user_ie_manufacturer_recv_cb(void *cb)
{
    if (!cb)
        return -1;

    g_ic.ic_user_ie_manufacturer_recv_cb = cb;

    return 0;
}

void wifi_unregister_user_ie_manufacturer_recv_cb(void)
{
    g_ic.ic_user_ie_manufacturer_recv_cb = NULL;
}

int wifi_set_user_ie(bool enable, const uint8_t *oui, uint8_t type, const uint8_t *data, uint8_t len)
{
    struct wifi_user_ie **slot;
    struct wifi_user_ie *ie;

    if (enable && !oui)
        return 0;

    if (type > 4)
        return 0;

    if (enable && (!data || len < 1 || len > 247))
        return 0;

    switch (type) {
    case 1:
        slot = &g_ic.ic_user_ie[1];
        break;
    case 2:
        slot = &g_ic.ic_user_ie[2];
        break;
    case 3:
        slot = &g_ic.ic_user_ie[3];
        break;
    case 4:
        slot = &g_ic.ic_user_ie[4];
        break;
    default:
        slot = &g_ic.ic_user_ie[0];
        break;
    }

    if (enable) {
        if (*slot)
            return 0;

        ie = g_osi_funcs_p->_wifi_malloc(sizeof(*ie));
        *slot = ie;
        if (!ie)
            return 0;

        ie->type = type;
        ie->data = g_osi_funcs_p->_wifi_malloc(len);
        if (!(*slot)->data) {
            g_osi_funcs_p->_free(*slot);
            return 0;
        }

        memcpy((*slot)->oui, oui, 3);
        memcpy((*slot)->data, data, len);
        (*slot)->len = len;
    } else if (*slot) {
        if ((*slot)->data)
            g_osi_funcs_p->_free((*slot)->data);
        g_osi_funcs_p->_free(*slot);
        *slot = NULL;
    }

    if (type == 0 && g_ic.ic_wifi_state > WIFI_STATE_INIT)
        g_ic.byte540 = 1;

    return 1;
}

struct wifi_user_ie *wifi_get_user_ie(int type)
{
    switch (type) {
    case 0:
        return g_ic.ic_user_ie[0];
    case 1:
        return g_ic.ic_user_ie[1];
    case 2:
        return g_ic.ic_user_ie[2];
    case 3:
        return g_ic.ic_user_ie[3];
    case 4:
        return g_ic.ic_user_ie[4];
    default:
        return NULL;
    }
}

bool wifi_check_chan_param(uint8_t chan, wifi_second_chan_t second)
{
    bool valid = ieee80211_regdomain_check_channel(chan);
    uint8_t mode;

    if (!valid || second > WIFI_SECOND_CHAN_BELOW)
        return 0;

    mode = chm_get_snd_chan_mode(chan);
    if (second == WIFI_SECOND_CHAN_NONE)
        return valid;

    if (!mode)
        return 0;

    if (second == WIFI_SECOND_CHAN_BELOW)
        return (mode >> 1) & 1;

    return mode & 1;
}

int wifi_deinit_in_caller_task(void)
{
    ieee80211_ioctl_deinit();
    ic_delete_wifi_task();
    misc_nvs_deinit();

    if (g_intr_lock_mux) {
        g_osi_funcs_p->_spin_lock_delete(g_intr_lock_mux);
        g_intr_lock_mux = NULL;
    }

    if (mac_list_lock) {
        g_osi_funcs_p->_mutex_delete(mac_list_lock);
        mac_list_lock = NULL;
    }

    return ESP_OK;
}

int wifi_init_in_caller_task(const wifi_init_config_t *config)
{
    int ret;

    if (!g_intr_lock_mux) {
        g_intr_lock_mux = g_osi_funcs_p->_spin_lock_create();
        if (!g_intr_lock_mux)
            goto no_mem;
    }

    if (!g_wifi_global_lock) {
        g_wifi_global_lock = g_osi_funcs_p->_recursive_mutex_create();
        if (!g_wifi_global_lock) {
            WIFI_LOGW(2, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0), "init failed to wifi global lock");
            goto no_mem;
        }
    }

    if (!mac_list_lock) {
        mac_list_lock = g_osi_funcs_p->_mutex_create();
        if (!mac_list_lock)
            goto no_mem;
    }

    ret = wifi_menuconfig_init(config);
    if (ret)
        goto fail;

    ret = misc_nvs_init();
    if (ret)
        goto fail;

    ret = ic_create_wifi_task();
    if (ret)
        goto fail;

    ret = ieee80211_ioctl_init();
    if (ret)
        goto fail;

    return ret;

no_mem:
    ret = ESP_ERR_NO_MEM;
fail:
    wifi_deinit_in_caller_task();

    return ret;
}

bool wifi_osi_ready(void)
{
    return g_osi_funcs_p != NULL;
}

esp_err_t wifi_osi_funcs_register(wifi_osi_funcs_t *funcs)
{
    if (g_osi_funcs_p)
        return ESP_OK;

    if (!funcs) {
        printf("OS adapter function is NULL\n");
        return ESP_ERR_INVALID_ARG;
    }

    if (funcs->_version != ESP_WIFI_OS_ADAPTER_VERSION) {
        printf("OS adapter function version error! Version %d is expected, but it is %x\n",
               ESP_WIFI_OS_ADAPTER_VERSION, funcs->_version);
        return ESP_ERR_INVALID_ARG;
    }

    if (funcs->_magic != ESP_WIFI_OS_ADAPTER_MAGIC) {
        printf("OS adapter function magic error! Magic %d is expected, but it is %x\n",
               ESP_WIFI_OS_ADAPTER_MAGIC, funcs->_magic);
        return ESP_ERR_INVALID_ARG;
    }

    g_osi_funcs_p = funcs;

    return ESP_OK;
}

esp_err_t esp_wifi_internal_osi_funcs_md5_check(const char *md5)
{
    if (!md5)
        return ESP_OK;

    if (strncmp(g_wifi_osi_funcs_md5, md5, strlen(g_wifi_osi_funcs_md5))) {
        printf("Invalid OSI esp_wifi_os_adapter.h md5, internal: %s, idf: %s\n", g_wifi_osi_funcs_md5, md5);
        return ESP_ERR_INVALID_ARG;
    }

    return ESP_OK;
}

esp_err_t esp_wifi_internal_crypto_funcs_md5_check(const char *md5)
{
    if (!md5)
        return ESP_OK;

    if (strncmp(g_wifi_crypto_funcs_md5, md5, strlen(g_wifi_crypto_funcs_md5))) {
        printf("Invalid WiFi esp_wifi_crypto_types.h md5, internal: %s, idf: %s\n", g_wifi_crypto_funcs_md5, md5);
        return ESP_ERR_INVALID_ARG;
    }

    return ESP_OK;
}

esp_err_t esp_wifi_internal_wifi_type_md5_check(const char *md5)
{
    if (!md5)
        return ESP_OK;

    if (strncmp(g_wifi_type_md5, md5, strlen(g_wifi_type_md5))) {
        printf("Invalid WiFi esp_wifi_types.h md5, internal: %s, idf: %s\n", g_wifi_type_md5, md5);
        return ESP_ERR_INVALID_ARG;
    }

    return ESP_OK;
}

esp_err_t esp_wifi_internal_esp_wifi_md5_check(const char *md5)
{
    if (!md5)
        return ESP_OK;

    if (strncmp(g_esp_wifi_md5, md5, strlen(g_esp_wifi_md5))) {
        printf("Invalid WiFi esp_wifi.h md5, internal: %s, idf: %s\n", g_esp_wifi_md5, md5);
        return ESP_ERR_INVALID_ARG;
    }

    return ESP_OK;
}

esp_err_t esp_wifi_internal_esp_wifi_he_md5_check(const char *md5)
{
    if (!md5)
        return ESP_OK;

    if (strncmp(g_esp_wifi_he_md5, md5, strlen(g_esp_wifi_he_md5))) {
        printf("Invalid WiFi esp_wifi_he.h md5, internal: %s, idf: %s\n", g_esp_wifi_he_md5, md5);
        return ESP_ERR_INVALID_ARG;
    }

    return ESP_OK;
}

esp_err_t esp_wifi_internal_wifi_he_type_md5_check(const char *md5)
{
    if (!md5)
        return ESP_OK;

    if (strncmp(g_wifi_he_type_md5, md5, strlen(g_wifi_he_type_md5))) {
        printf("Invalid WiFi esp_wifi_he_types.h md5, internal: %s, idf: %s\n", g_wifi_he_type_md5, md5);
        return ESP_ERR_INVALID_ARG;
    }

    return ESP_OK;
}

int wifi_ant_update_empty_func(void)
{
    return 0;
}

void net80211_data_ptr_init(void)
{
    if (s_net80211_data_init)
        return;

    g_wifi_nvs = &s_wifi_nvs;
    g_scan = gScanStruct;
    g_chm = &gChmCxt;
    g_ic_ptr = &g_ic;
    g_hmac_cnt_ptr = &g_hmac_cnt;
    g_tx_cacheq_ptr = s_tx_cacheq;
    g_mac_sleep_en_ptr = &g_mac_sleep_en;
    g_esp_mesh_quick_funcs_ptr = &esp_mesh_quick_funcs;
    g_mesh_init_ps_type_ptr = &g_mesh_init_ps_type;
    g_mesh_is_started_ptr = &g_mesh_is_started;
    g_mesh_is_root_ptr = &g_mesh_is_root;
    g_mesh_topology_ptr = &g_mesh_topology;
    s_net80211_data_init = true;
}

__attribute__((weak)) void net80211_softap_funcs_init(void)
{
    ieee80211_register_hostap_timer();

    net80211_funcs->_hostap_input = hostap_input;
    net80211_funcs->_wifi_create_softap = wifi_create_softap;
    net80211_funcs->_wifi_destroy_softap = wifi_destroy_softap;
    net80211_funcs->_wifi_softap_start = wifi_softap_start;
    net80211_funcs->_wifi_softap_stop = wifi_softap_stop;
    net80211_funcs->_wifi_softap_set_config = wifi_softap_set_config;
    net80211_funcs->_wifi_softap_get_config = wifi_softap_get_config;
    net80211_funcs->_wifi_softap_cur_max_ap_bss_num = wifi_softap_cur_max_ap_bss_num;
}

int net80211_funcs_init(void)
{
    printf("net80211 rom version: %s\n", esp_net80211_rom_version_get());
    net80211_data_ptr_init();

    net80211_funcs = g_osi_funcs_p->_calloc_internal(1, sizeof(*net80211_funcs));
    if (!net80211_funcs) {
        WIFI_LOGE(3, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(0), "alloc net80211 funcs fail\n");
        return ESP_ERR_NO_MEM;
    }

    net80211_funcs->_cnx_node_is_existing = cnx_node_is_existing;
    net80211_funcs->_cnx_node_search = cnx_node_search;
    net80211_funcs->_chm_is_at_home_channel = chm_is_at_home_channel;
    net80211_funcs->_ieee80211_copy_eb_header = ieee80211_copy_eb_header;
    net80211_funcs->_ieee80211_output_process = ieee80211_output_process;
    net80211_funcs->_ieee80211_output_pending_eb = ieee80211_output_pending_eb;
    net80211_funcs->_ieee80211_recycle_cache_eb = ieee80211_recycle_cache_eb;
    net80211_funcs->_wifi_is_started = wifi_is_started;
    net80211_funcs->_ieee80211_search_node = ieee80211_search_node;
    net80211_funcs->_ieee80211_classify = ieee80211_classify;
    net80211_funcs->_ieee80211_output_raw_process = ieee80211_output_raw_process;
    net80211_funcs->_ic_ebuf_alloc = ic_ebuf_alloc;
    net80211_funcs->_ic_ebuf_recycle_tx = ic_ebuf_recycle_tx;
    net80211_funcs->_ieee80211_encap_esfbuf = ieee80211_encap_esfbuf;
    net80211_funcs->_ieee80211_pwrsave = ieee80211_pwrsave;
    net80211_funcs->_ieee80211_is_tx_allowed = ieee80211_is_tx_allowed;
    net80211_funcs->_wifi_get_macaddr = wifi_get_macaddr;
    net80211_funcs->_ieee80211_crypto_encap = ieee80211_crypto_encap;
    net80211_funcs->_ieee80211_align_eb = ieee80211_align_eb;
    net80211_funcs->_ieee80211_ampdu_request = ieee80211_ampdu_request;
    net80211_funcs->word80 = NULL;
    net80211_funcs->_ieee80211_set_tx_desc = ieee80211_set_tx_desc;
    net80211_funcs->_sta_input = sta_input;
    net80211_funcs->_ieee80211_ampdu_reorder = ieee80211_ampdu_reorder;
    net80211_funcs->_ieee80211_crypto_decap = ieee80211_crypto_decap;
    net80211_funcs->_ieee80211_decap = ieee80211_decap;
    net80211_funcs->_sta_rx_eapol = sta_rx_eapol;
    net80211_funcs->_ieee80211_decap_amsdu = ieee80211_decap_amsdu;
    net80211_funcs->_ic_ebuf_recycle_rx = ic_ebuf_recycle_rx;
    net80211_funcs->_sta_bip_check = sta_bip_check;
    net80211_funcs->_sta_recv_mgmt = sta_recv_mgmt;
    net80211_funcs->_sta_recv_ctl = sta_recv_ctl;
    net80211_funcs->_ampdu_dispatch = ampdu_dispatch;
    net80211_funcs->_ampdu_dispatch_as_many_as_possible = ampdu_dispatch_as_many_as_possible;
    net80211_funcs->_ampdu_dispatch_movement = ampdu_dispatch_movement;
    net80211_funcs->_ampdu_dispatch_all = ampdu_dispatch_all;
    net80211_funcs->_ampdu_dispatch_upto = ampdu_dispatch_upto;
    net80211_funcs->_ieee80211_ampdu_start_age_timer = ieee80211_ampdu_start_age_timer;
    net80211_funcs->_ic_reset_rx_ba = ic_reset_rx_ba;
    net80211_funcs->_ieee80211_set_tx_pti = ieee80211_set_tx_pti;
    net80211_funcs->_esp_wifi_get_mode = esp_wifi_get_mode;
    net80211_funcs->_wifi_rf_phy_enable = wifi_rf_phy_enable;
    net80211_funcs->_wifi_rf_phy_disable = wifi_rf_phy_disable;
    net80211_funcs->_wifi_log = wifi_log;
    net80211_funcs->_ieee80211_gettid = ieee80211_gettid;
    net80211_funcs->_esp_wifi_get_mac = esp_wifi_get_mac;
    net80211_funcs->_ieee80211_encap_esfbuf_htc = ieee80211_encap_esfbuf_htc;
    net80211_funcs->_hal_he_set_ersu = hal_he_set_ersu;
    net80211_funcs->_sta_reset_beacon_timeout = sta_reset_beacon_timeout;
    net80211_funcs->_wifi_process_bsscolor_collision = wifi_process_bsscolor_collision;
    net80211_softap_funcs_init();

    return ESP_OK;
}

int net80211_funcs_deinit(void)
{
    if (net80211_funcs) {
        g_osi_funcs_p->_free(net80211_funcs);
        net80211_funcs = NULL;
    }

    return ESP_OK;
}

esp_err_t esp_wifi_init_internal(const wifi_init_config_t *config)
{
    struct ieee80211_ioctl_req *req;
    esp_err_t ret;

    if (!config) {
        printf("config is NULL\n");
        return ESP_ERR_INVALID_ARG;
    }

    ret = wifi_osi_funcs_register(config->osi_funcs);
    if (ret)
        return ret;

    ret = wifi_api_lock();
    if (ret)
        return ret;

    if (s_wifi_init_state != WIFI_INIT_STATE_DEINIT) {
        if (s_wifi_init_state == WIFI_INIT_STATE_DONE) {
            wifi_api_unlock();
            return ret;
        }

        if (s_wifi_init_state == WIFI_INIT_STATE_INITIALIZING) {
            wifi_api_unlock();
            WIFI_LOGW(4, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1), "init: init is in progress");
            return ESP_ERR_WIFI_INIT_STATE;
        } else if (s_wifi_init_state == WIFI_INIT_STATE_DEINITIALIZING) {
            wifi_api_unlock();
            WIFI_LOGW(5, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1), "init: deinit is in progress");
            return ESP_ERR_WIFI_INIT_STATE;
        }

        wifi_api_unlock();
        return ret;
    }

    ret = pm_funcs_init();
    if (ret)
        goto fail;

    ret = wdev_funcs_init(config->feature_caps);
    if (ret)
        goto fail;

    ret = net80211_funcs_init();
    if (ret)
        goto fail;

    s_wifi_init_state = WIFI_INIT_STATE_INITIALIZING;
    wifi_api_unlock();

    ret = wifi_init_in_caller_task(config);
    if (ret)
        goto fail;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req) {
        ret = ESP_ERR_NO_MEM;
        goto fail;
    }

    req->cmd = WIFI_IOCTL_INIT;
    req->process = wifi_init_process;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.ptr = (void *)config;
    ret = ieee80211_ioctl(req);
    if (ret)
        goto fail;

    wifi_api_lock();
    s_wifi_init_state = WIFI_INIT_STATE_DONE;
    wifi_api_unlock();

    return ret;

fail:
    wifi_deinit_in_caller_task();
    wifi_api_lock();
    wdev_funcs_deinit();
    pm_funcs_deinit();
    net80211_funcs_deinit();
    s_wifi_init_state = WIFI_INIT_STATE_DEINIT;
    wifi_api_unlock();

    return ret;
}

esp_err_t esp_wifi_deinit_internal(void)
{
    struct ieee80211_ioctl_req *req;
    esp_err_t ret;

    ret = wifi_api_lock();
    if (ret)
        return ret;

    if (g_ic.ic_wifi_state > WIFI_STATE_INIT) {
        wifi_api_unlock();
        WIFI_LOGE(6, WIFI_LOG_MODULE_WIFI, 3, "wifi deinit internal: wifi not stop");
        return ESP_ERR_WIFI_NOT_STOPPED;
    }

    if (s_wifi_init_state != WIFI_INIT_STATE_DONE) {
        if (s_wifi_init_state == WIFI_INIT_STATE_DEINIT) {
            wifi_api_unlock();
            return ESP_ERR_WIFI_NOT_INIT;
        }

        if (s_wifi_init_state == WIFI_INIT_STATE_INITIALIZING) {
            wifi_api_unlock();
            WIFI_LOGW(7, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1), "deinit: init is in progress");
            return ESP_ERR_WIFI_INIT_STATE;
        }

        if (s_wifi_init_state == WIFI_INIT_STATE_DEINITIALIZING) {
            wifi_api_unlock();
            WIFI_LOGW(8, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1), "deinit: deinit is in progress");
            return ESP_ERR_WIFI_INIT_STATE;
        }

        wifi_api_unlock();
        return ret;
    }

    s_wifi_init_state = WIFI_INIT_STATE_DEINITIALIZING;
    wifi_api_unlock();

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req) {
        ret = ESP_ERR_NO_MEM;
        goto fail;
    }

    req->process = wifi_deinit_process;
    req->cmd = WIFI_IOCTL_DEINIT;
    ret = ieee80211_ioctl(req);
    if (ret)
        goto fail;

    wifi_deinit_in_caller_task();
    wifi_api_lock();
    wdev_funcs_deinit();
    pm_funcs_deinit();
    net80211_funcs_deinit();
    s_wifi_init_state = WIFI_INIT_STATE_DEINIT;
    wifi_api_unlock();

    return ret;

fail:
    wifi_api_lock();
    s_wifi_init_state = WIFI_INIT_STATE_DONE;
    wifi_api_unlock();

    return ret;
}

esp_err_t esp_wifi_set_mode(wifi_mode_t mode)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_set_mode_process;
    req->cmd = WIFI_IOCTL_SET_MODE;
    req->byte8 = mode;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_ftm_initiate_session(wifi_ftm_initiator_cfg_t *cfg)
{
    struct ieee80211_ioctl_req *req;
    esp_err_t ret;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    if (!cfg)
        return ESP_ERR_INVALID_ARG;

    if (g_wifi_nvs->mode == WIFI_MODE_AP) {
        WIFI_LOGE(9, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(1), "FTM initiator needs Station mode!");
        return ESP_ERR_NOT_SUPPORTED;
    }

    if (!ftm_is_initiator_supported()) {
        WIFI_LOGE(10, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(1), "FTM Initiator mode not supported!");
        return ESP_ERR_NOT_SUPPORTED;
    }

    ret = ftm_validate_initiator_config(cfg);
    if (ret)
        return ret;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_FTM_START_INITIATOR;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.ptr = cfg;
    req->process = wifi_ftm_start_initiator_process;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_restart(void)
{
    struct ieee80211_ioctl_req *req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));

    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_restart_process;
    req->cmd = WIFI_IOCTL_RESTART;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_start(void)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_start_process;
    req->cmd = WIFI_IOCTL_START;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_stop(void)
{
    struct ieee80211_ioctl_req *req;
    uint32_t tries;
    int ret = wifi_api_lock();

    if (ret)
        return ret;

    req = g_osi_funcs_p->_wifi_malloc(sizeof(*req));
    if (!req) {
        wifi_api_unlock();
        WIFI_LOGE(11, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(1), "wifi stop: out of memory!");
        return ESP_ERR_NO_MEM;
    }

    if (s_wifi_stop_in_progress) {
        g_osi_funcs_p->_free(req);
        wifi_api_unlock();
        return ESP_ERR_WIFI_STOP_STATE;
    }

    s_wifi_stop_in_progress = true;
    wifi_api_unlock();
    reset_cs_thres();
    req->cmd = WIFI_IOCTL_STOP;
    req->process = wifi_stop_process;
    req->byte8 = 0;
    ret = ieee80211_ioctl(req);
    if (ret != ESP_ERR_WIFI_NOT_INIT) {
        if (ret == ESP_ERR_WIFI_NOT_STARTED) {
            ret = ESP_OK;
        } else {
            tries = 0;
            while (1) {
                req = g_osi_funcs_p->_wifi_malloc(sizeof(*req));
                if (!req) {
                    WIFI_LOGE(13, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "wifi stop stage2: out of memory!");
                    ret = ESP_ERR_NO_MEM;
                    goto done;
                }
                req->cmd = WIFI_IOCTL_STOP;
                req->byte8 = 1;
                req->process = wifi_stop_process;
                ret = ieee80211_ioctl(req);
                if (!ret)
                    break;
                tries++;
                g_osi_funcs_p->_task_delay(g_osi_funcs_p->_task_ms_to_tick(10));
                if (tries % 500 == 0)
                    WIFI_LOGW(14, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
                              "TX Q not empty: %d, TXQ_BLOCK=%x", tries, WIFI_MAC_TX_BLOCKS_REG);
                if (tries == 500) {
                    WIFI_LOGW(15, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "force witi stop");
                    break;
                }
            }

            req = g_osi_funcs_p->_wifi_malloc(sizeof(*req));
            if (req) {
                req->cmd = WIFI_IOCTL_STOP;
                req->byte8 = 2;
                req->process = wifi_stop_process;
                ret = ieee80211_ioctl(req);
            } else {
                WIFI_LOGE(16, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1), "wifi stop stage3: out of memory!");
                ret = ESP_ERR_NO_MEM;
            }
        }
    }

done:
    wifi_api_lock();
    s_wifi_stop_in_progress = false;
    wifi_api_unlock();

    return ret;
}

esp_err_t esp_wifi_connect_internal(void)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_connect_process;
    req->cmd = WIFI_IOCTL_CONNECT;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_disconnect_internal(void)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_disconnect_process;
    req->cmd = WIFI_IOCTL_DISCONNECT;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_clear_fast_connect(void)
{
    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    return ESP_OK;
}

esp_err_t esp_wifi_deauth_sta(uint16_t aid)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_DEAUTH_STA;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.value = aid;
    req->process = wifi_deauth_sta_process;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_promiscuous_scan_start(const wifi_scan_config_t *config, bool block)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (config) {
        req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req) + sizeof(*config));
        if (!req)
            return ESP_ERR_NO_MEM;

        req->cmd = WIFI_IOCTL_SCAN_START;
        req->process = wifi_scan_start_process;
        req->byte8 = 0;
        req->byte9 = 0;
        req->byte10 = 0;
        req->arg.value = block;
        memcpy(&req->extra, config, sizeof(*config));

        return ieee80211_ioctl(req);
    } else {
        req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
        if (!req)
            return ESP_ERR_NO_MEM;

        req->cmd = WIFI_IOCTL_SCAN_START;
        req->process = wifi_scan_start_process;
        req->byte8 = 1;
        req->byte9 = 0;
        req->byte10 = 0;
        req->arg.value = block;
        req->extra.ptr = NULL;

        return ieee80211_ioctl(req);
    }
}

int get_total_scan_time(const wifi_scan_config_t *config)
{
    wifi_country_policy_t policy = ieee80211_regdomain_policy();
    uint8_t band = g_ic.ic_band_mode;
    int channels = ieee80211_regdomain_chan_num(band);
    int passive_channels;
    int active_channels;
    int active = 120;
    int passive = 360;
    int total;
    bool passive_scan = false;

    if (band == WIFI_BAND_MODE_2G_ONLY) {
        active_channels = 11;
        passive_channels = 3;
    } else if (band == WIFI_BAND_MODE_5G_ONLY) {
        active_channels = 12;
        passive_channels = 16;
    } else {
        active_channels = 23;
        passive_channels = 19;
    }

    if (config) {
        if (config->scan_time.active.max)
            active = config->scan_time.active.max > 1500 ? 1500 : config->scan_time.active.max;
        if (config->scan_time.passive)
            passive = config->scan_time.passive > 1500 ? 1500 : config->scan_time.passive;
        if (config->scan_type == WIFI_SCAN_TYPE_PASSIVE)
            passive_scan = true;
    }

    if (passive_scan)
        total = passive * channels;
    else if (policy == WIFI_COUNTRY_POLICY_AUTO)
        total = active_channels * active + passive_channels * passive;
    else
        total = channels * active;

    if (g_ic.ic_vap[WIFI_IF_AP] || (g_ic.ic_vap[WIFI_IF_STA] && g_ic.ic_vap[WIFI_IF_STA]->iv_bss)) {
        if (!config) {
            total += g_ic.ic_scan->home_chan_dwell_time * channels;
        } else if ((config->scan_type == WIFI_SCAN_TYPE_ACTIVE && g_ic.ic_scan->home_chan_dwell_time < active) ||
                   (config->scan_type == WIFI_SCAN_TYPE_PASSIVE && g_ic.ic_scan->home_chan_dwell_time < passive)) {
            total += g_ic.ic_scan->home_chan_dwell_time * channels;
        }
    }

    return (total + 200 + channels * 500) / 100;
}

esp_err_t esp_wifi_scan_start(const wifi_scan_config_t *config, bool block)
{
    static uint8_t old_scan_id;
    struct ieee80211_ioctl_req *req;
    uint8_t id;
    uint8_t waits;
    uint8_t current_id;
    int timeout;
    int ret;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    id = old_scan_id++;
    if (old_scan_id == 0x80)
        old_scan_id = 0;
    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
    scan_set_scan_id(id);

    if (config) {
        if (config->channel && !ieee80211_regdomain_check_channel(config->channel)) {
            WIFI_LOGE(20, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                      "unsupported channel, ch_num:%d, band mode:%d", config->channel, g_wifi_nvs->band_mode);
            return ESP_ERR_INVALID_ARG;
        }

        req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req) + sizeof(*config));
        if (!req)
            return ESP_ERR_NO_MEM;

        req->cmd = WIFI_IOCTL_SCAN_START;
        req->process = wifi_scan_start_process;
        req->byte8 = 0;
        req->byte9 = 0;
        req->byte10 = 0;
        req->arg.value = 0;
        memcpy(&req->extra, config, sizeof(*config));
        ret = ieee80211_ioctl(req);
    } else {
        req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
        if (!req)
            return ESP_ERR_NO_MEM;

        req->cmd = WIFI_IOCTL_SCAN_START;
        req->process = wifi_scan_start_process;
        req->byte8 = 1;
        req->byte9 = 0;
        req->byte10 = 0;
        req->arg.value = 0;
        req->extra.ptr = NULL;
        ret = ieee80211_ioctl(req);
    }

    if (ret)
        return ret;
    if (!block)
        return ESP_OK;

    timeout = get_total_scan_time(config);
    waits = 0;
    while ((current_id = scan_get_scan_id()) < 0x80) {
        if (id != current_id) {
            WIFI_LOGW(21, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1) | WIFI_LOG_SUBMODULE(3), "scan is cancle");
            return ESP_FAIL;
        }
        g_osi_funcs_p->_task_delay(g_osi_funcs_p->_task_ms_to_tick(100));
        if (++waits == timeout) {
            WIFI_LOGV(22, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1) | WIFI_LOG_SUBMODULE(3), "blocking scan timeout");
            return ESP_ERR_WIFI_TIMEOUT;
        }
    }

    return ESP_OK;
}

esp_err_t esp_wifi_scan_stop(void)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_scan_stop_process;
    req->cmd = WIFI_IOCTL_SCAN_STOP;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_set_scan_parameters(const wifi_scan_default_params_t *config)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    if (config) {
        /* The copy is as long as a wifi_scan_config_t, longer than *config. */
        req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req) + sizeof(wifi_scan_config_t));
        if (!req)
            return ESP_ERR_NO_MEM;

        req->cmd = WIFI_IOCTL_SET_SCAN_PARAMS;
        req->process = wifi_set_scan_params_process;
        req->byte8 = 0;
        req->byte9 = 0;
        req->byte10 = 0;
        req->arg.value = 0;
        memcpy(&req->extra, config, sizeof(wifi_scan_config_t));

        return ieee80211_ioctl(req);
    } else {
        req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
        if (!req)
            return ESP_ERR_NO_MEM;

        req->cmd = WIFI_IOCTL_SET_SCAN_PARAMS;
        req->process = wifi_set_scan_params_process;
        req->byte8 = 1;
        req->byte9 = 0;
        req->byte10 = 0;
        req->arg.value = 0;
        req->extra.ptr = NULL;

        return ieee80211_ioctl(req);
    }
}

esp_err_t esp_wifi_get_scan_parameters(wifi_scan_default_params_t *config)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (!config)
        return ESP_ERR_INVALID_ARG;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_GET_SCAN_PARAMS;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->extra.ptr = config;
    req->process = wifi_get_scan_params_process;
    req->arg.value = 0;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_scan_get_ap_num(uint16_t *number)
{
    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    if (!number)
        return ESP_ERR_INVALID_ARG;

    wifi_api_lock();
    *number = scan_get_apnum();
    wifi_api_unlock();
    WIFI_LOGV(23, WIFI_LOG_MODULE_WIFI, 11, "get ap num=%d", *number);

    return ESP_OK;
}

esp_err_t esp_wifi_scan_get_ap_records(uint16_t *number, wifi_ap_record_t *ap_records)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    if (!number || (*number && !ap_records))
        return ESP_ERR_INVALID_ARG;

    if (g_ic.ic_mesh && !esp_mesh_quick_funcs.fn112())
        return ESP_ERR_WIFI_BASE + 16;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (req) {
        req->cmd = WIFI_IOCTL_GET_AP_LIST;
        req->byte8 = 0;
        req->byte9 = 0;
        req->byte10 = 0;
        req->arg.ptr = number;
        req->extra.ptr = ap_records;
        req->process = wifi_get_ap_list_process;

        return ieee80211_ioctl(req);
    }

    return ESP_ERR_NO_MEM;
}

esp_err_t esp_wifi_scan_get_ap_record(wifi_ap_record_t *ap_record)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    if (!ap_record)
        return ESP_ERR_INVALID_ARG;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_GET_AP_RECORD;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->extra.ptr = ap_record;
    req->process = wifi_get_ap_record_process;
    req->arg.value = 0;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_clear_ap_list(void)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_clear_ap_list_process;
    req->cmd = WIFI_IOCTL_CLEAR_AP_LIST;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_set_config(wifi_interface_t interface, wifi_config_t *conf)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (interface >= WIFI_IF_MAX)
        return ESP_ERR_WIFI_IF;

    if (!conf)
        return ESP_ERR_INVALID_ARG;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req) + sizeof(*conf));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_SET_CONFIG;
    req->process = wifi_set_config_process;
    req->byte8 = interface;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.value = 0;
    memcpy(&req->extra, conf, sizeof(*conf));

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_get_config(wifi_interface_t interface, wifi_config_t *conf)
{
    esp_err_t (*softap_get_config)(wifi_config_t *conf);

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (interface >= WIFI_IF_MAX)
        return ESP_ERR_WIFI_IF;

    if (!conf)
        return ESP_ERR_INVALID_ARG;

    if (interface == WIFI_IF_STA)
        return wifi_station_get_config_local(&conf->sta);

    softap_get_config = net80211_funcs->_wifi_softap_get_config;
    if (!softap_get_config)
        return ESP_ERR_INVALID_ARG;

    return softap_get_config(conf);
}

esp_err_t esp_wifi_ap_get_sta_list(wifi_sta_list_t *sta)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (!sta)
        return ESP_ERR_INVALID_ARG;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_GET_STA_LIST;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->extra.ptr = sta;
    req->process = wifi_get_sta_list_process;
    req->arg.value = 0;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_connectionless_module_set_wake_interval(uint16_t wake_interval)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_CONFIGURE_WAKE_INTERVAL;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.value = wake_interval;
    req->process = wifi_configure_wake_interval_process;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_set_ps(wifi_ps_type_t type)
{
    struct ieee80211_ioctl_req *req;
    esp_err_t ret;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    ret = ESP_ERR_INVALID_ARG;
    if (type <= WIFI_PS_MAX_MODEM) {
        ret = ESP_OK;
        req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
        if (req) {
            req->process = wifi_set_ps_process;
            req->cmd = WIFI_IOCTL_SET_PS;
            req->byte8 = type;
            ieee80211_ioctl(req);
        }
    }

    return ret;
}

esp_err_t esp_wifi_get_ps(wifi_ps_type_t *type)
{
    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (!type)
        return ESP_ERR_INVALID_ARG;

    *type = pm_get_sleep_type();

    return ESP_OK;
}

esp_err_t esp_wifi_config_11b_rate(wifi_interface_t ifx, bool disable)
{
    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state > WIFI_STATE_INIT) {
        WIFI_LOGW(33, WIFI_LOG_MODULE_WIFI, 3, "should be called before wifi start");
        return ESP_FAIL;
    }

    if (ifx > WIFI_IF_AP) {
        WIFI_LOGW(34, WIFI_LOG_MODULE_WIFI, 3, "invalid interface");
        return ESP_FAIL;
    }

    if (disable) {
        if (ifx == WIFI_IF_STA) {
            WIFI_LOGI(35, WIFI_LOG_MODULE_WIFI, 3, "disable sta 11b rate");
            g_ic.byte476 |= IC_STA_11B_RATE_DISABLED;
        } else {
            WIFI_LOGI(36, WIFI_LOG_MODULE_WIFI, 3, "disable ap 11b rate");
            g_ic.byte476 |= IC_AP_11B_RATE_DISABLED;
        }
    } else {
        if (ifx == WIFI_IF_STA) {
            WIFI_LOGI(37, WIFI_LOG_MODULE_WIFI, 3, "enable sta 11b rate");
            g_ic.byte476 &= ~IC_STA_11B_RATE_DISABLED;
        } else {
            WIFI_LOGI(38, WIFI_LOG_MODULE_WIFI, 3, "enable ap 11b rate");
            g_ic.byte476 &= ~IC_AP_11B_RATE_DISABLED;
        }
    }

    ic_set_bar_rate(disable);
    ic_trc_update_def_rate(1, ifx, disable);

    return ESP_OK;
}

esp_err_t esp_wifi_config_80211_tx_rate(wifi_interface_t ifx, wifi_phy_rate_t rate)
{
    struct ieee80211vap *vap;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (ifx > WIFI_IF_AP) {
        WIFI_LOGW(39, WIFI_LOG_MODULE_WIFI, 3, "invalid interface");
        return ESP_FAIL;
    }

    if (rate >= WIFI_PHY_RATE_MAX) {
        WIFI_LOGW(40, WIFI_LOG_MODULE_WIFI, 3, "invalid rate");
        return ESP_FAIL;
    }

    if (rate == WIFI_PHY_RATE_LORA_250K || rate == WIFI_PHY_RATE_LORA_500K) {
        if (ifx == WIFI_IF_STA ? !g_wifi_nvs->sta_lowrate : !g_wifi_nvs->ap_lowrate) {
            WIFI_LOGW(41, WIFI_LOG_MODULE_WIFI, 3, "invalid rate, need change phy mode to LR");
            return ESP_FAIL;
        }
    }

    if (ifx == WIFI_IF_AP)
        vap = g_ic.ic_vap[WIFI_IF_AP];
    else
        vap = g_ic.ic_vap[WIFI_IF_STA];
    if (!vap)
        return ESP_FAIL;

    if (vap->iv_phymode > IEEE80211_PHYMODE_MAX_LEGACY_HT) {
        WIFI_LOGW(42, WIFI_LOG_MODULE_WIFI, 3,
                  "This API is not supported in 11a/11ac/11ax mode, please use esp_wifi_config_80211_tx() instead");
        return ESP_FAIL;
    }

    ic_set_80211_tx_rate(ifx, rate);

    return ESP_OK;
}

esp_err_t esp_wifi_config_80211_tx(wifi_interface_t ifx, wifi_tx_rate_config_t *config)
{
    struct ieee80211vap *vap;
    uint8_t band;
    bool ht40;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (!config)
        return ESP_FAIL;

    if (ifx > WIFI_IF_AP) {
        WIFI_LOGW(43, WIFI_LOG_MODULE_WIFI, 3, "invalid interface");
        return ESP_FAIL;
    }

    if (config->rate >= WIFI_PHY_RATE_MAX) {
        WIFI_LOGW(44, WIFI_LOG_MODULE_WIFI, 3, "invalid rate");
        return ESP_FAIL;
    }

    if (config->phymode > WIFI_PHY_MODE_VHT20) {
        WIFI_LOGW(45, WIFI_LOG_MODULE_WIFI, 3, "invalid phymode");
        return ESP_FAIL;
    }

    if (ifx == WIFI_IF_AP)
        vap = g_ic.ic_vap[WIFI_IF_AP];
    else
        vap = g_ic.ic_vap[WIFI_IF_STA];
    if (!vap)
        return ESP_FAIL;

    band = chm_get_current_band();
    if (band == WIFI_BAND_2G) {
        if (vap->iv_phymode == IEEE80211_PHYMODE_LR && config->phymode != WIFI_PHY_MODE_LR) {
            WIFI_LOGW(46, WIFI_LOG_MODULE_WIFI, 3, "invalid phymode, need to change phy mode");
            return ESP_FAIL;
        }

        if ((vap->iv_phymode == IEEE80211_PHYMODE_LR || config->phymode == WIFI_PHY_MODE_LR) &&
            (config->rate == WIFI_PHY_RATE_LORA_250K || config->rate == WIFI_PHY_RATE_LORA_500K) &&
            !g_wifi_nvs->lorate) {
            WIFI_LOGW(47, WIFI_LOG_MODULE_WIFI, 3, "invalid rate, need change phy mode to LR");
            return ESP_FAIL;
        }

        if ((vap->iv_phymode <= IEEE80211_PHYMODE_11BG && config->phymode > WIFI_PHY_MODE_11G) ||
            (vap->iv_phymode > IEEE80211_PHYMODE_11BG &&
             (config->phymode == WIFI_PHY_MODE_11A || config->phymode == WIFI_PHY_MODE_VHT20))) {
            WIFI_LOGW(48, WIFI_LOG_MODULE_WIFI, 3, "invalid phymode, need to change phy mode");
            return ESP_FAIL;
        }

        if ((config->phymode <= WIFI_PHY_MODE_11G && config->rate > WIFI_PHY_RATE_9M) ||
            (config->phymode > WIFI_PHY_MODE_11G && config->rate <= WIFI_PHY_RATE_9M)) {
            WIFI_LOGW(49, WIFI_LOG_MODULE_WIFI, 3, "invalid rate, need change phy mode or rate");
            return ESP_FAIL;
        }
    } else if (band == WIFI_BAND_5G) {
        if (vap->iv_phymode > IEEE80211_PHYMODE_LR && config->phymode <= WIFI_PHY_MODE_11G) {
            WIFI_LOGW(50, WIFI_LOG_MODULE_WIFI, 3, "invalid phymode, need to change phy mode");
            return ESP_FAIL;
        }

        if ((config->phymode == WIFI_PHY_MODE_11A &&
             (config->rate < WIFI_PHY_RATE_48M || config->rate > WIFI_PHY_RATE_9M)) ||
            (config->phymode > WIFI_PHY_MODE_11A && config->rate <= WIFI_PHY_RATE_9M)) {
            WIFI_LOGW(51, WIFI_LOG_MODULE_WIFI, 3, "invalid rate, need change phy mode or rate");
            return ESP_FAIL;
        }
    }

    if (vap->iv_phymode == IEEE80211_PHYMODE_11BGN && config->phymode > WIFI_PHY_MODE_HT40) {
        WIFI_LOGW(52, WIFI_LOG_MODULE_WIFI, 3, "invalid phymode, need to change phy mode");
        return ESP_FAIL;
    }

    if (config->phymode == WIFI_PHY_MODE_HT40) {
        if (band == WIFI_BAND_2G) {
            ht40 = (ifx == WIFI_IF_AP ? g_wifi_nvs->ap_bandwidth : g_wifi_nvs->sta_bandwidth) == WIFI_BW40;
        } else {
            int bw20;

            if (ifx == WIFI_IF_AP)
                bw20 = g_wifi_nvs->ap_bandwidth_5g != WIFI_BW40;
            else
                bw20 = g_wifi_nvs->sta_bandwidth_5g != WIFI_BW40;
            ht40 = !bw20;
        }
        if (!ht40) {
            WIFI_LOGW(53, WIFI_LOG_MODULE_WIFI, 3, "invalid phymode, need change bandwidth to 40");
            return ESP_FAIL;
        }

        if (!g_chm->home.second) {
            WIFI_LOGW(54, WIFI_LOG_MODULE_WIFI, 3, "invalid chanel info, need change second channel");
            return ESP_FAIL;
        }
    } else if (config->phymode == WIFI_PHY_MODE_HE20) {
        if (config->ersu && ((config->rate >= WIFI_PHY_RATE_MCS3_LGI && config->rate <= WIFI_PHY_RATE_MCS9_LGI) ||
                             config->rate > WIFI_PHY_RATE_MCS2_SGI)) {
            WIFI_LOGW(55, WIFI_LOG_MODULE_WIFI, 3, "invalid rate, ersu only support mcs 0~2");
            return ESP_FAIL;
        }

        if (config->dcm &&
            (config->rate < WIFI_PHY_RATE_MCS0_LGI || config->rate == WIFI_PHY_RATE_MCS2_LGI ||
             (config->rate > WIFI_PHY_RATE_MCS4_LGI && config->rate < WIFI_PHY_RATE_MCS0_SGI) ||
             config->rate == WIFI_PHY_RATE_MCS2_SGI || config->rate > WIFI_PHY_RATE_MCS4_SGI)) {
            WIFI_LOGW(56, WIFI_LOG_MODULE_WIFI, 3, "invalid rate, dcm only support mcs 0 1 3 4");
            return ESP_ERR_ESPNOW_ARG;
        }
    }

    ic_set_80211_tx_rate_config(ifx, config);

    return ESP_OK;
}

esp_err_t esp_wifi_set_bandwidth(wifi_interface_t ifx, wifi_bandwidth_t bw)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (ifx >= WIFI_IF_MAX)
        return ESP_ERR_WIFI_IF;

    if (g_wifi_nvs->band_mode == WIFI_BAND_MODE_AUTO) {
        WIFI_LOGE(57, WIFI_LOG_MODULE_WIFI, 3, "can not set wifi Bandwidth under WiFi band mode WIFI_BAND_MODE_AUTO, "
                  "please use esp_wifi_set_bandwidths instead");
        return ESP_ERR_NOT_SUPPORTED;
    }

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_SET_BW;
    req->process = wifi_set_bw_process;
    req->byte8 = ifx;
    req->byte9 = g_wifi_nvs->band_mode == WIFI_BAND_MODE_2G_ONLY ? bw : 0;
    req->byte10 = g_wifi_nvs->band_mode == WIFI_BAND_MODE_5G_ONLY ? bw : 0;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_set_bandwidths(wifi_interface_t ifx, wifi_bandwidths_t *bw)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (ifx >= WIFI_IF_MAX)
        return ESP_ERR_WIFI_IF;

    if (!bw)
        return ESP_ERR_INVALID_ARG;

    if (bw->ghz_5g) {
        WIFI_LOGE(59, WIFI_LOG_MODULE_WIFI, 3, "5G is not supported, can not set wifi bandwidth of 5G band");
        return ESP_ERR_NOT_SUPPORTED;
    }

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_SET_BW;
    req->process = wifi_set_bw_process;
    req->byte8 = ifx;
    req->byte9 = g_wifi_nvs->band_mode & WIFI_BAND_MODE_2G_ONLY ? bw->ghz_2g : 0;
    req->byte10 = g_wifi_nvs->band_mode & WIFI_BAND_MODE_5G_ONLY ? bw->ghz_5g : 0;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_set_channel(uint8_t primary, wifi_second_chan_t second)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT && !g_ic.ic_promis)
        return ESP_ERR_WIFI_NOT_STARTED;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_set_channel_process;
    req->cmd = WIFI_IOCTL_SET_CHANNEL;
    req->byte8 = primary;
    req->byte9 = second;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_set_home_channel(uint8_t primary, wifi_second_chan_t second)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT && !g_ic.ic_promis)
        return ESP_ERR_WIFI_NOT_STARTED;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_set_home_channel_process;
    req->cmd = WIFI_IOCTL_SET_HOME_CHANNEL;
    req->byte8 = primary;
    req->byte9 = second;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_get_channel(uint8_t *primary, wifi_second_chan_t *second)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (!primary || !second)
        return ESP_ERR_INVALID_ARG;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_GET_CHANNEL;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.ptr = primary;
    req->extra.ptr = second;
    req->process = wifi_get_channel_process;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_get_home_channel(uint8_t *primary, wifi_second_chan_t *second)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    if (!primary || !second)
        return ESP_ERR_INVALID_ARG;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_GET_HOME_CHANNEL;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.ptr = primary;
    req->extra.ptr = second;
    req->process = wifi_get_home_channel_process;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_set_country(const wifi_country_t *country)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_SET_COUNTRY;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.ptr = (void *)country;
    req->process = wifi_set_country;
    req->extra.ptr = NULL;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_set_country_code(const char *country, bool ieee80211d_enabled)
{
    struct ieee80211_ioctl_req *req;
    wifi_country_t cfg = {0};
    uint8_t max_chan;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (ieee80211_regdomain_get_country_info(country, &cfg, &max_chan) < 0)
        return ESP_ERR_INVALID_ARG;

    memcpy(cfg.cc, country, sizeof(cfg.cc));
    cfg.nchan = max_chan + 1 - cfg.schan;
    cfg.policy = ieee80211d_enabled ? WIFI_COUNTRY_POLICY_AUTO : WIFI_COUNTRY_POLICY_MANUAL;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_SET_COUNTRY;
    req->process = wifi_set_country;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.ptr = &cfg;
    req->extra.ptr = NULL;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_get_country(wifi_country_t *country)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (!country)
        return ESP_ERR_INVALID_ARG;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_GET_COUNTRY;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.ptr = country;
    req->process = wifi_get_country;
    req->extra.ptr = NULL;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_get_country_code(char *country)
{
    struct ieee80211_ioctl_req *req;
    wifi_country_t cfg;
    esp_err_t ret;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (!country)
        return ESP_ERR_INVALID_ARG;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (req) {
        req->cmd = WIFI_IOCTL_GET_COUNTRY;
        req->arg.ptr = &cfg;
        req->process = wifi_get_country;
        req->byte8 = 0;
        req->byte9 = 0;
        req->byte10 = 0;
        req->extra.ptr = NULL;
        ret = ieee80211_ioctl(req);
    } else {
        ret = ESP_ERR_NO_MEM;
    }

    memcpy(country, cfg.cc, sizeof(cfg.cc));

    return ret;
}

esp_err_t esp_wifi_set_mac(wifi_interface_t ifx, const uint8_t mac[6])
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (ifx >= WIFI_IF_MAX)
        return ESP_ERR_WIFI_IF;

    if (!mac)
        return ESP_ERR_INVALID_ARG;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req) + 6);
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_SET_MAC;
    req->process = wifi_set_mac_process;
    req->byte8 = ifx;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.value = 0;
    memcpy(&req->extra, mac, 6);

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_softap_set_obss_overlap(bool overlap)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_softap_set_obss_overlap_process;
    req->cmd = WIFI_IOCTL_SOFTAP_SET_OBSS_OVERLAP;
    req->byte8 = overlap;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_sta_get_ap_info(wifi_ap_record_t *ap_info)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (!ap_info)
        return ESP_ERR_INVALID_ARG;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_GET_AP_INFO;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->extra.ptr = ap_info;
    req->process = wifi_get_ap_info_process;
    req->arg.value = 0;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_set_promiscuous_filter(const wifi_promiscuous_filter_t *filter)
{
    struct ieee80211_ioctl_req *req;
    esp_err_t ret;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    ret = ESP_ERR_INVALID_ARG;
    if (filter) {
        ret = ESP_OK;
        req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
        if (req) {
            req->cmd = WIFI_IOCTL_SET_PROMIS_FILTER;
            req->process = wifi_set_promis_filter_process;
            req->byte8 = 0;
            req->byte9 = 0;
            req->byte10 = 0;
            req->arg.ptr = (void *)filter;
            ieee80211_ioctl(req);
        }
    }

    return ret;
}

esp_err_t esp_wifi_get_promiscuous_filter(wifi_promiscuous_filter_t *filter)
{
    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (!filter)
        return ESP_ERR_INVALID_ARG;

    ic_get_promis_filter(filter);

    return ESP_OK;
}

esp_err_t esp_wifi_set_promiscuous_ctrl_filter(const wifi_promiscuous_filter_t *filter)
{
    struct ieee80211_ioctl_req *req;
    esp_err_t ret;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    ret = ESP_ERR_INVALID_ARG;
    if (filter) {
        ret = ESP_OK;
        req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
        if (req) {
            req->cmd = WIFI_IOCTL_SET_PROMIS_CTRL_FILTER;
            req->process = wifi_set_promis_ctrl_filter_process;
            req->byte8 = 0;
            req->byte9 = 0;
            req->byte10 = 0;
            req->arg.ptr = (void *)filter;
            ieee80211_ioctl(req);
        }
    }

    return ret;
}

esp_err_t esp_wifi_get_promiscuous_ctrl_filter(wifi_promiscuous_filter_t *filter)
{
    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (!filter)
        return ESP_ERR_INVALID_ARG;

    ic_get_promis_ctrl_filter(filter);

    return ESP_OK;
}

esp_err_t esp_wifi_set_promiscuous(bool en)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (en) {
        req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
        if (req) {
            req->process = wifi_set_promis_process;
            req->cmd = WIFI_IOCTL_SET_PROMIS;
            req->byte8 = true;
            ieee80211_ioctl(req);
        }
    } else {
        req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
        if (req) {
            req->process = wifi_set_promis_process;
            req->cmd = WIFI_IOCTL_SET_PROMIS;
            req->byte8 = false;
            ieee80211_ioctl(req);
        }
    }

    return ESP_OK;
}

esp_err_t esp_wifi_set_promiscuous_rx_cb(wifi_promiscuous_cb_t cb)
{
    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    ic_register_promis_rx_cb(cb);

    return ESP_OK;
}

esp_err_t esp_wifi_get_promiscuous(bool *en)
{
    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (!en)
        return ESP_ERR_INVALID_ARG;

    *en = g_ic.ic_promis == 1;

    return ESP_OK;
}

esp_err_t esp_wifi_set_storage(wifi_storage_t storage)
{
    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (storage > WIFI_STORAGE_RAM)
        return ESP_ERR_INVALID_ARG;

    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    g_ic.ic_storage = storage;
    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);

    return ESP_OK;
}

esp_err_t esp_wifi_internal_reg_rxcb(wifi_interface_t ifx, wifi_rxcb_t fn)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (ifx >= WIFI_IF_MAX)
        return ESP_ERR_WIFI_IF;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_SET_RXCB;
    req->byte8 = ifx;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.ptr = fn;
    req->process = wifi_set_rxcb_process;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_internal_set_sta_ip(void)
{
    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    g_ic.ic_sta_ip = true;

    return ESP_OK;
}

esp_err_t esp_wifi_set_auto_connect(bool en)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_set_auto_connect_process;
    req->cmd = WIFI_IOCTL_SET_AUTO_CONNECT;
    req->byte8 = en;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_get_auto_connect(bool *en)
{
    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (!en)
        return ESP_ERR_INVALID_ARG;

    *en = g_wifi_nvs->auto_connect != 0;

    return ESP_OK;
}

esp_err_t esp_wifi_restore(void)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    esp_wifi_stop();

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_restore_process;
    req->cmd = WIFI_IOCTL_RESTORE;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_set_vendor_ie(bool enable, wifi_vendor_ie_type_t type, wifi_vendor_ie_id_t idx, const void *vnd_ie)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_SET_VND_IE;
    req->byte8 = enable;
    req->byte9 = type;
    req->byte10 = idx;
    req->arg.ptr = (void *)vnd_ie;
    req->process = wifi_set_vnd_ie_process;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_set_vendor_ie_cb(esp_vendor_ie_cb_t cb, void *ctx)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_SET_VND_IE_CB;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.ptr = cb;
    req->extra.ptr = ctx;
    req->process = wifi_set_vnd_ie_cb_process;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_set_vendor_ie_with_ret_cb(esp_vendor_ie_cb_with_ret_t cb, void *ctx)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_SET_VND_IE_CB_WITH_RET;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.ptr = cb;
    req->extra.ptr = ctx;
    req->process = wifi_set_vnd_ie_cb_with_ret_process;

    return ieee80211_ioctl(req);
}

int wifi_event_post(int32_t event_id, void *event_data, size_t event_data_size)
{
    int ret = g_osi_funcs_p->_event_post(WIFI_EVENT, event_id, event_data, event_data_size,
                                         OSI_FUNCS_TIME_BLOCKING);

    if (ret)
        WIFI_LOGE(60, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(11), "failed to post WiFi event=%d ret=%d", event_id,
                  ret);

    return ret;
}

int wifi_mesh_event_post(int32_t event_id, void *event_data, size_t event_data_size)
{
    int ret = g_osi_funcs_p->_event_post(WIFI_MESH_EVENT, event_id, event_data, event_data_size,
                                         OSI_FUNCS_TIME_BLOCKING);

    if (ret)
        WIFI_LOGE(61, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(11), "failed to post event=%d ret=%d", event_id, ret);

    return ret;
}

esp_err_t esp_wifi_vnd_lora_enable(wifi_interface_t ifx)
{
    static const uint8_t lr_rates[] = { 0x20, 0x21 };
    struct wifi_appie *ie;
    uint8_t phymode;

    if (ifx == WIFI_IF_STA)
        phymode = g_wifi_nvs->sta_phymode;
    else
        phymode = g_wifi_nvs->ap_phymode;

    ie = g_ic.ic_lora_ie[WIFI_IF_STA];
    if (ie && ifx == WIFI_IF_STA) {
        ie->ie_data[7] = phymode == WIFI_NVS_PHYMODE_LR;
        return ESP_OK;
    }

    ie = g_ic.ic_lora_ie[WIFI_IF_AP];
    if (ie && ifx == WIFI_IF_AP) {
        ie->ie_data[7] = phymode == WIFI_NVS_PHYMODE_LR;
        return ESP_OK;
    }

    ie = g_osi_funcs_p->_wifi_malloc(sizeof(*ie) + 11);
    if (!ie)
        return ESP_ERR_NO_MEM;

    ieee80211_add_ie_vendor_esp_head(ie->ie_data, 7, 1, 9);
    ie->ie_data[8] = sizeof(lr_rates);
    memcpy(&ie->ie_data[9], lr_rates, sizeof(lr_rates));
    ie->ie_data[7] = phymode == WIFI_NVS_PHYMODE_LR;

    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    if (ifx == WIFI_IF_STA) {
        g_ic.ic_lora_ie[WIFI_IF_STA] = ie;
        ie->ie_len = 11;
    } else if (ifx == WIFI_IF_AP) {
        g_ic.ic_lora_ie[WIFI_IF_AP] = ie;
        ie->ie_len = 11;
        g_ic.byte540 = ifx;
    }
    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);

    return ESP_OK;
}

esp_err_t esp_wifi_vnd_lora_disable(wifi_interface_t ifx)
{
    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    if (g_ic.ic_lora_ie[WIFI_IF_STA] && ifx == WIFI_IF_STA) {
        g_osi_funcs_p->_free(g_ic.ic_lora_ie[WIFI_IF_STA]);
        g_ic.ic_lora_ie[WIFI_IF_STA] = NULL;
    } else if (g_ic.ic_lora_ie[WIFI_IF_AP] && ifx == WIFI_IF_AP) {
        g_osi_funcs_p->_free(g_ic.ic_lora_ie[WIFI_IF_AP]);
        g_ic.ic_lora_ie[WIFI_IF_AP] = NULL;
        g_ic.byte540 = ifx;
    }
    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);

    return ESP_OK;
}

esp_err_t esp_wifi_set_max_tx_power(int8_t power)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    if (power < 8 || power > 84)
        return ESP_ERR_INVALID_ARG;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_set_max_tpw;
    req->cmd = WIFI_IOCTL_SET_MAX_TPW;
    req->byte8 = power;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_get_max_tx_power(int8_t *power)
{
    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    if (!power)
        return ESP_ERR_INVALID_ARG;

    *power = phy_get_most_tpw();

    return ESP_OK;
}

esp_err_t esp_wifi_set_event_mask(uint32_t mask)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_SET_EVENT_MASK;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.value = mask;
    req->process = wifi_set_event_mask;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_get_event_mask(uint32_t *mask)
{
    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (!mask)
        return ESP_ERR_INVALID_ARG;

    *mask = g_wifi_event_mask;

    return ESP_OK;
}

esp_err_t esp_wifi_set_csi(bool en)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT && !g_ic.ic_promis)
        return ESP_ERR_WIFI_NOT_STARTED;

    if (!g_wifi_menuconfig.csi_enable) {
        WIFI_LOGE(62, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1), "CSI not enabled in menuconfig!");
        return ESP_FAIL;
    }

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_set_csi;
    req->cmd = WIFI_IOCTL_SET_CSI;
    req->byte8 = en;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_set_csi_config(const wifi_csi_config_t *config)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT && !g_ic.ic_promis)
        return ESP_ERR_WIFI_NOT_STARTED;

    if (!config)
        return ESP_ERR_INVALID_ARG;

    if (!g_wifi_menuconfig.csi_enable)
        return ESP_FAIL;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req) + sizeof(*config));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_CSI_SET_CONFIG;
    req->process = wifi_csi_set_config;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.value = 0;
    memcpy(&req->extra, config, sizeof(*config));

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_set_csi_rx_cb(wifi_csi_cb_t cb, void *ctx)
{
    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    ic_register_csi_rx_cb(cb, ctx);

    return ESP_OK;
}

esp_err_t esp_wifi_internal_set_fix_rate(wifi_interface_t ifx, bool en, wifi_phy_rate_t rate)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (ifx >= WIFI_IF_MAX)
        return ESP_ERR_WIFI_IF;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_SET_FIX_RATE;
    req->byte8 = ifx;
    req->byte9 = en;
    req->byte10 = 0;
    req->arg.value = rate;
    req->process = wifi_set_fix_rate_process;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_internal_get_fix_rate(wifi_interface_t ifx, uint8_t *en, uint32_t *rate)
{
    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (ifx >= WIFI_IF_MAX)
        return ESP_ERR_WIFI_IF;

    if (!rate || !en)
        return ESP_ERR_INVALID_ARG;

    return ic_get_fix_rate(ifx, en, rate);
}

esp_err_t esp_wifi_set_sta_rx_probe_req(void *cb)
{
    wifi_sta_rx_probe_req = cb;

    return ESP_OK;
}

int esp_wifi_ipc_internal(wifi_ipc_config_t *cfg, bool sync)
{
    struct ieee80211_ioctl_req *req;
    wifi_ipc_config_t *copy;
    int ret;

    if (!cfg || !cfg->fn)
        return ESP_ERR_INVALID_ARG;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (sync) {
        req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
        if (!req)
            return ESP_ERR_NO_MEM;

        req->cmd = WIFI_IOCTL_IPC;
        req->process = wifi_ipc_process;
        req->byte8 = WIFI_IPC_SYNC;
        req->byte9 = 0;
        req->byte10 = 0;
        req->arg.ptr = cfg;
        req->extra.ptr = NULL;

        return ieee80211_ioctl(req);
    }

    copy = g_osi_funcs_p->_wifi_zalloc(sizeof(*copy));
    if (!copy)
        return ESP_ERR_NO_MEM;

    memcpy(copy, cfg, sizeof(*copy));
    if (cfg->arg_size && cfg->arg) {
        copy->arg = g_osi_funcs_p->_wifi_zalloc(cfg->arg_size);
        if (!copy->arg) {
            g_osi_funcs_p->_free(copy);
            return ESP_ERR_NO_MEM;
        }

        memcpy(copy->arg, cfg->arg, cfg->arg_size);
    }

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req) {
        ret = ESP_ERR_NO_MEM;
        goto fail;
    }

    req->cmd = WIFI_IOCTL_IPC;
    req->process = wifi_ipc_process;
    req->byte8 = WIFI_IPC_ASYNC;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.ptr = copy;
    req->extra.ptr = NULL;
    ret = ieee80211_ioctl(req);
    if (!ret)
        return ESP_OK;

fail:
    WIFI_LOGE(63, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1), "wifi ipc: failed to post wifi task");
    if (cfg->arg_size && cfg->arg)
        g_osi_funcs_p->_free(copy->arg);
    g_osi_funcs_p->_free(copy);

    return ret;
}

esp_err_t esp_wifi_ftm_end_session(void)
{
    wifi_ipc_config_t cfg;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    cfg.fn = (wifi_ipc_fn_t)esp_wifi_ftm_end_session_local;
    cfg.arg = NULL;
    cfg.arg_size = 0;

    return esp_wifi_ipc_internal(&cfg, true);
}

esp_err_t esp_wifi_ftm_get_report(wifi_ftm_report_entry_t *report, uint8_t num_entries)
{
    struct wifi_ftm_report_query query;
    wifi_ipc_config_t cfg;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    if (!report)
        return ESP_ERR_INVALID_ARG;

    cfg.fn = (wifi_ipc_fn_t)esp_wifi_ftm_get_report_local;
    query.report = report;
    query.num_entries = num_entries;
    cfg.arg = &query;
    cfg.arg_size = 0;

    return esp_wifi_ipc_internal(&cfg, true);
}

esp_err_t esp_wifi_ftm_resp_set_offset(int16_t offset_cm)
{
    wifi_ipc_config_t cfg;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    cfg.fn = (wifi_ipc_fn_t)esp_wifi_ftm_resp_set_offset_local;
    cfg.arg = &offset_cm;
    cfg.arg_size = 0;

    return esp_wifi_ipc_internal(&cfg, true);
}

esp_err_t esp_wifi_send_auth_internal(uint8_t ifx, uint8_t *bssid, uint8_t algo, uint8_t seq, uint32_t status)
{
    struct wifi_send_auth_req req;
    wifi_ipc_config_t cfg;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    if (ifx == WIFI_IF_AP)
        return ESP_ERR_INVALID_ARG;

    if (ifx != WIFI_IF_STA)
        return ESP_FAIL;

    cfg.fn = (wifi_ipc_fn_t)wifi_send_auth_internal_process;
    req.ifx = ifx;
    req.algo = algo;
    req.seq = seq;
    req.status = status;
    cfg.arg = &req;
    cfg.arg_size = 0;

    return esp_wifi_ipc_internal(&cfg, true);
}

esp_err_t esp_wifi_send_assoc_internal(uint8_t ifx, uint8_t *bssid, uint8_t type, uint8_t status)
{
    wifi_ipc_config_t cfg;
    struct wifi_send_assoc_req req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    if (ifx == WIFI_IF_AP)
        return ESP_ERR_INVALID_ARG;

    if (ifx != WIFI_IF_STA)
        return ESP_FAIL;

    cfg.fn = (wifi_ipc_fn_t)wifi_send_assoc_internal_process;
    req.ifx = ifx;
    req.type = type;
    req.status = status;
    cfg.arg = &req;
    cfg.arg_size = 0;

    return esp_wifi_ipc_internal(&cfg, true);
}

esp_err_t esp_wifi_internal_set_mac_sleep(bool enable)
{
    if (!g_osi_funcs_p->_env_is_chip())
        g_mac_sleep_en = enable;

    if (enable)
        pm_mac_sleep_init();
    else
        pm_mac_sleep_deinit();

    return ESP_OK;
}

esp_err_t esp_wifi_internal_modem_state_configure(bool require_modem_state)
{
    ic_modem_state_configure(require_modem_state);

    return ESP_OK;
}

esp_err_t esp_wifi_internal_light_sleep_configure(bool light_sleep_enable)
{
    ic_light_sleep_configure(light_sleep_enable);

    return ESP_OK;
}

void *esp_wifi_internal_mac_retention_context_get(int *config_size)
{
    return (void *)ic_mac_retention_context_get(config_size);
}

esp_err_t esp_wifi_internal_set_log_level(wifi_log_level_t level)
{
    if (level > 7)
        return ESP_FAIL;

    g_log_level = level;

    return ESP_OK;
}

esp_err_t esp_wifi_internal_set_log_mod(wifi_log_module_t module, uint32_t submodule, bool enable)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_SET_LOG_MOD;
    req->byte8 = module;
    req->byte9 = submodule;
    req->byte10 = enable;
    req->process = wifi_set_log_mod_process;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_internal_get_log(wifi_log_level_t *log_level, uint32_t *log_mod)
{
    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    *log_level = g_log_level;
    memcpy(log_mod, g_log_mod, sizeof(g_log_mod));

    return ESP_OK;
}

esp_err_t esp_wifi_internal_ioctl(int cmd, wifi_ioctl_config_t *cfg)
{
    struct ieee80211_ioctl_req *req;

    if (!cfg)
        return ESP_ERR_INVALID_ARG;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_INTERNAL_IOCTL;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.value = cmd;
    req->extra.ptr = cfg;
    req->process = wifi_internal_ioctl_process;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_internal_configure_wake_window(wifi_interface_t ifx, uint32_t wake_window)
{
    struct ieee80211_ioctl_req *req;
    esp_err_t ret;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    ret = ESP_ERR_INVALID_ARG;
    if (wake_window) {
        ret = ESP_OK;
        req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req) + sizeof(wake_window));
        if (req) {
            req->cmd = WIFI_IOCTL_CONFIGURE_WAKE_WINDOW;
            req->process = wifi_configure_wake_window_process;
            req->byte8 = ifx;
            req->byte9 = 0;
            req->byte10 = 0;
            req->arg.value = 0;
            memcpy(&req->extra, &wake_window, sizeof(wake_window));
            ieee80211_ioctl(req);
        }
    }

    return ret;
}

esp_err_t esp_wifi_force_wakeup_acquire(void)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (req) {
        req->process = (int (*)(struct ieee80211_ioctl_req *))wifi_force_wakeup_process;
        req->cmd = WIFI_IOCTL_FORCE_WAKEUP;
        req->byte8 = true;
        ieee80211_ioctl(req);
    }

    return ESP_OK;
}

esp_err_t esp_wifi_force_wakeup_release(void)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (req) {
        req->process = (int (*)(struct ieee80211_ioctl_req *))wifi_force_wakeup_process;
        req->cmd = WIFI_IOCTL_FORCE_WAKEUP;
        req->byte8 = false;
        ieee80211_ioctl(req);
    }

    return ESP_OK;
}

esp_err_t esp_wifi_internal_on_coex_start(void)
{
    wifi_ipc_config_t cfg;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    cfg.fn = wifi_on_coex_start_process;
    cfg.arg = NULL;
    cfg.arg_size = 0;
    esp_wifi_ipc_internal(&cfg, false);

    return ESP_OK;
}

esp_err_t esp_wifi_internal_on_coex_schm_phase(void)
{
    wifi_ipc_config_t cfg;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    cfg.fn = wifi_on_coex_schm_phase_process;
    cfg.arg = NULL;
    cfg.arg_size = 0;
    esp_wifi_ipc_internal(&cfg, false);

    return ESP_OK;
}

esp_err_t esp_wifi_coex_pwr_configure(bool enabled)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (req) {
        req->process = wifi_coex_pwr_process;
        req->cmd = WIFI_IOCTL_COEX_PWR;
        req->byte8 = enabled;
        ieee80211_ioctl(req);
    }

    return ESP_OK;
}

esp_err_t esp_wifi_beacon_offset_sample_beacon(void)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (req) {
        req->process = wifi_sample_beacon_process;
        req->cmd = WIFI_IOCTL_SAMPLE_BEACON;
        ieee80211_ioctl(req);
    }

    return ESP_OK;
}

esp_err_t esp_wifi_tbtt_quick_wake_configure(bool enable)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (req) {
        req->process = wifi_tbtt_quick_wake_configure_process;
        req->cmd = WIFI_IOCTL_TBTT_QUICK_WAKE_CONFIGURE;
        req->byte8 = enable;
        ieee80211_ioctl(req);
    }

    return ESP_OK;
}

bool esp_wifi_internal_is_tsf_active(void)
{
    return ic_is_sta_tsf_active();
}

WIFI_SLP_IRAM_SECTION(64) void esp_wifi_internal_update_light_sleep_wake_ahead_time(uint32_t time)
{
    ic_update_light_sleep_wake_ahead_time(time);
}

esp_err_t esp_wifi_update_tsf_tick_interval(void)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_update_tsf_tick_interval_process;
    req->cmd = WIFI_IOCTL_UPDATE_TSF_TICK_INTERVAL;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_update_listen_interval(uint32_t interval)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_UPDATE_LISTEN_INTERVAL;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.value = interval;
    req->process = wifi_update_listen_interval_process;

    return ieee80211_ioctl(req);
}

void esp_wifi_internal_update_modem_sleep_default_params(void)
{
    ic_update_modem_sleep_default_params();
}

void esp_wifi_internal_update_light_sleep_default_params(int min_freq_mhz, int max_freq_mhz)
{
    ic_update_light_sleep_default_params(min_freq_mhz, max_freq_mhz);
}

void esp_wifi_set_sleep_min_active_time(uint32_t min_active_time)
{
    ic_set_sleep_min_active_time(min_active_time);
}

void esp_wifi_set_keep_alive_time(uint32_t keep_alive_time)
{
    ic_set_keep_alive_time(keep_alive_time);
}

void esp_wifi_beacon_monitor_configure(wifi_beacon_monitor_config_t *config)
{
    ic_beacon_monitor_configure(config);
}

void esp_wifi_set_sleep_wait_broadcast_data_time(uint32_t time)
{
    ic_set_sleep_wait_broadcast_data_time(time);
}

esp_err_t esp_wifi_beacon_offset_configure(void *config)
{
    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    ic_beacon_offset_configure(config);

    return ESP_OK;
}

esp_err_t esp_wifi_beacon_offset_set_rx_beacon_standard(uint32_t standard)
{
    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    ic_beacon_offset_set_rx_beacon_standard(standard);

    return ESP_OK;
}

esp_err_t esp_wifi_internal_reg_netstack_buf_cb(wifi_netstack_buf_ref_cb_t ref, wifi_netstack_buf_free_cb_t free)
{
    struct wifi_netstack_buf_cb cb = {
        .ref = ref,
        .free = free,
    };
    wifi_ipc_config_t cfg;

    cfg.fn = (wifi_ipc_fn_t)esp_wifi_internal_reg_netstack_buf_cb_local;
    cfg.arg = &cb;
    cfg.arg_size = 0;

    return esp_wifi_ipc_internal(&cfg, true);
}

esp_err_t esp_wifi_internal_get_config_channel(wifi_interface_t ifx, uint8_t *primary, uint8_t *second)
{
    wifi_ipc_config_t cfg;
    struct wifi_chan_query query;

    query.ifx = ifx;
    query.aid = 0;
    query.bw = NULL;
    query.primary = primary;
    query.second = second;
    cfg.fn = (wifi_ipc_fn_t)esp_wifi_get_config_channel_local;
    cfg.arg = &query;
    cfg.arg_size = 0;

    return esp_wifi_ipc_internal(&cfg, true);
}

esp_err_t esp_wifi_internal_band_get_config_channel(wifi_band_t band, wifi_interface_t ifx, uint8_t *primary,
                                                     uint8_t *second)
{
    struct wifi_band_chan_query query;
    wifi_ipc_config_t cfg;

    query.ifx = ifx;
    query.band = band;
    query.primary = primary;
    query.second = second;
    cfg.fn = (wifi_ipc_fn_t)esp_wifi_band_get_config_channel_local;
    cfg.arg = &query;
    cfg.arg_size = 0;

    return esp_wifi_ipc_internal(&cfg, true);
}

esp_err_t esp_wifi_internal_issue_disconnect(uint8_t reason_code)
{
    wifi_ipc_config_t cfg;

    cfg.fn = (wifi_ipc_fn_t)esp_wifi_send_deauth_local;
    cfg.arg = &reason_code;
    cfg.arg_size = 0;

    return esp_wifi_ipc_internal(&cfg, true);
}

esp_err_t esp_wifi_improve_contention_ability(bool enable)
{
    g_wifi_improve_contention_ability = enable;

    return ESP_OK;
}

esp_err_t esp_wifi_internal_get_negotiated_channel(wifi_interface_t ifx, uint8_t aid, uint8_t *primary,
                                                   uint8_t *second)
{
    wifi_ipc_config_t cfg;
    struct wifi_chan_query query;

    query.ifx = ifx;
    query.aid = aid;
    query.bw = NULL;
    query.primary = primary;
    query.second = second;
    cfg.fn = (wifi_ipc_fn_t)esp_wifi_get_negotiated_channel_local;
    cfg.arg = &query;
    cfg.arg_size = 0;

    return esp_wifi_ipc_internal(&cfg, true);
}

esp_err_t esp_wifi_internal_get_negotiated_bandwidth(wifi_interface_t ifx, uint8_t aid, uint8_t *bw)
{
    wifi_ipc_config_t cfg;
    struct wifi_chan_query query;

    query.ifx = ifx;
    query.aid = aid;
    query.bw = bw;
    query.primary = NULL;
    query.second = NULL;
    cfg.fn = (wifi_ipc_fn_t)esp_wifi_get_negotiated_bw_local;
    cfg.arg = &query;
    cfg.arg_size = 0;

    return esp_wifi_ipc_internal(&cfg, true);
}

esp_err_t esp_wifi_ap_get_sta_aid(const uint8_t mac[6], uint16_t *aid)
{
    struct wifi_sta_aid_query query;
    wifi_ipc_config_t cfg;

    if (!mac || !aid)
        return ESP_ERR_INVALID_ARG;

    query.mac = mac;
    query.aid = aid;
    cfg.fn = (wifi_ipc_fn_t)esp_wifi_ap_get_sta_aid_local;
    cfg.arg = &query;
    cfg.arg_size = 0;

    return esp_wifi_ipc_internal(&cfg, true);
}

esp_err_t esp_wifi_sta_get_aid(uint16_t *aid)
{
    wifi_ipc_config_t cfg;

    cfg.fn = (wifi_ipc_fn_t)esp_wifi_sta_get_aid_local;
    cfg.arg = aid;
    cfg.arg_size = 0;

    return esp_wifi_ipc_internal(&cfg, true);
}

esp_err_t esp_wifi_sta_get_negotiated_phymode(wifi_phy_mode_t *phymode)
{
    wifi_ipc_config_t cfg;

    cfg.fn = (wifi_ipc_fn_t)esp_wifi_sta_get_negotiated_phymode_local;
    cfg.arg = phymode;
    cfg.arg_size = 0;

    return esp_wifi_ipc_internal(&cfg, true);
}

esp_err_t esp_wifi_set_tx_done_cb(wifi_tx_done_cb_t cb)
{
    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    return ic_register_pp_tx_done_cb(cb);
}

esp_err_t esp_wifi_set_inactive_time(wifi_interface_t ifx, uint16_t sec)
{
    struct wifi_inactive_time arg;
    wifi_ipc_config_t cfg;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    arg.ifx = ifx;
    arg.sec = &sec;
    cfg.fn = (wifi_ipc_fn_t)esp_wifi_set_inactive_time_local;
    cfg.arg = &arg;
    cfg.arg_size = 0;

    return esp_wifi_ipc_internal(&cfg, true);
}

esp_err_t esp_wifi_get_inactive_time(wifi_interface_t ifx, uint16_t *sec)
{
    struct wifi_inactive_time arg;
    wifi_ipc_config_t cfg;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (!sec)
        return ESP_ERR_INVALID_ARG;

    cfg.fn = (wifi_ipc_fn_t)esp_wifi_get_inactive_time_local;
    arg.ifx = ifx;
    arg.sec = sec;
    cfg.arg = &arg;
    cfg.arg_size = 0;

    return esp_wifi_ipc_internal(&cfg, true);
}

esp_err_t esp_wifi_statis_dump(uint32_t modules)
{
    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    dbg_lmac_statis_dump(modules);
    dbg_hmac_statis_dump(modules);

    return ESP_OK;
}

esp_err_t esp_wifi_internal_set_spp_amsdu(wifi_interface_t ifidx, bool spp_cap, bool spp_req)
{
    uint16_t attr;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state > WIFI_STATE_INIT)
        return ESP_ERR_INVALID_STATE;

    if (ifidx >= WIFI_IF_MAX)
        return ESP_ERR_INVALID_ARG;

    attr = spp_req << 11 | spp_cap << 10;
    if (ifidx == WIFI_IF_STA)
        g_ic.spp_attr[WIFI_IF_STA] = attr;
    else if (ifidx == WIFI_IF_AP)
        g_ic.spp_attr[WIFI_IF_AP] = attr;
    else
        return ESP_ERR_INVALID_ARG;

    return ESP_OK;
}

esp_err_t esp_wifi_disable_pmf_config(wifi_interface_t ifx)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (ifx >= WIFI_IF_MAX)
        return ESP_ERR_WIFI_IF;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_disable_pmf_config_process;
    req->cmd = WIFI_IOCTL_DISABLE_PMF_CONFIG;
    req->byte8 = ifx;

    return ieee80211_ioctl(req);
}

esp_err_t esp_phy_apply_phy_init_data(uint8_t *init_data)
{
    struct chm_chan *chan = chm_get_current_channel();

    register_chipv7_phy_init_param(init_data);
    chip_v7_set_chan_misc(chan->chan);

    return ESP_OK;
}

void esp_wifi_mesh_reg_rxcb(void *cb)
{
    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    mesh_rxcb = cb;
    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
}

esp_err_t esp_mesh_set_active_duty_cycle(int dev_duty, int dev_duty_type)
{
    struct mesh_ps_duty_cycle cfg;
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (dev_duty > 100) {
        if (dev_duty != 255)
            return ESP_ERR_INVALID_ARG;
    } else if (dev_duty <= 0) {
        return ESP_ERR_INVALID_ARG;
    }

    if (dev_duty_type & MESH_PS_NETWORK_DUTY_MASTER) {
        WIFI_LOGI(67, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(16),
                  "(ps)set duty type, error, not accept MESH_PS_NETWORK_DUTY_MASTER");
        return ESP_ERR_INVALID_ARG;
    }

    if (!g_mesh_is_root && esp_mesh_ps_duty.duty == dev_duty && esp_mesh_ps_duty.type == dev_duty_type)
        return ESP_OK;

    memset(&cfg, 0, sizeof(cfg));
    cfg.type = dev_duty_type;
    cfg.duty = dev_duty;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_MESH_PS_DUTY_CYCLE_SET;
    req->process = wifi_mesh_ps_duty_cycle_set_process;
    req->byte8 = 1;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.ptr = NULL;
    req->extra.ptr = &cfg;

    return ieee80211_ioctl(req);
}

esp_err_t esp_mesh_set_ap_assoc_expire(int seconds)
{
    struct ieee80211_ioctl_req *req;
    esp_err_t ret;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    ret = ESP_ERR_INVALID_ARG;
    if (seconds >= 10) {
        ret = ESP_OK;
        req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
        if (req) {
            req->cmd = WIFI_IOCTL_MESH_ASSOC_EXPIRE_SET;
            req->process = wifi_mesh_assoc_expire_set_progress;
            req->byte8 = 0;
            req->byte9 = 0;
            req->byte10 = 0;
            req->arg.value = seconds;
            ieee80211_ioctl(req);
        }
    }

    return ret;
}

int esp_mesh_get_ap_assoc_expire(void)
{
    return map_assoc_expire;
}

esp_err_t esp_mesh_set_router_bssid(const uint8_t *router_bssid)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (!router_bssid)
        return ESP_ERR_INVALID_ARG;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_MESH_ROUTER_BSSID_SET;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.ptr = (void *)router_bssid;
    req->process = wifi_mesh_router_bssid_set_progress;

    return ieee80211_ioctl(req);
}

esp_err_t esp_mesh_get_router_bssid(uint8_t *router_bssid)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (!router_bssid)
        return ESP_ERR_INVALID_ARG;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_MESH_ROUTER_BSSID_GET;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.ptr = router_bssid;
    req->process = wifi_mesh_router_bssid_get_progress;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_get_beacon_interval(int *interval)
{
    struct wifi_nvs *nvs;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    if (!interval)
        return ESP_ERR_INVALID_ARG;

    nvs = wifi_nvs_get();
    if (!nvs)
        return ESP_ERR_INVALID_ARG;

    *interval = nvs->beacon_interval;

    return ESP_OK;
}

esp_err_t esp_wifi_set_beacon_interval(int interval)
{
    struct ieee80211_ioctl_req *req;
    struct wifi_nvs *nvs;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    if (interval < 100 || interval > 60000)
        return ESP_ERR_INVALID_ARG;

    nvs = wifi_nvs_get();
    if (nvs && nvs->beacon_interval == interval)
        return ESP_OK;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_MESH_SET_BEACON_INTERVAL;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.value = interval;
    req->process = wifi_mesh_set_beacon_interval_progress;

    return ieee80211_ioctl(req);
}

esp_err_t esp_mesh_map_deauth(const uint8_t *mac, uint8_t reason)
{
    struct ieee80211_ioctl_req *req;
    uint8_t addr[IEEE80211_ADDR_LEN];

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    if (mac)
        memcpy(addr, mac, IEEE80211_ADDR_LEN);
    else
        memcpy(addr, ieee80211_ethbroadcast, IEEE80211_ADDR_LEN);

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_AP_REMOVE_STA_NODE;
    req->process = wifi_ap_remove_sta_node_process;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = reason;
    req->arg.ptr = addr;

    return ieee80211_ioctl(req);
}

esp_err_t esp_mesh_sta_disassoc(void)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_mesh_sta_disassoc_progress;
    req->cmd = WIFI_IOCTL_MESH_STA_DISASSOC;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_scan_get_cur_ap_info(int type, void *info)
{
    struct scan_bss *bss;
    int *length = info;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    if (length)
        *length = 0;

    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    bss = g_ic.bss_queue.stqh_first;
    if (!bss) {
        g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
        return ESP_FAIL;
    }
    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);

    switch (type) {
    case 1:
        if (length && bss->buf52)
            *length = 58;
        break;
    case 16:
        if (length && bss->buf52)
            *length = 62;
        break;
    case 8:
        if (length && bss->buf56)
            *length = 13;
        break;
    case 9:
        if (length) {
            if (bss->buf52)
                *length = 58;
            if (bss->buf56)
                *length += 13;
        }
        break;
    case 24:
        if (length) {
            if (bss->buf52)
                *length = 62;
            if (bss->buf56)
                *length += 13;
        }
        break;
    }

    return ESP_OK;
}

esp_err_t esp_mesh_scan_get_ap_ie_len(int *len)
{
    return esp_wifi_scan_get_cur_ap_info(!g_mesh_topology ? 1 : 16, len);
}

esp_err_t esp_wifi_scan_get_cur_ap_record(int type, void *arg1, void *arg2)
{
    wifi_ap_record_t *record = arg1;
    uint8_t *ies = arg2;
    struct scan_bss *bss;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    bss = g_ic.bss_queue.stqh_first;
    if (!bss) {
        g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
        return ESP_FAIL;
    }
    g_ic.bss_queue.stqh_first = g_ic.bss_queue.stqh_first->next;
    if (!g_ic.bss_queue.stqh_first)
        g_ic.bss_queue.stqh_last = &g_ic.bss_queue.stqh_first;

    if (record) {
        memset(record, 0, sizeof(*record));
        memcpy(record->ssid, bss->ssid, bss->ssid_len);
        memcpy(record->bssid, bss->bssid, sizeof(record->bssid));
        record->primary = bss->primary;
        record->second = bss->second;
        record->rssi = bss->rssi;
        record->authmode = bss->authmode;
    }

    switch (type) {
    case 1:
        if (ies && bss->buf52)
            memcpy(ies, bss->buf52, 58);
        break;
    case 16:
        if (ies && bss->buf52)
            memcpy(ies, bss->buf52, 62);
        break;
    case 8:
        if (ies && bss->buf56)
            memcpy(ies, bss->buf56, 13);
        break;
    case 9:
        if (ies && bss->buf52) {
            memcpy(ies, bss->buf52, 58);
            if (bss->buf56)
                memcpy(ies + 58, bss->buf56, 13);
        }
        break;
    case 24:
        if (ies && bss->buf52) {
            memcpy(ies, bss->buf52, 62);
            if (bss->buf56)
                memcpy(ies + 62, bss->buf56, 13);
        }
        break;
    }

    free_bss_info(bss);
    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);

    return ESP_OK;
}

esp_err_t esp_mesh_scan_get_ap_record(void *ap_record, void *buffer)
{
    return esp_wifi_scan_get_cur_ap_record(!g_mesh_topology ? 1 : 16, ap_record, buffer);
}

esp_err_t esp_wifi_vnd_mesh_init(void *config, void *arg, uint8_t type)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    if (!config || !arg)
        return ESP_ERR_INVALID_ARG;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_MESH_IE_INIT;
    req->byte8 = type;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.ptr = config;
    req->extra.ptr = arg;
    req->process = wifi_mesh_ie_init_progress;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_vnd_mesh_deinit(void *config)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    if (!config)
        return ESP_ERR_INVALID_ARG;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_MESH_IE_DEINIT;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.ptr = config;
    req->process = wifi_mesh_ie_deinit_progress;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_vnd_mesh_set(const void *ie, const void *ext)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    if (!ie)
        return ESP_ERR_INVALID_ARG;

    if (!g_ic.ic_mesh)
        return ESP_FAIL;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_MESH_IE_SET;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.ptr = (void *)ie;
    req->extra.ptr = (void *)ext;
    req->process = wifi_mesh_ie_set_progress;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_vnd_mesh_get(void *ie, void *ext)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    if (!ie)
        return ESP_ERR_INVALID_ARG;

    if (!g_ic.ic_mesh)
        return ESP_FAIL;

    memset(ie, 0, 58);
    if (ext)
        memset(ext, 0, 4);

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_MESH_IE_GET;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.ptr = ie;
    req->extra.ptr = ext;
    req->process = wifi_mesh_ie_get_progress;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_vnd_roots_set(const void *roots)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    if (!roots)
        return ESP_ERR_INVALID_ARG;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_MESH_ROOTS_IE_SET;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.ptr = (void *)roots;
    req->process = wifi_mesh_roots_ie_set_progress;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_vnd_roots_get(void *roots)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    if (!roots)
        return ESP_ERR_INVALID_ARG;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_MESH_ROOTS_IE_GET;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.ptr = roots;
    req->process = wifi_mesh_roots_ie_get_progress;

    return ieee80211_ioctl(req);
}

esp_err_t esp_mesh_allow_root_conflicts(bool allowed)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (allowed) {
        req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
        if (req) {
            req->process = wifi_mesh_root_conflicts_set_progress;
            req->cmd = WIFI_IOCTL_MESH_ROOT_CONFLICTS_SET;
            req->byte8 = true;
            ieee80211_ioctl(req);
        }
    } else {
        req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
        if (req) {
            req->process = wifi_mesh_root_conflicts_set_progress;
            req->cmd = WIFI_IOCTL_MESH_ROOT_CONFLICTS_SET;
            req->byte8 = false;
            ieee80211_ioctl(req);
        }
    }

    return ESP_OK;
}

bool esp_mesh_is_root_conflicts_allowed(void)
{
    return g_mesh_root_conflicts_allowed;
}

esp_err_t esp_mesh_set_parent_monitor_config(const void *config)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (!config)
        return ESP_ERR_INVALID_ARG;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_MESH_PARENT_MONITOR_SET;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.ptr = (void *)config;
    req->process = wifi_mesh_parent_monitor_set_progress;

    return ieee80211_ioctl(req);
}

esp_err_t esp_mesh_get_parent_monitor_config(void *config)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (!config)
        return ESP_ERR_INVALID_ARG;

    memset(config, 0, 2);

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_MESH_PARENT_MONITOR_GET;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.ptr = config;
    req->process = wifi_mesh_parent_monitor_get_progress;

    return ieee80211_ioctl(req);
}

esp_err_t esp_mesh_set_ie_crypto_funcs_internal(const void *crypto_funcs)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_MESH_IE_CRYPTO_FUNCS_SET;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.ptr = (void *)crypto_funcs;
    req->process = wifi_mesh_ie_crypto_funcs_set_progress;

    return ieee80211_ioctl(req);
}

esp_err_t esp_mesh_set_ie_crypto_key_internal(const char *key, uint8_t len)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    if (!key)
        return ESP_ERR_INVALID_ARG;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_MESH_IE_CRYPTO_KEY_SET;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = len;
    req->arg.ptr = (void *)key;
    req->process = wifi_mesh_ie_crypto_key_set_progress;

    return ieee80211_ioctl(req);
}

static void scan_sort_insert(struct scan_bss **list, uint16_t count, struct scan_bss *bss, int topology)
{
    uint16_t cur;
    uint16_t other;
    uint16_t i;
    uint16_t j;

    for (i = 0; i < count; i++) {
        uint8_t *ie = bss->buf52;
        uint8_t *other_ie = list[i]->buf52;

        if (!topology) {
            cur = ie ? ie[15] : 0;
            other = other_ie ? other_ie[15] : 0;
        } else {
            cur = ie ? (ie[61] << 8 | ie[60]) : 0;
            other = other_ie ? (other_ie[61] << 8 | other_ie[60]) : 0;
        }

        if (cur > other)
            break;
    }

    for (j = count; j > i; j--)
        list[j] = list[j - 1];
    list[i] = bss;
}

esp_err_t esp_wifi_scan_sort_ap_records(void)
{
    static struct scan_bss **sort_bss;
    uint16_t num = scan_get_apnum();
    int topology = g_mesh_topology;
    struct scan_bss *bss;
    uint16_t count;

    if (!num) {
        WIFI_LOGW(65, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1) | WIFI_LOG_SUBMODULE(3), "scan number is 0");
        return ESP_OK;
    }

    sort_bss = g_osi_funcs_p->_wifi_malloc(num * sizeof(*sort_bss));
    if (!sort_bss) {
        WIFI_LOGW(66, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1), "no memory");
        return ESP_ERR_NO_MEM;
    }

    s_mesh_sort_bss = sort_bss;
    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    count = 0;
    while ((bss = g_ic.bss_queue.stqh_first) != NULL) {
        g_ic.bss_queue.stqh_first = bss->next;
        if (!bss->next)
            g_ic.bss_queue.stqh_last = &g_ic.bss_queue.stqh_first;

        scan_sort_insert(sort_bss, count, bss, topology);
        count++;
    }

    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
    s_mesh_sort_num = count;

    return ESP_OK;
}

esp_err_t esp_wifi_scan_sort_get_cur_ap_info(int type, int *length)
{
    struct scan_bss *bss;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    if (!length)
        return ESP_ERR_INVALID_ARG;

    *length = 0;
    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    if (!s_mesh_sort_bss) {
        s_mesh_sort_num = 0;
        g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
        return ESP_FAIL;
    }
    bss = s_mesh_sort_bss[s_mesh_fetch_num];
    if (!bss) {
        g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
        return ESP_FAIL;
    }
    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);

    switch (type) {
    case 1:
        if (bss->buf52)
            *length = 58;
        break;
    case 16:
        if (bss->buf52)
            *length = 62;
        break;
    case 8:
        if (bss->buf56)
            *length = 13;
        break;
    case 9:
        if (bss->buf52)
            *length = 58;
        if (bss->buf56)
            *length += 13;
        break;
    case 24:
        if (bss->buf52)
            *length = 62;
        if (bss->buf56)
            *length += 13;
        break;
    }

    return ESP_OK;
}

esp_err_t esp_wifi_scan_sort_get_cur_ap_record(int type, wifi_ap_record_t *record, void *arg)
{
    uint8_t *ies = arg;
    struct scan_bss **entry;
    struct scan_bss *bss;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    if (!record)
        return ESP_ERR_INVALID_ARG;

    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    if (!s_mesh_sort_bss) {
        s_mesh_sort_num = 0;
        g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
        return ESP_FAIL;
    }
    entry = &s_mesh_sort_bss[s_mesh_fetch_num];
    bss = *entry;
    if (!bss) {
        g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
        return ESP_FAIL;
    }

    memset(record, 0, sizeof(*record));
    memcpy(record->ssid, bss->ssid, bss->ssid_len);
    memcpy(record->bssid, bss->bssid, sizeof(record->bssid));
    record->primary = bss->primary;
    record->second = bss->second;
    record->rssi = bss->rssi;
    record->authmode = bss->authmode;

    switch (type) {
    case 1:
        if (ies && bss->buf52)
            memcpy(ies, bss->buf52, 58);
        break;
    case 16:
        if (ies && bss->buf52)
            memcpy(ies, bss->buf52, 62);
        break;
    case 8:
        if (ies && bss->buf56)
            memcpy(ies, bss->buf56, 13);
        break;
    case 9:
        if (ies && bss->buf52) {
            memcpy(ies, bss->buf52, 58);
            if (bss->buf56)
                memcpy(ies + 58, bss->buf56, 13);
        }
        break;
    case 24:
        if (ies && bss->buf52) {
            memcpy(ies, bss->buf52, 62);
            if (bss->buf56)
                memcpy(ies + 62, bss->buf56, 13);
        }
        break;
    }

    free_bss_info(*entry);
    s_mesh_fetch_num++;
    if (s_mesh_fetch_num >= s_mesh_sort_num) {
        s_mesh_fetch_num = 0;
        s_mesh_sort_num = 0;
        g_osi_funcs_p->_free(s_mesh_sort_bss);
        s_mesh_sort_bss = NULL;
    }
    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);

    return ESP_OK;
}

esp_err_t esp_mesh_set_parent_candidate(const uint8_t *bssid, uint32_t arg1, uint32_t arg2)
{
    struct ieee80211_ioctl_req *req;
    struct mesh_parent_candidate candidate;
    esp_err_t ret;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    ret = ESP_ERR_INVALID_ARG;
    if (bssid) {
        candidate.word0 = arg1;
        candidate.word4 = arg2;
        ret = ESP_OK;
        req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
        if (req) {
            req->cmd = WIFI_IOCTL_MESH_PARENT_CANDIDATE_SET;
            req->process = wifi_mesh_parent_candidate_set_progress;
            req->byte8 = 0;
            req->byte9 = 0;
            req->byte10 = 0;
            req->arg.ptr = (void *)bssid;
            req->extra.ptr = &candidate;
            ieee80211_ioctl(req);
        }
    }

    return ret;
}

esp_err_t esp_mesh_clear_parent_candidate(void)
{
    struct ieee80211_ioctl_req *req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));

    if (req) {
        req->process = wifi_mesh_parent_candidate_clear_progress;
        req->cmd = WIFI_IOCTL_MESH_PARENT_CANDIDATE_CLEAR;
        ieee80211_ioctl(req);
    }

    return ESP_OK;
}

esp_err_t esp_mesh_get_parent_candidate(void * candidate)
{
    struct ieee80211_ioctl_req *req;
    esp_err_t ret;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    ret = ESP_ERR_INVALID_ARG;
    if (candidate) {
        ret = ESP_OK;
        req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
        if (req) {
            req->cmd = WIFI_IOCTL_MESH_PARENT_CANDIDATE_GET;
            req->process = wifi_mesh_parent_candidate_get_progress;
            req->byte8 = 0;
            req->byte9 = 0;
            req->byte10 = 0;
            req->arg.ptr = candidate;
            ieee80211_ioctl(req);
        }
    }

    return ret;
}

esp_err_t esp_mesh_set_rssi_threshold_internal(const void * threshold)
{
    struct ieee80211_ioctl_req *req;
    esp_err_t ret;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    ret = ESP_ERR_INVALID_ARG;
    if (threshold) {
        ret = ESP_OK;
        req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
        if (req) {
            req->cmd = WIFI_IOCTL_MESH_RSSI_THRESHOLD_SET;
            req->process = wifi_mesh_rssi_threshold_set_progress;
            req->byte8 = 0;
            req->byte9 = 0;
            req->byte10 = 0;
            req->arg.ptr = (void *)threshold;
            ieee80211_ioctl(req);
        }
    }

    return ret;
}

esp_err_t esp_mesh_get_rssi_threshold_internal(void * threshold)
{
    struct ieee80211_ioctl_req *req;
    esp_err_t ret;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    ret = ESP_ERR_INVALID_ARG;
    if (threshold) {
        ret = ESP_OK;
        req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
        if (req) {
            req->cmd = WIFI_IOCTL_MESH_RSSI_THRESHOLD_GET;
            req->process = wifi_mesh_rssi_threshold_get_progress;
            req->byte8 = 0;
            req->byte9 = 0;
            req->byte10 = 0;
            req->arg.ptr = threshold;
            ieee80211_ioctl(req);
        }
    }

    return ret;
}

bool esp_mesh_is_roots_found(void)
{
    struct ieee80211_ioctl_req *req;
    bool found = false;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (req) {
        req->cmd = WIFI_IOCTL_MESH_IS_ROOTS_FOUND;
        req->process = wifi_mesh_is_roots_found_progress;
        req->byte8 = 0;
        req->byte9 = 0;
        req->byte10 = 0;
        req->arg.ptr = &found;
        ieee80211_ioctl(req);
    }

    return found;
}

wifi_storage_t esp_mesh_get_storage(void)
{
    return g_ic.ic_storage;
}

esp_err_t esp_mesh_switch_channel_internal(uint8_t chan, wifi_second_chan_t second)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_mesh_switch_channel_progress;
    req->cmd = WIFI_IOCTL_MESH_SWITCH_CHANNEL;
    req->byte8 = chan;
    req->byte9 = second;

    return ieee80211_ioctl(req);
}

esp_err_t esp_mesh_get_active_duty_cycle(int *dev_duty, int *dev_duty_type)
{
    struct mesh_ps_duty_cycle cfg;
    struct ieee80211_ioctl_req *req;
    esp_err_t ret;

    if (!dev_duty && !dev_duty_type)
        return ESP_OK;

    memset(&cfg, 0, sizeof(cfg));

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_MESH_PS_DUTY_CYCLE_GET;
    req->process = wifi_mesh_ps_duty_cycle_get_process;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.ptr = NULL;
    req->extra.ptr = &cfg;
    ret = ieee80211_ioctl(req);
    if (ret)
        return ret;

    if (dev_duty)
        *dev_duty = cfg.duty;
    if (dev_duty_type)
        *dev_duty_type = cfg.type;

    return ret;
}

esp_err_t esp_mesh_set_network_duty_internal(void *duty, void *arg)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (!duty)
        return ESP_ERR_INVALID_ARG;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_MESH_PS_DUTY_CYCLE_SET;
    req->process = wifi_mesh_ps_duty_cycle_set_process;
    req->byte8 = 0;
    req->byte9 = 1;
    req->byte10 = 0;
    req->arg.ptr = arg;
    req->extra.ptr = duty;

    return ieee80211_ioctl(req);
}

esp_err_t esp_mesh_set_network_duty_cycle(int nwk_duty, int duration_mins, int applied_rule)
{
    struct ieee80211_ioctl_req *req;
    struct mesh_ps_duty_cycle cfg;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (applied_rule == 1 || nwk_duty < 1 || nwk_duty > 100 || !duration_mins)
        return ESP_ERR_INVALID_ARG;

    memset(&cfg, 0, sizeof(cfg));
    cfg.network_duty = nwk_duty;
    cfg.duration_mins = duration_mins;
    cfg.applied_rule = applied_rule;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_MESH_PS_DUTY_CYCLE_SET;
    req->process = wifi_mesh_ps_duty_cycle_set_process;
    req->byte8 = 0;
    req->byte9 = 1;
    req->byte10 = 1;
    req->arg.ptr = NULL;
    req->extra.ptr = &cfg;

    return ieee80211_ioctl(req);
}

esp_err_t esp_mesh_get_network_duty_cycle(int *nwk_duty, int *duration_mins, int *dev_duty_type, int *applied_rule)
{
    struct ieee80211_ioctl_req *req;
    struct mesh_ps_duty_cycle cfg;
    int ret;

    if (!nwk_duty && !duration_mins && !dev_duty_type && !applied_rule)
        return ESP_OK;

    memset(&cfg, 0, sizeof(cfg));
    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_MESH_PS_DUTY_CYCLE_GET;
    req->process = wifi_mesh_ps_duty_cycle_get_process;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.ptr = NULL;
    req->extra.ptr = &cfg;
    ret = ieee80211_ioctl(req);
    if (ret)
        return ret;

    if (nwk_duty)
        *nwk_duty = cfg.network_duty;
    if (duration_mins)
        *duration_mins = cfg.duration_mins;
    if (dev_duty_type)
        *dev_duty_type = cfg.type;
    if (applied_rule)
        *applied_rule = cfg.applied_rule;

    return ESP_OK;
}

int esp_mesh_get_running_active_duty_cycle(void)
{
    struct ieee80211_ioctl_req *req;
    uint8_t duty = 0;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (req) {
        req->cmd = WIFI_IOCTL_MESH_PS_DUTY_CYCLE_GET;
        req->process = wifi_mesh_ps_duty_cycle_get_process;
        req->byte8 = 0;
        req->byte9 = 0;
        req->byte10 = 0;
        req->arg.ptr = &duty;
        req->extra.ptr = NULL;
        ieee80211_ioctl(req);
    }

    return duty;
}

esp_err_t esp_mesh_ps_get_ext_duty(void *ext)
{
    struct ieee80211_ioctl_req *req;

    if (!ext)
        return ESP_ERR_INVALID_ARG;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_MESH_PS_DUTY_EXT_GET;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.ptr = ext;
    req->process = wifi_mesh_ps_duty_ext_get_process;

    return ieee80211_ioctl(req);
}

esp_err_t esp_mesh_ps_duty_signaling(int fwd_times)
{
    static uint32_t token;
    struct ieee80211_ioctl_req *req;

    token++;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_MESH_ACT_DUTY_SIGNALING;
    req->process = wifi_mesh_act_duty_signaling_process;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = fwd_times + 1;
    req->arg.value = token;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_set_non_mesh_connections(int num)
{
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_AP];

    if (vap && vap->iv_aid_node[0])
        vap->iv_aid_node[0]->ni_non_mesh_connections = num;

    return ESP_OK;
}

esp_err_t esp_wifi_set_band(wifi_band_t band)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    if (band != WIFI_BAND_2G && band != WIFI_BAND_5G)
        return ESP_ERR_INVALID_ARG;

    if (g_wifi_nvs->band_mode == WIFI_BAND_MODE_2G_ONLY) {
        if (band == WIFI_BAND_5G)
            return ESP_ERR_INVALID_ARG;
    } else if (g_wifi_nvs->band_mode == WIFI_BAND_MODE_5G_ONLY) {
        if (band == WIFI_BAND_2G)
            return ESP_ERR_INVALID_ARG;
    }

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_set_band_process;
    req->cmd = WIFI_IOCTL_SET_BAND;
    req->byte8 = band;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_get_band(wifi_band_t *band)
{
    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (!band)
        return ESP_ERR_INVALID_ARG;

    wifi_api_lock();
    *band = chm_get_current_band();
    wifi_api_unlock();

    return ESP_OK;
}

esp_err_t esp_wifi_set_band_mode(wifi_band_mode_t band_mode)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    if (band_mode < WIFI_BAND_MODE_2G_ONLY || band_mode > WIFI_BAND_MODE_AUTO) {
        WIFI_LOGE(68, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0), "Can not support band mode %d", band_mode);
        return ESP_ERR_INVALID_ARG;
    }

    if (band_mode & WIFI_BAND_MODE_5G_ONLY) {
        WIFI_LOGE(69, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0), "This chip only support 2.4G band mode");
        return ESP_ERR_INVALID_ARG;
    }

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_set_band_mode_process;
    req->cmd = WIFI_IOCTL_SET_BAND_MODE;
    req->byte8 = band_mode;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_get_band_mode(wifi_band_mode_t *band_mode)
{
    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (!band_mode)
        return ESP_ERR_INVALID_ARG;

    wifi_api_lock();
    *band_mode = g_wifi_nvs->band_mode;
    wifi_api_unlock();

    return ESP_OK;
}

esp_err_t esp_wifi_enable_bsscolor_collision_detection(wifi_interface_t ifx, bool enable)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    if (ifx != WIFI_IF_STA)
        return ESP_ERR_WIFI_IF;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_enable_bss_color_collision_detection_process;
    req->cmd = WIFI_IOCTL_ENABLE_BSS_COLOR_COLLISION_DETECTION;
    req->byte8 = ifx;
    req->byte9 = enable;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_get_csi_config(wifi_csi_config_t *config)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT && !g_ic.ic_promis)
        return ESP_ERR_WIFI_NOT_STARTED;

    if (!config)
        return ESP_ERR_INVALID_ARG;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_CSI_GET_CONFIG;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->extra.ptr = config;
    req->process = wifi_csi_get_config;
    req->arg.value = 0;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_cert_set_mcs(int value)
{
    struct ieee80211_ioctl_req *req;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT) {
        esp_wifi_cert_tx_mcs = value;
        return ESP_OK;
    }

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_cert_set_tx_mcs_process;
    req->cmd = WIFI_IOCTL_CERT_SET_TX_MCS;
    req->byte8 = value;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_cert_set_bcc(int value)
{
    struct ieee80211_ioctl_req *req;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT) {
        esp_wifi_cert_tx_bcc = value;
        return ESP_OK;
    }

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_cert_set_tx_bcc_process;
    req->cmd = WIFI_IOCTL_CERT_SET_TX_BCC;
    req->byte8 = value;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_cert_set_ltf(float value)
{
    struct ieee80211_ioctl_req *req;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT) {
        esp_wifi_cert_tx_ltf = value / 3.2;
        return ESP_OK;
    }

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_cert_set_tx_ltf_process;
    req->cmd = WIFI_IOCTL_CERT_SET_TX_LTF;
    req->byte8 = value * 10;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_cert_set_gi(float value)
{
    struct ieee80211_ioctl_req *req;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT) {
        esp_wifi_cert_tx_gi = value / 0.8;
        return ESP_OK;
    }

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_cert_set_tx_gi_process;
    req->cmd = WIFI_IOCTL_CERT_SET_TX_GI;
    req->byte8 = value * 10;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_cert_set_nss(int value)
{
    struct ieee80211_ioctl_req *req;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT) {
        esp_wifi_cert_tx_nss = value;
        return ESP_OK;
    }

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_cert_set_tx_nss_process;
    req->cmd = WIFI_IOCTL_CERT_SET_TX_NSS;
    req->byte8 = value;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_cert_set_ersu(int value)
{
    struct ieee80211_ioctl_req *req;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT) {
        esp_wifi_cert_tx_ersu = value;
        return ESP_OK;
    }

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_cert_set_tx_ersu_process;
    req->cmd = WIFI_IOCTL_CERT_SET_TX_ERSU;
    req->byte8 = value;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_internal_set_cmw500_stbc_rx_test(bool enable)
{
    g_esp_wifi_cmw500_stbc_rx_test_enabled = enable;
    if (enable)
        WIFI_LOGW(70, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0),
                  "Enable sta RX STBC test with CMW500(AP), excluding sta 11b rates");

    return ESP_OK;
}

esp_err_t esp_wifi_cert_powersave(bool enable)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_cert_set_power_save_process;
    req->cmd = WIFI_IOCTL_CERT_SET_POWER_SAVE;
    req->byte8 = enable;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_sta_itwt_teardown(int flow_id)
{
    struct ieee80211_ioctl_req *req;
    struct ieee80211vap *vap;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    vap = g_ic.ic_vap[WIFI_IF_STA];
    if (!vap)
        return ESP_ERR_WIFI_CONN;

    if (!vap->iv_bss)
        return ESP_ERR_WIFI_NOT_ASSOC;

    if (flow_id < 0 || flow_id > FLOW_ID_ALL) {
        WIFI_LOGE(80, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1),
                  "(itwt)teardown, expect FLOW_ID_ALL or [0, 7], invalid flow_id:%d", flow_id);
        return ESP_ERR_INVALID_ARG;
    }

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_sta_itwt_teardown_process;
    req->cmd = WIFI_IOCTL_STA_ITWT_TEARDOWN;
    req->byte8 = flow_id;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_sta_itwt_get_flow_id_status(int *flow_id_bitmap)
{
    struct ieee80211_ioctl_req *req;
    struct ieee80211vap *vap;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    vap = g_ic.ic_vap[WIFI_IF_STA];
    if (!vap)
        return ESP_ERR_WIFI_CONN;

    if (!vap->iv_bss)
        return ESP_ERR_WIFI_NOT_ASSOC;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_STA_ITWT_GET_FLOW_ID_STATUS;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.ptr = flow_id_bitmap;
    req->process = wifi_sta_itwt_get_flow_id_status_process;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_sta_itwt_send_probe_req(int timeout_ms)
{
    struct ieee80211_ioctl_req *req;
    struct ieee80211vap *vap;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    vap = g_ic.ic_vap[WIFI_IF_STA];
    if (!vap)
        return ESP_ERR_WIFI_CONN;

    if (!vap->iv_bss)
        return ESP_ERR_WIFI_NOT_ASSOC;

    if (!vap->iv_bss->byte908) {
        WIFI_LOGE(81, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1), "(itwt)not setup");
        return ESP_FAIL;
    }

    vap->iv_itwt_probe_time = hal_now();

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_STA_ITWT_SEND_PROBE_REQ;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.value = timeout_ms;
    req->process = wifi_sta_itwt_send_probe_req_process;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_sta_itwt_set_target_wake_time_offset(int offset_us)
{
    struct ieee80211_ioctl_req *req;
    struct ieee80211vap *vap;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    vap = g_ic.ic_vap[WIFI_IF_STA];
    if (!vap)
        return ESP_ERR_WIFI_CONN;

    if (!vap->iv_bss)
        return ESP_ERR_WIFI_NOT_ASSOC;

    if (offset_us < 0 || offset_us > 102400) {
        WIFI_LOGE(82, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1), "(itwt)expect [0, 102400]us, offset_us:%d",
                  offset_us);
        return ESP_ERR_INVALID_ARG;
    }

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_STA_ITWT_SET_TARGET_WAKE_TIME_OFFSET;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.value = offset_us;
    req->process = wifi_sta_itwt_set_target_wake_time_offset_process;

    return ieee80211_ioctl(req);
}

esp_err_t wifi_sta_itwt_suspend(int flow_id, int next_twt_size, int type, uint32_t suspend_time_ms)
{
    struct ieee80211_ioctl_req *req;

    if (next_twt_size < 0 || next_twt_size > 3) {
        WIFI_LOGE(83, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1), "(itwt)expect [0, 3], invalid next_twt_size:%d",
                  next_twt_size);
        return ESP_ERR_INVALID_ARG;
    }

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_STA_ITWT_SUSPEND;
    req->process = wifi_sta_itwt_suspend_process;
    req->byte8 = flow_id;
    req->byte9 = next_twt_size;
    req->byte10 = type;
    req->arg.value = suspend_time_ms;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_sta_itwt_suspend(int flow_id, int suspend_time_ms)
{
    struct ieee80211vap *vap;
    bool all;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    vap = g_ic.ic_vap[WIFI_IF_STA];
    if (!vap)
        return ESP_ERR_WIFI_CONN;

    if (!vap->iv_bss)
        return ESP_ERR_WIFI_NOT_ASSOC;

    if (vap->iv_bss->byte1112) {
        WIFI_LOGE(84, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1),
                  "Connected AP does not support the reception of TWT Information frames\n");
        return ESP_ERR_NOT_SUPPORTED;
    }

    if (flow_id < 0 || flow_id > FLOW_ID_ALL) {
        WIFI_LOGE(85, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1),
                  "(itwt)suspend, expect FLOW_ID_ALL or [0, 7], invalid flow_id:%d", flow_id);
        return ESP_ERR_INVALID_ARG;
    }

    if (suspend_time_ms < 0) {
        WIFI_LOGE(86, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1), "(itwt)invalid suspend_time_ms:%d",
                  suspend_time_ms);
        return ESP_ERR_INVALID_ARG;
    }

    all = flow_id == FLOW_ID_ALL;

    return wifi_sta_itwt_suspend(flow_id, suspend_time_ms ? 3 : 0, all, suspend_time_ms);
}

esp_err_t esp_wifi_sta_btwt_setup(void *config)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    if (!config)
        return ESP_ERR_INVALID_ARG;

    if (!g_ic.ic_vap[WIFI_IF_STA])
        return ESP_ERR_WIFI_CONN;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_STA_BTWT_SETUP;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.ptr = config;
    req->process = wifi_sta_btwt_setup_process;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_sta_btwt_teardown(uint8_t btwt_id)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    if (btwt_id > 32) {
        WIFI_LOGW(87, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1), "(btwt)teardown, expect [0, 32], invalid btwt_id:%d",
                  btwt_id);
        return ESP_ERR_INVALID_ARG;
    }

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_sta_btwt_teardown_process;
    req->cmd = WIFI_IOCTL_STA_BTWT_TEARDOWN;
    req->byte8 = btwt_id;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_sta_get_btwt_num(uint8_t *btwt_number)
{
    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    if (!btwt_number)
        return ESP_ERR_INVALID_ARG;

    wifi_api_lock();
    *btwt_number = wifi_sta_get_btwt_num();
    wifi_api_unlock();

    return ESP_OK;
}

esp_err_t esp_wifi_sta_btwt_get_info(uint8_t btwt_number, void *btwt_info)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    if (!btwt_number || !btwt_info)
        return ESP_ERR_INVALID_ARG;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_STA_BTWT_GET_INFO;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = btwt_number;
    req->arg.ptr = btwt_info;
    req->process = wifi_sta_btwt_get_info_process;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_set_htc_omc(const void *om)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    if (!om)
        return ESP_ERR_INVALID_ARG;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req) + 4);
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_SET_HTC_OMC;
    req->process = wifi_set_htc_omc_process;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.value = 0;
    memcpy(&req->extra, om, 4);

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_enable_rx_statistics(uint8_t type, bool enable)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_set_rx_statistics_process;
    req->cmd = WIFI_IOCTL_SET_RX_STATISTICS;
    req->byte8 = type;
    req->byte9 = enable;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_get_rx_statistics(uint8_t type, void *stats)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_GET_RX_STATISTICS;
    req->byte8 = type;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.ptr = stats;
    req->process = wifi_get_rx_statistics_process;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_clr_rx_statistics(uint8_t type)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_clr_rx_statistics_process;
    req->cmd = WIFI_IOCTL_CLR_RX_STATISTICS;
    req->byte8 = type;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_get_rx_mu_statistics(void *stats)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_GET_RX_MU_STATISTICS;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.ptr = stats;
    req->process = wifi_get_rx_mu_statistics_process;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_clr_rx_mu_statistics(void)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_clr_rx_mu_statistics_process;
    req->cmd = WIFI_IOCTL_CLR_RX_MU_STATISTICS;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_enable_tx_statistics(uint8_t type, bool enable)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_set_tx_statistics_process;
    req->cmd = WIFI_IOCTL_SET_TX_STATISTICS;
    req->byte8 = type;
    req->byte9 = enable;

    return ieee80211_ioctl(req);
}

uint8_t esp_wifi_get_tx_statistics_ena_acibitmap(void)
{
    return esp_test_tx_statistics_aci_bitmap;
}

esp_err_t esp_wifi_get_tx_tb_statistics(uint8_t type, void *stats)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_GET_TX_TB_STATISTICS;
    req->byte8 = type;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.ptr = stats;
    req->process = wifi_get_tx_tb_statistics_process;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_clr_tx_tb_statistics(uint8_t type)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_clr_tx_tb_statistics_process;
    req->cmd = WIFI_IOCTL_CLR_TX_TB_STATISTICS;
    req->byte8 = type;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_get_tx_statistics(uint8_t aci, void *tx_stats, void *tx_fail)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_GET_TX_STATISTICS;
    req->byte8 = aci;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.ptr = tx_stats;
    req->extra.ptr = tx_fail;
    req->process = wifi_get_tx_statistics_process;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_clr_tx_statistics(uint8_t type)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_clr_tx_statistics_process;
    req->cmd = WIFI_IOCTL_CLR_TX_STATISTICS;
    req->byte8 = type;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_softap_add_color_change_announcement(uint8_t color)
{
    struct ieee80211_ioctl_req *req;

    if (color > 63)
        return ESP_ERR_INVALID_ARG;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_softap_add_color_change_announcement_process;
    req->cmd = WIFI_IOCTL_SOFTAP_ADD_COLOR_CHANGE_ANNOUNCEMENT;
    req->byte8 = color;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_sta_reset_muedca_timer(uint8_t aci_bitmap)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    if (!WIFI_MODE_HAS_STA(g_wifi_nvs->mode))
        return ESP_ERR_INVALID_STATE;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_sta_reset_muedca_timer_process;
    req->cmd = WIFI_IOCTL_STA_RESET_MUEDCA_TIMER;
    req->byte8 = aci_bitmap;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_sta_set_bss_color_collision_detection(bool enable, uint8_t threshold)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    if (!WIFI_MODE_HAS_STA(g_wifi_nvs->mode))
        return ESP_ERR_INVALID_STATE;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->process = wifi_sta_set_bss_color_collision_detection_process;
    req->cmd = WIFI_IOCTL_STA_SET_BSS_COLOR_COLLISION_DETECTION;
    req->byte8 = enable;
    req->byte9 = threshold;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_sta_twt_config(void *config)
{
    struct ieee80211_ioctl_req *req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));

    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_STA_TWT_CONFIG;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.ptr = config;
    req->process = wifi_sta_twt_config_process;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_set_dynamic_cs(bool enabled)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (req) {
        req->process = wifi_set_dynamic_cs_process;
        req->cmd = WIFI_IOCTL_SET_DYNAMIC_CS;
        req->byte8 = enabled;
        ieee80211_ioctl(req);
    }

    return ESP_OK;
}

bool esp_wifi_eb_tx_status_success_internal(void *eb)
{
    struct esf_buf *buf = eb;

    if (!wifi_init_completed())
        return true;

    if (!buf)
        return false;

    return buf->txinfo->byte19 == 1;
}

uint32_t esp_wifi_internal_get_mac_clock_time(void)
{
    return WIFI_PWR_NOW_REG;
}

esp_err_t esp_wifi_register_80211_tx_cb(esp_wifi_80211_tx_done_cb_t cb)
{
    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    g_ic.ic_80211_tx_cb = cb;

    return ESP_OK;
}

uint32_t esp_wifi_get_eb_data_len(void *eb_buf)
{
    struct esf_buf *eb = eb_buf;

    if (!eb)
        return 0;

    return eb->payload_len + eb->prefix_len;
}

uint8_t *esp_wifi_get_eb_data(void *eb_buf)
{
    struct esf_buf *eb = eb_buf;

    if (!eb)
        return NULL;

    return (uint8_t *)eb->desc->buf;
}

esp_err_t esp_wifi_internal_set_partial_ru_max_tx_pwr(uint8_t type, int8_t power)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (req) {
        req->process = wifi_set_partial_ru_max_txpwr_process;
        req->cmd = WIFI_IOCTL_SET_PARTIAL_RU_MAX_TXPWR;
        req->byte8 = type;
        req->byte9 = power;
        ieee80211_ioctl(req);
    }

    return ESP_OK;
}

esp_err_t esp_wifi_internal_get_partial_ru_max_tx_pwr(uint8_t type, int8_t *power)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (req) {
        req->cmd = WIFI_IOCTL_GET_PARTIAL_RU_MAX_TXPWR;
        req->process = wifi_get_partial_ru_max_txpwr_process;
        req->byte8 = type;
        req->byte9 = 0;
        req->byte10 = 0;
        req->arg.ptr = power;
        ieee80211_ioctl(req);
    }

    return ESP_OK;
}

__attribute__((weak)) void wifi_assert(bool expr, const char *file, const char *func, int line)
{
    if (expr)
        return;

    WIFI_LOGE(88, 4, WIFI_LOG_SUBMODULE(0), "%s %s %u\n", file, func, line);
    while (1)
        __asm__ __volatile__("nop");
}

void wifi_set_default_ssid(void);
int ieee80211_regdomain_check_ap_channel(uint8_t chan);
uint8_t ieee80211_regdomain_ap_min_chan(uint8_t band);

static int wifi_station_get_config_local(wifi_sta_config_t *config)
{
    struct wifi_nvs *nvs;
    wifi_sae_pwe_method_t sae;

    if (config == NULL)
        return ESP_ERR_INVALID_ARG;
    wifi_api_lock();
    nvs = wifi_nvs_get();
    if (nvs == NULL) {
        wifi_api_unlock();
        return ESP_ERR_WIFI_NVS;
    }
    if (nvs->sta_ssid.len == -1) {
        memset(&nvs->sta_ssid, 0, sizeof(nvs->sta_ssid));
        memset(nvs->sta_password, 0, sizeof(config->password));
    }
    memcpy(config->ssid, nvs->sta_ssid.ssid, sizeof(config->ssid));
    memcpy(config->password, nvs->sta_password, sizeof(config->password));
    config->scan_method = nvs->sta_scan_method;
    memcpy(&config->bssid_set, &nvs->sta_bssid_set, sizeof(config->bssid_set));
    memcpy(config->bssid, nvs->sta_bssid, sizeof(config->bssid));
    config->channel = nvs->sta_channel;
    config->listen_interval = nvs->sta_listen_interval;
    config->sort_method = nvs->sta_sort_method;
    config->threshold.authmode = nvs->sta_minauth;
    config->threshold.rssi = nvs->sta_minrssi;
    config->pmf_cfg.capable = nvs->sta_pmf_capable;
    config->pmf_cfg.required = nvs->sta_pmf_required;
    config->rm_enabled = nvs->sta_rrm_enabled;
    config->btm_enabled = nvs->sta_btm_enabled;
    config->mbo_enabled = nvs->sta_mbo_enabled;
    config->he_dcm_set = g_wifi_nvs->sta_he_dcm;
    config->he_dcm_max_constellation_tx = g_wifi_nvs->byte1098;
    config->he_dcm_max_constellation_rx = g_wifi_nvs->byte1099;
    config->he_mcs9_enabled = g_wifi_nvs->he_mcs9;
    config->he_su_beamformee_disabled = g_wifi_nvs->su_bmfmee_disabled;
    config->he_trig_su_bmforming_feedback_disabled = g_wifi_nvs->byte1102;
    config->he_trig_mu_bmforming_partial_feedback_disabled = g_wifi_nvs->byte1103;
    config->he_trig_cqi_feedback_disabled = g_wifi_nvs->byte1104;
    config->ft_enabled = nvs->sta_ft;
    config->owe_enabled = nvs->sta_owe;
    config->failure_retry_cnt = nvs->sta_bss_retry;
    config->transition_disable = nvs->sta_transition_disable;
    config->disable_wpa3_compatible_mode = nvs->sta_wpa3_com_d;
    sae = WPA3_SAE_PWE_HUNT_AND_PECK;
    if (nvs->sta_sae_h2e != 0) {
        sae = WPA3_SAE_PWE_BOTH;
        if (nvs->sta_sae_h2e == 1)
            sae = WPA3_SAE_PWE_HASH_TO_ELEMENT;
    }
    config->sae_pwe_h2e = sae;
    config->sae_pk_mode = nvs->sta_sae_pk_mode;
    memcpy(config->sae_h2e_identifier, nvs->sta_sae_h2e_id, sizeof(config->sae_h2e_identifier));
    if (g_ic.ic_mesh != NULL)
        config->channel = nvs->sta_channel;
    wifi_api_unlock();
    return ESP_OK;
}

esp_err_t wifi_softap_get_config(wifi_ap_config_t *config)
{
    struct wifi_nvs *nvs;
    wifi_sae_pwe_method_t sae;

    if (config == NULL)
        return ESP_ERR_INVALID_ARG;
    wifi_api_lock();
    nvs = wifi_nvs_get();
    if (nvs == NULL) {
        wifi_api_unlock();
        return ESP_ERR_WIFI_NVS;
    }
    config->authmode = nvs->ap_authmode;
    if (nvs->ap_ssid.len == 0 || nvs->ap_ssid.len == -1)
        wifi_set_default_ssid();
    memcpy(config->ssid, nvs->ap_ssid.ssid, sizeof(config->ssid));
    memcpy(config->password, nvs->ap_password, sizeof(config->password));
    config->gtk_rekey_interval = nvs->ap_gtk_rekey;
    config->sae_ext = nvs->ap_sae_ext;
    config->ssid_len = nvs->ap_ssid.len >= 1 && nvs->ap_ssid.len <= 32 ? nvs->ap_ssid.len : 0;
    if (!ieee80211_regdomain_check_ap_channel(nvs->ap_channel))
        config->channel = ieee80211_regdomain_ap_min_chan(WIFI_BAND_2G);
    else
        config->channel = nvs->ap_channel;
    config->ssid_hidden = nvs->ap_hidden <= 1 ? nvs->ap_hidden : 0;
    config->max_connection = nvs->ap_max_connection > wifi_softap_max_support_num() ?
                             wifi_softap_max_support_num() : nvs->ap_max_connection;
    config->beacon_interval = (uint16_t)(nvs->beacon_interval - 100) <= 59900 ? nvs->beacon_interval : 100;
    config->pairwise_cipher = nvs->ap_pairwise_cipher;
    config->csa_count = nvs->ap_csa_count;
    config->dtim_period = nvs->ap_dtim_period;
    config->ftm_responder = nvs->ap_ftm_responder;
    config->pmf_cfg.capable = nvs->ap_pmf_capable;
    config->pmf_cfg.required = nvs->ap_pmf_required;
    sae = WPA3_SAE_PWE_HUNT_AND_PECK;
    if (nvs->ap_sae_h2e != 0) {
        sae = WPA3_SAE_PWE_BOTH;
        if (nvs->ap_sae_h2e == 1)
            sae = WPA3_SAE_PWE_HASH_TO_ELEMENT;
    }
    config->sae_pwe_h2e = sae;
    config->bss_max_idle_cfg.period = nvs->ap_bss_max_idle;
    config->bss_max_idle_cfg.protected_keep_alive = nvs->ap_protected_keep_alive;
    config->transition_disable = nvs->ap_transition_disable;
    config->wpa3_compatible_mode = nvs->ap_wpa3_com;
    wifi_api_unlock();
    return ESP_OK;
}

bool is_twt_id_exist(uint16_t id);
bool is_twt_fid_setup_full(void);
int wifi_sta_itwt_setup_process(struct ieee80211_ioctl_req *req);

esp_err_t esp_wifi_sta_itwt_setup(wifi_itwt_setup_config_t *config)
{
    struct ieee80211vap *vap;
    struct ieee80211_node *node;
    struct ieee80211_ioctl_req *req;
    uint32_t duration;
    uint64_t interval;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;
    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return ESP_ERR_WIFI_NOT_STARTED;
    if (config == NULL)
        return ESP_ERR_INVALID_ARG;
    vap = g_ic.ic_vap[WIFI_IF_STA];
    if (vap == NULL)
        return ESP_ERR_WIFI_CONN;
    node = vap->iv_bss;
    if (node == NULL)
        return ESP_ERR_WIFI_NOT_ASSOC;
    if (!node->ni_he_extcap.twt_responder && !(node->ni_hecap[3] & 4)) {
        WIFI_LOGE(71, 1, 2, "Connected AP does not support setup individual TWT agreement\n");
        return ESP_ERR_NOT_SUPPORTED;
    }
    if (config->setup_cmd > TWT_DEMAND) {
        WIFI_LOGE(72, 1, 2, "(itwt)expect TWT_REQUEST, TWT_SUGGEST or TWT_DEMAND, invalid setup command:%d", config->setup_cmd);
        return ESP_ERR_INVALID_ARG;
    }
    if (config->min_wake_dura == 0) {
        WIFI_LOGE(73, 1, 2, "(itwt)expect [1, 255], invalid min_wake_dura:%d", config->min_wake_dura);
        return ESP_ERR_INVALID_ARG;
    }
    if (config->wake_invl_mant == 0) {
        WIFI_LOGE(74, 1, 2, "(itwt)expect [1, 65535], wake_invl_mant:%d", config->wake_invl_mant);
        return ESP_ERR_INVALID_ARG;
    }
    duration = config->min_wake_dura << (config->wake_duration_unit ? 10 : 8);
    interval = (uint64_t)config->wake_invl_mant << config->wake_invl_expn;
    if (interval < duration + 10000) {
        WIFI_LOGE(75, 1, 2, "(itwt)expect TWT SP(%lld) exceeds WD(%d) 10ms ", interval, duration);
        return ESP_ERR_INVALID_ARG;
    }
    if (config->timeout_time_ms < 100) {
        WIFI_LOGE(76, 1, 2, "(itwt)expect [100, 65535], timeout_time_ms:%d", config->timeout_time_ms);
        return ESP_ERR_INVALID_ARG;
    }
    if (config->twt_id > 32767) {
        WIFI_LOGE(77, 1, 2, "(itwt)expect [0, 32767], twt id:%d", config->twt_id);
        return ESP_ERR_INVALID_ARG;
    }
    if (is_twt_id_exist(config->twt_id)) {
        WIFI_LOGE(78, 1, 2, "(itwt)twt id:%d is already exist, please change to another value", config->twt_id);
        return ESP_ERR_INVALID_ARG;
    }
    if (is_twt_fid_setup_full()) {
        WIFI_LOGE(79, 1, 2, "(itwt)support at most 8 TWT agreements");
        return ESP_ERR_WIFI_TWT_FULL;
    }
    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (req == NULL)
        return ESP_ERR_NO_MEM;
    req->cmd = WIFI_IOCTL_STA_ITWT_SETUP;
    req->byte8 = 0;
    req->byte9 = 0;
    req->byte10 = 0;
    req->arg.ptr = config;
    req->process = wifi_sta_itwt_setup_process;
    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_get_protocols(wifi_interface_t ifx, wifi_protocols_t *protocols)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (ifx >= WIFI_IF_MAX)
        return ESP_ERR_WIFI_IF;

    if (!protocols)
        return ESP_ERR_INVALID_ARG;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_GET_PROTOCOLS;
    req->process = wifi_get_protocols_process;
    struct wifi_nvs *nvs = g_wifi_nvs;

    req->byte8 = ifx;
    req->byte9 = 0;
    req->byte10 = 0;
    uint32_t bands = nvs->band_mode;

    uintptr_t two_g = bands & WIFI_BAND_MODE_2G_ONLY;

    if (two_g)
        two_g = (uintptr_t)&protocols->ghz_2g;
    req->arg.value = two_g;
    uintptr_t five_g = bands & WIFI_BAND_MODE_5G_ONLY;

    if (five_g)
        five_g = (uintptr_t)&protocols->ghz_5g;
    req->extra.value = five_g;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_get_bandwidths(wifi_interface_t ifx, wifi_bandwidths_t *bw)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (ifx >= WIFI_IF_MAX)
        return ESP_ERR_WIFI_IF;

    if (!bw)
        return ESP_ERR_INVALID_ARG;

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_GET_BW;
    req->process = wifi_get_bw_process;
    struct wifi_nvs *nvs = g_wifi_nvs;

    req->byte8 = ifx;
    req->byte9 = 0;
    req->byte10 = 0;
    uint32_t bands = nvs->band_mode;
    uintptr_t two_g = bands & WIFI_BAND_MODE_2G_ONLY;

    if (two_g)
        two_g = (uintptr_t)&bw->ghz_2g;
    req->arg.value = two_g;
    uintptr_t five_g = bands & WIFI_BAND_MODE_5G_ONLY;

    if (five_g)
        five_g = (uintptr_t)&bw->ghz_5g;
    req->extra.value = five_g;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_get_bandwidth(wifi_interface_t ifx, wifi_bandwidth_t *bw)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (ifx >= WIFI_IF_MAX)
        return ESP_ERR_WIFI_IF;

    if (!bw)
        return ESP_ERR_INVALID_ARG;

    if (g_wifi_nvs->band_mode == WIFI_BAND_MODE_AUTO) {
        WIFI_LOGE(58, WIFI_LOG_MODULE_WIFI, 3, "can not get wifi bandwidth under WiFi band mode WIFI_BAND_MODE_AUTO, "
                  "please use esp_wifi_get_bandwidths instead");
        return ESP_ERR_NOT_SUPPORTED;
    }

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_GET_BW;
    req->process = wifi_get_bw_process;
    struct wifi_nvs *nvs = g_wifi_nvs;

    req->byte8 = ifx;
    req->byte9 = 0;
    req->byte10 = 0;
    uint32_t bands = nvs->band_mode;

    uintptr_t two_g = 0;

    if (bands == WIFI_BAND_MODE_2G_ONLY)
        two_g = (uintptr_t)bw;
    req->arg.value = two_g;
    uintptr_t five_g = 0;

    if (bands == WIFI_BAND_MODE_5G_ONLY)
        five_g = (uintptr_t)bw;
    req->extra.value = five_g;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_get_protocol(wifi_interface_t ifx, uint8_t *protocol_bitmap)
{
    struct ieee80211_ioctl_req *req;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (ifx >= WIFI_IF_MAX)
        return ESP_ERR_WIFI_IF;

    if (!protocol_bitmap)
        return ESP_ERR_INVALID_ARG;

    if (g_wifi_nvs->band_mode == WIFI_BAND_MODE_AUTO) {
        WIFI_LOGE(26, WIFI_LOG_MODULE_WIFI, 3, "can not get wifi protocol under WiFi band mode WIFI_BAND_MODE_AUTO, "
                  "please use esp_wifi_get_protocols instead");
        return ESP_ERR_NOT_SUPPORTED;
    }

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_GET_PROTOCOL;
    req->process = wifi_get_protocol_process;
    struct wifi_nvs *nvs = g_wifi_nvs;

    req->byte8 = ifx;
    req->byte9 = 0;
    req->byte10 = 0;
    uint32_t bands = nvs->band_mode;

    uintptr_t two_g = 0;

    if (bands == WIFI_BAND_MODE_2G_ONLY)
        two_g = (uintptr_t)protocol_bitmap;
    req->arg.value = two_g;
    uintptr_t five_g = 0;

    if (bands == WIFI_BAND_MODE_5G_ONLY)
        five_g = (uintptr_t)protocol_bitmap;
    req->extra.value = five_g;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_set_protocol(wifi_interface_t ifx, uint8_t protocol_bitmap)
{
    struct ieee80211_ioctl_req *req;
    uint8_t lr = protocol_bitmap & (WIFI_PROTOCOL_11A | WIFI_PROTOCOL_11AC);
    uint8_t phymode = 0;

    if (lr) {
        WIFI_LOGE(24, WIFI_LOG_MODULE_WIFI, 3, "this chip do not support 5G, please use 2G protocol");
        return ESP_ERR_INVALID_ARG;
    }

    if (g_osi_funcs_p->_wifi_disable_ac_ax() && (protocol_bitmap & WIFI_PROTOCOL_11AX)) {
        WIFI_LOGE(25, WIFI_LOG_MODULE_WIFI, 3, "can not set wifi ptorocol 11ac/11ax when 11ac/11ax is disabled");
        return ESP_ERR_INVALID_ARG;
    }

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (ifx >= WIFI_IF_MAX)
        return ESP_ERR_WIFI_IF;

    if (g_wifi_nvs->band_mode == WIFI_BAND_MODE_2G_ONLY) {
        switch (protocol_bitmap) {
        case WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N:
        case WIFI_PROTOCOL_LR | WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N:
            phymode = 3;
            break;
        case WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G:
        case WIFI_PROTOCOL_LR | WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G:
            phymode = 2;
            break;
        case WIFI_PROTOCOL_11B:
        case WIFI_PROTOCOL_LR | WIFI_PROTOCOL_11B:
            phymode = 1;
            break;
        case WIFI_PROTOCOL_LR:
            phymode = 4;
            break;
        case WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N | WIFI_PROTOCOL_11AX:
        case WIFI_PROTOCOL_LR | WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N | WIFI_PROTOCOL_11AX:
            phymode = 7;
            break;
        default:
            return ESP_ERR_INVALID_ARG;
        }

        lr = (protocol_bitmap & WIFI_PROTOCOL_LR) != 0;
    }

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_SET_PROTOCOL;
    req->byte8 = ifx;
    req->byte9 = phymode;
    req->byte10 = lr;
    req->process = wifi_set_protocol_process;
    req->arg.value = 0;

    return ieee80211_ioctl(req);
}

esp_err_t esp_wifi_set_protocols(wifi_interface_t ifx, wifi_protocols_t *protocols)
{
    struct ieee80211_ioctl_req *req;
    uint8_t lr = 0;
    uint8_t phymode_2g = IEEE80211_PHYMODE_AUTO;

    if (!wifi_init_completed())
        return ESP_ERR_WIFI_NOT_INIT;

    if (ifx >= WIFI_IF_MAX)
        return ESP_ERR_WIFI_IF;

    if (!protocols)
        return ESP_ERR_INVALID_ARG;

    if (protocols->ghz_5g) {
        WIFI_LOGE(27, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0) | WIFI_LOG_SUBMODULE(1),
                  "5G is not supported, can not set wifi protocol of 5G band");
        return ESP_ERR_NOT_SUPPORTED;
    }

    if (!protocols->ghz_2g) {
        WIFI_LOGE(28, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0) | WIFI_LOG_SUBMODULE(1),
                  "invalid wifi protocol bitmap");
        return ESP_ERR_INVALID_ARG;
    }

    if (g_wifi_nvs->band_mode & WIFI_BAND_MODE_2G_ONLY) {
        uint32_t invalid = protocols->ghz_2g & (WIFI_PROTOCOL_11A | WIFI_PROTOCOL_11AC);

        if (!invalid)
            invalid = protocols->ghz_2g & ~(WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N |
                                           WIFI_PROTOCOL_LR | WIFI_PROTOCOL_11A | WIFI_PROTOCOL_11AC | WIFI_PROTOCOL_11AX);
        if (invalid) {
            WIFI_LOGE(31, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0) | WIFI_LOG_SUBMODULE(1),
                      "2g: invalid wifi protocol bitmap:0x%x", protocols->ghz_2g);
            return ESP_ERR_INVALID_ARG;
        }
    }

    bool disable_ac_ax = g_osi_funcs_p->_wifi_disable_ac_ax();
    uint16_t two_g = protocols->ghz_2g;

    if (disable_ac_ax && (two_g & WIFI_PROTOCOL_11AX)) {
        WIFI_LOGE(32, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0) | WIFI_LOG_SUBMODULE(1),
                  "can not set wifi ptorocol 11ac/11ax when 11ac/11ax is disabled");
        return ESP_ERR_INVALID_ARG;
    }

    if (two_g && (g_wifi_nvs->band_mode & WIFI_BAND_MODE_2G_ONLY)) {
        if (two_g & WIFI_PROTOCOL_11AX)
            phymode_2g = IEEE80211_PHYMODE_11AX;
        else if (two_g & WIFI_PROTOCOL_11N)
            phymode_2g = IEEE80211_PHYMODE_11BGN;
        else if (two_g & WIFI_PROTOCOL_11G)
            phymode_2g = IEEE80211_PHYMODE_11BG;
        else if (two_g & WIFI_PROTOCOL_11B)
            phymode_2g = IEEE80211_PHYMODE_11B;
        else
            phymode_2g = two_g == WIFI_PROTOCOL_LR ? IEEE80211_PHYMODE_LR : IEEE80211_PHYMODE_AUTO;
        lr = !!(two_g & WIFI_PROTOCOL_LR);
    }

    uint16_t five_g = protocols->ghz_5g;
    uint8_t phymode_5g = IEEE80211_PHYMODE_AUTO;

    if (five_g && (g_wifi_nvs->band_mode & WIFI_BAND_MODE_5G_ONLY)) {
        if (five_g & WIFI_PROTOCOL_11AX)
            phymode_5g = IEEE80211_PHYMODE_11AX;
        else if (five_g & WIFI_PROTOCOL_11AC)
            phymode_5g = 6;
        else if (five_g & WIFI_PROTOCOL_11N)
            phymode_5g = IEEE80211_PHYMODE_11BGN;
        else if (five_g & WIFI_PROTOCOL_11A)
            phymode_5g = 5;
    }

    req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
    if (!req)
        return ESP_ERR_NO_MEM;

    req->cmd = WIFI_IOCTL_SET_PROTOCOL;
    req->byte8 = ifx;
    req->byte9 = phymode_2g;
    req->byte10 = lr;
    req->arg.value = phymode_5g;
    req->process = wifi_set_protocol_process;

    return ieee80211_ioctl(req);
}

int64_t esp_wifi_get_tsf_time(wifi_interface_t interface)
{
    struct ieee80211_ioctl_req *req;
    int64_t tsf_time = 0;

    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return 0;

    if (g_osi_funcs_p->_is_from_isr()) {
        struct ieee80211_ioctl_req local = {0};

        local.extra.ptr = &tsf_time;
        local.byte8 = interface;
        wifi_get_tsf_time_process(&local);
    } else {
        req = g_osi_funcs_p->_wifi_zalloc(sizeof(*req));
        if (req) {
            req->cmd = WIFI_IOCTL_GET_TSF_TIME;
            req->process = wifi_get_tsf_time_process;
            req->byte8 = interface;
            req->extra.ptr = &tsf_time;
            req->byte9 = 0;
            req->byte10 = 0;
            req->arg.value = 0;
            ieee80211_ioctl(req);
        }
    }

    return tsf_time;
}
