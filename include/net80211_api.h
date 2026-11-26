#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_wifi.h"

#include "ieee80211.h"
#include "beacon_types.h"
#include "pm_beacon_offset.h"
#include "pm_types.h"
#include "pp_types.h"
#include "wdev_types.h"
#include "wifi_phy_rate.h"

/* Functions that libnet80211 objects call across object boundaries, and the
 * if_hwctrl interface of libpp they use. Where no header or log names the
 * parameters, their number comes from the call sites (tools/callsig.py). */

uint32_t roundup2(uint32_t x, uint32_t y);
uint32_t hal_now(void);
int phy_get_max_pwr(uint8_t rate, struct phy_max_pwr *pwr);
int8_t hal_get_tx_pwr(uint32_t rate, uint32_t arg1);
void chm_cancel_op(void);
void chm_return_home_channel(void);
void chm_release_lock(void);
uint8_t chm_get_band_from_chan(uint8_t chan);
bool pm_offchan_is_waiting(void);
void pm_offchan_execute_ready_cb(int status);
void pm_on_channel(void);
int wifi_event_post(int32_t event_id, void *event_data, size_t event_data_size);
void reset_cs_thres(void);
void wifi_rf_phy_disable(uint8_t ifx);
int wifi_station_stop(void);
void ieee80211_set_hmac_stop(bool stop);
void wifi_destroy_sta(void);
void scan_set_scan_id(uint32_t id);
uint8_t scan_get_scan_id(void);
int scan_cancel(void);
int scan_start(uint32_t flags, uint32_t priority, void (*callback)(void *, int), void *arg);
void scan_remove_probe_ssid(uint32_t idx);
void scan_add_probe_ssid(uint32_t idx, const uint8_t *ssid, uint8_t len, uint8_t type);
void scan_remove_bssid(void);
void scan_set_act_duration(uint32_t min, uint32_t max);
void scan_set_pas_duration(uint32_t passive);
void scan_set_home_chan_dwell_time(uint8_t time);
uint8_t ieee80211_regdomain_chan_num(uint8_t band);
wifi_country_policy_t ieee80211_regdomain_policy(void);
struct ieee80211_node;
struct ieee80211vap;
struct ieee80211_wme_state;
struct chm_chan;
uint8_t *ieee80211_add_supportedchannels(uint8_t *frm, struct ieee80211_node *ni);
uint8_t *ieee80211_add_wme_param(uint8_t *frm, struct ieee80211_wme_state *wme);
int ieee80211_phy_init(struct ieee80211vap *vap, uint8_t band, uint32_t phymode);
int ieee80211_setup_ratetable(struct ieee80211vap *vap, uint8_t band, uint32_t phymode);
void ieee80211_update_channel(struct chm_chan *channel);
struct ieee80211_psq;
void ieee80211_psq_init(struct ieee80211_psq *psq, const char *name);
const char *phymode2str(int mode, int band);
struct esf_buf *ieee80211_beacon_alloc(struct ieee80211_node *ni, struct ieee80211_beacon_offsets *offsets);
struct ieee80211com;
int ieee80211_sta_new_state(struct ieee80211com *ic, enum ieee80211_state nstate, int arg);
int sta_rx_csa(struct ieee80211vap *vap, const struct ieee80211_csa_ie *csa);
struct wifi_nvs;
struct wifi_owe_data;
struct wifi_owe_data *sta_get_owe_data(void);
int wifi_softap_max_support_num(void);
void ieee80211_pwrsave_txcb(struct ieee80211_node *ni, struct esf_buf *eb);
uint16_t ieee80211w_get_active_igtk_key_id(uint8_t ifx);
int ieee80211_crypto_bip_encrypt(uint8_t ifx, struct esf_buf *eb, uint16_t cipher);
int ieee80211_crypto_gmac_decrypt(uint8_t ifx, struct esf_buf *eb);
int ieee80211_crypto_aes_128_cmac_decrypt(uint8_t ifx, struct esf_buf *eb);
void pm_on_coex_schm_status_config(int status);
void pm_on_coex_schm_process_restart(void);
struct wifi_nvs *wifi_nvs_get(void);
int wifi_nvs_set(int id, uint32_t value, bool commit);
int wifi_nvs_commit(void);
uint64_t hal_get_tsf_time(uint32_t tsf);
const char *twtsetupcmd_str(wifi_twt_setup_cmds_t cmd);
void ieee80211_close_all_twt_sessions(void);
extern ETSTimer itwt_probe_timer;
uint64_t hal_mac_color_get_bitmap(void);
void hal_mac_color_clr_bitmap(void);
void cnx_sta_pm(int enable, struct ieee80211_node *ni);
bool cnx_auth_done(void);
bool offchan_in_progress(void);
int offchan_recv_action(uint8_t *hdr, uint8_t *payload, size_t len, uint8_t channel);
int offchan_roc_req(wifi_roc_req_t *req, uint8_t type);
struct esf_buf *ieee80211_get_robustmgtframe(uint8_t **frm, int headroom, int pktlen, struct ieee80211_node *ni);
int ht_action_output(struct ieee80211_node *ni, struct esf_buf *eb);
bool ieee80211_sta_is_connected(void);
bool ieee80211_regdomain_chan_in_range(uint8_t chan);
struct regdomain;
const struct regdomain *ieee80211_get_regdomain(const char *cc);
uint8_t get_channel_max_bandwidth(uint8_t chan, const struct regdomain *rd);
extern wpa_crypto_funcs_t wpa_crypto_funcs;
int wifi_nvs_init(void);
void wifi_nvs_deinit(void);
int ieee80211_send_mgmt(struct ieee80211_node *ni, int type, int arg);
int ieee80211_recv_action(struct ieee80211_node *ni, const struct ieee80211_frame *wh,
                          const uint8_t *frm, const uint8_t *efrm);
int ieee80211_parse_action(struct ieee80211_node *ni, const struct ieee80211_frame *wh,
                          const uint8_t *frm, const uint8_t *efrm);
int ieee80211_send_deauth_no_bss(struct ieee80211_node *ni, const uint8_t *mac, int reason);
bool is_fid_setup(int flow_id);
bool is_fid_suspended(int flow_id);
bool is_fid_resumed(int flow_id);
int twt_update_inactive_time_secs(struct ieee80211_node *ni, int enable, int flow_id, uint64_t target_wake_time,
                                  uint32_t wake_duration, uint64_t wake_interval);
void he_twt_information_event_post(esp_err_t status, uint32_t flow_id_bitmap, const uint32_t *suspend_time_ms);
int ieee80211_itwt_information(struct ieee80211_node *ni, uint8_t flow_id, uint8_t next_twt_size,
                               bool all, uint32_t suspend_time_ms);
struct ieee80211_node *cnx_node_search(const uint8_t *mac);
void cnx_node_leave(struct ieee80211_node *ni);
struct scan_bss;
struct ieee80211_scanparams;
int ieee80211_parse_beacon(struct ieee80211_node *ni, struct esf_buf *eb,
                          struct ieee80211_scanparams *params, int isprobe, int rssi);
int ieee80211_parse_rsn(struct ieee80211_scanparams *params, const uint8_t *ie);
int ieee80211_parse_wpa(struct ieee80211_scanparams *params);
int ieee80211_parse_wapi(struct ieee80211_scanparams *params);
bool sta_is_wpa3_enabled(void);
bool sta_is_11r_enabled(void);
bool sta_is_wifi_ent_enabled(void);
extern bool g_authmode_threshold_failure;
extern bool g_authmode_incompatible;
extern bool g_in_blacklist_flag;
extern bool g_in_blacklist_scanned_again;
extern bool g_rssi_threshold_failure;
bool cnx_check_bssid_in_blacklist(const uint8_t *bssid);
uint8_t *wifi_sta_get_prof_password(void);
int ieee80211_parse_wmeparams(struct ieee80211_node *ni, const uint8_t *ie);
int ieee80211_setup_lr_rates(struct ieee80211_node *ni, const uint8_t *rates, int flags);
int ieee80211_ampdu_enable(struct ieee80211_node *ni, uint8_t tid);
int ieee80211_ampdu_request(struct ieee80211_node *ni, uint8_t tid);
int ieee80211_is_robust_mgmt_frm(int subtype, int category);
void ieee80211_set_tx_desc(struct ieee80211_node *ni, struct esf_buf *eb,
                         uint8_t tid, uint32_t type, uint32_t arg);
void free_bss_info(struct scan_bss *bss);
struct ieee80211_ioctl_req;
int wifi_stop_process(struct ieee80211_ioctl_req *req);
bool config_is_cache_tx_buf_enabled(void);
bool pm_is_sending_keep_alive(void);
int pm_offchan_ready_or_defer(void (*cb)(void *, uint8_t), void *arg);

/* Two declarations differ from the definitions in if_hwctrl, as the
 * vendor's code of each library shows. ic_update_listen_interval() is void
 * there, but wifi_update_listen_interval_process() returns its result.
 * ic_beacon_offset_set_rx_beacon_standard() takes a uint8_t there, but
 * libnet80211 passes a word without masking it. */
void bb_intr_handl(void);
struct if_ctrl *ic_get_addr(uint32_t ifidx);
bool ic_interface_enabled(uint32_t ifidx);
bool ic_is_pure_sta(uint32_t ifidx);
uint8_t ic_get_ptk_alg(uint32_t ifidx);
void ic_disable_crypto(uint32_t ifidx, bool keep);
void ic_del_ptk_and_gtk_alg(uint8_t ifidx);
void ic_set_key(uint8_t ifidx, uint8_t alg, uint8_t keyidx, const uint8_t *addr, uint8_t keyslot, const uint8_t *key,
                uint8_t keylen, uint32_t pmf_disabled, uint8_t spp);
int ic_get_key(uint8_t *ifidx, int *alg, int *keyidx, uint8_t *addr, uint8_t keyslot, uint8_t *key, uint8_t keylen);
int8_t ic_get_rssi(uint8_t ifidx, const uint8_t *addr);
int ic_tx_pkt(void *pkt);
struct esf_buf *ic_ebuf_alloc(void *data, uint32_t type, uint32_t len);
void ic_clear_data_ifx_tx_queue(uint8_t ifidx);
void ic_ebuf_recycle_tx(struct esf_buf *eb);
void ic_ebuf_recycle_rx(void *pkt);
void esp_wifi_internal_free_rx_buffer(void *buffer);
int ic_register_tx_cb(void *cb, uint32_t id, bool bitmap2);
void ic_register_rx_cb(void *cb, uint32_t ifidx);
void ic_register_timer_post_cb(void *cb);
void ic_register_michael_mic_failure_cb(void *cb);
int ic_register_pp_tx_done_cb(void *cb);
void ic_set_promis_filter(const wifi_promiscuous_filter_t *filter);
void ic_get_promis_filter(wifi_promiscuous_filter_t *filter);
void ic_set_promis_ctrl_filter(const wifi_promiscuous_filter_t *filter);
void ic_get_promis_ctrl_filter(wifi_promiscuous_filter_t *filter);
bool ic_register_promis_rx_cb(wifi_promiscuous_cb_t cb);
void ic_register_csi_rx_cb(wifi_csi_cb_t cb, void *ctx);
bool ic_register_config_cb(void *cb);
bool ic_is_mgmt_hwdecr_enabled(uint8_t ifidx);
bool ic_register_pm_tx_null_cb(pm_tx_null_cb_t cb);
void ic_register_net80211_tx_cb(void *cb);
void ic_register_timer_cb(void *cb);
int ic_register_ftm_callbacks(wdev_ftm_t1t4_cb_t t1t4, wdev_ftm_t2t3_cb_t t2t3, wdev_ftm_set_t1t4_cb_t set_t1t4);
int ic_pp_post(uint32_t sig, uint32_t par);
void ic_enable_sniffer(void);
void ic_disable_sniffer(void);
void ic_set_vif(uint8_t ifidx, int op, const uint8_t *addr, uint8_t byte6, bool byte7, bool crypto);
uint32_t ic_get_next_tbtt(void);
uint32_t ic_get_next_bcnoffset(void);
void ic_del_rx_ba(uint8_t idx);
void ic_reset_rx_ba(uint8_t idx, uint32_t tid, uint32_t ssn, uint32_t win);
void ic_add_rx_ba(uint8_t ifidx, uint8_t idx, const uint8_t *ta, uint32_t tid, uint32_t ssn, uint32_t win);
void ic_reset_tbtt(void);
void ic_del_key_all(uint32_t ifidx, uint32_t keep);
void ic_del_key(uint32_t keyslot);
void ic_set_ac_param(uint8_t ac, uint8_t aifs, uint8_t cwmin, uint8_t cwmax, uint32_t txop);
void ic_set_ac_muedca_param(uint8_t ac, uint8_t aifsn, uint8_t ecw_min, uint8_t ecw_max, uint8_t timer);
void ic_ampdu_op(uint8_t ifidx, uint8_t index, uint8_t tid, int op, const uint8_t *macaddr);
int esp_mesh_set_6m_rate(bool is_6m);
void ic_bb_check_noise_init(void);
int ic_deinit(void);
int ic_init(uint32_t rx_buf_num, uint32_t tx_buf_num, uint32_t trc_arg);
void ic_set_interrupt_handler(void);
void ic_clear_interrupt_handler(void);
void ic_enable_rx(void);
void ic_disable_rx(void);
void ic_set_beacon_int(uint32_t interval);
void ic_set_mac(uint8_t ifidx, const uint8_t *addr);
void ic_set_bssid(uint32_t n, const uint8_t *bssid);
void ic_set_current_channel(const uint8_t *channel);
uint32_t ic_get_random(void);
struct trc *ic_get_trc(uint8_t ifidx, uint8_t index);
void ic_update_trc_params(uint8_t ifidx, uint8_t index, uint8_t phy_type, int ampdu_param);

struct ieee80211_lr_rateset;

/* The station record that ic_set_sta() passes to ic_set_trc(), 32 bytes. */
struct ic_trc_config {
    uint8_t enable;
    uint8_t ifidx;
    uint8_t pad2[2];
    const uint8_t *addr;
    uint8_t index;
    uint8_t pad9;
    uint16_t aid;
    uint8_t phy_type;
    uint8_t pad13[3];
    int32_t rssi;
    const struct ieee80211_lr_rateset *lr_rateset;
    uint8_t max_rate;
    uint8_t rate_sig;
    uint8_t ampdu_param;
    uint8_t phymode;
    uint8_t he_packet_padding;
    int8_t noise;
    uint32_t ht_ampdu_factor : 2;
    uint32_t ht_mpdu_density : 3;
    uint32_t : 11;
};

void ic_set_trc(struct ic_trc_config *config);
bool ic_tx_is_idle(uint8_t ac);
void *ic_get_pp_hdl(void);
bool ic_set_rx_policy_ubssid_check(uint8_t ifidx, bool enable);
bool ic_set_rx_policy(uint8_t ifidx, uint8_t type, uint8_t bssid_mode, int bit16);
void ic_set_interface(uint8_t ifidx, void *vap);
void ic_trc_set_per_pkt_rate(struct esf_buf *eb, int unused);
int ic_trc_update_ifx_phy_mode(uint8_t ifidx, uint8_t phymode);
int ic_stop_hw_txq(void);
int ic_stop_sw_txq(void);
int ic_txq_empty(void);
int ic_set_fix_rate(uint32_t ifidx, bool enable, uint32_t rate);
int ic_get_fix_rate(wifi_interface_t ifidx, uint8_t *enable, uint32_t *rate);
int ic_create_wifi_task(void);
void ic_delete_wifi_task(void);
int ic_set_csi(bool enable);
int ic_mac_init(void);
int ic_mac_deinit(void);
int ic_csi_set_config(const wifi_csi_acquire_config_t *config);
bool ic_is_sta_tsf_active(void);
void ic_update_sta_tsf(uint32_t now, uint64_t tsf);
void ic_update_light_sleep_wake_ahead_time(uint32_t time);
void ic_update_tsf_tick_interval(void);
void ic_update_modem_sleep_default_params(void);
void ic_update_light_sleep_default_params(int min_freq_mhz, int max_freq_mhz);
void ic_set_sleep_min_active_time(uint32_t time);
void ic_set_keep_alive_time(uint32_t time);
uint32_t ic_get_keep_alive_time(void);
void ic_set_sleep_wait_broadcast_data_time(uint32_t time);
void ic_beacon_monitor_configure(const wifi_beacon_monitor_config_t *config);
void ic_beacon_offset_configure(const wifi_beacon_offset_config_t *config);
void ic_beacon_offset_set_rx_beacon_standard(uint32_t standard);
void ic_modem_state_configure(bool enable);
void ic_light_sleep_configure(bool enable);
const void *ic_mac_retention_context_get(int *count);
int ic_update_listen_interval(uint16_t interval);
void ic_rx_disable_bssid_check(uint32_t ifidx);
void ic_rx_enable_bssid_check(uint32_t ifidx);
void ic_set_bar_rate(uint8_t rate);
void ic_trc_update_def_rate(uint8_t rate, wifi_interface_t ifidx, bool p2p);
uint32_t ic_get_espnow_rate(wifi_interface_t ifidx);
uint32_t ic_get_80211_tx_rate(uint8_t ifidx);
void ic_get_80211_tx_rate_config(uint8_t ifidx, wifi_tx_rate_config_t *config);
void ic_set_80211_tx_rate(uint8_t ifidx, uint32_t rate);
void ic_set_80211_tx_rate_config(uint8_t ifidx, const wifi_tx_rate_config_t *config);
void *ic_get_default_sched(void);
void *ic_get_G6M_sched(void);
uint16_t ic_get_he_rts_threshold_bytes(bool su, uint8_t gi_ltf, uint8_t mcs, bool dcm);
