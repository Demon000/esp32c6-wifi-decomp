#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "esp_bit_defs.h"

#include "net80211_api.h"
#include "net80211_types.h"
#include "pp_api.h"
#include "pp_types.h"
#include "scan_types.h"
#include "chm_types.h"
#include "misc_nvs.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"
#include "wifi_osi.h"

#define SCAN_LOGD(n, format, ...) \
    WIFI_LOGD(n, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), format, ##__VA_ARGS__)

#define SCAN_LOGV(n, format, ...) \
    WIFI_LOG_AT(n, WIFI_LOG_VERBOSE, "verbose", WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), format, ##__VA_ARGS__)

#define SCAN_TIMER_SIG 7
#define SCAN_TIMER_INTER_CHAN 1
#define SCAN_TIMER_ENTER_OP_CHAN 2

#define SCAN_ACTIVE_TIME_MAX 1500
#define SCAN_PASSIVE_TIME_MAX 1500
#define SCAN_HOME_CHAN_DWELL_MIN 30
#define SCAN_HOME_CHAN_DWELL_MAX 150

#define SCAN_DEFAULT_ACTIVE_MAX 120
#define SCAN_DEFAULT_PASSIVE 360
#define SCAN_DEFAULT_HOME_CHAN_DWELL 30

#define IC_FLAGS_BIT14 BIT(14)

#define IEEE80211_CAPINFO_IBSS 0x0002
#define IEEE80211_CAPINFO_PRIVACY 0x0010

#define IEEE80211_CIPHER_TKIP 1
#define IEEE80211_CIPHER_WEP40 7
#define IEEE80211_CIPHER_WEP104 8

#define BSS_MEMBERSHIP_SELECTOR_SAE_H2E_ONLY 123
#define WLAN_RSNX_CAPAB_SAE_H2E BIT(5)
#define WLAN_RSNX_CAPAB_SAE_PK BIT(6)

extern struct scan_ctx *g_scan;
extern void *g_wifi_global_lock;

struct scan_ctx gScanStruct;

wifi_scan_default_params_t app_scan_params;

uint16_t scannum;

uint8_t connect_scan_flag;

static uint8_t g_scan_chan_list[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14};
static uint32_t s_owe_scan_flag;

int ieee80211_timer_process(uint32_t sig, uint8_t type, void *arg);
bool ppCheckTxIdle(int arg);
void scan_reset_default_app_params(void);
int scan_set_default_params(wifi_scan_default_params_t *params);
static void scan_next_channel(void);
static void scan_op_end(void *arg, int status);
void scan_enter_oper_channel_handler(void *arg, uint8_t status);
void wifi_gpio_debug(int gpio, int level);
void wifi_scan_restore_random_mac(void);
bool pm_is_force_return_home_chan(void);
void pm_coex_update_wifi_time_slice_state(uint64_t now, bool force);
void pm_coex_customized_wifi_time_slice(uint64_t start, uint64_t duration);
const struct chm_chan_info *chm_get_chan_info(uint8_t chan);
struct chm_chan *chm_get_home_channel(void);
bool ieee80211_regdomain_is_active_scan(uint8_t chan);
int ieee80211_send_probereq(struct ieee80211_node *ni, const uint8_t *source, const uint8_t *destination,
                            const uint8_t *bssid, const uint8_t *ssid, uint8_t ssid_len, uint32_t tx_cb_id, uint32_t arg7);
int wifi_get_macaddr(wifi_interface_t ifx, uint8_t *mac);
int chm_start_op(const struct chm_chan *chan, uint32_t min_dur, uint32_t max_dur, chm_op_cb_t start_cb,
                 chm_op_cb_t end_cb, void *arg);
extern const uint8_t ieee80211_ethbroadcast[6];

/* Bits of s_owe_scan_flag: which BSS of an OWE transition pair the scan saw
 * first, and an open BSS whose OWE partner is on another band. */
#define SCAN_OWE_OPEN_FIRST BIT(0)
#define SCAN_OWE_HIDDEN_FIRST BIT(1)
#define SCAN_OWE_OPEN_SKIPPED BIT(2)

#define WIFI_NVS_STA_BSSID 8
#define WIFI_NVS_STA_OWE_RECORD 46

#define WPA_PROTO_WPA BIT(0)
#define WPA_PROTO_RSN BIT(1)

#define WPA_KEY_MGMT_IEEE8021X BIT(0)
#define WPA_KEY_MGMT_PSK BIT(1)
#define WPA_KEY_MGMT_FT_IEEE8021X BIT(5)
#define WPA_KEY_MGMT_FT_PSK BIT(6)
#define WPA_KEY_MGMT_IEEE8021X_SHA256 BIT(7)
#define WPA_KEY_MGMT_PSK_SHA256 BIT(8)
#define WPA_KEY_MGMT_SAE BIT(10)
#define WPA_KEY_MGMT_FT_SAE BIT(11)
#define WPA_KEY_MGMT_WAPI_PSK BIT(12)
#define WPA_KEY_MGMT_IEEE8021X_SUITE_B_192 BIT(17)
#define WPA_KEY_MGMT_OWE BIT(22)
#define WPA_KEY_MGMT_DPP BIT(23)
#define WPA_KEY_MGMT_SAE_EXT_KEY BIT(26)
#define WPA_KEY_MGMT_PSK_ANY (WPA_KEY_MGMT_PSK | WPA_KEY_MGMT_FT_PSK | WPA_KEY_MGMT_PSK_SHA256)
#define WPA_KEY_MGMT_SAE_ANY (WPA_KEY_MGMT_SAE | WPA_KEY_MGMT_FT_SAE | WPA_KEY_MGMT_SAE_EXT_KEY)

#define WPA_CAPABILITY_MFPR BIT(6)
#define WPA_CAPABILITY_MFPC BIT(7)

/* The bits of scan_bss.phy_flags, in the order of wifi_ap_record_t. */
#define WIFI_PHY_11B BIT(0)
#define WIFI_PHY_11G BIT(1)
#define WIFI_PHY_11N BIT(2)
#define WIFI_PHY_LR BIT(3)
#define WIFI_PHY_11AX BIT(6)

#define IEEE80211_HTINFO_2NDCHAN 0x03
#define IEEE80211_HTINFO_2NDCHAN_ABOVE 0x01
#define IEEE80211_HTINFO_2NDCHAN_BELOW 0x03
#define IEEE80211_HTINFO_TXWIDTH_2040 0x04

#define IEEE80211_RATE_BASIC 0x80
#define IEEE80211_RATE_VAL 0x7f

#define SCAN_LOGW(n, format, ...) \
    WIFI_LOGW(n, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), format, ##__VA_ARGS__)

#define SCAN_LOGE(n, format, ...) \
    WIFI_LOGE(n, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), format, ##__VA_ARGS__)

bool sta_support_auto_mode_connect_passive_channel_hidden_ap(void);
bool scan_profile_check(const struct ieee80211_frame *wh, struct ieee80211_scanparams *params, int isprobe);
bool scan_update_scan_history(const char *ssid, uint8_t chan, uint8_t len, uint8_t ftm_responder);
int ieee80211_regdomain_update_in_scan(struct scan_bss *bss, const struct ieee80211_country_ie *ie);
struct ieee80211_node *cnx_rc_search(const uint8_t *bssid);
struct ieee80211_node *cnx_bss_alloc(const uint8_t *bssid, int rssi, uint8_t authmode);
void cnx_bss_init(struct ieee80211_node *ni, struct ieee80211vap *vap);
int cnx_add_rc(struct ieee80211_node *ni);
void cnx_rc_update_rssi(struct ieee80211_node *ni, int rssi, int smooth);
void cnx_rc_update_state_metric(struct ieee80211_node *ni, int metric, int op);
void cnx_rc_update_age(struct ieee80211_node *ni, int age, int op);
void cnx_update_bss(struct ieee80211_node *ni, const struct ieee80211_scanparams *sp, const struct ieee80211_frame *wh);
void cnx_update_bss_more(struct ieee80211_node *ni, const struct ieee80211_scanparams *sp, int probe_resp);
int sta_update_mbssid(struct ieee80211_node *ni, const struct ieee80211_scanparams *sp);
int ieee80211_update_twt(struct ieee80211_node *ni, const uint8_t *ie);
void ieee80211_amsdu_negotiate(struct ieee80211_node *ni, uint8_t capable, uint8_t required);
int wifi_mesh_event_post(int32_t event_id, void *event_data, size_t event_data_size);
extern volatile bool g_mesh_is_root;
extern int g_mesh_init_ps_type;
extern struct chm_context *g_chm;

static void scan_enter_oper_channel(void *arg)
{
    ieee80211_timer_process(SCAN_TIMER_SIG, SCAN_TIMER_ENTER_OP_CHAN, arg);
}

static void scan_inter_channel_timeout(void *arg)
{
    ieee80211_timer_process(SCAN_TIMER_SIG, SCAN_TIMER_INTER_CHAN, arg);
}

static void scan_send_probe(void)
{
    uint8_t macaddr[6];

    wifi_get_macaddr(WIFI_IF_STA, macaddr);

    for (; g_scan->probe_index <= 1; g_scan->probe_index++) {
        if (g_scan->probe_ssid_type[g_scan->probe_index])
            break;
    }

    if (g_scan->probe_index > 1)
        return;

    uint8_t idx = g_scan->probe_index;
    uint8_t type = g_scan->probe_ssid_type[idx];
    const uint8_t *bssid = g_scan->bssid_set ? g_scan->bssid : ieee80211_ethbroadcast;
    const struct wifi_ssid *probe = &g_scan->probe_ssid[idx];

    if (type == 2) {
        SCAN_LOGV(33, "scan any ssid");
        ieee80211_send_probereq(g_ic.ic_vap[WIFI_IF_STA]->node232, macaddr, bssid, bssid, NULL, 0, 1, 0);
        if (g_ic.ic_lora_ie[WIFI_IF_STA])
            ieee80211_send_probereq(g_ic.ic_vap[WIFI_IF_STA]->node232, macaddr, bssid, bssid, NULL, 0, 1, 1);
    } else if (type == 1 && probe->len) {
        SCAN_LOGV(34, "scan specific ssid=%s", probe->ssid);
        ieee80211_send_probereq(g_ic.ic_vap[WIFI_IF_STA]->node232, macaddr, bssid, bssid, probe->ssid, probe->len, 1,
                                0);
        if (g_ic.ic_lora_ie[WIFI_IF_STA]) {
            SCAN_LOGV(35, "scan specific ssid=%s via LR", probe->ssid);
            ieee80211_send_probereq(g_ic.ic_vap[WIFI_IF_STA]->node232, macaddr, bssid, bssid, probe->ssid, probe->len,
                                    1, 1);
        }
    }

    g_scan->probe_index++;
}

static void scan_op_start(void *arg, int status)
{
    const struct chm_chan *ch = arg;

    g_scan->byte70 &= ~8;
    g_scan->byte70 |= 2;
    SCAN_LOGV(16, "scan operation: state=0x%x, chan<%d,%d>, arg=%p, status=%d", g_scan->byte70, ch->chan, ch->second,
              arg, status);

    const struct chm_chan_info *info = chm_get_chan_info(ch->chan);

    NET80211_ASSERT(17, info, "ieee80211_scan.c", 580);

    g_scan->probe_index = (g_scan->type >> 13) & 1;
    if ((g_scan->type & BIT(14)) || (info->flags & BIT(9)) || !ieee80211_regdomain_is_active_scan(ch->chan)) {
        SCAN_LOGV(18, "passive scan, listen only");
        return;
    }

    scan_send_probe();
}

static bool is_profile_match(const struct ieee80211_scanparams *sp, const struct ieee80211_frame *wh,
                             struct ieee80211vap *vap, bool owe, bool owe_open, bool owe_hidden, bool hidden)
{
    struct wifi_nvs *nvs;

    if (owe && (owe_open || owe_hidden))
        return true;

    nvs = g_wifi_nvs;
    if (!hidden && nvs->sta_ssid.len == sp->ssid[1] && !memcmp(nvs->sta_ssid.ssid, sp->ssid + 2, nvs->sta_ssid.len))
        return true;

    if (nvs->sta_bssid_set && !memcmp(nvs->sta_bssid, wh->i_addr3, 6))
        return true;

    if (hidden && vap && vap->iv_bss)
        return !memcmp(vap->iv_bss->ni_macaddr, wh->i_addr3, 6);

    return false;
}

static void scan_set_global_scan_times(const wifi_scan_default_params_t *params)
{
    scan_set_act_duration(params->scan_time.active.min, params->scan_time.active.max);
    scan_set_pas_duration(params->scan_time.passive);
    scan_set_home_chan_dwell_time(params->home_chan_dwell_time);
}

static void sta_update_owe_bssid(struct ieee80211_node *ni, const struct ieee80211_scanparams *sp, bool hidden)
{
    struct wifi_owe_data *owe;

    if (sp->mbssid_max_indicator)
        return;

    owe = sta_get_owe_data();
    memcpy(ni->ni_owe_transition_bssid, g_wifi_nvs->sta_bssid, 6);
    if (hidden)
        return;

    if (s_owe_scan_flag & SCAN_OWE_OPEN_SKIPPED) {
        memcpy(ni->ni_macaddr, g_wifi_nvs->sta_bssid, 6);
        g_ic.sta_authmode = 1;
    } else {
        memcpy(ni->ni_macaddr, owe->bssid, 6);
    }
}

void ieee80211_scan_deattach(void)
{
    g_osi_funcs_p->_timer_done(&g_scan->inter_chan_timer);
    g_osi_funcs_p->_timer_done(&g_scan->oper_chan_timer);
}

uint16_t scan_get_apnum(void)
{
    return scannum;
}

void scan_set_current_scan_times(wifi_scan_time_t time, uint8_t home_chan_dwell_time)
{
    uint32_t act_max = time.active.max;
    uint32_t act_min = time.active.min;
    uint32_t passive = time.passive;
    uint32_t max = app_scan_params.scan_time.active.max;
    uint32_t min = app_scan_params.scan_time.active.min;

    if (act_max >= 1 && act_max <= SCAN_ACTIVE_TIME_MAX)
        max = act_max;
    else if (act_max > SCAN_ACTIVE_TIME_MAX)
        max = SCAN_ACTIVE_TIME_MAX;

    if (act_min) {
        if (act_min < max)
            min = act_min;
        else if (act_min > SCAN_ACTIVE_TIME_MAX && act_max == SCAN_ACTIVE_TIME_MAX)
            min = SCAN_ACTIVE_TIME_MAX;
    }

    g_scan->act_max = max;
    g_scan->act_min = min;

    if (passive >= 1 && passive <= SCAN_PASSIVE_TIME_MAX)
        g_scan->passive = passive;
    else if (passive > SCAN_PASSIVE_TIME_MAX)
        g_scan->passive = SCAN_PASSIVE_TIME_MAX;

    if (home_chan_dwell_time >= SCAN_HOME_CHAN_DWELL_MIN && home_chan_dwell_time <= SCAN_HOME_CHAN_DWELL_MAX)
        g_scan->home_chan_dwell_time = home_chan_dwell_time;
    else if (home_chan_dwell_time > SCAN_HOME_CHAN_DWELL_MAX)
        g_scan->home_chan_dwell_time = SCAN_HOME_CHAN_DWELL_MAX;
}

void scan_reset_default_app_params(void)
{
    app_scan_params.scan_time.active.max = SCAN_DEFAULT_ACTIVE_MAX;
    app_scan_params.scan_time.passive = SCAN_DEFAULT_PASSIVE;
    app_scan_params.home_chan_dwell_time = SCAN_DEFAULT_HOME_CHAN_DWELL;
    app_scan_params.scan_time.active.min = 0;
    scan_set_global_scan_times(&app_scan_params);

    SCAN_LOGD(3, "Reset scan defaults in ms : min,max,passive,chan_dwell :(%u,%u,%u,%u)",
              0, SCAN_DEFAULT_ACTIVE_MAX, SCAN_DEFAULT_PASSIVE, SCAN_DEFAULT_HOME_CHAN_DWELL);
}

void ieee80211_scan_attach(struct ieee80211com *ic)
{
    struct scan_ctx *scan = g_scan;

    ic->ic_scan = scan;
    scan->des_chan = 0xff;
    scan->act_max = SCAN_DEFAULT_ACTIVE_MAX;
    scan->passive = SCAN_DEFAULT_PASSIVE;
    scan->chan_list = g_scan_chan_list;
    scan->chan_num = sizeof(g_scan_chan_list);
    scan->home_chan_dwell_time = SCAN_DEFAULT_HOME_CHAN_DWELL;
    scan->byte281 = 0;
    scan->act_min = 0;
    scan->byte163 = 0;
    scan->history_num = 0;
    scan->scan_id = 0;
    scan_reset_default_app_params();
    g_osi_funcs_p->_timer_setfn(&g_scan->inter_chan_timer, scan_inter_channel_timeout, NULL);
    g_osi_funcs_p->_timer_setfn(&g_scan->oper_chan_timer, scan_enter_oper_channel, NULL);
    ic->ic_pending_ebq.stqh_first = NULL;
    ic->ic_pending_ebq.stqh_last = &ic->ic_pending_ebq.stqh_first;

    WIFI_LOG_AT(2, WIFI_LOG_VERBOSE, "verbose", WIFI_LOG_MODULE_WIFI,
              WIFI_LOG_SUBMODULE(3) | WIFI_LOG_SUBMODULE(0),
              "hint=%d, act_dur=<%d,%d>, pas_dur=%d, nchans=%d history_num=%d",
              g_scan->des_chan, g_scan->act_min, g_scan->act_max, g_scan->passive,
              g_scan->chan_num, g_scan->history_num);
}

int wifi_sta_set_scan_default_params(wifi_scan_default_params_t *params)
{
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_STA];
    int ret;

    if (gScanStruct.byte70 & 1) {
        WIFI_LOGE(4, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "sta is scanning, return error");
        return ESP_ERR_INVALID_STATE;
    }

    if (vap && vap->byte320 == 1) {
        WIFI_LOGE(5, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "sta is connecting, return error");
        return ESP_ERR_INVALID_STATE;
    }

    ret = scan_set_default_params(params);
    SCAN_LOGD(6, "Set scan defaults in ms : min,max,passive,chan_dwell :(%u,%u,%u,%u)",
              app_scan_params.scan_time.active.min, app_scan_params.scan_time.active.max,
              app_scan_params.scan_time.passive, app_scan_params.home_chan_dwell_time);

    return ret;
}

int scan_pm_offchan(void (*callback)(void *, uint8_t))
{
    int status;

    if (g_ic.ic_mesh || !(status = pm_offchan_ready_or_defer(callback, NULL))) {
        callback(NULL, 0);
        return 0;
    }

    if (status == 2) {
        WIFI_LOGW(7, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "scan: failed to change power status");
        return -1;
    }

    return 0;
}

void scan_pm_channel_op_cb(void)
{
    if (!(g_scan->byte70 & 1))
        return;

    g_osi_funcs_p->_timer_disarm(&g_scan->inter_chan_timer);
    g_osi_funcs_p->_timer_arm(&g_scan->inter_chan_timer, 0, false);
}

void scan_flush_all_tx_buf(bool transmit)
{
    struct esf_buf *eb;

    while ((eb = g_ic.ic_pending_ebq.stqh_first)) {
        SCAN_LOGV(19, "send eb=%p at home", eb);
        g_ic.ic_pending_ebq.stqh_first = g_ic.ic_pending_ebq.stqh_first->next;
        if (!g_ic.ic_pending_ebq.stqh_first)
            g_ic.ic_pending_ebq.stqh_last = &g_ic.ic_pending_ebq.stqh_first;
        eb->next = NULL;

        if (transmit) {
            ic_tx_pkt(eb);
        } else {
            WIFI_LOGI(20, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6), "clear tx_buf");
            ic_ebuf_recycle_tx(eb);
        }
    }
}

int scan_cancel(void)
{
    if (g_scan->byte70 & 1) {
        SCAN_LOGD(26, "cancel previous scan, ss_state=0x%x, just_scan=%d", g_scan->byte70, g_scan->byte71);
        g_scan->byte70 = 0;
        g_scan->byte71 = 0;
        chm_cancel_op();
        g_osi_funcs_p->_timer_disarm(&g_scan->oper_chan_timer);
        g_osi_funcs_p->_timer_disarm(&g_scan->inter_chan_timer);
        scan_set_global_scan_times(&app_scan_params);
        s_owe_scan_flag = 0;
        g_scan->byte163 = 0;
        if (!g_ic.ic_mesh)
            return 0;
        if (!g_scan->done_cb)
            return 0;
    } else if (!g_ic.ic_mesh) {
        return 0;
    }

    return g_scan->done_cb ? 0 : -1;
}

void scan_add_bssid(const uint8_t *bssid)
{
    struct scan_ctx *scan = g_scan;

    memcpy(scan->bssid, bssid, sizeof(scan->bssid));
    scan->bssid_set = 1;
}

void scan_remove_bssid(void)
{
    g_scan->bssid_set = 0;
}

void scan_set_act_duration(uint32_t min, uint32_t max)
{
    g_scan->act_min = min;
    g_scan->act_max = max;
}

void scan_set_pas_duration(uint32_t passive)
{
    g_scan->passive = passive;
}

void scan_set_home_chan_dwell_time(uint8_t time)
{
    g_scan->home_chan_dwell_time = time;
}

void scan_add_probe_ssid(uint32_t idx, const uint8_t *ssid, uint8_t len, uint8_t type)
{
    if (idx > 2)
        return;

    if (type == 1) {
        if (!ssid || len > sizeof(g_scan->probe_ssid[0].ssid))
            return;

        g_scan->probe_ssid[idx].len = len;
        memset(g_scan->probe_ssid[idx].ssid, 0, sizeof(g_scan->probe_ssid[idx].ssid));
        memcpy(g_scan->probe_ssid[idx].ssid, ssid, len);
    }

    g_scan->probe_ssid_type[idx] = type;
}

void scan_remove_probe_ssid(uint32_t idx)
{
    if (idx > 2)
        return;

    g_scan->probe_ssid_type[idx] = 0;
    g_scan->probe_ssid[idx].len = 0;
}

int scan_build_chan_list(uint32_t flags, uint8_t channel)
{
    for (int i = 0; i < 14; i++)
        g_scan->chan_list[i] = i + 1;

    g_scan->chan_num = 14;
    if (flags & BIT(17)) {
        if (channel <= 14) {
            for (int i = (uint8_t)(channel - 1); i-- > 0;)
                g_scan->chan_list[i + 1] = g_scan->chan_list[i];
            g_scan->chan_list[0] = channel;
        }
        SCAN_LOGD(47, "first chan=%d", g_scan->chan_list[0]);
    } else {
        SCAN_LOGD(48, "first chan=%d", g_scan->chan_list[0]);
    }

    return 0;
}

void scan_enter_oper_channel_process(void *arg)
{
    if (g_scan->byte70 & 1) {
        SCAN_LOGV(51, "oper_channel: arg=%p time=%d", arg, hal_now());
        scan_pm_offchan(scan_enter_oper_channel_handler);
    }
}

int scan_bitmap_to_channel_list(uint16_t ghz_2_channels, uint32_t ghz_5_channels)
{
    uint8_t *chan_list;
    uint8_t num = 0;
    uint8_t i;

    if (g_ic.ic_band_mode == WIFI_BAND_MODE_2G_ONLY) {
        if (!ghz_2_channels) {
            WIFI_LOGW(55, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3),
                      "2G channel bitmap is 0 in 2G band,  channel bitmap does not take effect");
            return -1;
        }
        if (ghz_5_channels) {
            WIFI_LOGW(56, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3),
                      "In 2G band, 5G channel bitmap does not take effect");
            ghz_5_channels = 0;
        }
    } else if (g_ic.ic_band_mode == WIFI_BAND_MODE_5G_ONLY) {
        if (!ghz_5_channels) {
            WIFI_LOGW(57, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3),
                      "5G channel bitmap is 0 in 5G band,  channel bitmap does not take effect");
            return -1;
        }
        if (ghz_2_channels) {
            WIFI_LOGW(58, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3),
                      "In 5G band, 2G channel bitmap does not take effect");
            ghz_2_channels = 0;
        }
    } else {
        if (!ghz_2_channels)
            ghz_2_channels = 0x7ffe;
        if (!ghz_5_channels)
            ghz_5_channels = 0x1ffffffe;
        if (ghz_2_channels & BIT(0)) {
            WIFI_LOGW(59, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3),
                      "skip all 2G channels in bandmode Auto when scanning");
            ghz_2_channels = 0;
        }
        if (ghz_5_channels & BIT(0)) {
            WIFI_LOGW(60, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3),
                      "skip all 5G channels in bandmode Auto when scanning");
            ghz_5_channels = 0;
        }
    }

    if (ghz_2_channels && (ghz_2_channels & ~0x7ffe)) {
        WIFI_LOGE(61, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "2g bitmap contains only invalid channels= 0x%x",
                  ghz_2_channels);
        return -1;
    }

    if (ghz_5_channels && (ghz_5_channels & ~0x1ffffffe)) {
        WIFI_LOGE(62, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "5g bitmap contains only invalid channels= 0x%lx",
                  ghz_5_channels);
        return -1;
    }

    chan_list = g_scan->chan_list;
    ghz_2_channels &= ~BIT(0);
    ghz_5_channels &= ~BIT(0);
    for (i = 1; i < 15 && ghz_2_channels; i++) {
        if (ghz_2_channels & BIT(i)) {
            chan_list[num++] = BIT_NUMBER_TO_CHANNEL(i, WIFI_BAND_2G);
            ghz_2_channels &= ~BIT(i);
        }
    }

    i = 1;
    while (ghz_5_channels) {
        if (ghz_5_channels & BIT(i)) {
            chan_list[num++] = BIT_NUMBER_TO_CHANNEL(i, WIFI_BAND_5G);
            ghz_5_channels &= ~BIT(i);
        }
        if (++i > 28)
            break;
    }

    g_scan->chan_num = num;

    return 0;
}

void scan_set_desChan(uint8_t chan)
{
    g_scan->des_chan = chan;
}

uint32_t scan_get_type(void)
{
    return g_scan->type;
}

void cannel_scan_connect_state(void)
{
    if (g_ic.ic_flags & IC_FLAGS_BIT14)
        g_ic.ic_flags &= ~IC_FLAGS_BIT14;
}

void scan_connect_state(const uint32_t *arg)
{
    uint32_t flags = *arg;

    if (!ppCheckTxIdle(1)) {
        g_ic.ic_flags &= ~IC_FLAGS_BIT14;
        scan_start(flags, 3, NULL, NULL);
    } else {
        g_ic.ic_flags |= IC_FLAGS_BIT14;
    }
}

bool scan_check_hidden(const uint8_t *ssid_ie)
{
    uint8_t len = ssid_ie[1];

    if (!len)
        return true;

    for (uint8_t i = 0; i < len; i++) {
        if (ssid_ie[2 + i])
            return false;
    }

    return true;
}

static uint32_t scan_get_phy_flags(uint8_t lr, const uint8_t *rates, const uint8_t *xrates, const uint8_t *htcap,
                                   const uint8_t *hecap)
{
    uint32_t phy = 0;

    if (lr)
        return WIFI_PHY_LR;

    if (rates) {
        for (int i = 0; i < rates[1]; i++) {
            if (rates[2 + i] == (IEEE80211_RATE_BASIC | 2))
                phy |= WIFI_PHY_11B;
            else if ((rates[2 + i] & IEEE80211_RATE_VAL) == 12)
                phy |= WIFI_PHY_11G;
        }
    }

    if (xrates)
        phy |= WIFI_PHY_11G;

    if (htcap) {
        phy |= WIFI_PHY_11N;
        if (hecap)
            phy |= WIFI_PHY_11AX;
    }

    return phy;
}

static void scan_add_ssid_do(struct ieee80211com *ic, struct scan_bss *bss, const struct ieee80211_scanparams *sp,
                             int8_t rssi, int16_t interval, uint8_t ant)
{
    wifi_wpa_ie_t rsn_ie;
    wifi_wpa_ie_t override_ie;
    uint32_t proto = 0;
    uint32_t key_mgmt = 0;
    uint32_t rsn_key_mgmt;
    uint32_t akm;
    uint16_t rsn_caps;
    bool override = false;
    const uint8_t *ssid;
    const uint8_t *ht;

    memset(&rsn_ie, 0, sizeof(rsn_ie));
    memset(&override_ie, 0, sizeof(override_ie));
    bss->authmode = WIFI_AUTH_UNKNOWN;
    memcpy(bss->bssid, sp->bssid, 6);
    bss->he_ap.bssid_index = sp->mbssid_index;
    memset(bss->ssid, 0, sizeof(bss->ssid));
    ssid = sp->ssid;
    if (scan_check_hidden(ssid)) {
        bss->hidden = 1;
        bss->ssid_len = 0;
    } else {
        bss->hidden = 0;
        strncpy((char *)bss->ssid, (const char *)ssid + 2, ssid[1]);
        bss->ssid_len = sp->ssid[1];
    }

    bss->second = WIFI_SECOND_CHAN_NONE;
    ht = sp->htinfo;
    if (ht) {
        if (ht[0] == IEEE80211_ELEMID_VENDOR)
            ht += 4;
        if (ht[3] & IEEE80211_HTINFO_TXWIDTH_2040) {
            if ((ht[3] & IEEE80211_HTINFO_2NDCHAN) == IEEE80211_HTINFO_2NDCHAN_ABOVE)
                bss->second = WIFI_SECOND_CHAN_ABOVE;
            else if ((ht[3] & IEEE80211_HTINFO_2NDCHAN) == IEEE80211_HTINFO_2NDCHAN_BELOW)
                bss->second = WIFI_SECOND_CHAN_BELOW;
        }
    }

    bss->primary = sp->chan;
    bss->rssi = rssi;
    bss->interval = interval;
    bss->half50 = sp->half134;

    if (sp->wpa) {
        if (ic->wpa_cb && ic->wpa_cb->wpa_parse_wpa_ie) {
            wifi_wpa_ie_t wpa_ie;

            if (!ic->wpa_cb->wpa_parse_wpa_ie(sp->wpa, sp->wpa[1] + 2, &wpa_ie)) {
                proto = WPA_PROTO_WPA;
                key_mgmt = wpa_ie.key_mgmt;
                bss->pairwise_cipher = wpa_ie.pairwise_cipher;
                bss->group_cipher = wpa_ie.group_cipher;
            } else {
                SCAN_LOGE(94, "Failed to parse WPA IE");
            }
        } else {
            SCAN_LOGE(95, "wpa_parse_wpa_ie function not found");
        }
    }

    if (sp->rsn) {
        if (ic->wpa_cb && ic->wpa_cb->wpa_parse_wpa_ie) {
            if (!ic->wpa_cb->wpa_parse_wpa_ie(sp->rsn, sp->rsn[1] + 2, &rsn_ie)) {
                proto |= WPA_PROTO_RSN;
                key_mgmt = rsn_ie.key_mgmt;
            } else {
                SCAN_LOGE(96, "Failed to parse RSN IE");
            }
        } else {
            SCAN_LOGE(97, "wpa_parse_wpa_ie function not found");
        }
    }

    if (sp->rsne_override) {
        if (ic->wpa_cb && ic->wpa_cb->wpa_parse_wpa_ie) {
            if (!ic->wpa_cb->wpa_parse_wpa_ie(sp->rsne_override, sp->rsne_override[1] + 2, &override_ie)) {
                proto |= override_ie.proto;
                key_mgmt |= override_ie.key_mgmt;
                bss->pairwise_cipher = override_ie.pairwise_cipher;
                bss->group_cipher = override_ie.group_cipher;
                override = true;
            } else {
                SCAN_LOGE(98, "Failed to parse rsne_override_ie");
            }
        } else {
            SCAN_LOGE(99, "wpa_parse_wpa_ie function not found");
        }
    }

    if (sp->wapi && ic->wapi_ops && ic->wapi_ops->callback4) {
        struct ieee80211_wapi_ie wapi_ie;

        if (!ic->wapi_ops->callback4(sp->wapi, sp->wapi[1] + 2, &wapi_ie)) {
            proto |= wapi_ie.proto;
            key_mgmt |= wapi_ie.key_mgmt;
        }
    }

    if (override) {
        rsn_key_mgmt = rsn_ie.key_mgmt | override_ie.key_mgmt;
        rsn_caps = override_ie.capabilities;
    } else {
        rsn_key_mgmt = rsn_ie.key_mgmt;
        rsn_caps = rsn_ie.capabilities;
    }

    akm = key_mgmt & ~WPA_KEY_MGMT_FT_IEEE8021X;
    if (!akm || (key_mgmt & (WPA_KEY_MGMT_PSK_ANY | WPA_KEY_MGMT_SAE_ANY))) {
        switch (proto) {
        case 0:
            if (sp->capinfo & IEEE80211_CAPINFO_PRIVACY)
                bss->authmode = WIFI_AUTH_WEP;
            else
                bss->authmode = WIFI_AUTH_OPEN;
            break;
        case WPA_PROTO_WPA:
            if (key_mgmt & (WPA_KEY_MGMT_PSK | WPA_KEY_MGMT_PSK_SHA256))
                bss->authmode = WIFI_AUTH_WPA_PSK;
            else
                SCAN_LOGD(100, "Invalid AP(" MACSTR ") SSID=%s: WPA proto but no PSK AKM. proto=0x%x keymgmt=0x%x",
                          MAC2STR(bss->bssid), bss->ssid, WPA_PROTO_WPA, akm);
            break;
        case WPA_PROTO_RSN:
            if (key_mgmt & WPA_KEY_MGMT_SAE_ANY) {
                if ((rsn_caps & WPA_CAPABILITY_MFPC) && bss->pairwise_cipher != WIFI_CIPHER_TYPE_TKIP &&
                    bss->group_cipher != WIFI_CIPHER_TYPE_TKIP && (key_mgmt & WPA_KEY_MGMT_PSK_ANY)) {
                    if (key_mgmt & WPA_KEY_MGMT_DPP)
                        bss->authmode = SCAN_AUTH_WPA2_WPA3_PSK_DPP;
                    else
                        bss->authmode = WIFI_AUTH_WPA2_WPA3_PSK;
                } else if ((rsn_caps & WPA_CAPABILITY_MFPR) && bss->pairwise_cipher != WIFI_CIPHER_TYPE_TKIP &&
                           bss->group_cipher != WIFI_CIPHER_TYPE_TKIP) {
                    if (key_mgmt & WPA_KEY_MGMT_DPP)
                        bss->authmode = SCAN_AUTH_WPA3_PSK_DPP;
                    else
                        bss->authmode = WIFI_AUTH_WPA3_PSK;
                } else if (key_mgmt & WPA_KEY_MGMT_PSK_ANY) {
                    if ((rsn_caps & WPA_CAPABILITY_MFPR) && bss->pairwise_cipher == WIFI_CIPHER_TYPE_TKIP) {
                        SCAN_LOGD(101, "AP(" MACSTR "): PMF required but TKIP-only pairwise in RSN IE, invalid RSN config",
                                  MAC2STR(bss->bssid));
                    } else if (bss->pairwise_cipher == WIFI_CIPHER_TYPE_TKIP) {
                        SCAN_LOGD(102, "AP(" MACSTR "): TKIP pairwise cipher is a WPA security level, falling back to WPA_PSK",
                                  MAC2STR(bss->bssid));
                        bss->authmode = WIFI_AUTH_WPA_PSK;
                    } else {
                        SCAN_LOGD(103, "AP(" MACSTR ") does not fulfill WPA3 specification requirements, falling back to WPA2_PSK",
                                  MAC2STR(bss->bssid));
                        if ((key_mgmt & WPA_KEY_MGMT_DPP) && (rsn_caps & WPA_CAPABILITY_MFPC))
                            bss->authmode = SCAN_AUTH_WPA2_PSK_DPP;
                        else
                            bss->authmode = WIFI_AUTH_WPA2_PSK;
                    }
                } else {
                    SCAN_LOGD(104, "Invalid AP(" MACSTR ") SSID=%s: WPA3 requirements not met. proto=0x%x keymgmt=0x%x pairwise=%d group=%d rsn_cap=0x%x",
                              MAC2STR(bss->bssid), bss->ssid, WPA_PROTO_RSN, akm, bss->pairwise_cipher, bss->group_cipher,
                              rsn_caps);
                }
            } else if (key_mgmt & WPA_KEY_MGMT_PSK_ANY) {
                if ((rsn_caps & WPA_CAPABILITY_MFPR) && bss->pairwise_cipher == WIFI_CIPHER_TYPE_TKIP) {
                    SCAN_LOGD(105, "AP(" MACSTR "): PMF required but TKIP-only pairwise in RSN IE, invalid RSN config",
                              MAC2STR(bss->bssid));
                } else if (bss->pairwise_cipher == WIFI_CIPHER_TYPE_TKIP) {
                    SCAN_LOGD(106, "AP(" MACSTR "): TKIP pairwise cipher is a WPA security level, falling back to WPA_PSK",
                              MAC2STR(bss->bssid));
                    bss->authmode = WIFI_AUTH_WPA_PSK;
                } else if ((key_mgmt & WPA_KEY_MGMT_DPP) && (rsn_caps & WPA_CAPABILITY_MFPC)) {
                    bss->authmode = SCAN_AUTH_WPA2_PSK_DPP;
                } else {
                    bss->authmode = WIFI_AUTH_WPA2_PSK;
                }
            } else {
                SCAN_LOGD(107, "Invalid AP(" MACSTR ") SSID=%s: Unexpected configuration. proto=0x%x keymgmt=0x%x pairwise=%d group=%d rsn_cap=0x%x",
                          MAC2STR(bss->bssid), bss->ssid, WPA_PROTO_RSN, akm, bss->pairwise_cipher, bss->group_cipher,
                          rsn_caps);
            }
            break;
        case WPA_PROTO_WPA | WPA_PROTO_RSN:
            if (key_mgmt & WPA_KEY_MGMT_SAE_ANY) {
                if ((rsn_caps & WPA_CAPABILITY_MFPC) && bss->pairwise_cipher != WIFI_CIPHER_TYPE_TKIP &&
                    bss->group_cipher != WIFI_CIPHER_TYPE_TKIP && (rsn_key_mgmt & WPA_KEY_MGMT_PSK_ANY)) {
                    SCAN_LOGD(108, "AP(" MACSTR ") RSN(SAE+PSK)+WPA%s, classifying as WPA2_WPA3_PSK", MAC2STR(bss->bssid),
                              sp->rsne_override ? " [using override IE]" : "");
                    if (key_mgmt & WPA_KEY_MGMT_DPP)
                        bss->authmode = SCAN_AUTH_WPA2_WPA3_PSK_DPP;
                    else
                        bss->authmode = WIFI_AUTH_WPA2_WPA3_PSK;
                } else if ((rsn_caps & WPA_CAPABILITY_MFPR) && bss->pairwise_cipher != WIFI_CIPHER_TYPE_TKIP &&
                           bss->group_cipher != WIFI_CIPHER_TYPE_TKIP) {
                    SCAN_LOGD(109, "AP(" MACSTR ") RSN(SAE)+WPA%s, classifying as WPA3_PSK", MAC2STR(bss->bssid),
                              sp->rsne_override ? " [using override IE]" : "");
                    if (key_mgmt & WPA_KEY_MGMT_DPP)
                        bss->authmode = SCAN_AUTH_WPA3_PSK_DPP;
                    else
                        bss->authmode = WIFI_AUTH_WPA3_PSK;
                } else if (key_mgmt & WPA_KEY_MGMT_PSK_ANY) {
                    if ((rsn_caps & WPA_CAPABILITY_MFPR) && bss->pairwise_cipher == WIFI_CIPHER_TYPE_TKIP) {
                        SCAN_LOGD(110, "AP(" MACSTR "): PMF required but TKIP-only pairwise in RSN IE, using WPA IE fallback",
                                  MAC2STR(bss->bssid));
                        bss->authmode = WIFI_AUTH_WPA_PSK;
                    } else if (bss->pairwise_cipher == WIFI_CIPHER_TYPE_TKIP) {
                        SCAN_LOGD(111, "AP(" MACSTR "): TKIP pairwise cipher is a WPA security level, falling back to WPA_PSK",
                                  MAC2STR(bss->bssid));
                        bss->authmode = WIFI_AUTH_WPA_PSK;
                    } else {
                        SCAN_LOGD(112, "AP(" MACSTR ") does not fulfill WPA3 specification requirements, falling back to WPA_WPA2_PSK",
                                  MAC2STR(bss->bssid));
                        bss->authmode = WIFI_AUTH_WPA_WPA2_PSK;
                    }
                } else {
                    SCAN_LOGD(113, "Invalid AP(" MACSTR ") SSID=%s: WPA3 requirements not met. proto=0x%x keymgmt=0x%x pairwise=%d group=%d rsn_cap=0x%x",
                              MAC2STR(bss->bssid), bss->ssid, WPA_PROTO_WPA | WPA_PROTO_RSN, akm, bss->pairwise_cipher,
                              bss->group_cipher, rsn_caps);
                }
            } else if (key_mgmt & WPA_KEY_MGMT_PSK_ANY) {
                if ((rsn_caps & WPA_CAPABILITY_MFPR) && bss->pairwise_cipher == WIFI_CIPHER_TYPE_TKIP) {
                    SCAN_LOGD(114, "AP(" MACSTR "): PMF required but TKIP-only pairwise in RSN IE, using WPA IE fallback",
                              MAC2STR(bss->bssid));
                    bss->authmode = WIFI_AUTH_WPA_PSK;
                } else if (bss->pairwise_cipher == WIFI_CIPHER_TYPE_TKIP) {
                    SCAN_LOGD(115, "AP(" MACSTR "): TKIP pairwise cipher is a WPA security level, falling back to WPA_PSK",
                              MAC2STR(bss->bssid));
                    bss->authmode = WIFI_AUTH_WPA_PSK;
                } else {
                    bss->authmode = WIFI_AUTH_WPA_WPA2_PSK;
                }
            } else {
                SCAN_LOGD(116, "Invalid AP(" MACSTR ") SSID=%s: Unexpected configuration for proto=WPA|RSN. proto=0x%x keymgmt=0x%x pairwise=%d group=%d rsn_cap=0x%x",
                          MAC2STR(bss->bssid), bss->ssid, WPA_PROTO_WPA | WPA_PROTO_RSN, akm, bss->pairwise_cipher,
                          bss->group_cipher, rsn_caps);
            }
            break;
        }
    } else if (key_mgmt & WPA_KEY_MGMT_WAPI_PSK) {
        bss->authmode = WIFI_AUTH_WAPI_PSK;
    } else if ((key_mgmt & WPA_KEY_MGMT_IEEE8021X_SUITE_B_192) && proto == WPA_PROTO_RSN &&
               (rsn_caps & WPA_CAPABILITY_MFPR) && bss->pairwise_cipher != WIFI_CIPHER_TYPE_TKIP &&
               bss->group_cipher != WIFI_CIPHER_TYPE_TKIP) {
        bss->authmode = WIFI_AUTH_WPA3_ENT_192;
    } else if (key_mgmt & (WPA_KEY_MGMT_IEEE8021X | WPA_KEY_MGMT_IEEE8021X_SHA256)) {
        if (proto == WPA_PROTO_RSN && (key_mgmt & WPA_KEY_MGMT_IEEE8021X_SHA256)) {
            if (akm == WPA_KEY_MGMT_IEEE8021X_SHA256 && (rsn_caps & WPA_CAPABILITY_MFPR) &&
                bss->pairwise_cipher != WIFI_CIPHER_TYPE_TKIP && bss->group_cipher != WIFI_CIPHER_TYPE_TKIP) {
                bss->authmode = WIFI_AUTH_WPA3_ENTERPRISE;
            } else if ((rsn_caps & WPA_CAPABILITY_MFPC) && bss->pairwise_cipher != WIFI_CIPHER_TYPE_TKIP &&
                       bss->group_cipher != WIFI_CIPHER_TYPE_TKIP) {
                bss->authmode = WIFI_AUTH_WPA2_WPA3_ENTERPRISE;
            } else if (bss->pairwise_cipher == WIFI_CIPHER_TYPE_TKIP) {
                if (rsn_caps & WPA_CAPABILITY_MFPR) {
                    SCAN_LOGW(117, "Invalid AP(" MACSTR ") SSID=%s: PMF Required but TKIP pairwise cipher. proto=0x%x keymgmt=0x%x pairwise=%d group=%d rsn_cap=0x%x",
                              MAC2STR(bss->bssid), bss->ssid, WPA_PROTO_RSN, akm, WIFI_CIPHER_TYPE_TKIP, bss->group_cipher,
                              rsn_caps);
                } else {
                    SCAN_LOGD(118, "AP(" MACSTR "): TKIP pairwise cipher is a WPA security level, falling back to WPA_ENTERPRISE",
                              MAC2STR(bss->bssid));
                    bss->authmode = WIFI_AUTH_WPA_ENTERPRISE;
                }
            } else {
                bss->authmode = WIFI_AUTH_WPA2_ENTERPRISE;
            }
        } else if (proto & WPA_PROTO_RSN) {
            if (rsn_caps & WPA_CAPABILITY_MFPR) {
                if (bss->pairwise_cipher == WIFI_CIPHER_TYPE_TKIP)
                    SCAN_LOGW(119, "Invalid AP(" MACSTR ") SSID=%s: PMF Required but TKIP pairwise cipher. proto=0x%x keymgmt=0x%x pairwise=%d group=%d rsn_cap=0x%x",
                              MAC2STR(bss->bssid), bss->ssid, proto, akm, WIFI_CIPHER_TYPE_TKIP, bss->group_cipher,
                              rsn_caps);
                else
                    bss->authmode = WIFI_AUTH_WPA2_ENTERPRISE;
            } else if (bss->pairwise_cipher == WIFI_CIPHER_TYPE_TKIP) {
                SCAN_LOGD(120, "AP(" MACSTR "): TKIP pairwise cipher is a WPA security level, falling back to WPA_ENTERPRISE",
                          MAC2STR(bss->bssid));
                bss->authmode = WIFI_AUTH_WPA_ENTERPRISE;
            } else {
                bss->authmode = WIFI_AUTH_WPA2_ENTERPRISE;
            }
        } else {
            bss->authmode = WIFI_AUTH_WPA_ENTERPRISE;
        }
    } else if ((key_mgmt & WPA_KEY_MGMT_OWE) && (rsn_caps & WPA_CAPABILITY_MFPR) && (proto & WPA_PROTO_RSN)) {
        bss->authmode = WIFI_AUTH_OWE;
    } else if ((key_mgmt & WPA_KEY_MGMT_DPP) && (rsn_caps & WPA_CAPABILITY_MFPR) && (proto & WPA_PROTO_RSN)) {
        bss->authmode = WIFI_AUTH_DPP;
    } else {
        SCAN_LOGD(121, "Invalid AP(" MACSTR ") SSID=%s: Unable to determine authmode. proto=0x%x keymgmt=0x%x pairwise=%d group=%d rsn_cap=0x%x",
                  MAC2STR(bss->bssid), bss->ssid, proto, akm, bss->pairwise_cipher, bss->group_cipher, rsn_caps);
    }

    if (sp->wps)
        bss->wps = true;

    bss->phy_flags = scan_get_phy_flags(sp->lr_rates[0], sp->rates, sp->xrates, sp->htcap, sp->hecap);
    ieee80211_regdomain_update_in_scan(bss, sp->country);
    bss->ant = ant;
    if (sp->heopr) {
        const struct ieee80211_he_operation_ie *heop = (const void *)sp->heopr;

        bss->he_ap.bss_color = heop->bss_color;
        bss->he_ap.partial_bss_color = heop->partial_bss_color;
        bss->he_ap.bss_color_disabled = heop->bss_color_disabled;
    }
}

void scan_reset_cipher_and_akm(void)
{
    g_ic.byte664 = 0;
    g_ic.sta_sae_pk = 0;
    g_ic.byte516 = 1;
    g_ic.sta_authmode = 1;
    g_ic.sta_pairwise_cipher = 0;
    g_ic.sta_group_cipher = 0;
    g_ic.sta_pmf_enabled = 0;
    g_ic.sta_mgmt_group_cipher = 0;
}

int cnx_get_authtype_strength(uint8_t authmode)
{
    switch (authmode) {
    case WIFI_AUTH_OPEN:
        return 0;
    case WIFI_AUTH_WEP:
        return 1;
    case WIFI_AUTH_WPA_PSK:
        return 2;
    case WIFI_AUTH_WPA2_PSK:
    case WIFI_AUTH_WPA_WPA2_PSK:
        return 4;
    case WIFI_AUTH_ENTERPRISE:
        return 6;
    case WIFI_AUTH_WPA3_PSK:
    case WIFI_AUTH_WPA2_WPA3_PSK:
        return 7;
    case WIFI_AUTH_WAPI_PSK:
        return 5;
    case WIFI_AUTH_OWE:
        return 3;
    case WIFI_AUTH_WPA3_ENT_192:
        return 9;
    case WIFI_AUTH_DPP:
        return 7;
    case WIFI_AUTH_WPA3_ENTERPRISE:
    case WIFI_AUTH_WPA2_WPA3_ENTERPRISE:
        return 8;
    case WIFI_AUTH_WPA_ENTERPRISE:
        return 5;
    case WIFI_AUTH_UNKNOWN:
        return -1;
    default:
        return -1;
    }
}

bool scan_profile_check(const struct ieee80211_frame *wh, struct ieee80211_scanparams *params, int isprobe)
{
    struct wifi_nvs *cfg = g_wifi_nvs;
    struct wifi_nvs *nvs;
    wifi_wpa_ie_t rsnxe;
    const uint8_t *ssid;
    const uint8_t *bssid;
    const uint8_t *password;
    uint8_t *key;
    size_t key_len;
    bool pmf_required;
    bool rsn_override_ok = false;
    bool rsn_ok = false;
    uint8_t authmode;
    uint8_t minauth;
    uint8_t h2e;
    uint8_t ap_h2e;
    bool sta_h2e;

    sta_get_owe_data();
    memset(&rsnxe, 0, sizeof(rsnxe));
    nvs = g_wifi_nvs;
    pmf_required = nvs->sta_pmf_required || g_ic.sta_wpa2_authmode_disabled;

    if (g_ic.byte24 == 2)
        return true;

    if (g_ic.sta_owe_trans_disabled && nvs->sta_owe && !(params->capinfo & IEEE80211_CAPINFO_PRIVACY) &&
        !params->owe_transition) {
        SCAN_LOGD(63, "OWE transition is disabled, reject legacy open bss profile");
        g_authmode_threshold_failure = true;
        return false;
    }

    ssid = params->ssid;
    if (!scan_check_hidden(ssid)) {
        if (cfg->sta_ssid.len != ssid[1] || memcmp(cfg->sta_ssid.ssid, ssid + 2, cfg->sta_ssid.len))
            return false;
    }

    if (nvs->sta_bssid_set && !params->owe_transition) {
        if (memcmp(nvs->sta_bssid, params->mbssid_index ? params->bssid : wh->i_addr3, 6))
            return false;
    }

    if (params->capinfo & IEEE80211_CAPINFO_IBSS) {
        g_authmode_incompatible = true;
        return false;
    }

    if (g_ic.ic_vap[WIFI_IF_STA]->byte320 == 5)
        return true;

    if (g_ic.ic_vap[WIFI_IF_STA]->iv_state == 2 || g_ic.ic_vap[WIFI_IF_STA]->iv_state == 3 ||
        g_ic.ic_vap[WIFI_IF_STA]->iv_state == 5)
        return false;

    params->authmode = WIFI_AUTH_OPEN;
    if (params->rsn || params->wpa || params->rsne_override) {
        scan_reset_cipher_and_akm();
        params->authmode = WIFI_AUTH_WPA2_ENTERPRISE;
        g_ic.ic_vap[WIFI_IF_STA]->iv_flags &= ~IEEE80211_F_PRIVACY;
        if (params->rsne_override && !g_wifi_nvs->sta_wpa3_com_d && g_wifi_nvs->sta_pmf_capable) {
            g_ic.ic_vap[WIFI_IF_STA]->iv_flags |= IEEE80211_F_PRIVACY;
            rsn_override_ok = ieee80211_parse_rsn(params, params->rsne_override);
            g_authmode_incompatible = params->incompatible;
            if (rsn_override_ok) {
                SCAN_LOGD(64, "rsn override valid: gcipher=%d ucipher=%d akm=%d mac=%02x:%02x:%02x:%02x:%02x:%02x",
                          g_ic.sta_group_cipher, g_ic.sta_pairwise_cipher, g_ic.sta_authmode, wh->i_addr2[0],
                          wh->i_addr2[1], wh->i_addr2[2], wh->i_addr2[3], wh->i_addr2[4], wh->i_addr2[5]);
                if (!params->rsnxe_override) {
                    rsn_override_ok = false;
                } else if (g_ic.wpa_cb && g_ic.wpa_cb->wpa_parse_wpa_ie) {
                    if (g_ic.wpa_cb->wpa_parse_wpa_ie(params->rsnxe_override, params->rsnxe_override[1] + 2, &rsnxe)) {
                        WIFI_LOGD(65, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "RSNXE parsing failed");
                        rsn_override_ok = false;
                    }
                } else {
                    WIFI_LOGE(66, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "null wpa_parse_wpa_ie");
                }
            }
        }

        if (params->rsn && !rsn_override_ok) {
            g_ic.ic_vap[WIFI_IF_STA]->iv_flags |= IEEE80211_F_PRIVACY;
            rsn_ok = ieee80211_parse_rsn(params, params->rsn);
            g_authmode_incompatible = params->incompatible;
            if (rsn_ok)
                SCAN_LOGD(67, "rsn valid: gcipher=%d ucipher=%d akm=%d mac=%02x:%02x:%02x:%02x:%02x:%02x",
                          g_ic.sta_group_cipher, g_ic.sta_pairwise_cipher, g_ic.sta_authmode, wh->i_addr2[0],
                          wh->i_addr2[1], wh->i_addr2[2], wh->i_addr2[3], wh->i_addr2[4], wh->i_addr2[5]);
        }

        if (params->rsnxe && rsn_ok) {
            if (g_ic.wpa_cb && g_ic.wpa_cb->wpa_parse_wpa_ie) {
                if (g_ic.wpa_cb->wpa_parse_wpa_ie(params->rsnxe, params->rsnxe[1] + 2, &rsnxe)) {
                    WIFI_LOGD(68, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "RSNXE parsing failed");
                    g_authmode_incompatible = true;
                    return false;
                }
            } else {
                WIFI_LOGE(69, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "null wpa_parse_wpa_ie");
            }
        }

        if (params->wpa && !pmf_required && !g_wifi_nvs->sta_mbo_enabled && !rsn_override_ok) {
            if (rsn_ok) {
                if (ieee80211_parse_wpa(params)) {
                    scan_reset_cipher_and_akm();
                    ieee80211_parse_rsn(params, params->rsn);
                    g_authmode_incompatible = params->incompatible;
                    if (params->authmode != WIFI_AUTH_WPA2_WPA3_PSK && !g_ic.wpa2_cb) {
                        if (g_ic.sta_pairwise_cipher == IEEE80211_CIPHER_TKIP)
                            params->authmode = WIFI_AUTH_WPA_PSK;
                        else
                            params->authmode = WIFI_AUTH_WPA_WPA2_PSK;
                    }
                }
            } else {
                scan_reset_cipher_and_akm();
                g_ic.ic_vap[WIFI_IF_STA]->iv_flags |= IEEE80211_F_PRIVACY;
                rsn_ok = ieee80211_parse_wpa(params);
                g_authmode_incompatible = params->incompatible;
                if (!rsn_ok) {
                    SCAN_LOGD(70, "wpa invalid: gcipher=%d ucipher=%d akm=%d mac=%02x:%02x:%02x:%02x:%02x:%02x",
                              g_ic.sta_group_cipher, g_ic.sta_pairwise_cipher, g_ic.sta_authmode, wh->i_addr2[0],
                              wh->i_addr2[1], wh->i_addr2[2], wh->i_addr2[3], wh->i_addr2[4], wh->i_addr2[5]);
                    return false;
                }
            }
        } else if (!rsn_override_ok && !rsn_ok) {
            if (params->wpa && pmf_required) {
                SCAN_LOGD(71, "WPA AP beacon recieved but sta has set PMF required configuration");
                g_authmode_incompatible = true;
            }
            return false;
        }
    } else if (params->wapi) {
        scan_reset_cipher_and_akm();
        ieee80211_parse_wapi(params);
        g_ic.ic_vap[WIFI_IF_STA]->iv_flags |= IEEE80211_F_PRIVACY;
    } else if (params->capinfo & IEEE80211_CAPINFO_PRIVACY) {
        key_len = strlen((const char *)nvs->sta_password);
        if (g_ic.wpa_cb && g_ic.wpa_cb->wpa_config_parse_string) {
            key = (uint8_t *)g_ic.wpa_cb->wpa_config_parse_string((const char *)nvs->sta_password, &key_len);
            if (!key) {
                WIFI_LOGW(72, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "WEP key pasrsing failed%s",
                          g_wifi_nvs->sta_password);
                g_authmode_incompatible = true;
                return false;
            }
        } else {
            WIFI_LOGE(73, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "wpa_config_parse_string is null");
            g_authmode_incompatible = true;
            return false;
        }

        if (key_len != 5 && key_len != 13) {
            SCAN_LOGD(74, "Invalid WEP key %s", g_wifi_nvs->sta_password);
            g_osi_funcs_p->_free(key);
            g_authmode_incompatible = true;
            return false;
        }

        scan_reset_cipher_and_akm();
        if (key_len == 5)
            g_ic.sta_pairwise_cipher = IEEE80211_CIPHER_WEP40;
        else if (key_len == 13)
            g_ic.sta_pairwise_cipher = IEEE80211_CIPHER_WEP104;
        memset(g_ic.ic_wep_key, 0, sizeof(g_ic.ic_wep_key));
        memcpy(g_ic.ic_wep_key, key, key_len);
        g_osi_funcs_p->_free(key);
        g_ic.ic_vap[WIFI_IF_STA]->iv_flags |= IEEE80211_F_PRIVACY;
        params->authmode = WIFI_AUTH_WEP;
    } else {
        if (nvs->sta_owe && params->owe_transition && ssid[1])
            return true;

        scan_reset_cipher_and_akm();
        g_ic.ic_vap[WIFI_IF_STA]->iv_flags &= ~IEEE80211_F_PRIVACY;
        params->authmode = WIFI_AUTH_OPEN;
    }

    if (params->xrates) {
        for (int i = 2; i <= params->xrates[1] + 1; i++) {
            if ((params->xrates[i] & 0x7f) == BSS_MEMBERSHIP_SELECTOR_SAE_H2E_ONLY && !g_wifi_nvs->sta_sae_h2e &&
                params->authmode == WIFI_AUTH_WPA3_PSK) {
                WIFI_LOGE(75, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "Station SAE H2E disabled, which is required by AP");
                g_authmode_incompatible = true;
                return false;
            }
        }
    }

    if (params->rsnxe || params->rsnxe_override) {
        if (g_ic.wpa_cb && g_ic.wpa_cb->wpa_parse_wpa_ie) {
            if (g_wifi_nvs->sta_sae_h2e && g_wifi_nvs->sta_sae_h2e != 3 && (rsnxe.rsnxe_capa & WLAN_RSNX_CAPAB_SAE_H2E))
                g_ic.byte664 = 1;
            if (g_wifi_nvs->sta_sae_pk_mode != 2 && (rsnxe.rsnxe_capa & WLAN_RSNX_CAPAB_SAE_PK))
                g_ic.sta_sae_pk = 1;
        } else {
            WIFI_LOGE(76, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "null wpa_parse_wpa_ie");
        }
    }

    if ((g_wifi_nvs->sta_sae_pk_mode == 1 || g_ic.sta_sae_pk_only) && !g_ic.sta_sae_pk) {
        WIFI_LOGI(77, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "SAE-PK is mandatory but AP does not support it");
        g_authmode_incompatible = true;
        return false;
    }

    h2e = g_wifi_nvs->sta_sae_h2e;
    if (h2e == 1 && !g_ic.byte664) {
        WIFI_LOGI(78, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "SAE H2E is configured as mandatory but AP does not support it");
        g_authmode_incompatible = true;
        return false;
    }

    if (g_ic.sta_authmode == WPA3_AUTH_PSK_EXT_KEY) {
        ap_h2e = rsnxe.rsnxe_capa & WLAN_RSNX_CAPAB_SAE_H2E;
        sta_h2e = h2e == 1 || h2e == 2;
        if (!ap_h2e || !sta_h2e) {
            if (params->akm & RSN_AKM_SAE) {
                if (params->authmode != WIFI_AUTH_WPA3_PSK && params->authmode != WIFI_AUTH_WPA2_WPA3_PSK)
                    goto ext_key;
                WIFI_LOGI(79, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "%s does not have H2E enabled. Using SAE to connect",
                          !ap_h2e ? "AP" : "STA");
                g_ic.sta_authmode = WPA3_AUTH_PSK;
            } else if (params->authmode == WIFI_AUTH_WPA2_WPA3_PSK) {
                if (params->akm & RSN_AKM_PSK_SHA256) {
                    WIFI_LOGI(80, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                              "%s does not have H2E enabled. Using WPA2-PSK-SHA256 to connect", !ap_h2e ? "AP" : "STA");
                    g_ic.sta_authmode = WPA2_AUTH_PSK_SHA256;
                } else {
                    WIFI_LOGI(81, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                              "%s does not have H2E enabled. Using WPA2-PSK to connect", !ap_h2e ? "AP" : "STA");
                    g_ic.sta_authmode = WPA2_AUTH_PSK;
                }
            } else {
ext_key:
                WIFI_LOGE(82, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                          "AP's AKM suite is 'SAE Extended Key' but %s does not have H2E enabled", !ap_h2e ? "AP" : "STA");
                if (ap_h2e && !sta_h2e)
                    g_authmode_incompatible = true;
                return false;
            }
        }
    }

    if (params->authmode == WIFI_AUTH_OWE) {
        if (g_wifi_nvs->sta_minauth == WIFI_AUTH_OWE && !g_wifi_nvs->sta_owe) {
            WIFI_LOGD(83, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "Authmode is bad");
            g_authmode_incompatible = true;
            return false;
        }

        if (*wifi_sta_get_prof_password()) {
            SCAN_LOGD(84, "Rejecting OWE beacon - password configured but OWE doesn't use passwords");
            g_authmode_incompatible = true;
            return false;
        }
    }

    if (cnx_check_bssid_in_blacklist(params->mbssid_index ? params->bssid : wh->i_addr3)) {
        bssid = params->mbssid_index ? params->bssid : wh->i_addr3;
        WIFI_LOGD(85, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "find the %02x:%02x:%02x:%02x:%02x:%02x in blacklist.\n",
                  bssid[0], bssid[1], bssid[2], bssid[3], bssid[4], bssid[5]);
        g_in_blacklist_flag = true;
        g_in_blacklist_scanned_again = true;
        return false;
    }

    if (!*wifi_sta_get_prof_password() &&
        (!g_misc_nvs->wps_type || !g_misc_nvs->wps_status || g_misc_nvs->wps_status == 3) && !g_ic.wpa2_cb &&
        !g_ic.sta_dpp_configured && params->authmode != WIFI_AUTH_OPEN && params->authmode != WIFI_AUTH_OWE &&
        params->authmode != WIFI_AUTH_DPP) {
        WIFI_LOGD(86, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                  "receive encrypted ap, but password is empty and no DPP credentials");
        g_authmode_incompatible = true;
        return false;
    }

    if (params->authmode == WIFI_AUTH_DPP && !g_ic.sta_dpp_configured) {
        WIFI_LOGD(87, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "DPP AP but DPP credentials not configured");
        g_authmode_incompatible = true;
        return false;
    }

    password = wifi_sta_get_prof_password();
    authmode = params->authmode;
    if (!*password && (!g_misc_nvs->wps_type || !g_misc_nvs->wps_status || g_misc_nvs->wps_status == 3) &&
        !g_ic.wpa2_cb) {
        if (g_ic.sta_dpp_configured && ((authmode >= WIFI_AUTH_WPA_PSK && authmode <= WIFI_AUTH_WPA_WPA2_PSK) ||
                                        authmode == WIFI_AUTH_WPA3_PSK || authmode == WIFI_AUTH_WPA2_WPA3_PSK)) {
            WIFI_LOGD(88, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                      "PSK AP requires password, but only DPP credentials configured");
            g_authmode_incompatible = true;
            return false;
        }
    } else if (g_ic.wpa2_cb && authmode != WIFI_AUTH_WPA_ENTERPRISE) {
        switch (authmode) {
        case WIFI_AUTH_WPA2_ENTERPRISE:
        case WIFI_AUTH_WPA3_ENT_192:
        case WIFI_AUTH_WPA3_ENTERPRISE:
        case WIFI_AUTH_WPA2_WPA3_ENTERPRISE:
            break;
        default:
            WIFI_LOGD(89, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "Enterprise mode enabled, but AP is open/PSK");
            g_authmode_incompatible = true;
            return false;
        }
    }

    nvs = g_wifi_nvs;
    minauth = nvs->sta_minauth;
    if (authmode >= WIFI_AUTH_MAX || cnx_get_authtype_strength(authmode) < cnx_get_authtype_strength(minauth)) {
        WIFI_LOGW(90, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                  "authmode threshold failure, ignore!, (recvd, thresh) : (%d, %d)", authmode, minauth);
        g_authmode_threshold_failure = true;
        return false;
    }

    if (params->rssi < nvs->sta_minrssi) {
        WIFI_LOGD(91, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "rssi(%d)is below threshold(%d), ignore!",
                  params->rssi, nvs->sta_minrssi);
        g_rssi_threshold_failure = true;
        return false;
    }

    return true;
}

void free_bss_info(struct scan_bss *bss)
{
    if (!bss) {
        SCAN_LOGD(92, "bss is NULL");
        return;
    }

    if (bss->buf52)
        g_osi_funcs_p->_free(bss->buf52);
    if (bss->buf56)
        g_osi_funcs_p->_free(bss->buf56);
    g_osi_funcs_p->_free(bss);
}

static int scan_add_ssid(const struct ieee80211_scanparams *sp, int8_t rssi, int16_t interval, uint8_t ant,
                         bool ftm_responder)
{
    struct scan_bss *bss;
    int extra;

    bss = g_osi_funcs_p->_wifi_zalloc(sizeof(*bss));
    if (!bss)
        return -1;

    bss->buf52 = NULL;
    bss->buf56 = NULL;
    if (g_ic.ic_mesh && sp->mesh_association) {
        if ((sp->mesh_channel_switch && g_mesh_init_ps_type) || (!sp->mesh_channel_switch && !g_mesh_init_ps_type)) {
            bss->buf52 = g_osi_funcs_p->_wifi_zalloc(62);
            if (!bss->buf52) {
                free_bss_info(bss);
                return -1;
            }

            memcpy(bss->buf52, sp->mesh_association, 62);
            if (sp->mesh_config) {
                bss->buf56 = g_osi_funcs_p->_wifi_zalloc(13);
                if (bss->buf56)
                    memcpy(bss->buf56, sp->mesh_config, 13);
            }
        }
    }

    if (g_wifi_nvs->sta_owe && sp->owe_transition) {
        const uint8_t *owe = sp->owe_transition;
        uint8_t len = owe[12];

        extra = owe[1] - (len + 11);
        if (extra == 1) {
            free_bss_info(bss);
            return -1;
        }

        if (extra == 2) {
            bss->owe_transition_op_class = owe[len + 13];
            bss->owe_transition_channel = owe[len + 14];
            if (!sp->rsn) {
                if (bss->owe_transition_op_class != 81)
                    s_owe_scan_flag |= SCAN_OWE_OPEN_SKIPPED;
            } else if (bss->owe_transition_op_class != 81) {
                free_bss_info(bss);
                return -1;
            }
        } else {
            bss->owe_transition_channel = 0;
            bss->owe_transition_op_class = 0;
        }
    }

    bss->byte60 = sp->mesh_lr;
    bss->ftm_responder = ftm_responder;
    scan_add_ssid_do(&g_ic, bss, sp, rssi, interval, ant);

    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    bss->next = NULL;
    *g_ic.bss_queue.stqh_last = bss;
    g_ic.bss_queue.stqh_last = &bss->next;
    scannum++;
    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);

    return 0;
}

void clear_bss_queue(void)
{
    struct scan_bss *bss;

    SCAN_LOGD(93, "clear scan ap list");
    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    while ((bss = g_ic.bss_queue.stqh_first)) {
        g_ic.bss_queue.stqh_first = bss->next;
        if (!g_ic.bss_queue.stqh_first)
            g_ic.bss_queue.stqh_last = &g_ic.bss_queue.stqh_first;
        free_bss_info(bss);
    }

    scannum = 0;
    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
}

static void scan_done(void *arg, int status)
{
    void (*done_cb)(void *, int) = g_scan->done_cb;

    if (!g_ic.ic_vap[WIFI_IF_STA]) {
        SCAN_LOGD(27, "sta is null");
        return;
    }

    if (pm_offchan_is_waiting())
        pm_offchan_execute_ready_cb(4);
    chm_return_home_channel();
    scan_flush_all_tx_buf(true);
    chm_release_lock();

    g_scan->byte70 &= ~(BIT(0) | BIT(2));
    g_scan->byte71 = 0;
    g_scan->byte163 = 0;
    g_scan->byte68 = 2;
    s_owe_scan_flag = 0;
    g_scan->type = 0;
    g_osi_funcs_p->_timer_disarm(&g_scan->inter_chan_timer);
    g_osi_funcs_p->_timer_disarm(&g_scan->oper_chan_timer);
    g_scan->done_cb = NULL;

    WIFI_LOGD(28, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2) | WIFI_LOG_SUBMODULE(3),
              "filter: set rx policy=%d", 4);
    wifi_set_rx_policy(4);
    scan_build_chan_list(0x100, 20);
    scan_set_global_scan_times(&app_scan_params);

    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    g_scan->scan_id |= BIT(7);
    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
    SCAN_LOGV(29, "scan_done: arg=%p, status=%d, cur_time=%d, scan_id=%d, scan state=%x",
              arg, status, hal_now(), g_scan->scan_id, g_scan->byte70);

    if (!g_ic.ic_mesh)
        pm_on_channel();
    wifi_gpio_debug(15, 1);

    if (done_cb) {
        if (g_scan->done_arg == &g_ic.bss_queue) {
            SCAN_LOGV(30, "call scan_done cb, arg=%p");
            struct scan_bss_queue *queue = g_scan->done_arg;

            done_cb(queue->stqh_first, status);
        } else {
            SCAN_LOGV(31, "call scan_done cb, arg=%p");
            done_cb(g_scan->done_arg, status);
        }
        clear_bss_queue();
        if (connect_scan_flag == 1 && status == 0)
            connect_scan_flag = false;
    } else {
        wifi_event_sta_scan_done_t event;

        wifi_scan_restore_random_mac();
        SCAN_LOGD(32, "Send scan done event: status=%d, apnum=%d", status, scannum);
        event.number = scannum;
        event.status = status;
        event.scan_id = g_scan->scan_id;
        wifi_event_post(WIFI_EVENT_SCAN_DONE, &event, sizeof(event));
    }
}

static void scan_next_channel(void)
{
    static struct chm_chan s_ch;
    uint8_t des_chan = g_scan->des_chan;
    struct chm_chan ch = { 0 };
    uint8_t chan;

    if (des_chan == 255)
        des_chan = 0;

    for (; g_scan->byte69 < g_scan->chan_num; g_scan->byte69++) {
        chan = g_scan->chan_list[g_scan->byte69];
        if (!ieee80211_regdomain_chan_in_range(chan))
            continue;

        const struct chm_chan_info *info = chm_get_chan_info(chan);

        NET80211_ASSERT(49, info, "ieee80211_scan.c", 1239);

        if ((info->flags & 3) != 3)
            continue;

        if ((g_scan->type & BIT(11)) && chm_get_home_channel()->chan == chan)
            continue;

        if ((g_scan->type & BIT(15)) && chan != des_chan)
            continue;

        if ((g_scan->type & BIT(16)) && (info->flags & BIT(9)))
            continue;

        g_scan->byte69++;
        goto found;
    }
    chan = 255;

found:
    ch.chan = chan;
    if (chan != 255) {
        if (!g_ic.ic_vap[WIFI_IF_STA]) {
            WIFI_LOGW(14, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "scan: sta is null");
            return;
        }

        uint32_t min_dur;
        uint32_t max_dur;

        if (!(g_scan->type & BIT(14))) {
            if (ieee80211_regdomain_is_active_scan(chan)) {
                min_dur = g_scan->act_min;
                max_dur = g_scan->act_max;
            } else {
                min_dur = max_dur = g_scan->passive;
            }
        } else {
            min_dur = max_dur = g_scan->passive;
        }

        g_scan->byte70 |= 8;
        s_ch.second = ch.second;
        s_ch.chan = ch.chan;
        SCAN_LOGD(15, "perform scan: ss_state=0x%x, chan<%d,%d>, dur<%d,%d>", g_scan->byte70, ch.chan, ch.second, min_dur,
                  max_dur);
        wifi_gpio_debug(14, 2);
        pm_on_coex_schm_status_config(1);

        uint32_t dur = max_dur;

        if (g_osi_funcs_p->_coex_status_get()) {
            pm_on_coex_schm_process_restart();
            min_dur = 0;
            dur = g_osi_funcs_p->_coex_schm_curr_period_get() * 10;
            if (max_dur > 120)
                dur = max_dur * dur / 120;
        }

        chm_start_op(&ch, min_dur, dur, scan_op_start, scan_op_end, &s_ch);
    } else {
        scan_done(NULL, 0);
    }
}

void scan_enter_oper_channel_handler(void *arg, uint8_t status)
{
    if (status == 4)
        SCAN_LOGD(50, "scan is cancelled");
    else
        scan_next_channel();
}

void scan_inter_channel_timeout_process(void *arg)
{
    SCAN_LOGV(53, "inter_channel_timeout: arg=%p, ss_state=0x%x", arg, g_scan->byte70);
    if (!(g_scan->byte70 & 1))
        return;

    if (g_scan->byte70 & (BIT(1) | BIT(3))) {
        SCAN_LOGV(54, "channel used");
        g_osi_funcs_p->_timer_arm(&g_scan->inter_chan_timer, 0, false);
        return;
    }

    if (g_scan->type & BIT(9))
        g_osi_funcs_p->_timer_arm(&g_scan->inter_chan_timer, g_scan->word44, false);
    scan_next_channel();
}

static void scan_op_end(void *arg, int status)
{
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_STA];

    SCAN_LOGD(21, "scan end: arg=%p, status=%d, ss_state=0x%x", arg, status, g_scan->byte70);

    bool open = pm_is_open();

    pm_on_coex_schm_status_config(open << 2);
    if (g_osi_funcs_p->_coex_status_get() && !open)
        pm_on_coex_schm_process_restart();

    if (g_scan->byte70 & 8)
        g_scan->byte70 &= ~8;
    else if (g_scan->byte70 & 2)
        g_scan->byte70 &= ~2;

    if (!g_wifi_nvs->sta_scan_method && (g_scan->byte70 & 4) && !g_scan->byte71) {
        SCAN_LOGD(22, "find first mathched ssid, scan done");
        scan_done(NULL, 0);
        return;
    }

    if (status) {
        g_osi_funcs_p->_timer_disarm(&g_scan->inter_chan_timer);
        g_scan->byte70 &= ~4;
        SCAN_LOGD(23, "stop scan timer and scan, ss_state=0x%x", g_scan->byte70);
        scan_done(NULL, 1);
        return;
    }

    if (g_scan->type & (BIT(8) | BIT(18))) {
        g_osi_funcs_p->_timer_disarm(&g_scan->inter_chan_timer);
        if ((!g_osi_funcs_p->_coex_status_get() || pm_is_force_return_home_chan() || g_scan->byte281) &&
            (g_ic.ic_vap[WIFI_IF_AP] || (vap && vap->iv_bss)) &&
            (!(g_scan->type & BIT(14)) ? g_scan->act_max : g_scan->passive) > 30) {
            uint8_t dwell = g_scan->home_chan_dwell_time;

            if (g_osi_funcs_p->_coex_status_get() && open) {
                uint64_t now = g_osi_funcs_p->_esp_timer_get_time();

                if (g_scan->byte281) {
                    pm_coex_update_wifi_time_slice_state(now, true);
                } else if (pm_is_force_return_home_chan()) {
                    pm_coex_customized_wifi_time_slice(now, 50000);
                    dwell = 50;
                }
            }
            chm_return_home_channel();
            SCAN_LOGV(24, "start scan timer");
            pm_on_channel();
            g_osi_funcs_p->_timer_arm(&g_scan->oper_chan_timer, dwell, false);
            scan_flush_all_tx_buf(true);
            return;
        }

        sta_reset_beacon_timeout();
        scan_next_channel();
    } else {
        if (!(g_scan->type & BIT(9)))
            g_osi_funcs_p->_timer_disarm(&g_scan->inter_chan_timer);
        SCAN_LOGV(25, "hint scan, stop scan");
        scan_done(NULL, 0);
    }
}

int check_bss_queue(const uint8_t *bssid)
{
    struct scan_bss *bss;

    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    for (bss = g_ic.bss_queue.stqh_first; bss; bss = bss->next) {
        if (!memcmp(bss->bssid, bssid, sizeof(bss->bssid))) {
            g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
            return true;
        }
    }

    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);

    return false;
}

void scan_set_scan_id(uint32_t id)
{
    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    g_scan->scan_id = id;
    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);

    SCAN_LOGV(122, "set_scan_id=%d", g_scan->scan_id);
}

uint8_t scan_get_scan_id(void)
{
    uint8_t id;

    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    id = g_scan->scan_id;
    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);

    SCAN_LOGV(123, "get_scan_id=%d", g_scan->scan_id);

    return id;
}

struct scan_wps_info {
    const uint8_t *bssid;
    uint8_t channel;
    uint8_t byte5;
    uint16_t capinfo;
    const uint8_t *ssid;
    const uint8_t *wpa;
    const uint8_t *rsn;
    const uint8_t *wps;
};

int scan_fill_wps_scan_ie(const struct ieee80211_scanparams *params, struct scan_wps_info *info)
{
    info->bssid = params->bssid;
    info->channel = params->chan;
    info->capinfo = params->capinfo;
    info->ssid = params->ssid;
    info->wpa = params->wpa;
    info->rsn = params->rsn;
    info->wps = params->wps;
    return 0;
}

void scan_get_owe_channel_info(uint8_t *info, const uint8_t *bssid, const uint8_t *transition_bssid)
{
    unsigned found = 1;

    for (struct scan_bss *bss = g_ic.bss_queue.stqh_first; bss && !(found & 4); bss = bss->next) {
        if (!memcmp(bss->bssid, bssid, 6)) {
            info[0] = bss->primary;
            info[1] = bss->owe_transition_channel;
            info[5] = bss->owe_transition_op_class;
            found <<= 1;
        } else if (!memcmp(bss->bssid, transition_bssid, 6)) {
            info[2] = bss->primary;
            info[3] = bss->owe_transition_channel;
            info[4] = bss->owe_transition_op_class;
            found <<= 1;
        }
    }
}

bool scan_validate_owe_scenarios(const struct ieee80211_scanparams *params, bool owe)
{
    if (params->owe_transition && *wifi_sta_get_prof_password()) {
        SCAN_LOGD(132, "Ignoring OWE beacon as config doesn't match");
        return 0;
    }

    if (!owe)
        return 1;

    struct wifi_nvs *nvs = g_wifi_nvs;
    unsigned len = params->ssid[1];

    if ((nvs->sta_ssid.len != len || memcmp(nvs->sta_ssid.ssid, params->ssid + 2, len)) && len)
        return owe;

    if (nvs->sta_minauth == WIFI_AUTH_OWE && params->owe_transition) {
        SCAN_LOGD(133, "Owe only mode configured but beacon has transition IE");
        return 0;
    }

    if (!nvs->sta_pmf_required && params->owe_transition) {
        SCAN_LOGD(134, "Pmf is required for OWE");
        return 0;
    }

    return owe;
}

struct scan_htcap_view {
    uint8_t id;
    uint8_t len;
    uint16_t cap;
};

int scan_parse_ht2040_coex(const struct ieee80211_scanparams *params)
{
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_STA];
    struct ieee80211_node *node = vap->iv_bss;

    if (node && vap->iv_state == 5) {
        if (!params->htcap) {
            node->ni_nonht_chan_bitmap |= 1u << params->chan;
            WIFI_LOGI(124, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5), "rx 11g in channel %d", params->chan);
        } else if (((const struct scan_htcap_view *)params->htcap)->cap & 0x4000) {
            WIFI_LOGI(125, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5), "rx 40M intolerant in chan %d", params->chan);
            node->ni_ht_coex_flags |= 4;
        }
    }

    return 0;
}

uint8_t chm_get_channel_index(uint8_t channel);

void scan_start_handler(void *arg, uint8_t status)
{
    if (status == 4) {
        SCAN_LOGD(8, "scan is cancelled");
        return;
    }

    if (!(g_scan->byte70 & 1)) {
        SCAN_LOGD(9, "scan is already cancelled");
        return;
    }

    WIFI_LOGD(10, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2) | WIFI_LOG_SUBMODULE(3),
              "filter: set rx policy=%d", 3);
    wifi_set_rx_policy(3);

    struct scan_ctx *scan = g_scan;

    if (!(scan->type & BIT(12))) {
        if (scan->type & 0x40100)
            scan->byte69 = 0;
        else
            scan->byte69 = chm_get_channel_index(scan->des_chan);
    }

    clear_bss_queue();
    SCAN_LOGD(11, "start scan: type=0x%x, priority=%d, cb=%p, arg=%p, ss_state=0x%x, time=%d, index=%d",
              g_scan->type, g_scan->byte68, g_scan->done_cb, g_scan->done_arg,
              g_scan->byte70, hal_now(), g_scan->byte69);

    uint32_t flags = g_ic.cnx_mgr->flags;

    if (flags & 2)
        scan_inter_channel_timeout_process(NULL);
    else
        WIFI_LOGW(12, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "scan not start, cnx_state=%d", flags);
}

static wifi_scan_channel_bitmap_t passive_scan_send_probereq;

uint32_t chm_acquire_lock(uint32_t priority, void (*callback)(void *, int), void *arg);

int scan_start(uint32_t flags, uint32_t priority, void (*callback)(void *, int), void *arg)
{
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_STA];

    if (vap->byte320 == 1 && (g_scan->byte70 & 1))
        connect_scan_flag = 1;

    g_osi_funcs_p->_timer_disarm(&vap->iv_mgt_timer);
    g_osi_funcs_p->_timer_done(&g_ic.ic_vap[WIFI_IF_STA]->iv_mgt_timer);
    memset(&passive_scan_send_probereq, 0, sizeof(passive_scan_send_probereq));

    if (chm_acquire_lock(priority, scan_done, NULL) == 3) {
        WIFI_LOGW(13, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3),
                  "scan: failed to lock the channel, priority=%d", priority);
        return -1;
    }

    wifi_gpio_debug(15, 0);
    g_scan->byte68 = priority;
    g_scan->byte70 = 1;
    g_scan->done_cb = callback;
    g_scan->done_arg = arg;
    g_scan->type = flags;
    return scan_pm_offchan(scan_start_handler);
}

struct chm_chan *chm_get_home_channel(void);

struct scan_history_entry {
    char ssid[33];
    uint8_t age;
    uint8_t channel;
    uint8_t byte35;
};

struct scan_history_ctx {
    uint8_t pad0[164];
    struct scan_history_entry history[3];
};

_Static_assert(sizeof(struct wifi_stored_ap) == 140, "wifi_stored_ap");

uint8_t scan_prefer_chan(const char *ssid)
{
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_STA];
    struct chm_chan *home = chm_get_home_channel();
    struct wifi_nvs *nvs = g_wifi_nvs;
    char saved_ssid[33] = {0};

    if (!ssid) {
        SCAN_LOGV(36, "ssid %p is NULL", ssid);
        return home->chan;
    }

    struct ieee80211_node *node;

    if (vap && (node = vap->iv_bss) && !strncmp(ssid, (const char *)nvs->sta_ssid.ssid, 32)) {
        SCAN_LOGV(37, "ssid=%s mathch eap, scan %d channel firstly", ssid, node->ni_channel.chan);
        return vap->iv_bss->ni_channel.chan;
    }

    for (uint8_t i = 0; i < g_scan->history_num; i++) {
        SCAN_LOGV(38, "history=%d, ssid=%s, channel=%d", i,
                  ((struct scan_history_ctx *)g_scan)->history[i].ssid,
                  ((struct scan_history_ctx *)g_scan)->history[i].channel);
        struct scan_history_ctx *ctx = (struct scan_history_ctx *)g_scan;
        const char *history_ssid = ctx->history[i].ssid;

        if (!strncmp(ssid, history_ssid, strlen(history_ssid))) {
            SCAN_LOGV(39, "ssid=%s match history %d, channel=%d", ssid, i, ctx->history[i].channel);
            return ((struct scan_history_ctx *)g_scan)->history[i].channel;
        }
    }

    struct wifi_stored_ap *stored = (void *)nvs->sta_apinfo;

    for (uint8_t i = 0; i < nvs->sta_apsw[0]; i++) {
        memset(saved_ssid, 0, sizeof(saved_ssid));
        struct wifi_stored_ap *ap = &stored[i];

        if (ap->ssid.len != 0 && ap->ssid.len != -1)
            memcpy(saved_ssid, ap->ssid.ssid, 32);
        SCAN_LOGV(40, "nvs=%d, ssid=%s, channel=%d", i, ap->ssid.ssid, ap->channel);
        if (!strncmp(ssid, saved_ssid, strlen(saved_ssid))) {
            SCAN_LOGV(41, "ssid=%s match nvs %d, channel=%d", ssid, i, ap->channel);
            return ap->channel;
        }
    }

    SCAN_LOGV(42, "ssid=%s no mathch, scan 1 firstly", ssid);
    return 1;
}

bool scan_update_scan_history(const char *ssid, uint8_t chan, uint8_t len, uint8_t byte35)
{
    struct scan_history *h;
    uint8_t oldest = 0;
    uint8_t max_age = 0;
    uint8_t found = 0;

    if (!ssid)
        return false;

    if (!(g_scan->byte70 & 1))
        return false;

    if (len >= 32) {
        SCAN_LOGV(43, "len=%d invalid, discard add ssid=%s, channel=%d", len, ssid, chan);
        return false;
    }

    for (uint8_t i = 0; i < g_scan->history_num; i++) {
        h = &g_scan->history[i];
        h->age++;
        if (!strncmp(ssid, (const char *)h->ssid, 32)) {
            h->age = 0;
            h->chan = chan;
            h->byte35 = byte35;
            SCAN_LOGV(44, "update scan history ssid=%s, channel=%d", ssid, chan);
            found = 1;
        } else if (!found && h->age > max_age) {
            max_age = h->age;
            oldest = i;
        }
    }

    if (found)
        return true;

    if (g_scan->history_num < 3) {
        SCAN_LOGV(45, "scan histroy table is not full yet, add");
        oldest = g_scan->history_num++;
    }

    memcpy(g_scan->history[oldest].ssid, ssid, len);
    len++;
    g_scan->history[oldest].ssid[len] = '\0';
    g_scan->history[oldest].chan = chan;
    g_scan->history[oldest].age = 0;
    g_scan->history[oldest].byte35 = byte35;
    SCAN_LOGV(46, "add ssid=%s, chan=%d to scan history", ssid, chan);

    return true;
}

int scan_set_default_params(wifi_scan_default_params_t *params)
{
    if (params->scan_time.active.max) {
        if (params->scan_time.active.max > SCAN_ACTIVE_TIME_MAX)
            return ESP_ERR_INVALID_ARG;
    } else {
        params->scan_time.active.max = SCAN_DEFAULT_ACTIVE_MAX;
    }

    if (params->scan_time.active.min && params->scan_time.active.min > params->scan_time.active.max)
        return ESP_ERR_INVALID_ARG;

    if (params->scan_time.passive) {
        if (params->scan_time.passive > SCAN_PASSIVE_TIME_MAX)
            return ESP_ERR_INVALID_ARG;
    } else {
        params->scan_time.passive = SCAN_DEFAULT_PASSIVE;
    }

    if (params->home_chan_dwell_time) {
        if (params->home_chan_dwell_time < SCAN_HOME_CHAN_DWELL_MIN ||
            params->home_chan_dwell_time > SCAN_HOME_CHAN_DWELL_MAX)
            return ESP_ERR_INVALID_ARG;
    } else {
        params->home_chan_dwell_time = SCAN_DEFAULT_HOME_CHAN_DWELL;
    }

    app_scan_params.scan_time.active.min = params->scan_time.active.min;
    uint32_t passive = params->scan_time.passive;
    uint32_t active_max = params->scan_time.active.max;

    app_scan_params.scan_time.passive = passive;
    uint8_t home_chan_dwell_time = params->home_chan_dwell_time;

    app_scan_params.scan_time.active.max = active_max;
    app_scan_params.home_chan_dwell_time = home_chan_dwell_time;
    scan_set_global_scan_times(&app_scan_params);
    return ESP_OK;
}

static bool scan_owe_check_open_bss(const uint8_t *trans, const uint8_t *bssid)
{
    struct wifi_owe_data *owe;
    struct wifi_nvs *cfg;
    struct wifi_nvs *nvs;
    const uint8_t *owe_bssid;
    const uint8_t *owe_ssid;
    int len;

    if (!s_owe_scan_flag)
        s_owe_scan_flag = SCAN_OWE_OPEN_FIRST;

    owe = sta_get_owe_data();
    if (g_ic.ic_vap[WIFI_IF_STA]->byte320 == 5)
        return true;

    cfg = wifi_nvs_get();
    nvs = g_wifi_nvs;
    len = trans[12];
    owe_ssid = trans + 13;
    owe_bssid = trans + 6;
    if (len == nvs->sta_ssid.len && !memcmp(nvs->sta_ssid.ssid, owe_ssid, len)) {
        SCAN_LOGD(126, "Error : SSID of open and owe bss are same");
        return false;
    }

    if (nvs->sta_bssid_set && memcmp(nvs->sta_bssid, bssid, 6)) {
        SCAN_LOGD(127, "BSSID mismatch");
        return false;
    }

    if (len > 32)
        len = 32;
    owe->ssid.len = len;
    memcpy(owe->ssid.ssid, owe_ssid, 32);
    if (s_owe_scan_flag & SCAN_OWE_HIDDEN_FIRST) {
        if (memcmp(nvs->sta_bssid, bssid, 6) || memcmp(owe->bssid, owe_bssid, 6)) {
            SCAN_LOGD(128, "BSSID mismatch");
            return false;
        }
        return true;
    }

    if (!nvs->sta_bssid_set) {
        memcpy(cfg->sta_bssid, bssid, 6);
        if (wifi_nvs_set(WIFI_NVS_STA_BSSID, (uint32_t)cfg->sta_bssid, g_ic.ic_storage == WIFI_STORAGE_FLASH))
            return true;
    }

    memcpy(owe->bssid, owe_bssid, 6);
    if (!wifi_nvs_set(WIFI_NVS_STA_OWE_RECORD, (uint32_t)owe, g_ic.ic_storage == WIFI_STORAGE_FLASH))
        wifi_nvs_commit();

    return true;
}

static bool scan_owe_check_hidden_bss(const uint8_t *trans, const uint8_t *bssid)
{
    struct wifi_owe_data *owe;
    struct wifi_nvs *cfg;
    struct wifi_nvs *nvs;
    const uint8_t *owe_bssid;
    uint8_t len;

    if (!s_owe_scan_flag)
        s_owe_scan_flag = SCAN_OWE_HIDDEN_FIRST;

    owe = sta_get_owe_data();
    if (g_ic.ic_vap[WIFI_IF_STA]->byte320 == 5)
        return true;

    len = trans[12];
    cfg = wifi_nvs_get();
    nvs = g_wifi_nvs;
    owe_bssid = trans + 6;
    if (nvs->sta_bssid_set && memcmp(nvs->sta_bssid, owe_bssid, 6)) {
        SCAN_LOGD(129, "BSSID mismatch");
        return false;
    }

    if (len != nvs->sta_ssid.len || memcmp(nvs->sta_ssid.ssid, trans + 13, len)) {
        SCAN_LOGD(130, "SSID mismatch");
        return false;
    }

    if (s_owe_scan_flag & SCAN_OWE_OPEN_FIRST) {
        if (memcmp(owe->bssid, bssid, 6) || memcmp(nvs->sta_bssid, owe_bssid, 6)) {
            SCAN_LOGD(131, "BSSID or ssid mismatch. Ignore beacon");
            return false;
        }
        return true;
    }

    if (!nvs->sta_bssid_set) {
        memcpy(cfg->sta_bssid, owe_bssid, 6);
        if (wifi_nvs_set(WIFI_NVS_STA_BSSID, (uint32_t)cfg->sta_bssid, g_ic.ic_storage == WIFI_STORAGE_FLASH))
            return true;
    }

    memcpy(owe->bssid, bssid, 6);

    return true;
}

static bool scan_bss_security_match(const struct ieee80211_scanparams *sp, const struct ieee80211_node *ni)
{
    if (!ni)
        return false;

    if (g_ic.sta_authmode == 11 || g_ic.sta_authmode == 12)
        return true;

    if (sp->rsn || ni->ni_sta_rsn_ie_len) {
        if (!sp->rsn || !ni->ni_sta_rsn_ie_len || memcmp(sp->rsn, ni->ni_sta_rsn_ie, ni->ni_sta_rsn_ie_len))
            return false;
    }

    if (sp->wpa || ni->ni_rsn_ie_len) {
        if (!sp->wpa || !ni->ni_rsn_ie_len || memcmp(sp->wpa, ni->ni_rsn_ie, ni->ni_rsn_ie_len))
            return false;
    }

    if (sp->rsnxe || ni->ni_sta_rsnxe) {
        if (!sp->rsnxe || !ni->ni_sta_rsnxe || sp->rsnxe[2] != ni->ni_sta_rsnxe[2])
            goto rsnxe_mismatch;
    }

    if (sp->rsne_override || ni->ni_sta_rsne_override) {
        if (!sp->rsne_override || !ni->ni_sta_rsne_override || sp->rsne_override[2] != ni->ni_sta_rsne_override[2])
            goto rsne_override_mismatch;
    }

    if (sp->rsnxe_override || ni->ni_sta_rsnxe_override) {
        if (!sp->rsnxe_override || !ni->ni_sta_rsnxe_override || sp->rsnxe_override[2] != ni->ni_sta_rsnxe_override[2])
            goto rsnxe_override_mismatch;
    }

    return true;

rsnxe_mismatch:
    SCAN_LOGD(135, "RSNXE did not match correctly");
    return false;

rsne_override_mismatch:
    SCAN_LOGD(136, "RSNE Override IE did not match correctly");
    return false;

rsnxe_override_mismatch:
    SCAN_LOGD(137, "RSNE Override IE did not match correctly");
    return false;
}

static void scan_passive_chan_send_probe(uint8_t chan)
{
    if (sta_support_auto_mode_connect_passive_channel_hidden_ap() &&
        !(passive_scan_send_probereq.ghz_2_channels & CHANNEL_TO_BIT(chan)) && !ieee80211_regdomain_is_active_scan(chan)) {
        SCAN_LOGD(138, "receive beacon in passive scan channel = %d, send probe request", chan);
        passive_scan_send_probereq.ghz_2_channels |= CHANNEL_TO_BIT(chan);
        scan_send_probe();
    }
}

static int scan_hidden_owe_accept(const struct ieee80211_scanparams *sp, const uint8_t *bssid, bool owe,
                                  bool cur_bss, struct ieee80211vap *vap, bool *owe_hidden, bool *hidden_ok)
{
    if (owe && sp->owe_transition && sp->rsn) {
        if (!scan_owe_check_hidden_bss(sp->owe_transition, bssid))
            return -1;
        *owe_hidden = true;
    }

    if (cur_bss || (owe && *owe_hidden && vap && vap->byte320 == 1) || g_scan->byte163)
        *hidden_ok = true;
    else
        return -1;

    return 0;
}

int scan_parse_beacon(struct esf_buf *eb, struct ieee80211_scanparams *sp, int isprobe)
{
    uint8_t chan = eb->rxinfo->channel;
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_STA];
    int8_t rssi = ((struct wdev_rx_ctrl *)eb->buf)->rssi;
    uint8_t ant = ((struct wdev_rx_ctrl *)eb->buf)->ant;
    struct wifi_owe_data *owe_data = sta_get_owe_data();
    uint8_t owe = g_wifi_nvs->sta_owe;
    bool valid;
    struct ieee80211_frame *wh;
    const uint8_t *bssid;
    bool cur_bss = false;
    bool hidden;
    bool owe_hidden = false;
    bool owe_open = false;
    bool hidden_ok = false;
    uint8_t ftm_responder;
    struct ieee80211_node *ni;

    if (eb->bit13)
        wh = (struct ieee80211_frame *)((uint8_t *)eb->desc->buf + 8);
    else
        wh = (struct ieee80211_frame *)eb->desc->buf;

    bssid = wh->i_addr3;
    if (vap && vap->iv_bss && vap->byte320 == 5)
        cur_bss = !memcmp(vap->iv_bss->ni_macaddr, bssid, 6);

    hidden = scan_check_hidden(sp->ssid);
    NET80211_ASSERT(139, chm_get_chan_info(chan), "ieee80211_scan.c", 3044);

    if (!ieee80211_regdomain_chan_in_range(sp->chan)) {
        SCAN_LOGD(140, "illegal scan channel = %d, drop it", sp->chan);
        return -1;
    }

    if (sp->chan != chan)
        return -1;

    scan_passive_chan_send_probe(chan);

    valid = scan_validate_owe_scenarios(sp, owe);
    if (!valid)
        return -1;

    if (owe) {
        if (g_wifi_nvs->sta_ssid.len == sp->ssid[1] &&
            !memcmp(g_wifi_nvs->sta_ssid.ssid, sp->ssid + 2, g_wifi_nvs->sta_ssid.len) && g_wifi_nvs->sta_ssid.len &&
            !sp->rsn &&
            sp->owe_transition) {
            if (!scan_owe_check_open_bss(sp->owe_transition, bssid))
                return -1;
            owe_open = true;
        }
    }

    if (hidden && scan_hidden_owe_accept(sp, bssid, owe, cur_bss, vap, &owe_hidden, &hidden_ok))
        return -1;

    if (owe && !owe_open && !owe_hidden && sp->owe_transition)
        return -1;

    if (g_scan->byte70 & 1)
        g_osi_funcs_p->_timer_disarm(&g_chm->min_timer);

    if (!isprobe && (g_ic.word580 & 1))
        scan_parse_ht2040_coex(sp);

    ftm_responder = 0;
    if (sp->extcap && sp->extcap[1] > 8)
        ftm_responder = (sp->extcap[10] >> 6) & 1;

    if (!(g_scan->byte70 & 1) || (g_scan->probe_ssid_type[0] && (!owe || (!owe_open && !owe_hidden))) ||
        check_bss_queue(wh->i_addr2)) {
        valid = false;
    } else {
        struct scan_ctx *scan = g_scan;

        if (owe && owe_hidden && scan->byte68 == 3 && !cur_bss &&
            !is_profile_match(sp, wh, vap, owe, owe_open, owe_hidden, hidden_ok))
            return -1;

        if (scan->probe_ssid_type[1] == 1) {
            if (scan->bssid_set == 1) {
                if (scan->probe_ssid[1].len != sp->ssid[1] ||
                    strncmp((const char *)scan->probe_ssid[1].ssid, (const char *)sp->ssid + 2, scan->probe_ssid[1].len) ||
                    memcmp(scan->bssid, wh->i_addr2, 6)) {
                    valid = false;
                    goto wps;
                }
                scan_add_ssid(sp, rssi, eb->rx_interval, ant, ftm_responder);
                SCAN_LOGV(141, "find matched ssid/bssid state");
            } else {
                if (scan->probe_ssid[1].len != sp->ssid[1] ||
                    strncmp((const char *)scan->probe_ssid[1].ssid, (const char *)sp->ssid + 2, scan->probe_ssid[1].len)) {
                    valid = false;
                    goto wps;
                }
                scan_add_ssid(sp, rssi, eb->rx_interval, ant, ftm_responder);
                SCAN_LOGV(142, "find matched ssid state");
            }
        } else if (scan->bssid_set == 1) {
            if (memcmp(scan->bssid, wh->i_addr2, 6)) {
                valid = false;
                goto wps;
            }
            scan_add_ssid(sp, rssi, eb->rx_interval, ant, ftm_responder);
            SCAN_LOGV(143, "find matched bssid");
        } else {
            scan_add_ssid(sp, rssi, eb->rx_interval, ant, ftm_responder);
            goto wps;
        }

        if (g_scan->type & BIT(10)) {
            g_scan->byte70 |= 4;
            SCAN_LOGV(144, "set terminate flag");
        }
        scan_update_scan_history((const char *)g_scan->probe_ssid[1].ssid, chan, sp->ssid[1], ftm_responder);
    }

wps:
    if (g_ic.wps_cb && g_ic.wps_cb->wps_parse_scan_result && g_misc_nvs->wps_type) {
        struct scan_wps_info wps;

        scan_fill_wps_scan_ie(sp, &wps);
        g_ic.wps_cb->wps_parse_scan_result((struct wps_scan_ie *)&wps);
    }

    if (g_ic.wpa_cb->wpa_sta_rx_mgmt && valid) {
        uint8_t subtype = isprobe ? IEEE80211_FC0_SUBTYPE_PROBE_RESP : IEEE80211_FC0_SUBTYPE_BEACON;

        if (((1 << (subtype >> 4)) & g_ic.mgmt_frame_type) || (g_scan->byte70 & 1)) {
            uint8_t *frm = (uint8_t *)eb->desc->buf;

            if (eb->bit13)
                frm += 8;

            g_ic.wpa_cb->wpa_sta_rx_mgmt(subtype >> 4, frm + 24, eb->payload_len, frm + 10,
                                         ((struct wdev_rx_ctrl *)eb->buf)->rssi, eb->rxinfo->channel, hal_get_tsf_time(0));
        }
    }

    if (g_wifi_nvs->sta_ssid.len == 0 || g_wifi_nvs->sta_ssid.len == UINT32_MAX) {
        SCAN_LOGV(145, "ssid not configure");
        return 0;
    }

    if (g_scan->byte68 == 3)
        return 0;

    if (!is_profile_match(sp, wh, vap, owe, owe_open, owe_hidden, hidden_ok))
        return 0;

    if (g_ic.ic_vap[WIFI_IF_STA]->byte320 != 1 && g_ic.ic_vap[WIFI_IF_STA]->byte320 != 5)
        return 0;

    if ((*wifi_sta_get_prof_password() || g_ic.wpa2_cb || g_ic.sta_dpp_configured) &&
        !(sp->capinfo & IEEE80211_CAPINFO_PRIVACY) && !g_ic.ic_mesh) {
        WIFI_LOGD(146, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "Open AP, but we want an encrypted AP, ignore");
        g_authmode_incompatible = true;
        return -1;
    }

    if (g_ic.ic_vap[WIFI_IF_STA]->byte320 == 5 && !scan_bss_security_match(sp, g_ic.ic_vap[WIFI_IF_STA]->iv_bss)) {
        WIFI_LOGD(147, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "Not our AP, security level doesn't match");
        return -1;
    }

    if (owe && owe_open && !g_wifi_nvs->sta_minauth)
        ni = cnx_rc_search(owe_data->bssid);
    else
        ni = cnx_rc_search(sp->mbssid_index ? sp->bssid : bssid);

    if (scan_profile_check(wh, sp, isprobe) || g_in_blacklist_scanned_again) {
        if (!ni) {
            ni = cnx_bss_alloc(sp->mbssid_index ? sp->bssid : bssid, rssi, sp->authmode);
            if (!ni) {
                g_in_blacklist_scanned_again = false;
                return -1;
            }

            cnx_bss_init(ni, g_ic.ic_vap[WIFI_IF_STA]);
            ni->byte759 = 0;
            ni->ni_ftm_responder = ftm_responder;
            cnx_rc_update_rssi(ni, rssi, 2);
            cnx_rc_update_state_metric(ni, 10, 0);
            cnx_rc_update_age(ni, 5, 0);
            cnx_update_bss(ni, sp, wh);
            sta_update_mbssid(ni, sp);
            ieee80211_update_twt(ni, sp->twt);
            memset(ni->ni_owe_transition_bssid, 0, 6);
            if (owe && (owe_open || owe_hidden))
                sta_update_owe_bssid(ni, sp, hidden);
            ieee80211_amsdu_negotiate(ni, sp->spp_capable, sp->spp_required);
            ni->ni_channel.chan = chan;
            ni->ni_channel.second = 0;
            ni->byte651 = sp->authmode;
            ni->ni_tsf_rx_time = eb->rxinfo->timestamp;
            if (g_in_blacklist_scanned_again) {
                ni->byte1280 = 1;
                ni->ni_flags &= ~BIT(2);
            }
            cnx_update_bss_more(ni, sp, isprobe);
            ni->ni_lr = sp->mesh_lr;
            if (g_ic.ic_mesh && !g_mesh_is_root) {
                if (sp->mesh_association)
                    cnx_add_rc(ni);
                else
                    wifi_mesh_event_post(62, NULL, 0);
            } else {
                cnx_add_rc(ni);
            }
            scan_add_ssid_do(&g_ic, &g_ic.ic_scan_bss, sp, rssi, eb->rx_interval, ant);
            if (!g_wifi_nvs->sta_scan_method && g_scan->byte68 == 2) {
                g_osi_funcs_p->_timer_disarm(&g_chm->max_timer);
                g_osi_funcs_p->_timer_arm(&g_chm->max_timer, 0, false);
            }
        } else {
            uint8_t old_chan = ni->ni_channel.chan;

            ni->ni_channel.chan = chan;
            if (owe && owe_open)
                ni->ni_channel.chan = old_chan;
            cnx_rc_update_rssi(ni, rssi, 2);
            if (g_ic.ic_vap[WIFI_IF_STA]->byte320 == 5 && g_ic.rssi_threshold && ni->ni_rc_rssi < g_ic.rssi_threshold) {
                int32_t rssi_event = ni->ni_rc_rssi;

                g_ic.rssi_threshold = 0;
                wifi_event_post(WIFI_EVENT_STA_BSS_RSSI_LOW, &rssi_event, sizeof(rssi_event));
            }
            cnx_rc_update_state_metric(ni, 6, 1);
            cnx_rc_update_age(ni, 5, 0);
            if (sp->tim) {
                ni->ni_dtim_count = sp->tim->count;
                ni->ni_dtim_period = sp->tim->period;
            }
            ni->ni_tsf_rx_time = eb->rxinfo->timestamp;
            sta_update_mbssid(ni, sp);
            ieee80211_update_twt(ni, sp->twt);
            if (owe && (owe_open || owe_hidden))
                sta_update_owe_bssid(ni, sp, hidden);
            cnx_update_bss_more(ni, sp, isprobe);
        }

        if (g_in_blacklist_scanned_again) {
            g_in_blacklist_scanned_again = false;
            return 0;
        }

        if (g_wifi_nvs->sta_bssid_set) {
            if (!memcmp(g_wifi_nvs->sta_bssid, sp->mbssid_index ? sp->bssid : bssid, 6) ||
                ((owe_open || owe_hidden) && !memcmp(g_wifi_nvs->sta_bssid, ni->ni_macaddr, 6))) {
                g_scan->byte70 |= 4;
                SCAN_LOGD(148, "bssid equal: ss_state=0x%x", g_scan->byte70);
            }
        }

        if (g_scan->type & BIT(10)) {
            g_scan->byte70 |= 4;
            SCAN_LOGD(149, "profile match: ss_state=0x%x", g_scan->byte70);
        }

        ni->byte10 |= 4;
        scan_update_scan_history((const char *)g_wifi_nvs->sta_ssid.ssid, chan, g_wifi_nvs->sta_ssid.len, ftm_responder);
    } else if (ni && !g_ic.ic_mesh) {
        ni->ni_flags &= ~BIT(2);
    }

    return 0;
}
