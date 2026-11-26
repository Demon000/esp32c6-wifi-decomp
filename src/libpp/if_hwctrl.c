#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <sys/param.h>

#include "net80211_types.h"
#include "pm_beacon_offset.h"
#include "pm_types.h"
#include "pp_api.h"
#include "pp_types.h"
#include "wdev_types.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"
#include "wifi_osi.h"
#include "wifi_pwr_reg.h"

#define IC_IF_NUM 4

/* The RTS threshold in bytes of each HE MCS, for SU and ER SU PPDUs, with
 * and without DCM, for each of the three GI and LTF types. DCM allows MCS
 * 0, 1, 3 and 4 in SU and MCS 0 and 1 in ER SU. */
struct he_rts_threshold_bytes {
    uint16_t su[3][10];
    uint16_t ersu[3][3];
    uint16_t su_dcm[3][5];
    uint16_t ersu_dcm[3][2];
};

extern struct pm_beacon_offset_funcs *ptr_beacon_offset_funcs;
extern uint8_t g_mesh_is_started;
extern volatile uint8_t g_mesh_is_root;
extern int esp_wifi_internal_on_coex_start(void);
extern int esp_wifi_internal_on_coex_schm_phase(int phase);
extern float he_time_per_sym[];
extern float he_preamble_su[];
extern float he_preamble_ersu[];
extern int he_data_bits_per_sym[][10];

struct he_rts_threshold_bytes g_rts_threshold_bytes;
struct if_ctrl if_ctrl[IC_IF_NUM];
uint8_t s_is_6m;

void bb_intr_handl(void)
{
    (void)WIFI_MAC_REG(0x600a704c);
}

struct if_ctrl *ic_get_addr(uint32_t ifidx)
{
    return &if_ctrl[ifidx];
}

WIFI_SLP_RX_IRAM_SECTION(2) bool ic_interface_enabled(uint32_t ifidx)
{
    return ((uint32_t)wDevCtrl.enabled_ifs >> ifidx) & 1;
}

bool ic_is_pure_sta(uint32_t ifidx)
{
    return if_ctrl[ifidx].byte6 != 1 && !if_ctrl[ifidx].byte7;
}

uint8_t ic_get_ptk_alg(uint32_t ifidx)
{
    return if_ctrl[ifidx].ptk_alg;
}

void ic_disable_crypto(uint32_t ifidx, bool keep)
{
    if (keep)
        return;

    if_ctrl[ifidx].ptk_alg = 0;
    if_ctrl[ifidx].gtk_alg = 0;
    wDev_Crypto_Disable(ifidx);
}

void ic_del_ptk_and_gtk_alg(uint8_t ifidx)
{
    if_ctrl[ifidx].ptk_alg = 0;
    if_ctrl[ifidx].gtk_alg = 0;
}

void ic_set_key(uint8_t ifidx, uint8_t alg, uint8_t keyidx, const uint8_t *addr, uint8_t keyslot, const uint8_t *key,
                uint8_t keylen, uint32_t pmf_disabled, uint8_t spp)
{
    if (keyslot >= 4) {
        if_ctrl[ifidx].ptk_alg = alg;
    } else if (!alg) {
        if_ctrl[ifidx].ptk_alg = 0;
        if_ctrl[ifidx].gtk_alg = 0;
    } else {
        if_ctrl[ifidx].gtk_alg = alg;
    }

    wDev_Insert_KeyEntry(alg, ifidx, keyidx, addr, keyslot, key, keylen, pmf_disabled, spp);
}

int ic_get_key(uint8_t *ifidx, int *alg, int *keyidx, uint8_t *addr, uint8_t keyslot, uint8_t *key, uint8_t keylen)
{
    struct hal_crypto_key_entry entry = { 0 };

    hal_crypto_get_key_entry(keyslot, key, keylen, &entry);
    *ifidx = entry.ifidx;
    *alg = entry.alg;
    *keyidx = entry.keyidx;
    memcpy(addr, entry.addr, sizeof(entry.addr));

    return 0;
}

int ic_obtain_key(uint8_t ifidx, uint8_t alg, uint8_t keyidx, const uint8_t *addr, uint8_t *key, uint32_t keylen)
{
    uint8_t key_ifidx = 2;
    int key_alg = 0;
    int key_keyidx = 3;
    uint8_t key_addr[6] = { 0 };

    for (uint32_t keyslot = 4; keyslot < 25; keyslot++) {
        int valid = hal_crypto_is_key_valid(keyslot);

        if (!valid)
            continue;

        ic_get_key(&key_ifidx, &key_alg, &key_keyidx, key_addr, keyslot, key, keylen);
        if (key_ifidx == ifidx && alg == key_alg && keyidx == key_keyidx && !memcmp(key_addr, addr, 6))
            return valid;
    }

    return 0;
}

int8_t ic_get_rssi(uint8_t ifidx, const uint8_t *addr)
{
    struct trc *trc = rc_get_trc(ifidx, addr);

    if (!trc)
        return 31;

    return trc->rssi - wDevCtrl.byte46;
}

int ic_tx_pkt(void *pkt)
{
    return ppTxPkt(pkt, 1);
}

struct esf_buf *ic_ebuf_alloc(void *data, uint32_t type, uint32_t len)
{
    return esf_buf_alloc(data, type, len);
}

void ic_clear_data_ifx_tx_queue(uint8_t ifidx)
{
    ppClearAlldataTxq_ifx(ifidx);
}

void ic_ebuf_recycle_tx(struct esf_buf *eb)
{
    esf_buf_recycle(eb);
}

void ic_ebuf_recycle_rx(void *pkt)
{
    ppRecycleRxPkt(pkt);
}

void esp_wifi_internal_free_rx_buffer(void *buffer)
{
    ppRecycleRxPkt(buffer);
}

int ic_register_tx_cb(void *cb, uint32_t id, bool bitmap2)
{
    return ppRegisterTxCallback(cb, id, bitmap2);
}

void ic_register_rx_cb(void *cb, uint32_t ifidx)
{
    ppRegisterRxCallback(cb, ifidx);
}

void ic_register_timer_post_cb(void *cb)
{
    pp_timer_register_post_cb(cb);
}

void ic_register_michael_mic_failure_cb(void *cb)
{
    pp_register_michael_mic_failure_cb(cb);
}

int ic_register_pp_tx_done_cb(void *cb)
{
    return ppRegisterTxDoneUserActionCallback(cb);
}

void ic_set_promis_filter(const wifi_promiscuous_filter_t *filter)
{
    wdev_set_promis_filter(filter);
}

void ic_get_promis_filter(wifi_promiscuous_filter_t *filter)
{
    wdev_get_promis_filter(filter);
}

void ic_set_promis_ctrl_filter(const wifi_promiscuous_filter_t *filter)
{
    wdev_set_promis_ctrl_filter(filter);
}

void ic_get_promis_ctrl_filter(wifi_promiscuous_filter_t *filter)
{
    wdev_get_promis_ctrl_filter(filter);
}

bool ic_register_promis_rx_cb(wifi_promiscuous_cb_t cb)
{
    return ppRegisterPromisRxCallback(cb) != 0;
}

void ic_register_csi_rx_cb(wifi_csi_cb_t cb, void *ctx)
{
    wdev_set_csi_rx_cb(cb, ctx);
}

bool ic_register_config_cb(void *cb)
{
    if (!cb)
        return false;

    pp_register_config_cb(cb);

    return true;
}

bool ic_is_mgmt_hwdecr_enabled(uint8_t ifidx)
{
    return wdev_is_mgmt_hwdecr_enabled(ifidx);
}

bool ic_register_pm_tx_null_cb(pm_tx_null_cb_t cb)
{
    if (!cb)
        return false;

    pm_register_pm_tx_null_cb(cb);

    return true;
}

void ic_register_net80211_tx_cb(void *cb)
{
    if (cb)
        pp_register_net80211_tx_cb(cb);
}

void ic_register_timer_cb(void *cb)
{
    if (cb)
        pp_register_timer_cb(cb);
}

int ic_register_ftm_callbacks(wdev_ftm_t1t4_cb_t t1t4, wdev_ftm_t2t3_cb_t t2t3, wdev_ftm_set_t1t4_cb_t set_t1t4)
{
    return wdev_ftm_set_callbacks(t1t4, t2t3, set_t1t4);
}

int ic_pp_post(uint32_t sig, uint32_t par)
{
    return pp_post(sig, par);
}

void ic_enable_sniffer(void)
{
    wdev_set_promis(true);
}

void ic_disable_sniffer(void)
{
    wdev_set_promis(false);
}

void ic_set_vif(uint8_t ifidx, int op, const uint8_t *addr, uint8_t byte6, bool byte7, bool crypto)
{
    if (op == 2) {
        if_ctrl[ifidx].byte6 = byte6;
        if_ctrl[ifidx].byte7 = byte7;
        return;
    }

    if (op == 0) {
        if (ifidx == 0) {
            WIFI_LOGD(3, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2) | WIFI_LOG_SUBMODULE(3),
                      "filter: set rx policy=%d", 1);
            wifi_set_rx_policy(1);
        } else if (ifidx == 1) {
            WIFI_LOGD(4, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2) | WIFI_LOG_SUBMODULE(3),
                      "filter: set rx policy=%d", 8);
            wifi_set_rx_policy(8);
        } else if (ifidx == 3) {
            ic_enable_sniffer();
        }

        memcpy(if_ctrl[ifidx].addr, addr, sizeof(if_ctrl[ifidx].addr));
        if_ctrl[ifidx].byte6 = byte6;
        if_ctrl[ifidx].byte7 = byte7;
        wDevCtrl.enabled_ifs |= 1 << ifidx;
        if (wDevCtrl.enabled_ifs)
            WIFI_MAC_RX_CTRL_REG |= WIFI_MAC_RX_EN_M;
        ic_disable_crypto(ifidx, crypto);
        return;
    }

    if (op == 1) {
        if (ic_interface_enabled(ifidx)) {
            wDevCtrl.enabled_ifs &= ~(1 << ifidx);
            rc_disable_trc_by_interface(ifidx);
        }

        if (!wDevCtrl.enabled_ifs) {
            WIFI_MAC_RX_CTRL_REG &= ~WIFI_MAC_RX_EN_M;
            pm_force_scan_unlock();
        }

        if (ifidx == 0) {
            WIFI_LOGD(5, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2) | WIFI_LOG_SUBMODULE(3),
                      "filter: set rx policy=%d", 2);
            wifi_set_rx_policy(2);
        } else if (ifidx == 1) {
            WIFI_LOGD(6, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2) | WIFI_LOG_SUBMODULE(3),
                      "filter: set rx policy=%d", 9);
            wifi_set_rx_policy(9);
        } else if (ifidx == 3) {
            ic_disable_sniffer();
        }
    } else {
        WIFI_LOGE(7, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(0), "set vif: invalid index=%d", ifidx);
    }
}

uint32_t ic_get_next_tbtt(void)
{
    return wDev_Get_Next_TBTT();
}

uint32_t ic_get_next_bcnoffset(void)
{
    return wDev_Get_Next_BcnOffset();
}

void ic_del_rx_ba(uint8_t idx)
{
    hal_agreement_del_rx_ba(idx);
}

void ic_reset_rx_ba(uint8_t idx, uint32_t tid, uint32_t ssn, uint32_t win)
{
    hal_agreement_clr_rx_ba(idx, tid, ssn, win);
}

void ic_add_rx_ba(uint8_t ifidx, uint8_t idx, const uint8_t *ta, uint32_t tid, uint32_t ssn, uint32_t win)
{
    hal_agreement_add_rx_ba(idx, ifidx, ta, tid, ssn, win);
}

void ic_reset_tbtt(void)
{
    wDev_Reset_TBTT();
}

void ic_del_key_all(uint32_t ifidx, uint32_t keep)
{
    wDev_remove_KeyEntry_all_cnx(ifidx, keep);
}

void ic_del_key(uint32_t keyslot)
{
    wDev_remove_KeyEntry(keyslot);
}

void ic_set_ac_param(uint8_t ac, uint8_t aifs, uint8_t cwmin, uint8_t cwmax, uint32_t txop)
{
    lmacSetAcParam(ac, aifs, cwmin, cwmax, txop);
}

void ic_set_ac_muedca_param(uint8_t ac, uint8_t aifsn, uint8_t ecw_min, uint8_t ecw_max, uint8_t timer)
{
    lmacSetMuEDCAParam(ac, aifsn, ecw_min, ecw_max, timer);
    hal_he_set_ac_muedca_param(ac, aifsn, ecw_min, ecw_max, timer);
}

void ic_ampdu_op(uint8_t ifidx, uint8_t index, uint8_t tid, int op, const uint8_t *macaddr)
{
    struct trc *trc = rc_get_trc_by_index(ifidx, index);

    if (op == 1)
        trc_onAmpduOp(trc, 2, tid);
    else
        trc_onAmpduOp(trc, 1, tid);
}

int esp_mesh_set_6m_rate(bool is_6m)
{
    s_is_6m = is_6m;

    return 0;
}

void ic_set_trc(struct ic_trc_config *config)
{
    if (config->enable) {
        const struct ieee80211_lr_rateset *lr_rateset = config->lr_rateset;
        struct trc *trc = rc_enable_trc(config->ifidx, config->addr, config->index, config->aid);

        if (!trc)
            return;

        uint8_t phymode = if_ctrl[config->ifidx].byte7;

        if (g_mesh_is_started) {
            if (config->ifidx != WIFI_IF_STA)
                phymode = s_is_6m;
            else if (!g_mesh_is_root)
                phymode = s_is_6m;
        }

        int ampdu_param = config->ampdu_param;

        rcUpdateAMPDUParam(trc, config->phy_type, ampdu_param & 3, (ampdu_param >> 2) & 7);
        trc->byte134 = config->phy_type;
        if (lr_rateset) {
            trc->byte139 = lr_rateset->lr_nrates;
            if (lr_rateset->lr_only)
                trc->byte134 = 6;
        }
        trc->byte141 = config->he_packet_padding;
        trc->byte142 = config->phymode;
        rcUpdatePhyMode(trc, config->rssi - config->noise, phymode, config->max_rate, config->rate_sig);
    } else {
        rc_disable_trc(config->ifidx, config->addr, config->index);
    }
}

void ic_bb_check_noise_init(void)
{
    WIFI_LOGI(8, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(11), "bb noise check init");
    g_osi_funcs_p->_set_isr(9, bb_intr_handl, NULL);
    g_osi_funcs_p->_ints_on(0x200);
}

int ic_deinit(void)
{
    pm_deattach();
    wDev_Rxbuf_Deinit();
    pp_deattach();
    trc_deinit();

    return 0;
}

int ic_init(uint32_t rx_buf_num, uint32_t tx_buf_num, uint32_t trc_arg)
{
    trc_init(trc_arg);
    lmacInit();

    int ret = pp_attach(tx_buf_num);

    if (ret == 0)
        ret = wDev_Rxbuf_Init(rx_buf_num);

    if (ret == 0) {
        pm_attach();
        g_osi_funcs_p->_coex_register_start_cb(esp_wifi_internal_on_coex_start);
        g_osi_funcs_p->_coex_schm_register_cb(0, esp_wifi_internal_on_coex_schm_phase);
        if (g_wifi_menuconfig.sta_disconnected_pm)
            pm_enable_sta_disconnected_power_management(true);
    } else {
        ic_deinit();
    }

    return ret;
}

void ic_set_interrupt_handler(void)
{
    hal_init();
    g_osi_funcs_p->_set_intr(g_wifi_menuconfig.wifi_task_core_id, 2, 1, 1);
    g_osi_funcs_p->_set_intr(g_wifi_menuconfig.wifi_task_core_id, 0, 1, 1);
    g_osi_funcs_p->_set_isr(1, wDev_ProcessFiq, NULL);
    g_osi_funcs_p->_ints_on(2);
}

void ic_clear_interrupt_handler(void)
{
    g_osi_funcs_p->_ints_off(2);
    g_osi_funcs_p->_set_isr(1, NULL, NULL);
    g_osi_funcs_p->_clear_intr(0, 1);
    g_osi_funcs_p->_clear_intr(2, 1);
    hal_deinit();
}

void ic_enable_rx(void)
{
    WIFI_MAC_RX_CTRL_REG |= WIFI_MAC_RX_EN_M;
}

void ic_disable_rx(void)
{
    WIFI_MAC_RX_CTRL_REG &= ~WIFI_MAC_RX_EN_M;
}

void ic_set_beacon_int(uint32_t interval)
{
    wDev_Set_Beacon_Int(interval);
}

void ic_set_mac(uint8_t ifidx, const uint8_t *addr)
{
    if (ifidx >= IC_IF_NUM) {
        WIFI_LOGE(9, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0), "ic_set_mac: invalid interface index %d (max %d)",
                  ifidx);
        return;
    }

    hal_mac_set_addr(ifidx, addr);
    memcpy(if_ctrl[ifidx].addr, addr, sizeof(if_ctrl[ifidx].addr));
}

void ic_set_bssid(uint32_t n, const uint8_t *bssid)
{
    hal_mac_set_bssid(n, bssid);
}

void ic_set_current_channel(const uint8_t *channel)
{
    if (channel)
        wDev_SetCurChannel(channel);
}

uint32_t ic_get_random(void)
{
    return hal_random();
}

struct trc *ic_get_trc(uint8_t ifidx, uint8_t index)
{
    return rc_get_trc_by_index(ifidx, index);
}

bool ic_tx_is_idle(uint8_t ac)
{
    return lmacIsIdle(ac);
}

void *ic_get_pp_hdl(void)
{
    return ppGetTaskHdl();
}

bool ic_set_rx_policy_ubssid_check(uint8_t ifidx, bool enable)
{
    if (ifidx >= IC_IF_NUM)
        return false;

    hal_mac_set_rxq_policy(ifidx, enable);

    return true;
}

bool ic_set_rx_policy(uint8_t ifidx, uint8_t type, uint8_t bssid_mode, int bit16)
{
    hal_mac_rx_set_policy(ifidx, type, bssid_mode, bit16);

    return true;
}

void ic_set_interface(uint8_t ifidx, void *vap)
{
    ppSetInterface(ifidx, vap);
}

void ic_trc_set_per_pkt_rate(struct esf_buf *eb, int unused)
{
    trc_set_per_pkt_rate(eb);
}

int ic_trc_update_ifx_phy_mode(uint8_t ifidx, uint8_t phymode)
{
    return trc_update_ifx_phy_mode(ifidx, phymode);
}

void ic_update_trc_params(uint8_t ifidx, uint8_t index, uint8_t phy_type, int ampdu_param)
{
    struct trc *trc = rc_get_trc_by_index(ifidx, index);

    if (!trc)
        return;

    trc->byte134 = phy_type;
    rcUpdateAMPDUParam(trc, phy_type, ampdu_param & 3, (ampdu_param >> 2) & 7);
}

int ic_stop_hw_txq(void)
{
    return lmac_stop_hw_txq();
}

int ic_stop_sw_txq(void)
{
    WIFI_LOGI(10, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(0), "stop sw txq");
    pp_stop_sw_txq();

    return 0;
}

int ic_txq_empty(void)
{
    return ppTxqEmpty();
}

int ic_set_fix_rate(uint32_t ifidx, bool enable, uint32_t rate)
{
    return rc_set_fix_rate(ifidx, enable, rate);
}

int ic_get_fix_rate(wifi_interface_t ifidx, uint8_t *enable, uint32_t *rate)
{
    return rc_get_fix_rate(ifidx, enable, rate);
}

int ic_create_wifi_task(void)
{
    return pp_create_task();
}

void ic_delete_wifi_task(void)
{
    pp_delete_task();
}

int ic_set_csi(bool enable)
{
    return hal_mac_set_csi(enable);
}

WIFI_SLP_RX_IRAM_SECTION(11) int ic_mac_init(void)
{
    hal_mac_init();

    return 0;
}

WIFI_SLP_RX_IRAM_SECTION(12) int ic_mac_deinit(void)
{
    hal_mac_deinit();

    return 0;
}

int ic_csi_set_config(const wifi_csi_acquire_config_t *config)
{
    hal_mac_set_csi_filter(config);

    if (config->dump_ack_en) {
        WIFI_MAC_REG_00F8 |= BIT(29);
        WIFI_MAC_REG_00FC |= BIT(29);
    } else {
        WIFI_MAC_REG_00F8 &= ~BIT(29);
        WIFI_MAC_REG_00FC &= ~BIT(29);
    }

    return 0;
}

bool ic_is_sta_tsf_active(void)
{
    return hal_is_sta_tsf_active();
}

void ic_update_sta_tsf(uint32_t now, uint64_t tsf)
{
    uint64_t time = tsf + (uint32_t)(WIFI_PWR_NOW_REG - now);

    hal_set_sta_tsf(time, time >> 32);
}

WIFI_SLP_IRAM_SECTION(13) void ic_update_light_sleep_wake_ahead_time(uint32_t time)
{
    if (!g_pm.byte14)
        return;

    g_pm_cfg.light_sleep_wake_ahead_time = time + g_pm_cfg.word44;
    g_pm.word48 = g_pm_cfg.light_sleep_wake_ahead_time;

    if (pm_is_twt_start())
        hal_set_sta_light_sleep_wake_ahead_time(g_pm.word48);
    else
        hal_set_sta_light_sleep_wake_ahead_time(g_pm.word44 + g_pm.word48);
}

void ic_update_tsf_tick_interval(void)
{
    pm_update_tsf_tick_interval();
}

void ic_update_modem_sleep_default_params(void)
{
    pm_update_modem_sleep_default_params();
}

void ic_update_light_sleep_default_params(int min_freq_mhz, int max_freq_mhz)
{
    pm_update_light_sleep_default_params(min_freq_mhz, max_freq_mhz);
}

void ic_set_sleep_min_active_time(uint32_t time)
{
    pm_set_sleep_min_active_time(time);
}

void ic_set_keep_alive_time(uint32_t time)
{
    pm_set_keep_alive_time(time);
}

uint32_t ic_get_keep_alive_time(void)
{
    return pm_get_keep_alive_time();
}

void ic_set_sleep_wait_broadcast_data_time(uint32_t time)
{
    pm_set_sleep_wait_broadcast_data_time(time);
}

void ic_beacon_monitor_configure(const wifi_beacon_monitor_config_t *config)
{
    pm_beacon_monitor_configure(config);
}

void ic_beacon_offset_configure(const wifi_beacon_offset_config_t *config)
{
    if (ptr_beacon_offset_funcs->configure)
        ptr_beacon_offset_funcs->configure(config);
}

void ic_beacon_offset_set_rx_beacon_standard(uint8_t standard)
{
    if (ptr_beacon_offset_funcs->set_rx_beacon_standard)
        ptr_beacon_offset_funcs->set_rx_beacon_standard(standard);
}

void ic_modem_state_configure(bool enable)
{
    pm_modem_state_configure(enable);
}

void ic_light_sleep_configure(bool enable)
{
    pm_light_sleep_configure(enable);
}

const void *ic_mac_retention_context_get(int *count)
{
    return wdev_mac_retention_context_get(count);
}

void ic_update_listen_interval(uint16_t interval)
{
    wifi_nvs_set_sta_listen_interval(interval);
    if (pm_is_open())
        pm_scale_listen_interval();
}

void ic_rx_disable_bssid_check(uint32_t ifidx)
{
    hal_rx_disable_bssid_check(ifidx);
}

void ic_rx_enable_bssid_check(uint32_t ifidx)
{
    hal_rx_enable_bssid_check(ifidx);
}

void ic_set_bar_rate(uint8_t rate)
{
    ppSetBarRate(rate);
}

void ic_trc_update_def_rate(uint8_t rate, wifi_interface_t ifidx, bool p2p)
{
    trc_update_def_rate(rate, ifidx, p2p);
}

uint32_t ic_get_espnow_rate(uint8_t ifidx)
{
    return trc_get_espnow_rate(ifidx);
}

uint32_t ic_get_80211_tx_rate(uint8_t ifidx)
{
    return trc_get_80211_tx_rate(ifidx);
}

void ic_get_80211_tx_rate_config(uint8_t ifidx, wifi_tx_rate_config_t *config)
{
    trc_get_80211_tx_rate_config(ifidx, config);
}

void ic_set_80211_tx_rate(uint8_t ifidx, uint32_t rate)
{
    trc_set_80211_tx_rate(ifidx, rate);
}

void ic_set_80211_tx_rate_config(uint8_t ifidx, const wifi_tx_rate_config_t *config)
{
    trc_set_80211_tx_rate_config(ifidx, config);
}

void *ic_get_default_sched(void)
{
    return rc_get_default_sched();
}

void *ic_get_G6M_sched(void)
{
    return rc_get_G6M_sched();
}

void ic_set_he_min_subframe_len_tab(void)
{
    uint8_t gi_ltf_types[3] = { 1, 2, 3 };

    for (int i = 0; i < 3; i++) {
        uint8_t gi_ltf = MAX(gi_ltf_types[i], 1) - 1;

        for (uint8_t rate = 16; rate != 26; rate++)
            he_get_min_subframe_len(3, gi_ltf, rate, 0);
    }

    for (int i = 0; i < 3; i++) {
        uint8_t gi_ltf = MAX(gi_ltf_types[i], 1) - 1;

        for (uint8_t rate = 16; rate != 21; rate++) {
            if (rate != 18)
                he_get_min_subframe_len(3, gi_ltf, rate, 1);
        }
    }
}

WIFI_EXTRA_IRAM_SECTION(14) uint16_t ic_get_he_rts_threshold_bytes(bool su, uint8_t gi_ltf, uint8_t mcs, bool dcm)
{
    if (!gi_ltf)
        gi_ltf = 1;

    uint8_t i = gi_ltf - 1;

    if (su)
        return dcm ? g_rts_threshold_bytes.su_dcm[i][mcs] : g_rts_threshold_bytes.su[i][mcs];

    return dcm ? g_rts_threshold_bytes.ersu_dcm[i][mcs] : g_rts_threshold_bytes.ersu[i][mcs];
}

void ic_set_he_rts_threshold_bytes_tab(uint16_t txop, uint8_t packet_padding)
{
    if (txop == 0 || txop == 1023)
        return;

    uint8_t gi_ltfs[3] = { 1, 2, 3 };
    int padding;
    int bytes;
    int dcm_bytes = 0;

    padding = packet_padding == 1 ? 8 : packet_padding == 2 ? 16 : 0;

    for (uint8_t i = 0; i < 3; i++) {
        uint8_t gi_ltf = gi_ltfs[i];
        uint8_t index = MAX(gi_ltf, 1) - 1;
        float time_per_sym = he_time_per_sym[index];
        float time = txop * 32 - 20 - he_preamble_su[gi_ltf] - 16.0f - padding;

        for (uint8_t mcs = 0; mcs < 10; mcs++) {
            int batime = get_estimated_batime(mcs);

            if (batime < time) {
                int symbols = floor((time - batime) / time_per_sym);

                bytes = (he_data_bits_per_sym[3][mcs] * symbols - 22) >> 3;
                if (mcs <= 4 && mcs != 2)
                    dcm_bytes = (he_data_bits_per_sym[3][mcs] / 2 * symbols - 22) >> 3;
            } else {
                bytes = 0;
                if (mcs <= 4 && mcs != 2)
                    dcm_bytes = 0;
            }

            g_rts_threshold_bytes.su[i][mcs] = bytes;
            if (mcs <= 4 && mcs != 2)
                g_rts_threshold_bytes.su_dcm[i][mcs] = dcm_bytes;
        }
    }

    for (uint8_t i = 0; i < 3; i++) {
        uint8_t gi_ltf = gi_ltfs[i];
        uint8_t index = MAX(gi_ltf, 1) - 1;
        float time_per_sym = he_time_per_sym[index];
        float time = txop * 32 - 20 - he_preamble_ersu[gi_ltf] - 16.0f - padding;

        for (uint8_t mcs = 0; mcs < 3; mcs++) {
            int batime = get_estimated_batime(mcs);

            if (batime < time) {
                int symbols = floor((time - batime) / time_per_sym);

                bytes = (he_data_bits_per_sym[3][mcs] * symbols - 22) >> 3;
                if (mcs != 2)
                    dcm_bytes = (he_data_bits_per_sym[3][mcs] / 2 * symbols - 22) >> 3;
            } else {
                bytes = 0;
                if (mcs != 2)
                    dcm_bytes = 0;
            }

            g_rts_threshold_bytes.ersu[i][mcs] = bytes;
            if (mcs != 2)
                g_rts_threshold_bytes.ersu_dcm[i][mcs] = dcm_bytes;
        }
    }
}

