#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_wifi.h"

#include "pm_types.h"
#include "pp_types.h"
#include "wdev_types.h"
#include "wifi_phy_rate.h"

/* Functions of libpp that the decompiled objects call across object
 * boundaries. Where no header or log names the parameters, their number
 * comes from the call sites, estimated with tools/callsig.py. */

struct trc;
struct esf_buf;

int ppCheckTxQIdle(int arg);
void rcUpdateTxDone(struct trc *trc, struct esf_tx_info *txinfo);
void rcGetAmpduSched(struct trc *trc, struct esf_tx_info *txinfo);
struct esf_buf *ppCalTxHEAMPDULength(struct esf_buf *eb);
struct esf_buf *ppCalTxAMPDULength(struct esf_buf *eb);
uint16_t ppCalSubFrameLength(struct esf_buf *eb);
uint16_t ppEmptyDelimiterLength(struct esf_buf *eb);
void pm_active_timeout_process(void *data);
void pm_twt_process(wifi_twt_type_t type, bool awake);
void pm_parse_mbssid_element(uint8_t *ies, int len);
void pm_tx_null_data_done_twt_process(uint8_t sleep, uint8_t status);

extern bool g_bss_color_collision_detection_enabled[2];

void hal_set_sta_tsf_wakeup(bool enable);
void pm_incr_twt_active_cnt(void);
void sta_reset_beacon_timeout(void);
void hal_clear_rx_beacon_pti(void);
void wifi_rf_phy_disable(uint8_t ifx);
bool config_is_cache_tx_buf_enabled(void);
void pm_twt_keep_alive_timeout(void *arg);
int pm_start_twt(int enable, const struct pm_twt_start_flow *flow, uint64_t target_wake_time,
                 uint32_t wake_duration, int64_t wake_interval, bool was_enabled, int action);

bool wl_is_ap_no_lr(void);
const char *phytype2str(int type);
const char *rxformat2str(int format);
const char *lratecoding2str(uint8_t rate);
const char *rate2str(int rate);
const char *trig2str(int type);
const char *giltf2str(int giltf);
const char *ru2str(int ru);
int phy_get_max_pwr(uint8_t rate, struct phy_max_pwr *pwr);
int8_t hal_get_tx_pwr(uint32_t rate, uint32_t arg1);
void hal_init_tx_pwr(void);
void hal_set_tx_min_pwr(uint32_t pwr);
void hal_init_bf(void);
void hal_he_clr_multi_bssid(void);
void hal_he_set_co_hosted_bss(bool enable, uint8_t max_indicator);
void hal_init_tb_power(void);
void hal_init_imrsp_power(void);
void hal_he_init(void);
uint8_t wifi_he_get_hetb_tid_bitmap(void);
void hal_he_clr_tid_bitmap(uint8_t tid);
void hal_he_set_tid_bitmap(uint8_t tid);
void hal_ba_session_restore_by_hw_index(uint8_t idx, const uint32_t *ssn, const uint32_t *bitmap0,
                                        const uint32_t *bitmap1);
extern const uint8_t mu_mimo_special_cfg_user_num_2[][8];
extern const uint8_t mu_mimo_special_cfg_user_num_3[][8];
extern const uint8_t mu_mimo_special_cfg_user_num_4[][8];
extern const uint8_t mu_mimo_special_cfg_user_num_5[][8];
extern const uint8_t mu_mimo_special_cfg_user_num_6[][8];
extern const uint8_t mu_mimo_special_cfg_user_num_7[][8];
extern const uint8_t mu_mimo_special_cfg_user_num_8[][8];
const char *ampduTidState2str(int state);

struct esf_buf *esf_buf_alloc(void *data, uint32_t type, uint32_t len);
void esf_buf_recycle(struct esf_buf *eb);
void wifi_gpio_debug(int event, int level);
int esp_test_rx_process_complete(struct esf_dma_desc *desc, uint32_t tid, struct esf_dma_desc *last, int nblks,
                                 bool noeb);
void ppRecycleRxPkt(void *pkt);
void ppClearAlldataTxq_ifx(uint8_t ifidx);
uint32_t ppRegisterTxCallback(void *cb, uint32_t id, bool cb2);
int ppRegisterRxCallback(void *cb, uint32_t ifidx);
int pp_timer_register_post_cb(void *cb);
int pp_register_michael_mic_failure_cb(void *cb);
int ppRegisterTxDoneUserActionCallback(void *cb);
int ppRegisterPromisRxCallback(void *cb);
int pp_register_config_cb(void *cb);
int pm_register_pm_tx_null_cb(pm_tx_null_cb_t cb);
int pp_register_net80211_tx_cb(void *cb);
int pp_register_timer_cb(void *cb);
int ppTxPkt(struct esf_buf *eb, int post);
int pp_post(uint32_t sig, uint32_t par);
int ppTxqEmpty(void);
void *ppGetTaskHdl(void);
void ppSetInterface(uint8_t ifidx, void *vap);
void ppSetBarRate(uint8_t rate);
void ppCalFrameTimes(struct esf_buf *eb);
void ppDirectRecycleAmpdu(struct esf_buf *eb);
int pp_attach(uint32_t static_tx_num);
int esf_buf_setup(uint32_t static_tx_num);
void pp_deattach(void);
int pp_create_task(void);
int pp_delete_task(void);
void pp_stop_sw_txq(void);

int wdev_set_promis(bool enable);
int wdev_set_promis_filter(const void *filter);
int wdev_get_promis_filter(void *filter);
int wdev_set_promis_ctrl_filter(const void *filter);
int wdev_get_promis_ctrl_filter(void *filter);
int wdev_set_csi_rx_cb(wifi_csi_cb_t cb, void *ctx);
bool wdev_is_mgmt_hwdecr_enabled(uint8_t ifidx);
int wdev_ftm_set_callbacks(wdev_ftm_t1t4_cb_t t1t4, wdev_ftm_t2t3_cb_t t2t3, wdev_ftm_set_t1t4_cb_t set_t1t4);
const void *wdev_mac_retention_context_get(int *count);
uint32_t wDev_Get_Next_TBTT(void);
uint32_t wDev_Get_Next_BcnOffset(void);
void wDev_Reset_TBTT(void);
void wDev_Set_Beacon_Int(uint32_t interval);
void wDev_SetCurChannel(const uint8_t *channel);
void wDev_Crypto_Disable(uint32_t ifidx);
void wDev_Insert_KeyEntry(uint8_t alg, uint8_t ifidx, uint8_t keyidx, const uint8_t *addr, int keyslot,
                          const uint8_t *key, uint8_t keylen, uint32_t arg7, uint8_t arg8);
void wDev_remove_KeyEntry(uint32_t keyslot);
void wDev_remove_KeyEntry_all_cnx(uint32_t ifidx, uint32_t keep);
int wDev_Rxbuf_Init(uint32_t num);
void wDev_Rxbuf_Deinit(void);
void wDev_ProcessFiq(void *arg);

void hal_agreement_add_rx_ba(uint32_t idx, uint32_t ifidx, const uint8_t *ta, uint32_t tid, uint32_t ssn, uint32_t win);
void hal_agreement_del_rx_ba(uint32_t idx);
void hal_agreement_clr_rx_ba(uint32_t idx, uint32_t tid, uint32_t ssn, uint32_t win);
void hal_crypto_get_key_entry(uint32_t slot, void *key, uint32_t keylen, struct hal_crypto_key_entry *entry);
int hal_crypto_is_key_valid(uint32_t keyslot);
uint64_t hal_get_tsf_time(uint32_t n);
void hal_wdev_timer_set_target(uint32_t timer, uint32_t target);
uint32_t hal_wdev_timer_get_target(uint32_t timer);
void hal_wdev_timer_target_enable(uint32_t timer, bool enable);
void hal_mac_set_addr(uint32_t ifidx, const uint8_t *addr);
void hal_mac_set_bssid(uint32_t n, const uint8_t *bssid);
int hal_mac_rx_set_policy(uint8_t ifidx, uint8_t type, uint8_t bssid_mode, int bit16);
void hal_mac_set_rxq_policy(uint32_t ifidx, bool enable);
int hal_mac_set_csi(bool enable);
void hal_mac_set_csi_filter(const wifi_csi_acquire_config_t *config);
int hal_mac_init(void);
int hal_mac_deinit(void);
uint32_t hal_mac_get_txq_state(enum hal_txq_state_kind kind);
int hal_mac_clr_txq_state(enum hal_txq_state_kind kind, uint8_t queue);
int hal_mac_tx_get_blockack(uint8_t queue, struct hal_mac_tx_blockack *ba);
uint64_t tsf_hal_get_time(uint32_t tsf);
void hal_init(void);
void hal_deinit(void);
uint32_t hal_random(void);
bool hal_is_sta_tsf_active(void);
void hal_set_sta_tsf(uint32_t lo, uint32_t hi);
void hal_set_sta_light_sleep_wake_ahead_time(uint32_t wake_ahead_time);
void hal_set_sta_tbtt_ahead_time(uint32_t ahead_time);
void hal_rx_disable_bssid_check(uint32_t ifidx);
void hal_rx_enable_bssid_check(uint32_t ifidx);
void hal_he_set_ac_muedca_param(uint32_t ac, uint32_t aifsn, uint32_t ecw_min, uint32_t ecw_max, uint8_t timer);

void lmacInit(void);
bool lmacIsIdle(uint8_t ac);
bool lmacIsLongFrame(struct esf_buf *eb);
uint16_t ppCheckTxRTS(struct esf_buf *eb, uint32_t length);
uint32_t rx11AXRate2AMPDULimit(uint8_t format, uint8_t rate, uint8_t gi_ltf, uint8_t ru);
void lmacSetAcParam(uint32_t ac, uint8_t aifs, uint8_t cwmin, uint8_t cwmax, uint32_t txop);
void lmacSetMuEDCAParam(uint32_t ac, uint32_t aifsn, uint32_t ecw_min, uint32_t ecw_max, uint32_t timer);
int lmac_stop_hw_txq(void);

void rcGetSched(struct trc *trc, struct esf_tx_info *txinfo);
struct trc *rc_get_trc(uint8_t ifidx, const uint8_t *addr);
struct trc *rc_get_trc_by_index(uint8_t ifidx, uint8_t index);
struct trc *rc_enable_trc(uint8_t ifidx, const uint8_t *addr, uint8_t index, uint8_t arg3);
void rc_disable_trc(uint8_t ifidx, const uint8_t *addr, uint8_t index);
void rc_disable_trc_by_interface(uint8_t ifidx);
int rc_set_fix_rate(uint32_t ifidx, bool enable, uint32_t rate);
int rc_get_fix_rate(wifi_interface_t ifidx, uint8_t *enable, uint32_t *rate);
struct rc_sched *rc_get_default_sched(void);
struct rc_sched *rc_get_G6M_sched(void);
void rcUpdateAMPDUParam(struct trc *trc, uint8_t phy_type, uint8_t factor, uint8_t density);
void rcUpdatePhyMode(struct trc *trc, int8_t rssi, uint8_t p2p, uint8_t arg3, uint8_t arg4);
int trc_init(uint32_t arg0);
int trc_deinit(void);
void trc_onAmpduOp(struct trc *trc, uint8_t op, uint8_t tid);
void trc_set_per_pkt_rate(struct esf_buf *eb);
int trc_update_ifx_phy_mode(uint8_t ifidx, uint8_t phymode);
void trc_update_def_rate(uint8_t rate, wifi_interface_t ifidx, bool p2p);
uint32_t trc_get_espnow_rate(uint8_t ifidx);
uint32_t trc_get_80211_tx_rate(uint8_t ifidx);
void trc_get_80211_tx_rate_config(uint8_t ifidx, wifi_tx_rate_config_t *config);
void trc_set_80211_tx_rate(uint8_t ifidx, uint32_t rate);
void trc_set_80211_tx_rate_config(uint8_t ifidx, const wifi_tx_rate_config_t *config);

void pm_attach(void);
void pm_deattach(void);
void pm_sleep(void);
bool pm_on_data_tx(uint32_t ifidx, int data);
void pm_on_data_tx_done(int acked, int multicast, int data, int twt_awake);
void pm_enable_keep_alive_timer(void);
void pm_disable_keep_alive_timer(void);
void pm_set_bss_max_idle(uint32_t period);
uint64_t hal_get_time_to_sta_next_tbtt(void);
void sta_twt_null_data_max_retry_times_reached(void);
bool pm_is_open(void);
bool pm_is_twt_start(void);
bool pm_is_twt_awake(void);
bool pm_is_twt_active_cnt_zero(void);
void pm_reset_twt_active_cnt(void);
void pm_force_scan_unlock(void);
void pm_scale_listen_interval(void);
bool pm_enable_sta_disconnected_power_management(bool enable);
void pm_update_tsf_tick_interval(void);
void pm_update_modem_sleep_default_params(void);
void pm_update_light_sleep_default_params(int min_freq_mhz, int max_freq_mhz);
void pm_set_sleep_min_active_time(uint32_t time);
void pm_set_keep_alive_time(uint32_t time);
uint32_t pm_get_keep_alive_time(void);
void pm_set_sleep_wait_broadcast_data_time(uint32_t time);
void pm_beacon_monitor_configure(const wifi_beacon_monitor_config_t *config);
void pm_modem_state_configure(bool enable);
void pm_light_sleep_configure(bool enable);
uint32_t pm_get_null_max_tx_time(bool sleep, uint32_t start);

bool wifi_set_rx_policy(uint8_t policy);
void wifi_nvs_set_sta_listen_interval(uint16_t interval);
int he_get_min_subframe_len_dcm(uint8_t format, uint8_t gi_ltf, uint8_t rate);
int he_get_min_subframe_len(uint8_t format, uint8_t gi_ltf, uint8_t rate, uint8_t dcm);
int he_get_min_subframe_len_static(uint8_t gi_ltf, uint8_t mcs, bool dcm);
int ht_get_min_subframe_len(void);
int get_estimated_batime(uint8_t mcs);

void wDev_ftm_record_t1t4(const uint8_t *addr, uint8_t dialog_token, uint64_t t1, uint64_t t4, int8_t rssi);
void dbg_read_txq_conf1(void);
void dbg_read_tx_ppdu(struct lmac_txq *txq, uint32_t queue);
