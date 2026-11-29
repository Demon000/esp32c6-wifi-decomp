#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "chm_types.h"
#include "esp_mesh_decls.h"
#include "ieee80211.h"
#include "misc_nvs.h"
#include "net80211_api.h"
#include "net80211_types.h"
#include "pp_types.h"
#include "scan_types.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"
#include "wifi_osi.h"

#define CNX_LOGE(n, format, ...) \
    WIFI_LOGE(n, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), format, ##__VA_ARGS__)

#define CNX_LOGW(n, format, ...) \
    WIFI_LOGW(n, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), format, ##__VA_ARGS__)

#define CNX_LOGD(n, format, ...) \
    WIFI_LOGD(n, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), format, ##__VA_ARGS__)

#define CNX_LOGI(n, format, ...) \
    WIFI_LOGI(n, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), format, ##__VA_ARGS__)

#define CNX_ASSERT_LOGE(n, format, ...) \
    WIFI_LOGE(n, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(11), format, ##__VA_ARGS__)

#define IEEE80211_NODE_AUTH 0x0001
#define IEEE80211_NODE_QOS 0x0002
#define IEEE80211_NODE_PWR_MGT 0x0010
#define IEEE80211_NODE_HT 0x0040
#define IEEE80211_NODE_HE 0x00200000

#define IEEE80211_F_WME 0x00002000

#define IEEE80211_FHT_HT 0x00080000
#define IEEE80211_FHT_USEHT40 0x01000000

#define IEEE80211_HTCAP_40INTOLERANT 0x4000

#define IEEE80211_ACTION_CAT_PUBLIC 4

#define WIFI_NVS_AP_CHANNEL 26

#define IEEE80211_CAPINFO_SHORT_SLOTTIME 0x0400

#define CNX_TIMER_SIG 7
#define CNX_TIMER_CSA 3
#define CNX_TIMER_PROBE_SEND 4
#define CNX_TIMER_BEACON 5
#define CNX_TIMER_HANDSHAKE 6
#define CNX_TIMER_AUTH 11
#define CNX_TIMER_ASSOC 13
#define CNX_TIMER_CONNECT_NEXT_AP 32

/* The mesh event 68 of cnx_node_join(), a station event with three more bytes. */
struct cnx_mesh_child_event {
    wifi_event_ap_staconnected_t sta;
    uint8_t byte8;
    uint8_t byte757;
    uint8_t byte758;
};

/* join_deny_flag bits. */
#define JOIN_DENY_TOOMANY_ENABLE 0x1
#define JOIN_DENY_TOOMANY 0x2
#define JOIN_DENY_STACONNECTED_EVENT 0x4

int ieee80211_timer_process(uint32_t sig, uint8_t type, void *arg);
struct chm_chan_info *chm_get_chan_info(uint8_t chan);
bool scan_update_scan_history(const uint8_t *ssid, uint8_t channel, uint8_t ssid_len, bool ftm_responder);
static int cnx_do_handoff(void);
static uint32_t cnx_connect_to_bss(struct ieee80211_node *ni);
static struct ieee80211_node *cnx_choose_rc(void);
int cnx_softap_csa(const struct chm_chan *chan, struct ieee80211_node *ni);
void cnx_remove_all_rc(void);
void cnx_add_to_blacklist(const uint8_t *bssid);
uint8_t *wifi_sta_get_prof_password(void);
void pm_coex_set_reconnect_policy(void);
void pm_wake_done(void);
bool pm_is_twt_start(void);
int ieee80211_setup_rateset(struct ieee80211_rateset *rs, const uint8_t *rates, const uint8_t *xrates, int flags);
int cnx_obss_scan(void);
void cnx_obss_scan_done_cb(void *arg, int status);
bool pm_is_open(void);
extern int g_mesh_init_ps_type;
extern volatile bool g_mesh_is_root;
void send_ap_probe(void);
extern ETSTimer sta_csa_timer;
extern const uint8_t ieee80211_ethbroadcast[IEEE80211_ADDR_LEN];
extern void *g_wifi_global_lock;
void ieee80211_ht_node_cleanup(struct ieee80211_node *ni);
void cnx_rc_update_state_metric(struct ieee80211_node *ni, int metric, int op);
void cnx_remove_rc(struct ieee80211_node *ni);
extern uint8_t g_mesh_self_organized;
void ieee80211_update_phy_country(void);
void ic_set_sta(unsigned int enable, struct ieee80211_node *ni);
int ieee80211_phy_type_get(struct ieee80211_node *ni);
void hal_he_set_mmss_and_aid(uint32_t n, int mmss, int aid, uint32_t ru);
void hal_he_set_packet_padding_us(uint8_t us);
void hal_he_bsr_init(void);
void ic_set_he_min_subframe_len_tab(uint8_t density);
void ic_set_he_rts_threshold_bytes_tab(uint16_t threshold, uint8_t arg);
void hal_he_disable_rts_threshold(void);
const char *spacing2str(int spacing);
const char *phytype2str(int type);
void scan_set_desChan(uint8_t chan);
uint8_t ieee80211_regdomain_min_chan(uint8_t band);
int scan_build_chan_list(uint32_t flags, uint8_t channel);
uint8_t scan_prefer_chan(const char *ssid);
extern struct scan_ctx *g_scan;
void scan_add_bssid(const uint8_t *bssid);
int scan_bitmap_to_channel_list(uint16_t ghz_2_channels, uint32_t ghz_5_channels);
bool chm_check_channel_is_valid(uint8_t chan);
void scan_set_current_scan_times(wifi_scan_time_t time, uint8_t home_chan_dwell_time);
int ieee80211_parse_wmeparams(struct ieee80211_node *ni, const uint8_t *ie);
void ieee80211_wme_updateparams(void *arg, const void *wme);
int ieee80211_setup_rates(struct ieee80211_node *ni, const uint8_t *rates, const uint8_t *xrates, int flags);
bool ieee80211_is_ht_cipher(void);
bool ieee80211_is_he_cipher(void);
void ieee80211_ht_updateparams(struct ieee80211_node *ni, const uint8_t *cap, const uint8_t *info);
void ieee80211_he_updateparams(struct ieee80211_node *ni, const uint8_t *hecap, const uint8_t *heopr,
                               const uint8_t *muedca, const uint8_t *sr, const uint8_t *uora, const uint8_t *bcca);
int ieee80211_regdomain_update_in_connect(struct ieee80211_node *ni, const struct ieee80211_country_ie *ie);
void ieee80211_set_max_rate(struct ieee80211_node *ni);
void ieee80211_parse_obss_scan_param(struct ieee80211_node *ni, const uint8_t *param);
void ieee80211_set_shortslottime(struct ieee80211com *ic, int onoff);
bool ieee80211_sta_is_connected(void);
void pm_start(uint8_t ifidx, uint16_t aid, const uint8_t *bssid, uint32_t beacon_interval, uint32_t tsf_rx_time,
              uint64_t tsf, const uint8_t *trans_bssid, uint8_t max_indicator, uint8_t index, bool he);
void pm_stop(int ifidx);
void pm_enable_keep_alive_timer(void);
void pm_disable_keep_alive_timer(void);
void pm_set_bss_max_idle(uint32_t period);
void ieee80211_phy_mode_show(struct ieee80211_node *ni, char *buf);
void ieee80211_amsdu_negotiate(struct ieee80211_node *ni, uint8_t capable, uint8_t required);
int wifi_station_save_ap_channel(uint8_t channel);
int ieee80211_ampdu_request(struct ieee80211_node *ni, uint8_t tid);
void cnx_remove_rc_except(struct ieee80211_node *ni);
int cnx_start_obss_scan(void);
void cnx_remove_from_blacklist(const uint8_t *bssid);
void hal_he_set_bss_color(uint8_t idx, bool enable, uint8_t color, bool bit28);
void wifi_set_rx_policy(uint8_t policy);
void clear_ic_key(uint32_t idx);
bool ieee80211_set_tim(struct ieee80211_node *ni, int set);
void cnx_node_remove(struct ieee80211_node *ni);
int wifi_mesh_event_post(int32_t event_id, void *event_data, size_t event_data_size);
void pm_send_probe_stop(void);
void pm_send_probe_start(void);
extern struct scan_ctx gScanStruct;
struct chm_chan *chm_get_current_channel(void);
int chm_start_op(const struct chm_chan *chan, uint32_t min_dur, uint32_t max_dur, chm_op_cb_t start_cb,
                 chm_op_cb_t end_cb, void *arg);
int itwt_probe_rc_tx_cb(uint8_t tx_status);
int wifi_get_macaddr(uint8_t ifx, uint8_t *macaddr);
int ieee80211_send_probereq(struct ieee80211_node *ni, const uint8_t *source,
                           const uint8_t *destination, const uint8_t *bssid,
                           const uint8_t *ssid, uint8_t ssid_len, uint32_t tx_cb_id, uint32_t arg7);
static struct ieee80211_node *cnx_get_next_rc(void);
static int cnx_cal_rc_util(struct ieee80211_node *ni);
void cnx_bss_init(struct ieee80211_node *ni, struct ieee80211vap *vap);
int check_bss_queue(const uint8_t *bssid);
void clear_bss_queue(void);
void scan_get_owe_channel_info(uint8_t *info, const uint8_t *bssid, const uint8_t *transition_bssid);
uint32_t scan_get_type(void);
int ieee80211_adjust_2nd_chan(void);
struct esf_buf *ieee80211_getmgtframe(uint8_t **frame, int headroom, int length);
int ieee80211_mgmt_output(struct ieee80211_node *ni, struct esf_buf *eb, int subtype);
uint8_t chm_get_current_band(void);
uint32_t chm_acquire_lock(uint8_t prio, chm_op_cb_t cb, void *arg);
int hostap_ht_operation_update(struct ieee80211vap *vap);
void ieee80211_pwrsave_node_cleanup(struct ieee80211_node *ni);
int ieee80211_set_phy_bw(uint8_t ifx, wifi_bandwidth_t bw, int band);
void ieee80211_mlme_connect_bss(struct ieee80211_node *ni, int reconnect, int auth);
void hal_he_bssid_init(uint32_t ifidx);
void hal_he_bssid_deinit(uint32_t ifidx);
int ppInstallKey(int alg, uint8_t *addr, int key_idx, int set_tx, uint8_t *seq, size_t seq_len, uint8_t *key,
                 size_t key_len, int hw_key_idx);
bool wifi_wps_is_started(void);
bool wifi_wpa2_is_started(void);
bool cnx_validate_owe_bss(struct ieee80211_node *ni);
int cnx_get_authtype_strength(uint8_t authmode);
static void cnx_traverse_rc_lis_done(void *arg, int status);

static uint8_t join_deny_flag = JOIN_DENY_STACONNECTED_EVENT;

struct cnx_mgr g_cnxMgr;

chm_op_cb_t *g_cnx_probe_rc_list_cb;

bool ap_no_lr;

bool g_in_blacklist_flag;
bool g_in_blacklist_scanned_again;

bool g_rssi_threshold_failure;

bool g_authmode_threshold_failure;

bool g_authmode_incompatible;

ETSTimer sta_con_timer;

uint8_t esp_test_tx_addba_request = 1;

static ETSTimer cnx_csa_timer;

static struct ieee80211_node *s_csa_timer_bss;

static uint8_t is_connected_sync;

static uint16_t s_sta_last_start_txseq;

DRAM_SECTION(2) uint8_t g_sta_connected_flag = 0;

static void cnx_probe_rc_tx_cb(struct esf_buf *eb);
static int cnx_find_rc_position(struct ieee80211_node *ni, uint8_t count);
static int cnx_connect_rc_list(struct ieee80211_node *ni);
static void update_ic_params_using_bss(struct ieee80211_node *ni);
static bool cnx_aid_is_free(struct ieee80211vap *vap, uint8_t aid);
static int cnx_obss_report_channel_count(struct ieee80211_node *ni);

void cnx_sta_connect_led_timer_cb(void *arg)
{
    g_ic.ic_sta_connect_led = (~g_ic.ic_sta_connect_led) & 1;
}

static int cnx_cal_rc_util(struct ieee80211_node *ni)
{
    uint8_t flags = g_cnxMgr.utility_flags;
    int util;

    if (flags & BIT(0)) {
        util = ni->ni_rc_state_metric;
        if (flags & BIT(1))
            util *= ni->ni_rc_rssi;
    } else if (flags & BIT(1)) {
        util = ni->ni_rc_rssi;
    } else {
        util = 0;
    }

    if ((flags & BIT(2)) && util && ni->ni_rc_rssi_delta)
        util += 2;
    if ((flags & BIT(3)) && ni->byte170)
        util *= 2;

    return util;
}

static __attribute__((noinline)) struct ieee80211_node *cnx_get_next_rc(void)
{
    struct ieee80211_node *ni;

    while (g_cnxMgr.next_candidate < g_cnxMgr.candidate_count) {
        ni = g_cnxMgr.candidates[g_cnxMgr.next_candidate];
        g_cnxMgr.next_candidate++;
        if (!(chm_get_chan_info(ni->ni_channel.chan)->flags & BIT(9)))
            return ni;
    }

    return NULL;
}

static __attribute__((noipa)) void cnx_traverse_rc_lis_done(void *arg, int status)
{
    chm_op_cb_t *cb = g_cnx_probe_rc_list_cb;

    g_cnxMgr.next_candidate = 0;
    chm_return_home_channel();
    chm_release_lock();
    if (cb)
        (*cb)(NULL, status);
}

void ieee80211_cnx_attach(void)
{
    memset(&g_cnxMgr, 0, sizeof(g_cnxMgr));
    g_ic.cnx_mgr = &g_cnxMgr;
    g_cnxMgr.flags = 2;
    g_cnxMgr.utility_flags = 15;
    ic_register_tx_cb(cnx_probe_rc_tx_cb, 0, true);
}

void cnx_connect_next_ap_timeout(void *arg)
{
    ieee80211_timer_process(CNX_TIMER_SIG, CNX_TIMER_CONNECT_NEXT_AP, NULL);
}

void cnx_connect_next_ap_timeout_process(void)
{
    CNX_LOGD(28, "Try to connect with next matched AP");
    cnx_do_handoff();
}

static inline bool cnx_is_zero_addr(const uint8_t *addr)
{
    return *(const uint32_t *)addr == 0 && (*(const uint32_t *)(addr + 4) & 0xffff) == 0;
}

void cnx_handshake_timeout(void *arg)
{
    ieee80211_timer_process(CNX_TIMER_SIG, CNX_TIMER_HANDSHAKE, NULL);
}

bool cnx_csa_fn(void *arg)
{
    ieee80211_timer_process(CNX_TIMER_SIG, CNX_TIMER_CSA, arg);

    return true;
}

static void mgd_probe_send_timeout(void *arg)
{
    ieee80211_timer_process(CNX_TIMER_SIG, CNX_TIMER_PROBE_SEND, NULL);
}

static void cnx_beacon_timeout(void *arg)
{
    ieee80211_timer_process(CNX_TIMER_SIG, CNX_TIMER_BEACON, NULL);
}

static void cnx_connect_op(void *arg, int status)
{
    struct ieee80211_node *ni = arg;
    uint8_t seq[8] = {0};
    bool reconnect = false;

    chm_release_lock();
    CNX_LOGD(58, "connect_op: status=%d, auth=%d, cipher=%d ", status, g_ic.sta_authmode, g_ic.sta_pairwise_cipher);
    if (status)
        return;

    ic_del_key(0);
    ic_del_key(1);
    ic_del_key(4);
    ic_del_key(5);
    ic_del_ptk_and_gtk_alg(0);
    clear_ic_key(ni->ni_ucastkey_idx);
    clear_ic_key(0);
    clear_ic_key(1);
    clear_ic_key(5);
    CNX_LOGI(59, "(connect)dot11_authmode:0x%x, pairwise_cipher:0x%x, group_cipher:0x%x",
             ni->ni_sta_dot11_authmode, ni->ni_sta_pairwise_cipher, ni->ni_sta_group_cipher);
    if (g_ic.sta_authmode != NONE_AUTH) {
        CNX_LOGD(60, "auth mode is not none");
        if (g_ic.wapi_ops && g_ic.wapi_ops->callback16)
            g_ic.wapi_ops->callback16(ni->ni_macaddr);
        ni->ni_gtk_idx = 0xff;
        for (int i = 0; i < 4; i++)
            ni->ni_gtk_idx_by_keyid[i] = 0xff;
    } else {
        if (g_ic.sta_pairwise_cipher == 7) {
            ppInstallKey(1, ni->ni_macaddr, 0, 1, seq, sizeof(seq), g_ic.ic_wep_key, 5, 4);
            ppInstallKey(1, ni->ni_macaddr, 1, 1, seq, sizeof(seq), g_ic.ic_wep_key, 5, 5);
            ni->ni_gtk_idx = 4;
        } else if (g_ic.sta_pairwise_cipher == 8) {
            ppInstallKey(5, ni->ni_macaddr, 0, 1, seq, sizeof(seq), g_ic.ic_wep_key, 13, 4);
            ppInstallKey(5, ni->ni_macaddr, 1, 1, seq, sizeof(seq), g_ic.ic_wep_key, 13, 5);
            ni->ni_gtk_idx = 4;
        }
    }

    scan_get_type();
    if (g_cnxMgr.node5220 && !cnx_is_zero_addr(g_cnxMgr.node5220->ni_macaddr))
        reconnect = true;
    if (!reconnect || !g_cnxMgr.byte5232)
        ieee80211_mlme_connect_bss(ni, reconnect, 1);
    else
        ieee80211_mlme_connect_bss(ni, 1, 0);
}

static void cnx_probe_rc(void *arg, int status)
{
    struct ieee80211_node *ni = arg;
    struct wifi_nvs *nvs = g_wifi_nvs;
    struct chm_chan *chan = chm_get_current_channel();
    uint8_t macaddr[IEEE80211_ADDR_LEN];

    wifi_get_macaddr(0, macaddr);
    if (ni->ni_channel.chan != chan->chan) {
        chm_start_op(&ni->ni_channel, 0, 0, cnx_probe_rc, NULL, ni);
        return;
    }

    ieee80211_send_probereq(ni, macaddr, ni->ni_macaddr, ni->ni_macaddr, nvs->sta_ssid.ssid, nvs->sta_ssid.len, 0, 0);
}

void _cnx_start_connect_without_scan(void)
{
    struct ieee80211vap *vap;

    CNX_LOGD(3, "connect status %d -> %d", g_ic.ic_vap[NET80211_IF_STA]->byte320, 1);
    vap = g_ic.ic_vap[NET80211_IF_STA];
    vap->byte320 = 1;
    vap->iv_flags &= ~0x40;
    g_cnxMgr.flags |= 0x10;
    gScanStruct.byte68 = 2;
}

bool cnx_can_do_obss_scan(void)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_STA];

    if (!(g_ic.word580 & 1)) {
        WIFI_LOGD(5, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "obss scan is disabled");
    } else if (!vap) {
        WIFI_LOGD(6, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "obss scan stop: sta not start");
    } else if (vap->iv_state != IEEE80211_S_RUN) {
        WIFI_LOGD(7, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3),
                  "obss scan stop: sta state %d not run", vap->iv_state);
    } else if (!vap->iv_bss) {
        WIFI_LOGD(8, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "obss scan stop: sta not connect to ap");
    } else {
        return true;
    }

    return false;
}

int cnx_obss_scan(void)
{
    int ret = 0;

    if (cnx_can_do_obss_scan()) {
        scan_cancel();
        scan_remove_probe_ssid(0);
        scan_add_probe_ssid(1, NULL, 0, 2);
        scan_remove_bssid();
        scan_set_act_duration(0, 120);
        ret = scan_start(0x10f, 0, cnx_obss_scan_done_cb, &g_ic.bss_queue);
        if (ret) {
            WIFI_LOGD(14, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "obss scan: start failed, ret=%d", ret);
            ret = -1;
        } else {
            WIFI_LOGD(15, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "obss scan: start obss scan success");
        }
    } else {
        WIFI_LOGD(16, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "obss scan: can't do obss scan");
    }

    return ret;
}

void cnx_obss_scan_timeout(void *arg)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_STA];

    if (!vap) {
        WIFI_LOGD(102, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "obss scan stop: sta not start");
    } else if (vap->iv_state != IEEE80211_S_RUN) {
        WIFI_LOGD(103, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3),
                  "obss scan stop: sta state %d not run", vap->iv_state);
    } else if (!vap->iv_bss) {
        WIFI_LOGD(104, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "obss scan stop: sta not connect to ap");
    } else {
        WIFI_LOGI(105, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0), "obss scan timeout: scan begin");
        cnx_obss_scan();
    }
}

int cnx_sta_scan_cmd(const wifi_scan_config_t *config, void (*callback)(void *, int), void *arg)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_STA];
    uint32_t flags;
    uint8_t chan;

    if (vap) {
        if (vap->byte320 == 1) {
            WIFI_LOGW(17, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3),
                      "sta_scan: STA is connecting, scan are not allowed!");
            return ESP_ERR_WIFI_STATE;
        }
    } else {
        WIFI_LOGE(18, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "sta_scan: STA not exist!");
        return -1;
    }

    scan_cancel();
    gScanStruct.byte71 = 1;
    scan_remove_probe_ssid(0);
    if (!config) {
        scan_add_probe_ssid(1, NULL, 0, 2);
        scan_remove_bssid();
        g_scan->byte163 = 0;
        WIFI_LOGD(19, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3),
                  "sta_scan: default parameters, hidden=0, type=active, dur=<0,%d>", 120);
        chan = scan_prefer_chan(NULL);
        if (!ieee80211_regdomain_chan_in_range(chan) && (g_wifi_nvs->band_mode & WIFI_BAND_MODE_2G_ONLY))
            chan = ieee80211_regdomain_min_chan(WIFI_BAND_2G);
        scan_build_chan_list(0x20000, chan);

        return scan_start(0x10f, 3, callback, arg);
    }

    WIFI_LOGD(20, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3),
              "ssid=%s, channel=%d, hidden=%d, type=%s, active=<%d,%d>, passive=%d",
              config->ssid ? (const char *)config->ssid : "", config->channel, config->show_hidden,
              config->scan_type == WIFI_SCAN_TYPE_ACTIVE ? "active" : "passive",
              config->scan_time.active.min, config->scan_time.active.max, config->scan_time.passive);
    WIFI_LOGD(21, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "home_channel_dwell_time=%d",
              config->home_chan_dwell_time);
    if (config->ssid)
        scan_add_probe_ssid(1, config->ssid, strlen((const char *)config->ssid), 1);
    else
        scan_add_probe_ssid(1, NULL, 0, 2);
    if (config->bssid) {
        WIFI_LOGD(22, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3),
                  "sta_scan: add bssid=%02x:%02x:%02x:%02x:%02x:%02x", config->bssid[0], config->bssid[1],
                  config->bssid[2], config->bssid[3], config->bssid[4], config->bssid[5]);
        scan_add_bssid(config->bssid);
    } else {
        scan_remove_bssid();
    }

    if (config->channel && chm_check_channel_is_valid(config->channel)) {
        scan_set_desChan(config->channel);
        flags = 0x8000;
    } else if (!config->channel &&
               (config->channel_bitmap.ghz_2_channels || config->channel_bitmap.ghz_5_channels)) {
        if (scan_bitmap_to_channel_list(config->channel_bitmap.ghz_2_channels,
                                        config->channel_bitmap.ghz_5_channels))
            flags = 0x10f;
        else
            flags = 0x40000;
    } else {
        if (config->channel)
            WIFI_LOGD(23, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3),
                      "Scan Bitmap & channel not set. Initiating all channel scan");
        flags = 0x10f;
    }

    g_scan->byte163 = config->show_hidden;
    g_scan->byte281 = config->coex_background_scan;
    if (!g_ic.ic_mesh && g_osi_funcs_p->_coex_status_get()) {
        if (config->scan_type == WIFI_SCAN_TYPE_ACTIVE &&
            (config->scan_time.active.min ||
             (config->scan_time.active.max && config->scan_time.active.max != 120)))
            WIFI_LOGW(24, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3),
                      "Error! Should use default active scan time parameter for WiFi scan "
                      "when Bluetooth is enabled!!!!!!\n");
        if (config->scan_type == WIFI_SCAN_TYPE_PASSIVE && config->scan_time.passive &&
            config->scan_time.passive != 360)
            WIFI_LOGW(25, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3),
                      "Error! Should use default passive scan time parameter for WiFi scan "
                      "when Bluetooth is enabled!!!!!!\n");
    }

    scan_set_current_scan_times(config->scan_time, config->home_chan_dwell_time);
    switch (config->scan_type) {
    case WIFI_SCAN_TYPE_ACTIVE:
        break;
    case WIFI_SCAN_TYPE_PASSIVE:
        flags |= 0x4000;
        break;
    default:
        WIFI_LOGW(26, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "invalid type");
        break;
    }
    if (!(flags & 0x48000)) {
        chan = scan_prefer_chan((const char *)config->ssid);
        if (!ieee80211_regdomain_chan_in_range(chan) && (g_wifi_nvs->band_mode & WIFI_BAND_MODE_2G_ONLY))
            chan = ieee80211_regdomain_min_chan(WIFI_BAND_2G);
        scan_build_chan_list(0x20000, chan);
    }

    return scan_start(flags, 3, callback, arg);
}

void cnx_connect_next_ap(void)
{
    if ((!g_ic.ic_mesh || g_mesh_is_root) && g_cnxMgr.candidate_count) {
        g_osi_funcs_p->_timer_disarm(g_cnxMgr.timer5236);
        g_osi_funcs_p->_timer_done(g_cnxMgr.timer5236);
        g_osi_funcs_p->_timer_setfn(g_cnxMgr.timer5236, cnx_connect_next_ap_timeout, NULL);
        g_osi_funcs_p->_timer_arm(g_cnxMgr.timer5236, 0, false);
        CNX_LOGD(29, "connect status %d -> %d", g_ic.ic_vap[NET80211_IF_STA]->byte320, 1);
        g_ic.ic_vap[NET80211_IF_STA]->byte320 = 1;
    }
}

void cnx_auth_timeout(void *arg)
{
    ieee80211_timer_process(CNX_TIMER_SIG, CNX_TIMER_AUTH, NULL);
}

void cnx_auth_timeout_process(void)
{
    CNX_LOGE(30, "auth timeout, dropping to S_INIT");
    ieee80211_sta_new_state(&g_ic, IEEE80211_S_INIT, 512);
}

void cnx_assoc_timeout(void *arg)
{
    ieee80211_timer_process(CNX_TIMER_SIG, CNX_TIMER_ASSOC, NULL);
}

void cnx_assoc_timeout_process(void)
{
    CNX_LOGD(31, "assoc timeout");
    ieee80211_sta_new_state(&g_ic, IEEE80211_S_INIT, 1024);
}

void cnx_handshake_timeout_process(void)
{
    CNX_LOGD(32, "handshake timeout t=%x", hal_now());
    if (g_ic.wpa2_ent_state == 1) {
        g_ic.wpa2_ent_state = 0;
        if (g_ic.wpa2_cb && g_ic.wpa2_cb->wpa2_deinit)
            g_ic.wpa2_cb->wpa2_deinit();
    }
    ieee80211_sta_new_state(&g_ic, IEEE80211_S_INIT, 0xcc00);
}

bool wl_is_ap_no_lr(void)
{
    return ap_no_lr;
}

void wl_clear_ap_no_lr(void)
{
    ap_no_lr = false;
}

int cnx_softap_csa(const struct chm_chan *chan, struct ieee80211_node *ni)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_AP];
    uint8_t count;

    if (!vap || (g_wifi_nvs->mode != WIFI_MODE_AP && g_wifi_nvs->mode != WIFI_MODE_APSTA) || !g_ic.byte494 ||
        g_ic.byte495 == 1)
        return -1;

    if (vap->iv_channel.chan == chan->chan || vap->iv_channel.chan == 14 || chan->chan == 14)
        return -1;

    if (chm_get_band_from_chan(vap->iv_channel.chan) != chm_get_band_from_chan(chan->chan))
        return -1;

    CNX_LOGI(49, "primary chan differ, old=%d, new=%d, start CSA timer", vap->iv_channel.chan, chan->chan);
    g_ic.byte495 = 1;
    g_ic.ic_csa_count = g_wifi_nvs->ap_csa_count;
    if (g_ic.ic_mesh) {
        uint8_t event[1];

        if (g_ic.ic_csa_count < 15)
            g_ic.ic_csa_count = 15;
        WIFI_LOGI(50, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(15), "<connect>csa, newchan=%d, old=%d, csa_count:%d",
                  chan->chan, vap->iv_channel.chan, g_ic.ic_csa_count);
        event[0] = chan->chan;
        wifi_mesh_event_post(66, event, sizeof(event));
    }

    s_csa_timer_bss = ni;
    g_ic.ic_csa_chan = *chan;
    count = g_ic.ic_csa_count;
    if (g_wifi_nvs->mode == WIFI_MODE_APSTA)
        count++;
    g_osi_funcs_p->_timer_disarm(&cnx_csa_timer);
    g_osi_funcs_p->_timer_done(&cnx_csa_timer);
    g_osi_funcs_p->_timer_setfn(&cnx_csa_timer, cnx_csa_fn, NULL);
    g_osi_funcs_p->_timer_arm(&cnx_csa_timer, g_wifi_nvs->beacon_interval * count + ic_get_next_bcnoffset(), false);
    CNX_LOGD(51, "softap switch channel, csa_count:%d, bcnoffset:%lu", count, ic_get_next_bcnoffset());

    return 0;
}

static uint32_t cnx_connect_to_bss(struct ieee80211_node *ni)
{
    struct ieee80211_node *cur = g_cnxMgr.current_bss;
    struct ieee80211vap *ap = g_ic.ic_vap[NET80211_IF_AP];
    struct ieee80211vap *sta = g_ic.ic_vap[NET80211_IF_STA];
    struct chm_chan *chan = chm_get_current_channel();
    struct chm_chan *vap_chan;
    struct chm_chan *target;

    if (g_ic.ic_mesh && !g_mesh_is_root && g_mesh_self_organized)
        cur = NULL;
    CNX_LOGD(52, "new_bss=%p, cur_bss=%p, new_chan=<%d,%d>, cur_chan=%d", ni, cur,
             ni ? ni->ni_channel.chan : 0xff, ni ? ni->ni_channel.second : 0xff, chan->chan);
    if (cur && cur == ni) {
        if (cur->ni_channel.chan == chan->chan) {
            g_cnxMgr.word5228 |= 0x140;
            CNX_LOGD(53, "connect status %d -> %d", g_ic.ic_vap[NET80211_IF_STA]->byte320, 5);
            g_ic.ic_vap[NET80211_IF_STA]->byte320 = 5;
            pm_wake_done();
            return 0;
        }
    } else if (__predict_true(ni == NULL)) {
        return 1;
    }

    WIFI_LOGD(54, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2) | WIFI_LOG_SUBMODULE(3), "filter: set rx policy=%d", 5);
    wifi_set_rx_policy(5);
    if ((sta->word552 & 1) && (ni->ni_flags & IEEE80211_NODE_HE) && ieee80211_is_he_cipher()) {
        hal_he_bssid_init(0);
        hal_mac_color_clr_bitmap();
        hal_he_set_bss_color(0, !(ni->ni_heopr_bss_color & 0x80), ni->ni_heopr_bss_color & 0x3f,
                             (ni->ni_heopr_bss_color >> 6) & 1);
    } else {
        hal_he_bssid_deinit(0);
        hal_mac_color_clr_bitmap();
        hal_he_set_bss_color(0, false, 0, false);
    }

    if (!cnx_softap_csa(&ni->ni_channel, ni))
        return 0;

    ni->ni_ucastkey_idx = 4;
    ni->ni_associd = 0;
    vap_chan = &ni->ni_vap->iv_channel;
    vap_chan->second = ni->ni_channel.second;
    vap_chan->chan = ni->ni_channel.chan;
    NET80211_ASSERT(55, ni->ni_vap == sta, "wl_cnx.c", 1147);
    target = &ni->ni_channel;
    if (ap && ni->ni_channel.chan == ap->iv_channel.chan && !vap_chan->second &&
        ((ap->iv_channel.second == 1 && ap->iv_channel.chan >= 1 && ap->iv_channel.chan <= 9) ||
         (ap->iv_channel.second == 2 && ap->iv_channel.chan >= 5 && ap->iv_channel.chan <= 13)) &&
        ni->ni_phymode != IEEE80211_PHYMODE_11AC && ni->ni_phymode != IEEE80211_PHYMODE_11AX) {
        CNX_LOGD(56, "sta/ap in the same channel, but ap is ht40, use ht40");
        target = &ap->iv_channel;
    }

    ieee80211_update_channel(target);
    g_cnxMgr.word5224 = hal_now();
    if (ni->ni_channel.chan != chan->chan) {
        if (chm_acquire_lock(3, cnx_connect_op, ni)) {
            CNX_LOGD(57, "fail to get chan lock");
            return 1;
        }

        chm_start_op(&ni->ni_channel, 0, 0, cnx_connect_op, NULL, ni);
    } else {
        cnx_connect_op(ni, 0);
    }

    return 2;
}

uint32_t cnx_csa_fn_process(void)
{
    struct ieee80211vap *sta = g_ic.ic_vap[NET80211_IF_STA];
    struct ieee80211vap *ap = g_ic.ic_vap[NET80211_IF_AP];
    int ret;

    CNX_LOGI(46, "switch to channel %d", g_ic.ic_csa_chan.chan);
    if (sta && sta->iv_bss) {
        sta->iv_bss->ni_channel.second = g_ic.ic_csa_chan.second;
        sta->iv_channel.second = g_ic.ic_csa_chan.second;
        sta->iv_bss->ni_channel.chan = g_ic.ic_csa_chan.chan;
        sta->iv_channel.chan = g_ic.ic_csa_chan.chan;
        WIFI_LOGD(47, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(14) | WIFI_LOG_SUBMODULE(15),
                  "sta switch to chan=%d width=%d", g_ic.ic_csa_chan.chan, g_ic.ic_csa_chan.second);
    }

    if (ap && (ap->byte321 & BIT(0)))
        WIFI_LOGD(48, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(14) | WIFI_LOG_SUBMODULE(15),
                  "ap switch to chan=%d width=%d", ap->iv_channel.chan, ap->iv_channel.second);

    ieee80211_update_channel(&g_ic.ic_csa_chan);
    if (s_csa_timer_bss) {
        cnx_connect_to_bss(s_csa_timer_bss);
        s_csa_timer_bss = NULL;
    }

    g_ic.byte495 = 0;
    if (g_ic.ic_mesh) {
        wifi_station_save_ap_channel(g_ic.ic_csa_chan.chan);
        if (g_wifi_nvs->mode == WIFI_MODE_APSTA) {
            wifi_nvs_get()->ap_channel = g_ic.ic_csa_chan.chan;
            ret = wifi_nvs_set(WIFI_NVS_AP_CHANNEL, g_ic.ic_csa_chan.chan, g_ic.ic_storage == WIFI_STORAGE_FLASH);
            if (ret)
                return ret;

            ieee80211_adjust_2nd_chan();
            g_ic.byte540 = 1;
            ret = wifi_nvs_commit();
            if (ret)
                return ret;
        }
    }

    return 0;
}

bool cnx_validate_owe_bss(struct ieee80211_node *ni)
{
    struct wifi_owe_data *owe = sta_get_owe_data();
    uint8_t info[6];
    uint8_t zero_bssid[IEEE80211_ADDR_LEN] = {0};
    struct wifi_nvs *nvs;

    memset(info, 0, sizeof(info));
    scan_get_owe_channel_info(info, ni->ni_owe_transition_bssid, ni->ni_macaddr);
    if (info[5] && info[5] != 81)
        return !check_bss_queue(owe->bssid);

    if (memcmp(ni->ni_owe_transition_bssid, zero_bssid, IEEE80211_ADDR_LEN) && !check_bss_queue(ni->ni_macaddr))
        return false;

    nvs = g_wifi_nvs;
    if (!nvs->sta_owe || g_ic.sta_authmode != WPA3_AUTH_OWE || nvs->sta_minauth)
        return true;

    if (!memcmp(ni->ni_owe_transition_bssid, zero_bssid, IEEE80211_ADDR_LEN))
        return true;

    if (memcmp(nvs->sta_bssid, ni->ni_owe_transition_bssid, IEEE80211_ADDR_LEN) ||
        memcmp(owe->bssid, ni->ni_macaddr, IEEE80211_ADDR_LEN) || !check_bss_queue(ni->ni_owe_transition_bssid) ||
        !check_bss_queue(ni->ni_macaddr))
        return false;

    if (__predict_true((info[1] && info[3] && info[2] == info[1] && info[0] == info[3]) || (!info[1] && !info[3])))
        return true;

    return false;
}

void cnx_bss_init(struct ieee80211_node *ni, struct ieee80211vap *vap)
{
    if (!ni) {
        CNX_LOGE(63, "cnx_bss_init: null bss");
        return;
    }

    memset(ni, 0, sizeof(*ni));
    ni->ni_vap = vap;
    for (int tid = 0; tid < 18; tid++) {
        uint16_t seq = 0;

        if (g_wifi_menuconfig.privacy_enhancements && !g_ic.ic_mesh)
            seq = g_osi_funcs_p->_rand();
        ni->ni_txseqs[tid] = seq;
        ni->ni_rxseqs[tid] = 0xfff0;
        ni->ni_rxseq_reset[tid] = 1;
    }

    if (!s_sta_last_start_txseq) {
        ni->ni_txseqs[16] = g_osi_funcs_p->_random() & 0xfff;
        s_sta_last_start_txseq = ni->ni_txseqs[16];
    } else {
        ni->ni_txseqs[16] = (s_sta_last_start_txseq + 0x800) & 0xfff;
        s_sta_last_start_txseq = 0;
    }
    ni->ni_connect_retry_count = g_wifi_nvs->sta_bss_retry;
    WIFI_LOGV(64, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "updated connection retries to %d",
              ni->ni_connect_retry_count);
}

int cnx_check_bssid_in_blacklist(const uint8_t *bssid)
{
    for (struct cnx_blacklist *entry = g_cnxMgr.blacklist; entry; entry = entry->next) {
        if (!memcmp(bssid, entry->bssid, sizeof(entry->bssid)))
            return true;
    }

    return false;
}

void cnx_remove_from_blacklist(const uint8_t *bssid)
{
    struct cnx_blacklist *prev = NULL;
    struct cnx_blacklist *entry;

    CNX_LOGD(66, "remove bssid %02x:%02x:%02x:%02x:%02x:%02x from blacklist, cnt=%d", bssid[0], bssid[1], bssid[2],
             bssid[3], bssid[4], bssid[5], g_cnxMgr.blacklist_count);
    for (entry = g_cnxMgr.blacklist; entry; prev = entry, entry = entry->next) {
        if (!memcmp(bssid, entry->bssid, sizeof(entry->bssid))) {
            if (prev)
                prev->next = entry->next;
            else
                g_cnxMgr.blacklist = entry->next;
            g_osi_funcs_p->_free(entry);
            g_cnxMgr.blacklist_count--;
            return;
        }
    }
}

void cnx_add_to_blacklist(const uint8_t *bssid)
{
    struct cnx_blacklist *entry;

    CNX_LOGD(67, "add bssid %02x:%02x:%02x:%02x:%02x:%02x to blacklist, cnt=%d", bssid[0], bssid[1], bssid[2],
             bssid[3], bssid[4], bssid[5], g_cnxMgr.blacklist_count);
    entry = g_osi_funcs_p->_wifi_malloc(sizeof(*entry));
    if (!entry) {
        CNX_LOGW(68, "add to blacklist: out of memory!");
        return;
    }

    memcpy(entry->bssid, bssid, sizeof(entry->bssid));
    entry->next = NULL;
    if (!g_cnxMgr.blacklist) {
        g_cnxMgr.blacklist = entry;
        g_cnxMgr.blacklist_count++;
        return;
    }

    if (!cnx_check_bssid_in_blacklist(bssid)) {
        entry->next = g_cnxMgr.blacklist;
        g_cnxMgr.blacklist = entry;
        g_cnxMgr.blacklist_count++;
        return;
    }

    CNX_LOGD(69, "already in blacklist");
    g_osi_funcs_p->_free(entry);
}

void cnx_clear_blacklist(void)
{
    struct cnx_blacklist *entry;

    CNX_LOGD(70, "clear blacklist");
    entry = g_cnxMgr.blacklist;
    while (entry) {
        g_cnxMgr.blacklist = g_cnxMgr.blacklist->next;
        memset(entry, 0, sizeof(*entry));
        g_osi_funcs_p->_free(entry);
        if (g_cnxMgr.blacklist_count)
            g_cnxMgr.blacklist_count--;
        entry = g_cnxMgr.blacklist;
    }

    g_cnxMgr.blacklist = NULL;
    for (int i = 0; i < g_cnxMgr.candidate_count; i++) {
        if (g_cnxMgr.candidates[i])
            g_cnxMgr.candidates[i]->byte1280 = 0;
    }
}

struct ieee80211_node *cnx_rc_search(const uint8_t *bssid)
{
    size_t count = g_cnxMgr.candidate_count;

    for (uint8_t i = 0; count != i; i++) {
        struct ieee80211_node *ni = g_cnxMgr.candidates[i];

        if (ni && !memcmp(ni->ni_macaddr, bssid, IEEE80211_ADDR_LEN))
            return ni;
    }

    return NULL;
}

int cnx_do_handoff_internal(const uint8_t *bssid)
{
    struct ieee80211_node *ni = cnx_rc_search(bssid);
    int status;

    if (!ni) {
        WIFI_LOGE(44, WIFI_LOG_MODULE_WIFI, 5,
                  "failed to get bss for bssid=%02x:%02x:%02x:%02x:%02x:%02x",
                  bssid[0], bssid[1], bssid[2], bssid[3], bssid[4], bssid[5]);
        return 1;
    }
    WIFI_LOGD(45, WIFI_LOG_MODULE_WIFI, 5,
              "going for connection with bssid=%02x:%02x:%02x:%02x:%02x:%02x",
              ni->ni_macaddr[0], ni->ni_macaddr[1], ni->ni_macaddr[2],
              ni->ni_macaddr[3], ni->ni_macaddr[4], ni->ni_macaddr[5]);
    status = cnx_connect_to_bss(ni);
    if (status == 0)
        g_cnxMgr.flags &= ~0x10;
    else if (status == 1)
        g_cnxMgr.word5228 |= 0x140;

    return status;
}

int cnx_add_rc(struct ieee80211_node *ni)
{
    uint8_t count = g_cnxMgr.candidate_count;

    if (count >= 4)
        return -1;
    if (count < 2) {
        g_cnxMgr.candidates[count] = ni;
    } else {
        int index = cnx_find_rc_position(ni, count);
        uint8_t j;

        for (j = count; j > index + 1; j--)
            g_cnxMgr.candidates[j] = g_cnxMgr.candidates[j - 1];
        if (index == count)
            g_cnxMgr.candidates[count] = ni;
        else
            g_cnxMgr.candidates[index + 1] = ni;
    }
    g_cnxMgr.candidate_count++;
    return 0;
}

void cnx_remove_all_rc(void)
{
    CNX_LOGD(71, "clear rc list");
    for (uint8_t i = 0; i < g_cnxMgr.candidate_count; i++) {
        if (g_cnxMgr.candidates[i]->ni_sta_rsnxe)
            g_osi_funcs_p->_free(g_cnxMgr.candidates[i]->ni_sta_rsnxe);
        if (g_cnxMgr.candidates[i]->ni_sta_rsne_override) {
            g_osi_funcs_p->_free(g_cnxMgr.candidates[i]->ni_sta_rsne_override);
            g_cnxMgr.candidates[i]->ni_sta_rsne_override = NULL;
        }
        if (g_cnxMgr.candidates[i]->ni_sta_rsnxe_override) {
            g_osi_funcs_p->_free(g_cnxMgr.candidates[i]->ni_sta_rsnxe_override);
            g_cnxMgr.candidates[i]->ni_sta_rsnxe_override = NULL;
        }
        if (g_cnxMgr.candidates[i]->ni_btwt_wake_interval) {
            g_osi_funcs_p->_free(g_cnxMgr.candidates[i]->ni_btwt_wake_interval);
            g_cnxMgr.candidates[i]->ni_btwt_wake_interval = NULL;
        }
        if (g_cnxMgr.candidates[i]->ni_btwt_id_present) {
            g_osi_funcs_p->_free(g_cnxMgr.candidates[i]->ni_btwt_id_present);
            g_cnxMgr.candidates[i]->ni_btwt_id_present = NULL;
        }
        if (g_cnxMgr.candidates[i]->ni_btwt_params) {
            g_osi_funcs_p->_free(g_cnxMgr.candidates[i]->ni_btwt_params);
            g_cnxMgr.candidates[i]->ni_btwt_params = NULL;
        }
        memset(g_cnxMgr.candidates[i], 0, sizeof(struct ieee80211_node));
        g_cnxMgr.candidates[i] = NULL;
    }

    g_cnxMgr.candidate_count = 0;
}

void cnx_remove_rc(struct ieee80211_node *ni)
{
    CNX_LOGD(72, "remove %02x:%02x:%02x:%02x:%02x:%02x from rc list",
             ni->ni_macaddr[0], ni->ni_macaddr[1], ni->ni_macaddr[2],
             ni->ni_macaddr[3], ni->ni_macaddr[4], ni->ni_macaddr[5]);
    if (s_csa_timer_bss == ni)
        s_csa_timer_bss = NULL;

    for (uint8_t i = 0; i < g_cnxMgr.candidate_count; i++) {
        if (g_cnxMgr.candidates[i] != ni)
            continue;

        if (ni->ni_sta_rsnxe)
            g_osi_funcs_p->_free(ni->ni_sta_rsnxe);
        if (ni->ni_sta_rsne_override)
            g_osi_funcs_p->_free(ni->ni_sta_rsne_override);
        if (ni->ni_sta_rsnxe_override)
            g_osi_funcs_p->_free(ni->ni_sta_rsnxe_override);
        if (ni->ni_btwt_wake_interval) {
            g_osi_funcs_p->_free(ni->ni_btwt_wake_interval);
            ni->ni_btwt_wake_interval = NULL;
        }
        if (ni->ni_btwt_id_present) {
            g_osi_funcs_p->_free(ni->ni_btwt_id_present);
            ni->ni_btwt_id_present = NULL;
        }
        if (ni->ni_btwt_params)
            g_osi_funcs_p->_free(ni->ni_btwt_params);
        memset(ni, 0, sizeof(*ni));
        g_cnxMgr.candidates[i] = NULL;
        g_cnxMgr.candidate_count--;
        for (uint8_t j = i; j < g_cnxMgr.candidate_count; j++)
            g_cnxMgr.candidates[j] = g_cnxMgr.candidates[j + 1];
        return;
    }
}

struct ieee80211_node *cnx_bss_alloc(const uint8_t *bssid, int rssi, uint8_t authmode)
{
    struct ieee80211_node *worst = &g_cnxMgr.nodes[0];
    struct ieee80211_node *ni;
    int min_util = INT32_MAX;
    uint32_t worst_age;
    uint32_t now;
    uint32_t age;
    uint32_t last_rx;
    int i;

    sta_get_owe_data();
    worst_age = hal_now() - g_cnxMgr.nodes[0].ni_last_rx_time;
    for (i = 0; i < 4; i++) {
        ni = &g_cnxMgr.nodes[i];
        now = hal_now();
        last_rx = ni->ni_last_rx_time;
        if (!g_cnxMgr.slots[i].macaddr_words[0] && !(g_cnxMgr.slots[i].macaddr_words[1] & 0xffff)) {
            worst = ni;
            break;
        }
        if (ni == g_cnxMgr.current_bss)
            continue;

        age = now - last_rx;
        if (age >= 30000000) {
            worst_age = age;
            worst = ni;
            break;
        }
        if (!g_wifi_nvs->sta_sort_method) {
            int util = cnx_cal_rc_util(ni);

            if (util < min_util) {
                min_util = util;
                worst = ni;
                worst_age = age;
            }
        } else if (cnx_get_authtype_strength(ni->byte651) < cnx_get_authtype_strength(worst->byte651)) {
            worst = ni;
            worst_age = age;
        }
    }

    if (cnx_is_zero_addr(worst->ni_macaddr))
        return worst;

    if (worst_age >= 30000000 || (worst->ni_rssi < rssi && !g_wifi_nvs->sta_sort_method) ||
        (cnx_get_authtype_strength(authmode) > cnx_get_authtype_strength(worst->byte651) &&
         g_wifi_nvs->sta_sort_method) ||
        (g_wifi_nvs->sta_bssid_set && !memcmp(g_wifi_nvs->sta_bssid, bssid, IEEE80211_ADDR_LEN))) {
        cnx_remove_rc(worst);
        return worst;
    }

    CNX_LOGD(65, "Not found worse bss to replace");

    return NULL;
}

void cnx_remove_rc_except(struct ieee80211_node *ni)
{
    CNX_LOGD(73, "remove all except %02x:%02x:%02x:%02x:%02x:%02x from rc list",
             ni->ni_macaddr[0], ni->ni_macaddr[1], ni->ni_macaddr[2],
             ni->ni_macaddr[3], ni->ni_macaddr[4], ni->ni_macaddr[5]);
    for (uint8_t i = 0; i < g_cnxMgr.candidate_count; i++) {
        if (g_cnxMgr.candidates[i] == ni)
            continue;

        if (g_cnxMgr.candidates[i]->ni_sta_rsnxe)
            g_osi_funcs_p->_free(g_cnxMgr.candidates[i]->ni_sta_rsnxe);
        if (g_cnxMgr.candidates[i]->ni_btwt_wake_interval) {
            g_osi_funcs_p->_free(g_cnxMgr.candidates[i]->ni_btwt_wake_interval);
            g_cnxMgr.candidates[i]->ni_btwt_wake_interval = NULL;
        }
        if (g_cnxMgr.candidates[i]->ni_btwt_id_present) {
            g_osi_funcs_p->_free(g_cnxMgr.candidates[i]->ni_btwt_id_present);
            g_cnxMgr.candidates[i]->ni_btwt_id_present = NULL;
        }
        if (g_cnxMgr.candidates[i]->ni_btwt_params) {
            g_osi_funcs_p->_free(g_cnxMgr.candidates[i]->ni_btwt_params);
            g_cnxMgr.candidates[i]->ni_btwt_params = NULL;
        }
        memset(g_cnxMgr.candidates[i], 0, sizeof(struct ieee80211_node));
        g_cnxMgr.candidates[i] = NULL;
    }

    g_cnxMgr.candidate_count = 1;
    g_cnxMgr.candidates[0] = ni;
}

static struct ieee80211_node *cnx_choose_rc(void)
{
    struct ieee80211_node *best;
    uint8_t sort_method;
    bool open;

    if (*wifi_sta_get_prof_password() || wifi_wpa2_is_started())
        open = false;
    else
        open = !wifi_wps_is_started();

    sort_method = g_wifi_nvs->sta_sort_method;
    do {
        int best_util = -1920;

        best = NULL;
        for (int i = 0; i < g_cnxMgr.candidate_count; i++) {
            struct ieee80211_node *ni = g_cnxMgr.candidates[i];
            int util = cnx_cal_rc_util(ni);

            if (ni->byte1280 || util < -1919 || !cnx_validate_owe_bss(ni))
                continue;

            if (open && ni->byte651 && ni->byte651 != WIFI_AUTH_OWE && ni->byte651 != WIFI_AUTH_DPP) {
                if (g_ic.ic_mesh && g_wifi_nvs->sta_bssid_set &&
                    !memcmp(g_wifi_nvs->sta_bssid, ni->ni_macaddr, IEEE80211_ADDR_LEN))
                    return ni;
                continue;
            }

            if (g_wifi_nvs->sta_bssid_set && !memcmp(g_wifi_nvs->sta_bssid, ni->ni_macaddr, IEEE80211_ADDR_LEN))
                return ni;

            if (best) {
                if (sort_method && !open) {
                    int best_strength = cnx_get_authtype_strength(best->byte651);
                    int strength = cnx_get_authtype_strength(ni->byte651);

                    if (best_strength >= strength && (best_strength != strength || best_util >= util))
                        continue;
                } else if (best_util >= util) {
                    continue;
                }
            }

            best_util = util;
            best = ni;
        }

        if (best)
            continue;

        if (!g_cnxMgr.blacklist_count || !g_cnxMgr.candidate_count)
            return NULL;

        CNX_LOGD(61, "no ap found,connect to ap in blacklist");
        if (g_wifi_nvs->sta_scan_method) {
            for (int i = 0; i < g_cnxMgr.candidate_count; i++) {
                struct ieee80211_node *ni = g_cnxMgr.candidates[i];

                ni->byte1280 = 0;
                ni->byte10 |= 4;
                scan_update_scan_history(g_wifi_nvs->sta_ssid.ssid, ni->ni_channel.chan, g_wifi_nvs->sta_ssid.len,
                                         ni->ni_ftm_responder);
            }
        } else {
            struct ieee80211_node *ni = g_cnxMgr.candidates[0];

            ni->byte1280 = 0;
            ni->byte10 |= 4;
            scan_update_scan_history(g_wifi_nvs->sta_ssid.ssid, ni->ni_channel.chan, g_wifi_nvs->sta_ssid.len, ni->ni_ftm_responder);
            cnx_remove_rc_except(g_cnxMgr.candidates[0]);
        }
        cnx_clear_blacklist();
    } while (!best);

    WIFI_LOGV(62, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "best bss has set.");

    return best;
}

static int cnx_event_authmode(uint8_t cipher, uint8_t authmode, struct ieee80211_node *ni)
{
    switch (cipher) {
    case 6:
    case 7:
    case 8:
        return WIFI_AUTH_WEP;
    default:
        switch (authmode) {
        case NONE_AUTH:
            return WIFI_AUTH_OPEN;
        case WPA_AUTH_PSK:
            return WIFI_AUTH_WPA_PSK;
        case WPA2_AUTH_ENT:
        case WPA2_AUTH_ENT_SHA256:
            if (ni->byte651 == WIFI_AUTH_WPA3_ENTERPRISE ||
                ni->byte651 == WIFI_AUTH_WPA2_WPA3_ENTERPRISE)
                return WIFI_AUTH_WPA3_ENTERPRISE;
            else if (cipher != 1)
                return WIFI_AUTH_WPA2_ENTERPRISE;
            else
                return WIFI_AUTH_WPA_ENTERPRISE;
        case WPA2_AUTH_ENT_SHA384_SUITE_B:
            return WIFI_AUTH_WPA3_ENT_192;
        case WPA2_AUTH_PSK:
        case WPA2_AUTH_PSK_SHA256:
        case WPA2_AUTH_FT_PSK:
            return cipher != 1 ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_WPA_PSK;
        case WPA3_AUTH_PSK:
        case WPA3_AUTH_PSK_EXT_KEY:
        case WPA3_AUTH_FT_SAE:
            return WIFI_AUTH_WPA3_PSK;
        case WAPI_AUTH_PSK:
            return WIFI_AUTH_WAPI_PSK;
        case WPA3_AUTH_OWE:
            return WIFI_AUTH_OWE;
        case WPA3_AUTH_DPP:
            return WIFI_AUTH_DPP;
        default:
            return WIFI_AUTH_MAX;
        }
    }
}

static const char *cnx_security_str(struct ieee80211_node *ni)
{
    switch (g_ic.sta_pairwise_cipher) {
    case 6:
        return "WEP";
    case 7:
        return "WEP-40";
    case 8:
        return "WEP-104";
    default:
        switch (g_ic.sta_authmode) {
        case NONE_AUTH:
            return "Open Auth";
        case WPA_AUTH_PSK:
            return "WPA-PSK";
        case WPA2_AUTH_ENT:
            if (ni->byte651 == WIFI_AUTH_WPA_ENTERPRISE)
                return "WPA-ENT";
            if (ni->byte651 == WIFI_AUTH_WPA2_ENTERPRISE)
                return "WPA2-ENT";
            /* fall through */
        case WPA2_AUTH_ENT_SHA256:
            if (ni->byte651 == WIFI_AUTH_WPA3_ENTERPRISE || ni->byte651 == WIFI_AUTH_WPA2_WPA3_ENTERPRISE)
                return "WPA3-ENT-SHA256";
            if (ni->byte651 == WIFI_AUTH_WPA2_ENTERPRISE)
                return "WPA2-ENT-SHA256";
            if (ni->byte651 == WIFI_AUTH_WPA_ENTERPRISE)
                return "WPA-ENT-SHA256";
            /* fall through */
        case WPA2_AUTH_ENT_SHA384_SUITE_B:
            return "WPA3-ENT-192";
        case WPA2_AUTH_CCKM:
            return "WPA2-CCKM";
        case WPA2_AUTH_PSK:
            return ni->byte651 != WIFI_AUTH_WPA_PSK ? "WPA2-PSK" : "WPA-PSK";
        case WPA2_AUTH_PSK_SHA256:
            return ni->byte651 != WIFI_AUTH_WPA_PSK ? "WPA2-PSK-SHA256" : "WPA-PSK-SHA256";
        case WPA2_AUTH_FT_PSK:
            return ni->byte651 != WIFI_AUTH_WPA_PSK ? "WPA2-PSK-FT" : "WPA-PSK-FT";
        case WPA3_AUTH_PSK:
            return "WPA3-SAE";
        case WAPI_AUTH_PSK:
            return "WAPI-PSK";
        case WAPI_AUTH_CERT:
            return "WAPI-CERT";
        case WPA3_AUTH_OWE:
            return "WPA3-OWE";
        case WPA3_AUTH_PSK_EXT_KEY:
            return "WPA3-SAE-EXT";
        case WPA3_AUTH_DPP:
            return "WPA3-DPP";
        case WPA3_AUTH_FT_SAE:
            return "WPA3-SAE-FT";
        default:
            return "Unknown";
        }
    }
}

static int cnx_do_handoff(void)
{
    struct ieee80211vap *vap;
    struct ieee80211_node *ni;
    int reason;

    g_cnxMgr.flags |= 0x10;
    vap = g_ic.ic_vap[NET80211_IF_STA];
    ni = cnx_choose_rc();
    if (g_ic.ic_mesh && ni) {
        bool encrypted_without_password = !wifi_sta_get_prof_password()[0] && ni->byte651;

        if ((wifi_sta_get_prof_password()[0] && !ni->byte651) || encrypted_without_password) {
            reason = ni->byte651 ? 110 : 111;
            cnx_add_to_blacklist(ni->ni_macaddr);
            cnx_remove_rc(ni);
            goto disconnect;
        }
    }

    if (!cnx_connect_rc_list(ni))
        return 0;

    cnx_remove_all_rc();
    reason = WIFI_REASON_NO_AP_FOUND;
    cnx_clear_blacklist();
    ni = NULL;

disconnect:
    update_ic_params_using_bss(NULL);
    CNX_LOGD(40, "connect status %d -> %d", g_ic.ic_vap[NET80211_IF_STA]->byte320, 3);
    g_ic.ic_vap[NET80211_IF_STA]->byte320 = 3;
    if (!ni) {
        if (g_in_blacklist_flag)
            reason = WIFI_REASON_CONNECTION_FAIL;
        else if (g_rssi_threshold_failure)
            reason = WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD;
        else if (g_authmode_threshold_failure)
            reason = WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD;
        else if (g_authmode_incompatible)
            reason = WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY;
        else
            reason = WIFI_REASON_NO_AP_FOUND;
    }
    g_ic.wpa_cb->wpa_sta_disconnected_cb(reason);

    struct wifi_nvs *nvs = g_wifi_nvs;
    wifi_event_sta_disconnected_t event;

    event.rssi = -128;
    memset(event.bssid, 0, sizeof(event.bssid));
    memcpy(event.ssid, nvs->sta_ssid.ssid, sizeof(event.ssid));
    event.ssid_len = nvs->sta_ssid.len;
    event.reason = reason;
    WIFI_LOGD(35, WIFI_LOG_MODULE_WIFI, 5, "Send disconnect event, reason=%d", reason);
    wifi_event_post(WIFI_EVENT_STA_DISCONNECTED, &event, sizeof(event));
    pm_coex_set_reconnect_policy();
    if (!g_ic.ic_vap[NET80211_IF_STA]->byte320) {
        WIFI_LOGD(41, WIFI_LOG_MODULE_WIFI, 5, "sta status is idle");
    } else {
        if (g_ic.ic_vap[NET80211_IF_STA]->byte320 == 2)
            WIFI_LOGD(42, WIFI_LOG_MODULE_WIFI, 5, "sta status is wrong password");
        CNX_LOGD(43, "disable connect timer");
        g_osi_funcs_p->_timer_disarm(&vap->iv_mgt_timer);
        g_osi_funcs_p->_timer_done(&vap->iv_mgt_timer);
        pm_on_coex_schm_status_config(0);
        if (g_osi_funcs_p->_coex_status_get())
            pm_on_coex_schm_process_restart();
        pm_wake_done();
    }

    return 0;
}

void cnx_start_handoff_cb(void *arg, int status)
{
    CNX_LOGD(33, "handoff_cb: status=%d", status);
    if (!status) {
        if (cnx_do_handoff() == 1)
            pm_wake_done();
    } else {
        pm_wake_done();
        if (g_ic.ic_mesh) {
            wifi_event_sta_disconnected_t event;

            event.reason = 106;
            CNX_LOGD(34, "Send disconnect event, reason=%d", event.reason);
            wifi_event_post(5, &event, sizeof(event));
        }
    }
}

int cnx_sta_connect_cmd(uint8_t channel)
{
    struct wifi_nvs *nvs = g_wifi_nvs;
    uint32_t flags;

    WIFI_LOGD(4, WIFI_LOG_MODULE_WIFI, 5, "connect chan=%d", channel);
    if (g_ic.ic_mesh && !g_mesh_is_root && g_mesh_self_organized) {
        if (gScanStruct.byte70 & 1)
            return ESP_ERR_WIFI_BASE + 17;
        if (nvs->sta_ssid.len) {
            struct ieee80211_node *ni = cnx_choose_rc();

            if (ni) {
                if (g_wifi_nvs->sta_bssid_set && !memcmp(g_wifi_nvs->sta_bssid, ni->ni_macaddr, IEEE80211_ADDR_LEN) &&
                    g_wifi_nvs->sta_channel == ni->ni_channel.chan) {
                    _cnx_start_connect_without_scan();
                    return cnx_do_handoff();
                }
                cnx_remove_rc(ni);
                g_cnxMgr.current_bss = NULL;
            }
        }
    }

    scan_remove_probe_ssid(1);
    g_in_blacklist_flag = false;
    g_authmode_incompatible = false;
    g_authmode_threshold_failure = false;
    g_rssi_threshold_failure = false;
    if (g_ic.byte544 == 1 && g_wifi_nvs->mode == WIFI_MODE_STA) {
        g_osi_funcs_p->_timer_disarm(&sta_con_timer);
        g_osi_funcs_p->_timer_done(&sta_con_timer);
        g_osi_funcs_p->_timer_setfn(&sta_con_timer, cnx_sta_connect_led_timer_cb, NULL);
        g_osi_funcs_p->_timer_arm(&sta_con_timer, 50, true);
    }
    scan_remove_bssid();

    flags = 0x50f;
    if (channel) {
        scan_set_desChan(channel);
        flags = 0x8400;
    }
    if (g_cnxMgr.word4 & 1)
        flags |= 0xc000;
    else
        scan_add_probe_ssid(0, nvs->sta_ssid.ssid, nvs->sta_ssid.len, 1);
    if (!(flags & 0x8000)) {
        uint8_t chan;

        if (ieee80211_regdomain_chan_in_range(g_wifi_nvs->sta_channel))
            chan = g_wifi_nvs->sta_channel;
        else
            chan = scan_prefer_chan((const char *)nvs->sta_ssid.ssid);
        if (!ieee80211_regdomain_chan_in_range(chan) && (g_wifi_nvs->band_mode & WIFI_BAND_MODE_2G_ONLY))
            chan = ieee80211_regdomain_min_chan(WIFI_BAND_2G);
        scan_build_chan_list(0x20000, chan);
    }

    CNX_LOGD(27, "connect status %d -> %d", g_ic.ic_vap[NET80211_IF_STA]->byte320, 1);
    g_ic.ic_vap[NET80211_IF_STA]->byte320 = 1;
    g_ic.ic_vap[NET80211_IF_STA]->iv_flags &= ~0x40;
    g_cnxMgr.flags |= 0x10;
    scan_cancel();
    if (g_ic.ic_mesh) {
        if (!g_mesh_is_root && g_mesh_self_organized) {
            flags |= 0x4000;
            scan_set_pas_duration(1500);
        } else {
            scan_set_act_duration(0, 120);
        }
    }
    scan_start(flags, 2, cnx_start_handoff_cb, NULL);

    return 0;
}

void cnx_rc_update_rssi(struct ieee80211_node *ni, int rssi, int smooth)
{
    int8_t sample = rssi;

    ni->ni_rssi = sample;
    int previous = ni->ni_rc_rssi;

    if (smooth && previous)
        rssi = (previous * 13 + rssi * 3) / 16;
    if (previous) {
        int difference = rssi - previous;
        int8_t delta;

        if (!ni->ni_rc_rssi_delta)
            delta = difference;
        else
            delta = (difference * 6 + ni->ni_rc_rssi_delta * 10) / 16;
        ni->ni_rc_rssi_delta = delta;
    }
    ni->ni_rc_rssi = rssi;
    g_ic.ic_scan_bss.rssi = sample;
}

struct ieee80211_node *cnx_rc_search(const uint8_t *bssid);

void cnx_rc_update_state_metric(struct ieee80211_node *ni, int metric, int op)
{
    int8_t maximum = 10;

    if (op == 1)
        ni->ni_rc_state_metric += metric;
    else if (op == 0)
        ni->ni_rc_state_metric = metric;
    if (ni->ni_rc_state_metric < 0)
        ni->ni_rc_state_metric = 0;
    if (g_cnxMgr.current_bss == ni)
        maximum = 15;
    if (ni->ni_rc_state_metric > maximum) {
        ni->ni_rc_state_metric = maximum;
        return;
    }
    if (!ni->ni_rc_state_metric && g_cnxMgr.current_bss != ni)
        cnx_remove_rc(ni);
}

static void cnx_probe_rc_tx_cb(struct esf_buf *eb)
{
    uint8_t *frame = (uint8_t *)eb->desc->buf;
    struct ieee80211_frame *wh;
    struct ieee80211_node *ni;

    if (eb->bit13)
        frame += 8;
    wh = (struct ieee80211_frame *)frame;
    ni = cnx_rc_search(wh->i_addr3);
    if (ni) {
        if (eb->txinfo->byte19 == 1)
            ni->ni_rc_age = 5;
        else
            cnx_rc_update_state_metric(ni, -3, 1);
    }

    if (!itwt_probe_rc_tx_cb(eb->txinfo->byte19))
        return;

    ni = cnx_get_next_rc();
    if (ni)
        cnx_probe_rc(ni, 0);
    else
        cnx_traverse_rc_lis_done(NULL, 0);
}

void cnx_rc_update_age(struct ieee80211_node *ni, int age, int op)
{
    if (op == 0) {
        ni->ni_rc_age = age;
        return;
    }

    if (op == 1)
        ni->ni_rc_age += age;
}

static int cnx_find_rc_position(struct ieee80211_node *ni, uint8_t count)
{
    for (uint8_t i = 0; ; i++) {
        if (i == count || g_cnxMgr.candidates[i]->ni_channel.chan == ni->ni_channel.chan)
            return i;
    }
}

void cnx_update_bss(struct ieee80211_node *ni, const struct ieee80211_scanparams *sp,
                    const struct ieee80211_frame *wh)
{
    memcpy(ni->ni_macaddr, wh->i_addr3, IEEE80211_ADDR_LEN);
    ieee80211_setup_rateset(&ni->ni_rates, sp->rates, sp->xrates, 15);
}

int64_t esp_mesh_get_tsf_time(void)
{
    return hal_get_tsf_time(0);
}

void cnx_update_bss_more(struct ieee80211_node *ni, const struct ieee80211_scanparams *sp, int probe_resp)
{
    struct ieee80211_node *bss = g_cnxMgr.current_bss;
    bool intval_changed;

    if (!sp->hecap)
        ni->ni_max_rate_he = 0;
    if (sp->wps)
        ni->ni_wps = true;
    if (g_ic.ic_mesh && g_wifi_nvs->beacon_interval != sp->bintval && g_ic.ic_vap[NET80211_IF_STA] &&
        g_ic.ic_vap[NET80211_IF_STA]->iv_state == IEEE80211_S_RUN && g_ic.ic_vap[NET80211_IF_STA]->iv_bss) {
        int min_intval = 1000;

        if (g_mesh_init_ps_type)
            min_intval = 300;

        if (sp->bintval >= min_intval)
            esp_mesh_quick_funcs.callback12(ni->ni_intval);
    }

    intval_changed = false;
    if (ni->ni_intval != sp->bintval) {
        ni->ni_intval = sp->bintval;
        intval_changed = true;
    }

    if (g_ic.ic_vap[NET80211_IF_STA]->byte320 != 5) {
        if (sp->rsnxe) {
            if (ni->ni_sta_rsnxe) {
                if (ni->ni_sta_rsnxe[1] < sp->rsnxe[1]) {
                    g_osi_funcs_p->_free(ni->ni_sta_rsnxe);
                    ni->ni_sta_rsnxe = g_osi_funcs_p->_wifi_malloc(sp->rsnxe[1] + 2);
                }
            } else {
                ni->ni_sta_rsnxe = g_osi_funcs_p->_wifi_malloc(sp->rsnxe[1] + 2);
            }
            memcpy(ni->ni_sta_rsnxe, sp->rsnxe, sp->rsnxe[1] + 2);
            ni->ni_protected_twt = (sp->rsnxe[2] >> 4) & 1;
        } else {
            if (ni->ni_sta_rsnxe)
                g_osi_funcs_p->_free(ni->ni_sta_rsnxe);
            ni->ni_sta_rsnxe = NULL;
        }

        if (sp->rsn && sp->rsn[1] <= sizeof(ni->ni_sta_rsn_ie) - 2) {
            ni->ni_sta_rsn_ie_len = sp->rsn[1] + 2;
            memcpy(ni->ni_sta_rsn_ie, sp->rsn, sp->rsn[1] + 2);
        } else if (g_ic.sta_authmode != 15 || sp->rsn) {
            memset(ni->ni_sta_rsn_ie, 0, sizeof(ni->ni_sta_rsn_ie));
            ni->ni_sta_rsn_ie_len = 0;
        }

        if (sp->rsne_override) {
            if (ni->ni_sta_rsne_override) {
                if (ni->ni_sta_rsne_override[1] < sp->rsne_override[1]) {
                    g_osi_funcs_p->_free(ni->ni_sta_rsne_override);
                    ni->ni_sta_rsne_override = g_osi_funcs_p->_wifi_malloc(sp->rsne_override[1] + 2);
                }
            } else {
                ni->ni_sta_rsne_override = g_osi_funcs_p->_wifi_malloc(sp->rsne_override[1] + 2);
            }
            memcpy(ni->ni_sta_rsne_override, sp->rsne_override, sp->rsne_override[1] + 2);
        } else {
            if (ni->ni_sta_rsne_override)
                g_osi_funcs_p->_free(ni->ni_sta_rsne_override);
            ni->ni_sta_rsne_override = NULL;
        }

        if (sp->rsnxe_override) {
            if (ni->ni_sta_rsnxe_override) {
                if (ni->ni_sta_rsnxe_override[1] < sp->rsnxe_override[1]) {
                    g_osi_funcs_p->_free(ni->ni_sta_rsnxe_override);
                    ni->ni_sta_rsnxe_override = g_osi_funcs_p->_wifi_malloc(sp->rsnxe_override[1] + 2);
                }
            } else {
                ni->ni_sta_rsnxe_override = g_osi_funcs_p->_wifi_malloc(sp->rsnxe_override[1] + 2);
            }
            memcpy(ni->ni_sta_rsnxe_override, sp->rsnxe_override, sp->rsnxe_override[1] + 2);
        } else {
            if (ni->ni_sta_rsnxe_override)
                g_osi_funcs_p->_free(ni->ni_sta_rsnxe_override);
            ni->ni_sta_rsnxe_override = NULL;
        }

        if (sp->wpa && sp->wpa[1] <= sizeof(ni->ni_rsn_ie) - 2) {
            ni->ni_rsn_ie_len = sp->wpa[1] + 2;
            memcpy(ni->ni_rsn_ie, sp->wpa, sp->wpa[1] + 2);
        } else {
            memset(ni->ni_rsn_ie, 0, sizeof(ni->ni_rsn_ie));
            ni->ni_rsn_ie_len = 0;
        }

        ni->ni_sta_pmf_enabled = g_ic.sta_pmf_enabled;
        ni->byte764 = g_ic.sta_pmf_enabled != 0;
        ni->ni_sta_pairwise_cipher = g_ic.sta_pairwise_cipher;
        ni->ni_sta_sae_h2e = g_ic.byte664 != 0;
        ni->ni_sta_sae_pk = g_ic.sta_sae_pk != 0;
        ni->ni_sta_dot11_authmode = g_ic.byte516;
        ni->ni_sta_authmode = g_ic.sta_authmode;
        ni->ni_sta_group_cipher = g_ic.sta_group_cipher;
        ni->ni_sta_mgmt_group_cipher = g_ic.sta_mgmt_group_cipher;
    }

    if (!probe_resp && sp->tim) {
        ni->ni_dtim_count = sp->tim->count;
        ni->ni_dtim_period = sp->tim->period;
    }
    ni->ni_erp = sp->erp;
    memcpy(&ni->ni_tstamp, sp->tstamp, sizeof(ni->ni_tstamp));
    if (g_ic.ic_mesh && ieee80211_sta_is_connected()) {
        esp_mesh_quick_funcs.fn116(ni->ni_intval, is_connected_sync, intval_changed, 0);
        is_connected_sync = 1;
        if (g_mesh_init_ps_type && esp_mesh_quick_funcs.fn144())
            cnx_sta_pm(1, ni);
    }

    if (((ni->ni_capinfo ^ sp->capinfo) & IEEE80211_CAPINFO_SHORT_SLOTTIME) && ni == bss)
        ieee80211_set_shortslottime(&g_ic, sp->capinfo & IEEE80211_CAPINFO_SHORT_SLOTTIME);
    ni->ni_capinfo = sp->capinfo;
    if ((ni->ni_vap->iv_flags & IEEE80211_F_WME) && sp->wme) {
        ni->ni_flags |= IEEE80211_NODE_QOS;
        if (ieee80211_parse_wmeparams(ni, sp->wme) > 0 && ni == bss)
            ieee80211_wme_updateparams(ni, ni->ni_wme_params);
    } else if (ni->ni_wme_params[0]) {
        memset(ni->ni_wme_params, 0, sizeof(ni->ni_wme_params));
    }

    ni->ni_last_rx_time = hal_now();
    ieee80211_setup_rates(ni, sp->rates, sp->xrates, 0);
    ieee80211_setup_phy_mode(ni, sp->htcap && ieee80211_is_ht_cipher(), 0,
                             sp->hecap && ieee80211_is_he_cipher());
    if (sp->htcap && sp->htinfo && (ni->ni_vap->iv_flags_ht & IEEE80211_FHT_HT)) {
        ieee80211_ht_updateparams(ni, sp->htcap, sp->htinfo);
    } else if (ni->ni_channel.second) {
        ni->ni_channel.second = 0;
        if (ni->ni_vap->iv_bss == ni) {
            ni->ni_vap->iv_channel.second = 0;
            ieee80211_update_channel(&ni->ni_channel);
        }
    }
    if (sp->hecap && sp->heopr && (ni->ni_vap->word552 & 1))
        ieee80211_he_updateparams(ni, sp->hecap, sp->heopr, sp->mu_edca, sp->spatial_reuse, sp->uora,
                                  sp->color_change);
    ieee80211_regdomain_update_in_connect(ni, sp->country);
    ieee80211_set_max_rate(ni);
    if ((g_ic.word580 & 1) && sp->obss_scan)
        ieee80211_parse_obss_scan_param(ni, sp->obss_scan);
}

void send_ap_probe(void)
{
    struct ieee80211_node *ni = g_ic.ic_vap[NET80211_IF_STA]->iv_bss;
    struct wifi_nvs *nvs = g_wifi_nvs;
    uint8_t macaddr[IEEE80211_ADDR_LEN];

    wifi_get_macaddr(0, macaddr);
    if (!ni) {
        g_ic.ic_vap[NET80211_IF_STA]->byte148 = 5;
    } else {
        int result;

        pm_send_probe_start();
        if (g_ic.ic_vap[NET80211_IF_STA]->byte148 < 3)
            result = ieee80211_send_probereq(ni, macaddr, ni->ni_macaddr, ni->ni_macaddr,
                                             nvs->sta_ssid.ssid, nvs->sta_ssid.len, 0, 0);
        else
            result = ieee80211_send_probereq(ni, macaddr, ieee80211_ethbroadcast, ieee80211_ethbroadcast,
                                             nvs->sta_ssid.ssid, nvs->sta_ssid.len, 0, 0);
        if (result)
            pm_send_probe_stop();
    }
    g_ic.ic_vap[NET80211_IF_STA]->byte148++;
    g_osi_funcs_p->_timer_disarm(g_ic.ic_vap[NET80211_IF_STA]->timer24);
    g_osi_funcs_p->_timer_arm(g_ic.ic_vap[NET80211_IF_STA]->timer24, 500, false);
}

void mgd_probe_send_timeout_process(void)
{
    if (!g_ic.ic_vap[NET80211_IF_STA]->byte148) {
        g_osi_funcs_p->_timer_disarm(g_ic.ic_vap[NET80211_IF_STA]->timer24);
        g_osi_funcs_p->_timer_done(g_ic.ic_vap[NET80211_IF_STA]->timer24);
        g_osi_funcs_p->_timer_setfn(g_ic.ic_vap[NET80211_IF_STA]->timer24, cnx_beacon_timeout, NULL);
        g_osi_funcs_p->_timer_arm(g_ic.ic_vap[NET80211_IF_STA]->timer24,
                                  g_ic.ic_vap[NET80211_IF_STA]->iv_inactive_time * 1000 >> 1, false);
        return;
    }

    if (g_ic.ic_vap[NET80211_IF_STA]->byte148 <= 4) {
        g_osi_funcs_p->_timer_done(g_ic.ic_vap[NET80211_IF_STA]->timer24);
        g_osi_funcs_p->_timer_setfn(g_ic.ic_vap[NET80211_IF_STA]->timer24, mgd_probe_send_timeout, NULL);
        send_ap_probe();
        return;
    }

    g_osi_funcs_p->_timer_done(g_ic.ic_vap[NET80211_IF_STA]->timer24);
    g_osi_funcs_p->_timer_setfn(g_ic.ic_vap[NET80211_IF_STA]->timer24, cnx_beacon_timeout, NULL);
    pm_send_probe_stop();
    CNX_LOGI(80, "ap_probe_send over, reset wifi status to disassoc");
    ieee80211_sta_new_state(&g_ic, IEEE80211_S_INIT, 0xc800);
    if (gScanStruct.byte70 & 1) {
        CNX_LOGD(81, "connect status %d -> %d", g_ic.ic_vap[NET80211_IF_STA]->byte320, 3);
        g_ic.ic_vap[NET80211_IF_STA]->byte320 = 3;
    } else {
        CNX_LOGD(82, "connect status %d -> %d", g_ic.ic_vap[NET80211_IF_STA]->byte320, 0);
        g_ic.ic_vap[NET80211_IF_STA]->byte320 = 0;
    }
}

struct ieee80211_node *cnx_node_alloc(const uint8_t *macaddr)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_AP];
    struct ieee80211_node *ni;

    for (uint8_t aid = 1; aid <= g_wifi_nvs->ap_max_connection; aid++) {
        if (cnx_aid_is_free(vap, aid)) {
            ni = g_osi_funcs_p->_wifi_zalloc(sizeof(*ni));
            if (aid <= IEEE80211_AID_NODE_MAX)
                vap->iv_aid_node[aid] = ni;
            else
                vap->iv_aid_node_ext[aid - IEEE80211_AID_NODE_MAX - 1] = ni;
            if (!ni)
                return NULL;

            cnx_bss_init(ni, vap);
            ni->ni_ucastkey_idx = aid + 7;
            if (g_ic.ic_keys[ni->ni_ucastkey_idx]) {
                ic_del_key(ni->ni_ucastkey_idx);
                g_osi_funcs_p->_free(g_ic.ic_keys[ni->ni_ucastkey_idx]);
                g_ic.ic_keys[ni->ni_ucastkey_idx] = NULL;
            }
            if (aid <= IEEE80211_AID_NODE_MAX)
                memcpy(vap->iv_aid_node[aid]->ni_macaddr, macaddr, IEEE80211_ADDR_LEN);
            else
                memcpy(vap->iv_aid_node_ext[aid - IEEE80211_AID_NODE_MAX - 1]->ni_macaddr, macaddr, IEEE80211_ADDR_LEN);
            ni->ni_vap = vap;
            vap->iv_aid_bitmap |= 1 << aid;

            return ni;
        }
    }

    return NULL;
}

static void update_ic_params_using_bss(struct ieee80211_node *ni)
{
    if (ni) {
        uint8_t dot11_authmode = ni->ni_sta_dot11_authmode;
        uint8_t authmode = ni->ni_sta_authmode;

        g_ic.byte527 = 0;
        g_ic.sta_pairwise_cipher = ni->ni_sta_pairwise_cipher;
        ni->ni_pairwise_cipher = ni->ni_sta_pairwise_cipher;
        ni->ni_auth_alg = 0;
        g_ic.byte516 = dot11_authmode;
        g_ic.sta_authmode = authmode;
        g_ic.sta_group_cipher = ni->ni_sta_group_cipher;
        g_ic.sta_pmf_enabled = ni->ni_sta_pmf_enabled;
        g_ic.byte664 = ni->ni_sta_sae_h2e;
        g_ic.sta_sae_pk = ni->ni_sta_sae_pk;
        g_ic.sta_mgmt_group_cipher = ni->ni_sta_mgmt_group_cipher;
    } else {
        g_ic.byte516 = 0;
        g_ic.sta_authmode = 0;
        g_ic.sta_pairwise_cipher = 0;
        g_ic.sta_group_cipher = 0;
        g_ic.byte664 = 0;
        g_ic.sta_sae_pk = 0;
        g_ic.sta_pmf_enabled = 0;
        g_ic.sta_mgmt_group_cipher = 0;
        g_ic.byte527 = 0;
    }
}

static int cnx_connect_rc_list(struct ieee80211_node *ni)
{
    while (ni) {
        WIFI_LOGD(36, WIFI_LOG_MODULE_WIFI, 5, "ap found, mac=%02x:%02x:%02x:%02x:%02x:%02x",
                  ni->ni_macaddr[0], ni->ni_macaddr[1], ni->ni_macaddr[2],
                  ni->ni_macaddr[3], ni->ni_macaddr[4], ni->ni_macaddr[5]);
        update_ic_params_using_bss(ni);
        if (g_ic.ic_vap[NET80211_IF_STA]->byte320 == 3) {
            CNX_LOGD(37, "connect status %d -> %d", g_ic.ic_vap[NET80211_IF_STA]->byte320, 1);
            g_ic.ic_vap[NET80211_IF_STA]->byte320 = 1;
        }
        WIFI_LOGV(38, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "bssid=%02x:%02x:%02x:%02x:%02x:%02x, LR=%d",
                  ni->ni_macaddr[0], ni->ni_macaddr[1], ni->ni_macaddr[2],
                  ni->ni_macaddr[3], ni->ni_macaddr[4], ni->ni_macaddr[5], ni->ni_lr);
        if (ni->ni_lr)
            ap_no_lr = false;
        else
            ap_no_lr = true;
        if (g_ic.wpa_cb && !g_ic.wpa_cb->wpa_sta_connect(ni->ni_macaddr))
            return 0;
        cnx_add_to_blacklist(ni->ni_macaddr);
        cnx_remove_rc(ni);
        CNX_LOGD(39, "get next bss");
        ni = cnx_choose_rc();
    }

    return -1;
}

__attribute__((weak)) void cnx_node_remove(struct ieee80211_node *ni)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_AP];

    for (uint8_t aid = 1; aid <= g_wifi_nvs->ap_max_connection; aid++) {
        struct ieee80211_node *node;

        if (aid <= IEEE80211_AID_NODE_MAX)
            node = vap->iv_aid_node[aid];
        else
            node = vap->iv_aid_node_ext[aid - IEEE80211_AID_NODE_MAX - 1];
        if (node == ni) {
            if (g_ic.wpa_cb)
                g_ic.wpa_cb->wpa_ap_remove(ni->ni_macaddr);
            ic_del_key(ni->ni_ucastkey_idx);
            g_osi_funcs_p->_free(g_ic.ic_keys[ni->ni_ucastkey_idx]);
            g_ic.ic_keys[ni->ni_ucastkey_idx] = NULL;
            ieee80211_pwrsave_node_cleanup(ni);
            if (ni->ni_htcap & IEEE80211_HTCAP_40INTOLERANT)
                vap->byte578--;
            if (ni->ni_flags & IEEE80211_NODE_HT) {
                ieee80211_ht_node_cleanup(ni);
            } else if (ni->ni_nonht) {
                ni->ni_nonht = 0;
                if (vap->byte573)
                    vap->byte573--;
            }

            if (!vap->byte578 && !vap->byte573 && (vap->iv_flags_ht & IEEE80211_FHT_USEHT40)) {
                ieee80211_set_phy_bw(WIFI_IF_AP, WIFI_BW40, chm_get_current_band());
                ieee80211_update_channel(&vap->iv_channel);
            }
            if (hostap_ht_operation_update(vap) > 0)
                g_ic.byte540 = 1;
            g_osi_funcs_p->_free(ni);
            g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
            if (aid <= IEEE80211_AID_NODE_MAX)
                vap->iv_aid_node[aid] = NULL;
            else
                vap->iv_aid_node_ext[aid - IEEE80211_AID_NODE_MAX - 1] = NULL;
            vap->iv_aid_bitmap &= ~(1 << aid);
            g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);

            return;
        }
    }
}

WIFI_IRAM_SECTION(87) struct ieee80211_node *cnx_node_search(const uint8_t *macaddr)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_AP];
    struct ieee80211_node *ni;
    uint8_t aid;

    if (!vap) {
        CNX_ASSERT_LOGE(88, "%s %d\n", "wl_cnx.c", 2802);
        while (1)
            ;
    }

    for (aid = 0; aid <= g_wifi_nvs->ap_max_connection; aid++) {
        if (macaddr[0] & 1)
            return vap->iv_aid_node[0];

        if (aid <= IEEE80211_AID_NODE_MAX)
            ni = vap->iv_aid_node[aid];
        else
            ni = vap->iv_aid_node_ext[aid - IEEE80211_AID_NODE_MAX - 1];

        if (ni && !memcmp(macaddr, ni->ni_macaddr, IEEE80211_ADDR_LEN))
            return ni;
    }

    return NULL;
}

WIFI_IRAM_SECTION(89) bool cnx_node_is_existing(const struct ieee80211_node *node)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_AP];
    struct ieee80211_node *ni;

    if (!vap) {
        CNX_ASSERT_LOGE(90, "%s %d\n", "wl_cnx.c", 2822);
        while (1)
            ;
    }

    for (uint8_t aid = 1; aid <= g_wifi_nvs->ap_max_connection; aid++) {
        if (aid <= IEEE80211_AID_NODE_MAX)
            ni = vap->iv_aid_node[aid];
        else
            ni = vap->iv_aid_node_ext[aid - IEEE80211_AID_NODE_MAX - 1];

        if (ni == node)
            return true;
    }

    return false;
}

static bool cnx_aid_is_free(struct ieee80211vap *vap, uint8_t aid)
{
    if (aid <= IEEE80211_AID_NODE_MAX)
        return !vap->iv_aid_node[aid];

    return !vap->iv_aid_node_ext[aid - IEEE80211_AID_NODE_MAX - 1];
}

bool cnx_is_any_node_connected(void)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_AP];

    if (!vap)
        return false;

    /* The vendor indexes iv_aid_node up to ap_max_connection without
     * switching to iv_aid_node_ext. */
    for (int aid = 1; aid <= g_wifi_nvs->ap_max_connection; aid++) {
        if (vap->iv_aid_node[aid])
            return true;
    }

    return false;
}

bool cnx_is_any_node_connecting(void)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_AP];
    struct ieee80211_node *ni;

    if (!vap)
        return false;

    for (int aid = 1; aid <= g_wifi_nvs->ap_max_connection; aid++) {
        if (aid <= IEEE80211_AID_NODE_MAX)
            ni = vap->iv_aid_node[aid];
        else
            ni = vap->iv_aid_node_ext[aid - IEEE80211_AID_NODE_MAX - 1];

        if (ni && !(ni->ni_flags & IEEE80211_NODE_AUTH))
            return true;
    }

    return false;
}

bool wifi_softap_staconnected_event_policy(int enable)
{
    if (enable == 1) {
        join_deny_flag |= JOIN_DENY_STACONNECTED_EVENT;
        return true;
    }

    if (enable == 0) {
        join_deny_flag &= ~JOIN_DENY_STACONNECTED_EVENT;
        return true;
    }

    return false;
}

bool wifi_softap_toomany_deny(void)
{
    wifi_mode_t mode = g_wifi_nvs->mode;

    if ((mode == WIFI_MODE_AP || mode == WIFI_MODE_APSTA) && (join_deny_flag & JOIN_DENY_TOOMANY_ENABLE)) {
        join_deny_flag |= JOIN_DENY_TOOMANY;
        return true;
    }

    return false;
}

void cnx_sta_pm(int enable, struct ieee80211_node *ni)
{
    if (enable) {
        uint16_t aid = IEEE80211_AID(ni->ni_associd);
        bool twt = (ni->ni_flags & IEEE80211_NODE_HE) && (g_ic.ic_vap[NET80211_IF_STA]->word552 & 1);

        pm_start(0, aid, ni->ni_macaddr, ni->ni_intval, ni->ni_tsf_rx_time, ni->ni_tstamp,
                 ni->ni_mbssid_index ? ni->ni_mbssid_tx_bssid : ni->ni_macaddr, ni->ni_mbssid_max_indicator,
                 ni->ni_mbssid_index, twt);
        pm_set_bss_max_idle(ni->ni_bss_max_idle_period);
        pm_enable_keep_alive_timer();
    } else {
        ieee80211_close_all_twt_sessions();
        pm_stop(0);
        pm_disable_keep_alive_timer();
    }
}

void cnx_beacon_timeout_process(void)
{
    if (g_ic.ic_vap[NET80211_IF_STA]->byte148) {
        WIFI_LOGD(78, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "Beacon timeout process already ongoing");
        return;
    }

    CNX_LOGI(79, "bcn_timeout,ap_probe_send_start");
    wifi_event_post(WIFI_EVENT_STA_BEACON_TIMEOUT, NULL, 0);
    if (g_ic.ic_mesh && !g_mesh_is_root && g_mesh_init_ps_type && pm_is_open())
        cnx_sta_pm(0, NULL);

    g_ic.ic_vap[NET80211_IF_STA]->byte148 = 0;
    g_osi_funcs_p->_timer_done(g_ic.ic_vap[NET80211_IF_STA]->timer24);
    g_osi_funcs_p->_timer_setfn(g_ic.ic_vap[NET80211_IF_STA]->timer24, mgd_probe_send_timeout, NULL);
    send_ap_probe();
}

void ic_set_sta(unsigned int enable, struct ieee80211_node *ni)
{
    if (!ni || !ni->ni_vap)
        return;

    struct ieee80211vap *vap = ni->ni_vap;
    uint16_t aid = ni->ni_associd & 0xfff;
    const uint8_t *addr = ni->ni_macaddr;
    bool ap;
    uint8_t index;

    if (vap->iv_ifidx == WIFI_IF_STA) {
        ap = false;
        index = 0;
    } else {
        ap = true;
        index = aid;
    }

    int phy_type = ieee80211_phy_type_get(ni);
    struct ic_trc_config config;

    memset(&config, 0, sizeof(config));
    config.enable = enable;
    config.addr = addr;
    config.ifidx = ap;
    config.index = index;
    config.aid = aid;
    config.phy_type = phy_type;
    config.rssi = ni->ni_rc_rssi;
    config.lr_rateset = &ni->ni_lr_rateset;
    config.max_rate = ni->ni_max_rate;
    config.rate_sig = ni->ni_rate_sig;
    config.ampdu_param = ni->ni_htparam;
    if (enable) {
        config.phymode = ni->ni_phymode;
        config.noise = vap->iv_noise;
        config.ht_ampdu_factor = ni->ni_ht_ampdu_factor;
        config.ht_mpdu_density = ni->ni_ht_mpdu_density;
        if (ni->ni_phymode == IEEE80211_PHYMODE_11AX) {
            config.he_packet_padding = ni->byte852;
            WIFI_LOGI(99, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0),
                      "(he)ppe_thresholds_present:%d, nominal_packet_padding(rx:%d, cfg:%d)",
                      ni->ni_he_ppe_thresholds_present, ni->ni_he_nominal_packet_padding, ni->byte852);
            if (ni->ni_max_rate == 172)
                config.phymode = IEEE80211_PHYMODE_11BGN;
            config.he_packet_padding = ap ? 2 : config.he_packet_padding;
        } else if (ni->ni_phymode == IEEE80211_PHYMODE_11AC && config.max_rate == 144) {
            config.phymode = IEEE80211_PHYMODE_11BGN;
        }
    }
    ic_set_trc(&config);

    if (config.enable) {
        if (ni->ni_phymode == IEEE80211_PHYMODE_11AX) {
            hal_he_set_mmss_and_aid(ap, config.ht_mpdu_density, config.aid, ni->ni_mbssid_index);
            hal_he_set_packet_padding_us(config.he_packet_padding << 3);
            if (!ap)
                hal_he_bsr_init();
            ic_set_he_min_subframe_len_tab(config.ht_mpdu_density);
            ic_set_he_rts_threshold_bytes_tab(ni->ni_txop_rts_threshold, config.he_packet_padding);
        } else {
            hal_he_disable_rts_threshold();
        }

        bool ht = (ni->ni_flags & IEEE80211_NODE_HT) && (vap->iv_flags_ht & IEEE80211_FHT_HT);
        bool he = (ni->ni_flags & IEEE80211_NODE_HE) && (vap->word552 & 1);

        WIFI_LOGI(100, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0),
                  "ifidx:%d, rssi:%d, nf:%d, phytype(0x%x, %s), phymode(0x%x, %s), max_rate:%d, he:%d, vht:%d, ht:%d",
                  ap, ni->ni_rc_rssi, vap->iv_noise, phy_type, phytype2str(phy_type), ni->ni_phymode,
                  phymode2str(ni->ni_phymode, 1), config.max_rate, he, 0, ht);
        if (ht) {
            uint8_t factor = ni->ni_htparam & 3;
            uint8_t density = (ni->ni_htparam >> 2) & 7;

            WIFI_LOGI(101, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0),
                      "(ht)max.RxAMPDULenExponent:%d(%d bytes), MMSS:%d(%s)", factor, (1 << (factor + 13)) - 1,
                      density, spacing2str(density));
        }
    }

    if (ap) {
        g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
        if (enable) {
            g_ic.byte494++;
        } else if (g_ic.byte494) {
            g_ic.byte494--;
        }
        g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
    }
}

static void cnx_probe_rc_tx_cb(struct esf_buf *eb);

void cnx_sta_leave(struct ieee80211vap *vap, struct ieee80211_node *ni)
{
    if (ni->ni_associd) {
        ic_set_sta(0, ni);
        cnx_sta_pm(0, ni);
    }
    hal_he_set_bss_color(0, false, 0, false);
    CNX_LOGD(74, "stop CSA timer");
    g_osi_funcs_p->_timer_disarm(&cnx_csa_timer);
    g_osi_funcs_p->_timer_done(&cnx_csa_timer);
    g_osi_funcs_p->_timer_disarm(&sta_csa_timer);
    g_osi_funcs_p->_timer_done(&sta_csa_timer);
    g_ic.byte495 = 0;
    g_osi_funcs_p->_timer_disarm(ni->timer776);
    g_osi_funcs_p->_timer_done(ni->timer776);
    g_osi_funcs_p->_timer_disarm(ni->timer796);
    g_osi_funcs_p->_timer_done(ni->timer796);
    g_osi_funcs_p->_timer_disarm(ni->ni_obss_scan_timer);
    g_osi_funcs_p->_timer_done(ni->ni_obss_scan_timer);
    g_osi_funcs_p->_timer_disarm(vap->timer84);
    g_osi_funcs_p->_timer_done(vap->timer84);
    if (g_ic.sta_authmode == WPA2_AUTH_ENT || g_ic.sta_authmode == WPA2_AUTH_ENT_SHA256 ||
        g_ic.sta_authmode == WPA2_AUTH_ENT_SHA384_SUITE_B) {
        if (g_ic.wpa2_cb && g_ic.wpa2_cb->wpa2_deinit)
            g_ic.wpa2_cb->wpa2_deinit();
        g_ic.wpa2_ent_state = 0;
    }
    if (g_ic.wapi_ops && g_ic.wapi_ops->callback16)
        g_ic.wapi_ops->callback16(ieee80211_ethbroadcast);
    ieee80211_ht_node_cleanup(ni);
    g_cnxMgr.flags = 2;
    if (ni->byte10 & 2) {
        ni->byte10 &= ~2;
        cnx_rc_update_state_metric(ni, -7, 1);
        g_cnxMgr.node5220 = ni;
    }
    is_connected_sync = 0;
    if (!g_ic.ic_mesh || g_mesh_is_root || !g_mesh_self_organized || !g_wifi_nvs->sta_bssid_set ||
        memcmp(g_wifi_nvs->sta_bssid, ni->ni_macaddr, IEEE80211_ADDR_LEN)) {
        WIFI_LOGV(75, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "bss connection retry cnt=%d",
                  ni->ni_connect_retry_count);
        if (g_ic.ic_vap[NET80211_IF_STA]->byte320 != 6 && ni->ni_connect_retry_count) {
            ni->ni_connect_retry_count--;
            g_ic.wpa_cb->wpa_sta_clear_curr_pmksa();
            cnx_remove_from_blacklist(ni->ni_macaddr);
            ni->ni_flags &= ~IEEE80211_NODE_AUTH;
        } else {
            cnx_remove_rc(ni);
        }
        g_cnxMgr.current_bss = NULL;
    }

    if (g_ic.ic_vap[NET80211_IF_STA]->byte320 != 6 || !g_ic.sta_pmf_enabled) {
        CNX_LOGD(76, "connect status %d -> %d", g_ic.ic_vap[NET80211_IF_STA]->byte320, 0);
        g_ic.ic_vap[NET80211_IF_STA]->byte320 = 0;
        ic_del_key_all(0, g_ic.ic_mt_key_mask[0]);
        clear_ic_key(4);
        clear_ic_key(0);
        clear_ic_key(1);
    }
    g_sta_connected_flag = 0;
    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    vap->iv_bss = NULL;
    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
    ieee80211_update_phy_country();
    ieee80211_update_channel(NULL);
    ap_no_lr = false;
    WIFI_LOGD(77, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2) | WIFI_LOG_SUBMODULE(3), "filter: set rx policy=%d", 7);
    wifi_set_rx_policy(7);
    hal_he_set_bss_color(0, false, 0, false);
}

void cnx_sta_associated(struct ieee80211vap *vap, struct ieee80211_node *ni, bool reassoc)
{
    ic_set_sta(1, ni);
    g_osi_funcs_p->_timer_disarm(vap->timer24);
    g_osi_funcs_p->_timer_done(vap->timer24);
    g_osi_funcs_p->_timer_setfn(vap->timer24, cnx_beacon_timeout, NULL);
    g_osi_funcs_p->_timer_arm(vap->timer24, vap->iv_inactive_time * 1000, false);
    g_osi_funcs_p->_timer_disarm(&vap->iv_mgt_timer);
    g_osi_funcs_p->_timer_done(&vap->iv_mgt_timer);
    g_osi_funcs_p->_timer_setfn(&vap->iv_mgt_timer, cnx_handshake_timeout, NULL);
    if (g_misc_nvs->wps_type && g_misc_nvs->wps_status == WPS_STATUS_PENDING) {
        CNX_LOGD(83, "start 20s connect timer");
        g_osi_funcs_p->_timer_arm(&vap->iv_mgt_timer, 20000, false);
        if (g_ic.wps_cb && g_ic.wps_cb->wps_start_pending)
            g_ic.wps_cb->wps_start_pending();
    } else if (g_ic.sta_authmode == WPA2_AUTH_ENT ||
               g_ic.sta_authmode == WPA2_AUTH_ENT_SHA256 ||
               g_ic.sta_authmode == WPA2_AUTH_ENT_SHA384_SUITE_B) {
        if (g_ic.wpa2_cb && g_ic.wpa2_cb->wpa2_init) {
            if (g_ic.wpa2_cb->wpa2_init()) {
                CNX_LOGD(84, "start 1s connect timer for 4 way handshake");
                g_osi_funcs_p->_timer_arm(&vap->iv_mgt_timer, 1000, false);
            } else {
                CNX_LOGD(85, "start 30s connect timer for 4 way handshake");
                g_osi_funcs_p->_timer_arm(&vap->iv_mgt_timer, 30000, false);
                if (g_ic.wpa2_cb && g_ic.wpa2_cb->wpa2_start)
                    g_ic.wpa2_cb->wpa2_start();
            }
        }
    } else {
        CNX_LOGD(86, "start 10s connect timer for 4 way handshake");
        g_osi_funcs_p->_timer_arm(&vap->iv_mgt_timer, 10000, false);
    }
}

__attribute__((weak)) void cnx_node_leave(struct ieee80211_node *ni)
{
    struct ieee80211vap *vap;
    wifi_event_ap_stadisconnected_t event;
    uint16_t aid;

    NET80211_ASSERT(91, ni && (vap = ni->ni_vap), "wl_cnx.c", 2878);

    g_osi_funcs_p->_timer_disarm(ni->timer316);
    g_osi_funcs_p->_timer_done(ni->timer316);
    if (vap->iv_aid_node[0] == ni)
        return;

    if (ni->byte764) {
        g_osi_funcs_p->_timer_disarm(ni->timer776);
        g_osi_funcs_p->_timer_done(ni->timer776);
        g_osi_funcs_p->_timer_disarm(ni->timer796);
        g_osi_funcs_p->_timer_done(ni->timer796);
    }

    aid = IEEE80211_AID(ni->ni_associd);
    if (aid)
        WIFI_LOGI(92, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                  "station: %02x:%02x:%02x:%02x:%02x:%02x leave, AID = %d, reason = %d, bss_flags is %d, bss:%p",
                  ni->ni_macaddr[0], ni->ni_macaddr[1], ni->ni_macaddr[2], ni->ni_macaddr[3], ni->ni_macaddr[4],
                  ni->ni_macaddr[5], aid, ni->half1260, ni->ni_flags, ni);
    else
        WIFI_LOGI(93, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                  "removing station <%02x:%02x:%02x:%02x:%02x:%02x> after unsuccessful auth/assoc, AID = %d",
                  ni->ni_macaddr[0], ni->ni_macaddr[1], ni->ni_macaddr[2], ni->ni_macaddr[3], ni->ni_macaddr[4],
                  ni->ni_macaddr[5], aid);

    if (g_ic.ic_mesh) {
        if (ni->byte762) {
            memcpy(event.mac, ni->ni_macaddr, sizeof(event.mac));
            event.aid = ni->ni_associd;
            event.is_mesh_child = true;
            event.reason = ni->half1260 ? ni->half1260 : 1;
            wifi_event_post(WIFI_EVENT_AP_STADISCONNECTED, &event, sizeof(event));
        } else {
            vap->iv_aid_node[0]->ni_non_mesh_connections++;
        }
    }

    if (ni->ni_flags & IEEE80211_NODE_AUTH) {
        if (!ni->ni_associd)
            goto remove;

        if (!g_ic.ic_mesh || !ni->byte762) {
            memcpy(event.mac, ni->ni_macaddr, sizeof(event.mac));
            event.aid = ni->ni_associd;
            event.is_mesh_child = false;
            event.reason = ni->half1260 ? ni->half1260 : 1;
            wifi_event_post(WIFI_EVENT_AP_STADISCONNECTED, &event, sizeof(event));
        }
    }

    if (ni->ni_flags & IEEE80211_NODE_PWR_MGT)
        ieee80211_set_tim(ni, 0);
    ic_set_sta(0, ni);
    g_ic.half436 &= ~(1 << ni->ni_associd);
    ni->ni_associd = 0;
    if (vap->iv_aid_node[0] != ni)
        ni->ni_flags &= ~IEEE80211_NODE_AUTH;
    ieee80211_update_channel(NULL);

remove:
    cnx_node_remove(ni);
}

void cnx_node_join(struct ieee80211_node *ni, int subtype)
{
    bool spp_capable = false;
    bool spp_required = false;
    char phy[8];
    struct ieee80211vap *vap;
    uint16_t aid;
    uint16_t map;

    if (!ni || !ni->ni_vap) {
        CNX_ASSERT_LOGE(94, "%s %d\n", "wl_cnx.c", 3028);
        while (1)
            ;
    }
    vap = ni->ni_vap;
    CNX_LOGD(95, "bss=%p, resp=%d join", ni, subtype);
    if (!memcmp(ni->ni_macaddr, ieee80211_ethbroadcast, IEEE80211_ADDR_LEN)) {
        ieee80211_send_mgmt(ni, subtype, 17);
        CNX_LOGI(96, "max connection!");
        cnx_node_leave(ni);
        return;
    }

    for (aid = 1; aid < g_wifi_nvs->ap_max_connection + 1; aid++) {
        struct ieee80211_node *node;

        if (aid <= IEEE80211_AID_NODE_MAX)
            node = vap->iv_aid_node[aid];
        else
            node = vap->iv_aid_node_ext[aid - IEEE80211_AID_NODE_MAX - 1];
        if (node == ni)
            break;
    }
    if (aid >= g_wifi_nvs->ap_max_connection + 1)
        goto fail;

    ni->ni_associd = aid | 0xc000;
    map = g_ic.half436;
    g_ic.half436 = map | 1 << aid;
    ic_set_sta(1, ni);
    ieee80211_phy_mode_show(ni, phy);
    CNX_LOGI(97, "station: %02x:%02x:%02x:%02x:%02x:%02x join, AID=%d, %s, %s", ni->ni_macaddr[0],
             ni->ni_macaddr[1], ni->ni_macaddr[2], ni->ni_macaddr[3], ni->ni_macaddr[4], ni->ni_macaddr[5],
             IEEE80211_AID(ni->ni_associd), phy,
             ni->ni_channel.second == WIFI_SECOND_CHAN_NONE  ? "20"
             : ni->ni_channel.second == WIFI_SECOND_CHAN_ABOVE ? "40U"
                                                           : "40D");
    join_deny_flag |= JOIN_DENY_TOOMANY_ENABLE;
    if (g_ic.ic_mesh) {
        struct cnx_mesh_child_event event;

        event.sta.is_mesh_child = ni->byte762;
        event.byte8 = 0;
        memcpy(event.sta.mac, ni->ni_macaddr, IEEE80211_ADDR_LEN);
        event.sta.aid = ni->ni_associd;
        event.byte757 = ni->byte757;
        event.byte758 = ni->byte758;
        wifi_mesh_event_post(68, &event, sizeof(event));
    }
    if (g_wifi_nvs->ap_authmode <= WIFI_AUTH_WEP) {
        wifi_event_ap_staconnected_t event;

        event.is_mesh_child = g_ic.ic_mesh ? ni->byte762 : 0;
        memcpy(event.mac, ni->ni_macaddr, IEEE80211_ADDR_LEN);
        event.aid = ni->ni_associd;
        wifi_event_post(WIFI_EVENT_AP_STACONNECTED, &event, sizeof(event));
    }
    if (join_deny_flag & JOIN_DENY_TOOMANY) {
        join_deny_flag = 0;
        goto fail;
    }

    if (vap->byte168 != 3)
        ni->ni_flags |= IEEE80211_NODE_AUTH;
    else
        ni->ni_flags &= ~(IEEE80211_NODE_AUTH | IEEE80211_NODE_PWR_MGT);
    if (vap->iv_hostap_private) {
        wpa_station_join_param_t join;

        join.bssid = ni->ni_macaddr;
        join.wpa_ie = ni->ni_rsn_ie;
        join.rsnxe = ni->ni_rsnxe;
        join.pmf_enable = &ni->byte764;
        join.pairwise_cipher = &ni->ni_pairwise_cipher;
        join.rsn_selection_ie = ni->ni_owe_transition;
        join.owe_dhie = ni->ni_owe_dh;
        join.subtype = subtype;
        join.rsnxe_len = ni->ni_rsnxe_len;
        join.wpa_ie_len = ni->ni_rsn_ie_len;
        join.owe_dh_len = ni->ni_owe_dh_len;
        if (g_ic.wpa_cb->wpa_ap_join(&join))
            return;
        ni->byte36 = 1;
        join_deny_flag = 0;
        g_ic.wpa_cb->wpa_ap_get_peer_spp_msg(ni->ni_wpa_sm, &spp_capable, &spp_required);
        ieee80211_amsdu_negotiate(ni, spp_capable, spp_required);
    } else {
        CNX_LOGD(98, "join success, ap send assoc response");
        join_deny_flag = 0;
        ieee80211_send_mgmt(ni, subtype, 0);
    }
    if (ni->ni_flags & 0x01000000)
        ni->ni_flags &= ~0x01000000;
    if (g_ic.ic_mesh && !ni->byte762)
        vap->iv_aid_node[0]->ni_non_mesh_connections--;
    return;

fail:
    ieee80211_send_mgmt(ni, subtype, 17);
    cnx_node_leave(ni);
}

int cnx_start_obss_scan(void)
{
    if (cnx_can_do_obss_scan()) {
        struct ieee80211_node *ni = g_ic.ic_vap[NET80211_IF_STA]->iv_bss;

        ni->ni_nonht_chan_bitmap = 0;
        ni->ni_ht_coex_flags = 0;
        g_osi_funcs_p->_timer_setfn(ni->ni_obss_scan_timer, cnx_obss_scan_timeout, NULL);
        if (!ni->ni_obss_scan.trigger_interval) {
            ni->ni_obss_scan.trigger_interval = 120;
            WIFI_LOGD(106, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3),
                      "start obss scan, set default trigger interval to 120s");
        }
        WIFI_LOGI(107, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0), "start obss scan, interval: %d",
                  ni->ni_obss_scan.trigger_interval);
        g_osi_funcs_p->_timer_arm(ni->ni_obss_scan_timer, ni->ni_obss_scan.trigger_interval * 1000, false);
    } else {
        WIFI_LOGD(108, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "start obss scan: obss scan is stopped");
    }

    return 0;
}

void cnx_obss_scan_done_cb(void *arg, int status)
{
    clear_bss_queue();

    do {
        struct ieee80211_node *ni = g_ic.ic_vap[NET80211_IF_STA]->iv_bss;
        uint8_t *frm = NULL;
        struct esf_buf *eb;
        int nchans;
        int len;

        if (!cnx_can_do_obss_scan()) {
            WIFI_LOGD(9, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "send ht2040 coex frame: ignore");
            break;
        }

        WIFI_LOGD(10, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "obss scan done: send ht2040 coexist frame");
        nchans = cnx_obss_report_channel_count(ni);
        if (nchans < 0)
            break;

        len = nchans + 8;
        eb = ieee80211_getmgtframe(&frm, sizeof(struct ieee80211_frame), len);
        if (!eb) {
            WIFI_LOGE(12, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "ht2040 coex frame alloc fail");
            break;
        }

        uint8_t *act = frm;

        act[0] = IEEE80211_ACTION_CAT_PUBLIC;
        act[1] = 0;
        act[2] = 72;
        act[3] = 1;
        act[4] = ni->ni_ht_coex_flags;
        act[5] = 73;
        act[6] = nchans + 1;
        act[7] = 0;
        uint32_t bitmap = ni->ni_nonht_chan_bitmap;

        for (int chan = 0, i = 0; chan < 32; chan++) {
            if (bitmap & (1u << chan))
                act[8 + i++] = chan;
        }

        eb->prefix_len = sizeof(struct ieee80211_frame);
        eb->payload_len = len;
        WIFI_LOGI(13, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3),
                  "tx ht2040 coex frame: hdr=%d len=%d chan_num=%d", eb->prefix_len, eb->payload_len, nchans);
        ieee80211_set_tx_desc(ni, eb, 7, 0, 0);
        ieee80211_mgmt_output(ni, eb, IEEE80211_FC0_SUBTYPE_ACTION);
    } while (0);

    cnx_start_obss_scan();
}

int cnx_stop_obss_scan(void)
{
    struct ieee80211_node *ni = g_ic.ic_vap[NET80211_IF_STA]->iv_bss;

    if (ni) {
        g_osi_funcs_p->_timer_disarm(ni->ni_obss_scan_timer);
        g_osi_funcs_p->_timer_done(ni->ni_obss_scan_timer);
    }

    return 0;
}

bool cnx_auth_done(void)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_STA];
    struct ieee80211_node *bss = g_cnxMgr.current_bss;
    const struct wifi_ssid *ssid = &g_wifi_nvs->sta_ssid;
    struct wifi_owe_data *owe = sta_get_owe_data();
    struct ieee80211_node *ni = vap->iv_bss;
    char phy[8];
    char ssid_str[33];
    const char *security;
    const char *sae;
    wifi_event_sta_connected_t event;

    if (g_wifi_nvs->sta_owe && !g_wifi_nvs->sta_minauth && !memcmp(owe->bssid, ni->ni_macaddr, IEEE80211_ADDR_LEN))
        ssid = &owe->ssid;
    if (!ni) {
        WIFI_LOGW(109, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "auth is done, but sta is disconnected");
        return false;
    }
    if (ni->ni_flags & IEEE80211_NODE_AUTH)
        goto done;

    ieee80211_phy_mode_show(ni, phy);
    if (vap->iv_bss->ni_phymode == IEEE80211_PHYMODE_11AX)
        WIFI_LOGI(110, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3),
                  "(extcap)mbssid:%d, enhanced_mbssid_advertise:%d, complete_nontxbssid_profiles:%d, "
                  "twt_responder: %d",
                  vap->iv_bss->ni_he_extcap.mbssid, vap->iv_bss->ni_he_extcap.ema,
                  vap->iv_bss->ni_he_extcap.complete_nontx_bssid, vap->iv_bss->ni_he_extcap.twt_responder);

    ssid_str[32] = '\0';
    memcpy(ssid_str, ssid->ssid, sizeof(ssid->ssid));
    ni = vap->iv_bss;
    CNX_LOGI(111, "connected with %s, aid = %d, channel %d, %s, bssid = %02x:%02x:%02x:%02x:%02x:%02x", ssid_str,
             IEEE80211_AID(ni->ni_associd), ni->ni_channel.chan,
             ni->ni_channel.second == WIFI_SECOND_CHAN_NONE  ? "BW20"
             : ni->ni_channel.second == WIFI_SECOND_CHAN_ABOVE ? "40U"
                                                           : "40D",
             ni->ni_macaddr[0], ni->ni_macaddr[1], ni->ni_macaddr[2], ni->ni_macaddr[3], ni->ni_macaddr[4],
             ni->ni_macaddr[5]);

    security = cnx_security_str(bss);
    if (g_ic.byte516 == 6)
        sae = g_ic.byte664 ? " H2E" : " HUNT_AND_PECK";
    else
        sae = "";
    CNX_LOGI(112, "security: %s%s, phy: %s, rssi: %d, cipher(pairwise:0x%x, group:0x%x), pmf:%d", security, sae,
             phy, bss->ni_rc_rssi, g_ic.sta_pairwise_cipher, g_ic.sta_group_cipher, g_ic.sta_pmf_enabled);

    cnx_remove_rc_except(bss);
    cnx_clear_blacklist();
    if (!g_misc_nvs->wps_type || g_misc_nvs->wps_status != 2) {
        g_osi_funcs_p->_timer_disarm(&vap->iv_mgt_timer);
        g_osi_funcs_p->_timer_done(&vap->iv_mgt_timer);
        pm_on_coex_schm_status_config(0);
        if (g_osi_funcs_p->_coex_status_get())
            pm_on_coex_schm_process_restart();
    }
    if (!g_wifi_nvs->sta_bssid_set)
        memcpy(g_wifi_nvs->sta_bssid, vap->iv_bss->ni_macaddr, IEEE80211_ADDR_LEN);
    wifi_station_save_ap_channel(vap->iv_bss->ni_channel.chan);
    g_ic.byte616 = true;
    vap->iv_bss->byte36 = 0;
    vap->iv_bss->ni_flags |= IEEE80211_NODE_AUTH;
    bool mesh = g_ic.ic_mesh != NULL;

    g_sta_connected_flag = 1;
    if (!mesh || !g_mesh_init_ps_type)
        cnx_sta_pm(1, bss);
    pm_wake_done();

    memcpy(event.ssid, ssid->ssid, sizeof(event.ssid));
    event.ssid_len = ssid->len;
    memcpy(event.bssid, vap->iv_bssid, sizeof(event.bssid));
    event.channel = vap->iv_bss->ni_channel.chan;
    event.authmode = cnx_event_authmode(g_ic.sta_pairwise_cipher, g_ic.sta_authmode, vap->iv_bss);
    memcpy(vap->iv_bss->ni_ssid, ssid->ssid, sizeof(vap->iv_bss->ni_ssid));
    event.aid = IEEE80211_AID(vap->iv_bss->ni_associd);
    g_ic.wpa_cb->wpa_sta_connected_cb(bss->ni_macaddr);
    CNX_LOGD(113, "Send sta connected event");
    wifi_event_post(WIFI_EVENT_STA_CONNECTED, &event, sizeof(event));
    CNX_LOGD(114, "connect status %d -> %d", g_ic.ic_vap[NET80211_IF_STA]->byte320, 5);
    g_ic.ic_vap[NET80211_IF_STA]->byte320 = 5;
    bss->ni_connect_retry_count = 0;
    g_ic.ic_sta_ip = 0;
    ni = vap->iv_bss;
    ni->dword912 = 0;
    ni->ni_htc_omc.ul_mu_disable = 0;
    ni->ni_htc_omc.er_su_disable = 0;
    ni->ni_htc_omc.dl_mu_mimo_resounding_recommendation = 0;
    ni->ni_htc_omc.ul_mu_data_disable = 0;
    ni->ni_itwt_target_wake_time_offset = 0;
    ni->byte908 = 0;
    if (g_ic.ic_mesh) {
        esp_test_tx_addba_request = 0;
    } else if (esp_test_tx_addba_request && ieee80211_is_ht_cipher() && g_wifi_menuconfig.ampdu_tx_enable &&
               (vap->iv_bss->ni_phymode == IEEE80211_PHYMODE_11AC ||
                vap->iv_bss->ni_phymode == IEEE80211_PHYMODE_11AX ||
                vap->iv_bss->ni_phymode == IEEE80211_PHYMODE_11BGN)) {
        ieee80211_ampdu_request(vap->iv_bss, 0);
        ieee80211_ampdu_request(vap->iv_bss, 7);
        ieee80211_ampdu_request(vap->iv_bss, 5);
    }

done:
    cnx_start_obss_scan();

    return true;
}

WIFI_SLP_RX_IRAM_SECTION(115) void sta_reset_beacon_timeout(void)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_STA];

    if (!vap || !vap->iv_bss || vap->iv_state != IEEE80211_S_RUN || vap->byte148)
        return;

    g_osi_funcs_p->_timer_disarm(vap->timer24);
    if (pm_is_twt_start())
        g_osi_funcs_p->_timer_arm(vap->timer24, vap->half576 * 1000, false);
    else
        g_osi_funcs_p->_timer_arm(vap->timer24, vap->iv_inactive_time * 1000, false);
}

static int cnx_obss_report_channel_count(struct ieee80211_node *ni)
{
    if (ni->ni_nonht_chan_bitmap || ni->ni_ht_coex_flags) {
        int nchans = 0;

        ni->ni_ht_coex_flags |= 4;
        for (int chan = 0; chan < 32; chan++) {
            if (ni->ni_nonht_chan_bitmap & (1u << chan))
                nchans++;
        }
        return nchans;
    }

    WIFI_LOGD(11, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3),
              "obss scan done: don't need to send 2040 coexist frame");
    return -1;
}

WIFI_SLP_RX_IRAM_SECTION(116) uint16_t ieee80211_get_nvs_sta_inactive_time(void)
{
    return g_wifi_nvs->sta_inactive_time;
}

WIFI_SLP_RX_IRAM_SECTION(117) uint16_t sta_get_beacon_timeout(void)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_STA];

    if (vap && vap->iv_bss && vap->iv_state == IEEE80211_S_RUN) {
        if (pm_is_twt_start())
            return vap->half576;

        return vap->iv_inactive_time;
    }

    return g_wifi_nvs->sta_inactive_time;
}

void sta_twt_null_data_max_retry_times_reached(void)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_STA];

    if (vap && vap->iv_bss && vap->iv_state == IEEE80211_S_RUN) {
        WIFI_LOGW(118, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0),
                  "itwt null data max retry times reached, disconnect");
        ieee80211_sta_new_state(&g_ic, IEEE80211_S_INIT, 1024);
    }
}
