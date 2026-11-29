#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "esp_wifi.h"
#include "esp_wifi_he_types.h"

#include "ieee80211.h"
#include "net80211_api.h"
#include "net80211_types.h"
#include "pp_api.h"
#include "pp_types.h"
#include "wdev_types.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"
#include "wifi_osi.h"

#define HE_FILE "ieee80211_he.c"

/* ieee80211_node.ni_flags bit that ieee80211_he_node_init() sets. */
#define IEEE80211_NODE_HE 0x00200000

/* Element IDs, IEEE 802.11-2020 table 9-92 and IEEE 802.11ax. */
#define IEEE80211_ELEMID_PWRCAP 33
#define IEEE80211_ELEMID_OPMODE_NOTIF 199
#define IEEE80211_ELEMID_EXTN 255
#define IEEE80211_ELEMID_EXT_HE_OPERATION 36
#define IEEE80211_ELEMID_EXT_MU_EDCA 38
#define IEEE80211_ELEMID_EXT_BSS_COLOR_CHANGE 42
#define IEEE80211_ELEMID_EXT_UL_MU_POWER_CAP 60

/* SR Control bits of the Spatial Reuse Parameter Set element. The OBSS PD
 * offsets of the element count from -82 dBm. */
#define SR_CTRL_NON_SRG_OFFSET_PRESENT 0x04
#define SR_CTRL_SRG_INFO_PRESENT 0x08
#define OBSS_PD_MIN 82

/* The Spatial Reuse Parameter Set element, IEEE 802.11ax 9.4.2.252. */
struct he_spr_ie {
    uint8_t eid;
    uint8_t len;
    uint8_t ext_id;
    uint8_t psr_disallowed : 1;
    uint8_t non_srg_obss_pd_sr_disallowed : 1;
    uint8_t non_srg_offset_present : 1;
    uint8_t srg_info_present : 1;
    uint8_t hesiga_sr_value15_allowed : 1;
    uint8_t : 3;
};

#define HE_TXOP_RTS_THRESHOLD_DISABLED 1023

#define EXTCAP_2040_COEX 0x01

/* Offsets in the HE Capabilities element of the PHY capabilities and of
 * the Supported HE-MCS And NSS Set for 80 MHz. */
#define HE_CAP_PHY 9
#define HE_CAP_PHY_LEN 11
#define HE_CAP_MCS 20
#define HE_CAP_MCS_LEN 4
#define HE_PHY_PPE_THRESHOLDS_PRESENT 0x80

/* One HE-MCS map of the Supported HE-MCS And NSS Set. */
struct he_mcs_map {
    uint16_t nss1 : 2;
    uint16_t other : 14;
} __attribute__((packed));

/* The HE Capabilities element, IEEE 802.11ax 9.4.2.248, up to the first
 * byte pair of the PPE Thresholds field. */
struct he_cap_ie {
    uint8_t eid;
    uint8_t len;
    uint8_t ext_id;
    uint8_t mac_cap[6];
    uint8_t phy_cap[11];
    struct he_mcs_map rx_mcs_80;
    struct he_mcs_map tx_mcs_80;
    uint16_t ppe_nsts : 3;
    uint16_t ppe_ru_index_bitmap : 4;
    uint16_t ppe_ppet16_ru242 : 3;
    uint16_t ppe_ppet8_ru242 : 3;
    uint16_t : 3;
} __attribute__((packed));

/* The ni_max_rate_he of a peer that supports HE-MCS 0 to 7, or 0 to 9. */
#define HE_MAX_RATE_MCS7 0xac
#define HE_MAX_RATE_MCS9 0xe5

/* The HE Operation element, IEEE 802.11ax 9.4.2.249. */
struct he_opr_ie {
    uint8_t eid;
    uint8_t len;
    uint8_t ext_id;
    union {
        struct {
            uint32_t default_pe : 3;
            uint32_t twt_required : 1;
            uint32_t txop_rts_threshold : 10;
            uint32_t vht_info_present : 1;
            uint32_t co_hosted_bss : 1;
            uint32_t er_su_disable : 1;
            uint32_t six_ghz_info_present : 1;
            uint32_t : 6;
        } __attribute__((packed));
        struct {
            uint32_t params : 24;
        } __attribute__((packed));
    };
    uint8_t bss_color : 6;
    uint8_t partial_bss_color : 1;
    uint8_t bss_color_disabled : 1;
    uint16_t basic_mcs;
    uint8_t variable[];
} __attribute__((packed));

/* The HE variant of the HT Control field and its A-Control subfields,
 * IEEE 802.11ax 9.2.4.6.4. */
#define HTC_HE_VARIANT 3
#define HTC_CTRL_TRS 0
#define HTC_CTRL_OM 1
#define HTC_CTRL_BSR 3
#define HTC_CTRL_UPH 4

struct htc_he {
    uint32_t id : 2;
    uint32_t ctrl_id : 4;
    uint32_t : 26;
};

struct htc_bsr {
    uint32_t id : 2;
    uint32_t ctrl_id : 4;
    uint32_t aci_bitmap : 4;
    uint32_t delta_tid : 2;
    uint32_t aci_high : 2;
    uint32_t scaling_factor : 2;
    uint32_t queue_size_high : 8;
    uint32_t queue_size_all : 8;
    uint32_t : 2;
};

/* A UPH Control subfield followed by an OM Control subfield. */
struct htc_uph_om {
    uint32_t id : 2;
    uint32_t ctrl_id : 4;
    uint32_t ul_power_headroom : 5;
    uint32_t min_tx_power_flag : 1;
    uint32_t reserved : 2;
    uint32_t om_ctrl_id : 4;
    uint32_t rx_nss : 3;
    uint32_t bw : 2;
    uint32_t ul_mu_disable : 1;
    uint32_t tx_nsts : 3;
    uint32_t er_su_disable : 1;
    uint32_t dl_mu_mimo_resounding : 1;
    uint32_t ul_mu_data_disable : 1;
    uint32_t : 2;
};

#define IEEE80211_FC0_SUBTYPE_TRIGGER 0x20
#define IEEE80211_FC0_SUBTYPE_BFRP 0x40
#define IEEE80211_FC0_SUBTYPE_NDPA 0x50
#define IEEE80211_FC0_SUBTYPE_BAR 0x80

/* The bytes of an NDP Announcement frame around its STA Info fields, the FCS
 * included. */
#define NDPA_HE_OVERHEAD 21
#define NDPA_AID_DISALLOWED_SUBCHANNELS 2047

struct ndpa_sounding_token {
    uint32_t : 1;
    uint32_t he : 1;
    uint32_t number : 6;
};

struct ndpa_he_sta_info {
    uint32_t aid11 : 11;
    uint32_t : 21;
};

struct ndpa_he_disallowed_info {
    uint32_t : 11;
    uint32_t bitmap : 8;
    uint32_t : 8;
    uint32_t disambiguation : 1;
    uint32_t : 4;
};

#define IEEE80211_ACTION_CAT_WNM 10
#define IEEE80211_ACTION_CAT_S1G 22
#define IEEE80211_ACTION_CAT_PROTECTED_S1G 23
#define IEEE80211_ACTION_CAT_PROTECTED_HE 31
#define IEEE80211_ACTION_WNM_EVENT_REPORT 1
#define IEEE80211_ELEMID_EVENT_REPORT 79

/* Event types of the Event Report element, IEEE 802.11ax. */
#define IEEE80211_EVENT_BSS_COLOR_COLLISION 4
#define IEEE80211_EVENT_BSS_COLOR_IN_USE 5

/* A WNM Event Report frame body with one BSS color event. */
struct wnm_event_report_bsscolor {
    uint32_t category : 8;
    uint32_t action : 8;
    uint32_t dialog_token : 8;
    uint32_t eid : 8;
    uint32_t len : 8;
    uint32_t event_token : 8;
    uint32_t event_type : 8;
    uint32_t event_status : 8;
    uint64_t tsf;
    uint64_t bitmap;
} __attribute__((packed));

/* The BSS color of the softAP, with the countdown of a pending color change. */
int ieee80211_timer_process(uint32_t sig, uint8_t type, void *arg);
void hal_he_bssid_deinit(uint32_t ifidx);
int pp_unregister_tx_cb(uint32_t id);
void hal_he_set_ul_mu(bool ul_mu_disable, bool ul_mu_data_disable);
uint8_t chm_get_current_band(void);
void ieee80211_he_deattach(struct ieee80211vap *vap);
int ieee80211_set_phy_bw(uint8_t ifx, wifi_bandwidth_t bw, int band);
void hal_he_bssid_init(uint32_t ifidx);
int ieee80211_recv_action_register(int category, int action, void *func);
int ieee80211_send_action_register(int category, int action, void *func);
int he_recv_action_twt_setup(struct ieee80211_node *ni, const struct ieee80211_frame *wh, const uint8_t *frm,
                             const uint8_t *efrm);
int he_send_action_twt_setup(struct ieee80211_node *ni, int category, int action, uint8_t *request);
int he_recv_action_twt_teardown(struct ieee80211_node *ni, const struct ieee80211_frame *wh, const uint8_t *frm,
                                const uint8_t *efrm);
int he_send_action_twt_teardown(struct ieee80211_node *ni, int category, int action, uint8_t *request);
int he_recv_action_twt_information(struct ieee80211_node *ni, const struct ieee80211_frame *wh, const uint8_t *frm,
                                   const uint8_t *efrm);
int he_send_action_twt_information(struct ieee80211_node *ni, int category, int action, uint8_t *request);
void he_twt_setup_txcb(struct esf_buf *eb);
void he_twt_teardown_txcb(struct esf_buf *eb);
void he_twt_information_txcb(struct esf_buf *eb);
int he_recv_action_event_bsscolor(struct ieee80211_node *ni, const struct ieee80211_frame *wh, const uint8_t *frm,
                                  const uint8_t *efrm);
int he_send_action_event_bsscolor(struct ieee80211_node *ni, int category, int action, void *arg);
void hal_he_reset_muedca_timer(uint8_t aci_bitmap);
void hal_he_set_bss_color(uint8_t idx, bool enable, uint8_t color, bool bit28);
void hal_he_set_uora_parameter(const uint8_t *ocw_range);
int8_t hal_get_tx_min_pwr(void);
struct ieee80211_node *ieee80211_search_node(int ifidx, const uint8_t *data, int *err);
int ieee80211_send_action(struct ieee80211_node *ni, int category, int action, void *arg);
void ieee80211_parse_hecap(struct ieee80211_node *ni, const uint8_t *ie);
void ieee80211_parse_heopr(struct ieee80211_node *ni, const uint8_t *ie);
void ieee80211_muedca_updateparams(struct ieee80211_node *ni, const uint8_t *ie);
int ieee80211_sta_parse_he_color_change_announcent(struct ieee80211_node *ni, const uint8_t *heopr,
                                                    const uint8_t *ie);
void ieee80211_recv_bar(struct ieee80211_node *ni, struct esf_buf *eb);
void hal_he_set_default_pe(uint8_t pe);
void hal_he_disable_rts_threshold(void);
void ic_set_he_rts_threshold_bytes_tab(uint16_t threshold, uint8_t arg);
void hal_he_set_ersu(bool disable);
bool ieee80211_is_he_cipher(void);
void hal_he_set_packet_padding_us(uint8_t us);
void ieee80211_parse_spatial_reuse(struct ieee80211_node *ni, const uint8_t *ie);
int ieee80211_parse_he_mu_edca(struct ieee80211_node *ni, const uint8_t *ie);
int ieee80211_event_report_bsscolor_collision(struct ieee80211_node *ni);
void bsscolor_event_dump(const struct wnm_event_report_bsscolor *ev, const char *path);
int he_send_action_bsscolor_collision(struct ieee80211_node *ni, int category, int action, void *arg);
int he_recv_action_bsscolor_inuse(struct ieee80211_node *ni, const struct ieee80211_frame *wh, const uint8_t *frm,
                                  const uint8_t *efrm);
int he_send_action_bsscolor_inuse(struct ieee80211_node *ni, int category, int action, void *arg);
int wifi_softap_process_bsscolor_collision(uint64_t bitmap);

extern uint8_t g_phy_cap_rx_stbc;

uint32_t esp_test_rx_trs_count;
struct bss_color_opr esp_wifi_opr_bss_color;
static uint8_t s_mac_cap_padding_duration = 2;
static uint8_t s_phy_cap_bmfmee_sts = 3;

struct he_operation_ie {
    uint8_t id;
    uint8_t len;
    uint8_t extension;
    uint32_t params : 24;
    uint8_t bss_color;
    uint16_t basic_mcs;
} __attribute__((packed));

void wifi_htc_omc_txcb(struct esf_buf *eb);
int pp_register_tx_cb(void *cb, uint32_t id, bool cb2);
struct esf_buf *ieee80211_encap_null_data(bool sleep, bool mcs, uint32_t arg2, int arg3);
void ieee80211_he_node_cleanup(struct ieee80211_node *ni);

extern bool g_bss_color_collision_detection_enabled[2];
uint8_t hal_he_get_bss_color(uint32_t ifidx);
esp_err_t esp_wifi_sta_report_bsscolor_collision(void);

ETSTimer color_change_timer;

int cnx_sta_color_change_fn(void *arg);

struct he_ulmu_power_cap {
    uint32_t eid : 8;
    uint32_t len : 8;
    uint32_t extension : 8;
    uint32_t mcs1 : 8;
    uint32_t mcs2 : 8;
    uint32_t mcs3 : 8;
    uint32_t mcs4 : 8;
    uint32_t mcs5 : 8;
    uint32_t mcs6 : 8;
    uint32_t mcs7 : 8;
    uint32_t mcs8 : 8;
    uint32_t mcs9 : 8;
    uint16_t reserved;
} __attribute__((packed));

int cnx_sta_color_change_fn(void *arg)
{
    ieee80211_timer_process(7, 25, arg);

    return 1;
}

int he_recv_action_muedca_reset(struct ieee80211_node *ni, const struct ieee80211_frame *wh, const uint8_t *frm,
                                const uint8_t *efrm)
{
    WIFI_LOGW(53, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10),
              "recv IEEE80211_ACTION_PROTECTED_HE_MUEDCA_RESET, mu edca reset");
    hal_he_reset_muedca_timer(frm[2] & 0xf);

    return 0;
}

void wifi_htc_omc_txcb(struct esf_buf *eb)
{
    struct ieee80211_node *ni;
    const esp_wifi_htc_omc_t *om;
    uint8_t *frame;

    if (!g_ic.ic_vap[WIFI_IF_STA])
        return;

    ni = g_ic.ic_vap[WIFI_IF_STA]->iv_bss;
    if (!ni)
        return;

    if (eb->txinfo->byte19 != 1) {
        ni->byte903 = 0;
        pp_unregister_tx_cb(17);
        return;
    }

    frame = (uint8_t *)eb->desc->buf;
    if (eb->half36 & 0x2000)
        frame += 8;
    om = (const void *)(frame + sizeof(struct ieee80211_qosframe));
    hal_he_set_ul_mu(om->ul_mu_disable, om->ul_mu_data_disable);
    if (om->ul_mu_disable || om->ul_mu_data_disable)
        hal_he_reset_muedca_timer(0xf);

    ni->byte902 = 0;
    ni->byte903 = 0;
    pp_unregister_tx_cb(17);
    WIFI_LOGI(67, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0),
              "(txcb)tx om control successfully, tid:%d(%s), seqno:%d, ampdu_count:%d, disable(ul_mu:%d, ul_mu_data:%d, "
              "er-su:%d)",
              eb->txinfo->tid, eb->txinfo->is_qosnull ? "qos null" : "qos data", eb->seqno, eb->ampdu_count,
              om->ul_mu_disable, om->ul_mu_data_disable, om->er_su_disable);
}

const char *bandmode2str(int mode)
{
    switch (mode) {
    case WIFI_BAND_MODE_2G_ONLY:
        return "2G_only";
    case WIFI_BAND_MODE_5G_ONLY:
        return "5G_only";
    case WIFI_BAND_MODE_AUTO:
        return "Auto";
    default:
        WIFI_LOGW(2, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "unknown bandmode:%d", mode);
        return "unknown";
    }
}

struct bss_color_opr *wifi_get_bss_color(void)
{
    return &esp_wifi_opr_bss_color;
}

void wifi_init_bss_color(bool enabled, uint8_t color)
{
    esp_wifi_opr_bss_color.enabled = enabled;
    esp_wifi_opr_bss_color.color = color;
    esp_wifi_opr_bss_color.countdown = 0;
}

void wifi_set_bss_color(int ifidx, bool enable, uint8_t color)
{
    if (!ifidx) {
        hal_he_set_bss_color(ifidx, enable, color, false);
        return;
    }

    esp_wifi_opr_bss_color.enabled = false;
    esp_wifi_opr_bss_color.color = color;
    esp_wifi_opr_bss_color.countdown = 10;
    g_ic.byte540 = 1;
}

uint8_t *ieee80211_add_he_mu_edca_parameter_set(uint8_t *frm, struct ieee80211_node *ni)
{
    frm[0] = IEEE80211_ELEMID_EXTN;
    frm[1] = 14;
    frm[2] = IEEE80211_ELEMID_EXT_MU_EDCA;
    frm[3] = 0;
    frm[4] = 0x00;
    frm[5] = 0xa4;
    frm[6] = 0xff;
    frm[7] = 0x20;
    frm[8] = 0xa4;
    frm[9] = 0xff;
    frm[10] = 0x40;
    frm[11] = 0x43;
    frm[12] = 0xff;
    frm[13] = 0x60;
    frm[14] = 0x32;
    frm[15] = 0xff;

    return frm + 16;
}

void ieee80211_softap_add_uora_parameter(void)
{
}

uint8_t *ieee80211_add_operating_mode_notification(uint8_t *frm)
{
    frm[0] = IEEE80211_ELEMID_OPMODE_NOTIF;
    frm[1] = 1;
    frm[2] = 8;

    return frm + 3;
}

uint8_t *ieee80211_softap_add_bss_color_change_announcement(uint8_t *frm, struct ieee80211_node *ni)
{
    uint8_t countdown = esp_wifi_opr_bss_color.countdown;

    if (countdown) {
        uint8_t color = esp_wifi_opr_bss_color.color;

        frm[0] = IEEE80211_ELEMID_EXTN;
        frm[1] = 3;
        frm[2] = IEEE80211_ELEMID_EXT_BSS_COLOR_CHANGE;
        frm[3] = countdown;
        frm[4] = color;
        frm += 5;
    }

    return frm;
}

void esp_wifi_enable_su_bmfmee(bool enable)
{
    g_wifi_nvs->su_bmfmee_disabled = !enable;
}

void esp_wifi_enable_rx_stbc(bool enable)
{
    struct ieee80211vap *vap;

    g_phy_cap_rx_stbc = enable;
    vap = g_ic.ic_vap[WIFI_IF_STA];
    if (vap) {
        if (enable) {
            vap->word324 |= 0x80000000u;
            vap->iv_htcaps |= 0x100;
        } else {
            vap->word324 &= ~0x80000000u;
            vap->iv_htcaps &= ~0x100;
        }
    }
}

esp_err_t esp_wifi_set_tf_padding_duration(int tf_padding_duration)
{
    if ((unsigned int)tf_padding_duration > 2) {
        WIFI_LOGW(3, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(9), "(mac)invalid tf_padding_duration:%d, expect:[0, 2]",
                  tf_padding_duration);
        return ESP_ERR_INVALID_ARG;
    }

    s_mac_cap_padding_duration = tf_padding_duration;

    return ESP_OK;
}

esp_err_t esp_wifi_set_he_mcs(int mcs)
{
    g_wifi_nvs->he_mcs9 = mcs == 1;

    return ESP_OK;
}

void esp_wifi_set_bmfmee_nsts(bool he, uint8_t bmfmee_sts)
{
    if (he)
        s_phy_cap_bmfmee_sts = bmfmee_sts;
}

uint8_t *ieee80211_add_hecap(uint8_t *frm, struct ieee80211_node *ni)
{
    struct he_mac_cap {
        uint8_t min_frag_size : 2;
        uint8_t trigger_frame_mac_padding_dur : 2;
        uint8_t multi_tid_aggregation_rx : 3;
        uint8_t he_link_adaptation : 2;
        uint8_t all_ack : 1;
        uint8_t trs : 1;
        uint8_t bsr : 1;
        uint8_t broadcast_twt : 1;
        uint8_t ba_bitmap_32bit : 1;
        uint8_t mu_cascading : 1;
        uint8_t ack_enabled_aggregation : 1;
        uint8_t mac_reserved24 : 1;
        uint8_t om_control : 1;
        uint8_t ofdma_ra : 1;
        uint8_t max_ampdu_length_exp_ext : 2;
        uint8_t amsdu_fragmentation : 1;
        uint8_t flexible_twt_schedule : 1;
        uint8_t rx_control_frame_to_multibss : 1;
        uint8_t bsrp_bqrp_ampdu_aggregation : 1;
        uint8_t qtp : 1;
        uint8_t bqr : 1;
        uint8_t psr_responder : 1;
        uint8_t ndp_feedback_report : 1;
        uint8_t ops : 1;
        uint8_t amsdu_not_under_ba_in_ack_enabled_ampdu : 1;
        uint8_t multi_tid_aggregation_tx : 3;
        uint8_t he_subchannel_selective_tx : 1;
        uint8_t ul_2x996_tone_ru : 1;
        uint8_t om_control_ul_mu_data_disable_rx : 1;
        uint8_t he_dynamic_sm_power_save : 1;
        uint8_t punctured_sounding : 1;
        uint8_t ht_vht_trigger_frame_rx : 1;
    } __attribute__((packed)) *mac = (struct he_mac_cap *)(frm + 4);
    struct he_phy_cap {
        uint8_t phy_reserved0 : 1;
        uint8_t channel_width_set : 7;
        uint8_t punctured_preamble_rx : 4;
        uint8_t device_class : 1;
        uint8_t ldpc_coding_in_payload : 1;
        uint8_t su_ppdu_1x_ltf_08us_gi : 1;
        uint8_t midamble_tx_rx_max_nsts : 2;
        uint8_t ndp_4x_ltf_32us_gi : 1;
        uint8_t stbc_tx_le_80 : 1;
        uint8_t stbc_rx_le_80 : 1;
        uint8_t doppler_tx : 1;
        uint8_t doppler_rx : 1;
        uint8_t full_bw_ul_mu_mimo : 1;
        uint8_t partial_bw_ul_mu_mimo : 1;
        uint8_t dcm_max_constellation_tx : 2;
        uint8_t dcm_max_nss_tx : 1;
        uint8_t dcm_max_constellation_rx : 2;
        uint8_t dcm_max_nss_rx : 1;
        uint8_t rx_partial_bw_su_in_20mhz_mu_ppdu : 1;
        uint8_t su_beamformer : 1;
        uint8_t su_beamformee : 1;
        uint8_t mu_beamformer : 1;
        uint8_t beamformee_sts_le_80 : 3;
        uint8_t beamformee_sts_gt_80 : 3;
        uint8_t sounding_dimensions_le_80 : 3;
        uint8_t sounding_dimensions_gt_80 : 3;
        uint8_t ng16_su_feedback : 1;
        uint8_t ng16_mu_feedback : 1;
        uint8_t codebook_size_42_su : 1;
        uint8_t codebook_size_75_mu : 1;
        uint8_t triggered_su_bf_feedback : 1;
        uint8_t triggered_mu_bf_feedback : 1;
        uint8_t triggered_cqi_feedback : 1;
        uint8_t partial_bw_extended_range : 1;
        uint8_t partial_bw_dl_mu_mimo : 1;
        uint8_t ppe_thresholds_present : 1;
        uint8_t psr_based_sr : 1;
        uint8_t power_boost_factor : 1;
        uint8_t su_mu_ppdu_4x_ltf_08us_gi : 1;
        uint8_t max_nc : 3;
        uint8_t stbc_tx_gt_80 : 1;
        uint8_t stbc_rx_gt_80 : 1;
        uint8_t er_su_ppdu_4x_ltf_08us_gi : 1;
        uint8_t ppdu_20mhz_in_40mhz_2g : 1;
        uint8_t ppdu_20mhz_in_160mhz : 1;
        uint8_t ppdu_80mhz_in_160mhz : 1;
        uint8_t er_su_ppdu_1x_ltf_08us_gi : 1;
        uint8_t midamble_2x_1x_ltf : 1;
        uint8_t dcm_max_ru : 2;
        uint8_t longer_than_16_sigb_symbols : 1;
        uint8_t non_triggered_cqi_feedback : 1;
        uint8_t tx_1024qam_lt_242_ru : 1;
        uint8_t rx_1024qam_lt_242_ru : 1;
        uint8_t rx_full_bw_su_compressed_sigb : 1;
        uint8_t rx_full_bw_su_non_compressed_sigb : 1;
        uint8_t nominal_packet_padding : 2;
        uint8_t mu_ppdu_more_than_one_ru_rx_max_ltf : 1;
        uint8_t phy_reserved81 : 7;
    } __attribute__((packed)) phy;
    struct {
        struct he_mcs_map rx;
        struct he_mcs_map tx;
    } mcs;

    NET80211_ASSERT(5, ni, HE_FILE, 458);

    frm[0] = IEEE80211_ELEMID_EXTN;
    frm[1] = 22;
    frm[2] = 35;
    NET80211_ASSERT(4, ni->ni_vap, HE_FILE, 282);

    memset(&mcs, 0, sizeof(mcs));

    if (g_wifi_nvs->mode == WIFI_MODE_AP) {
        frm[3] = 0;
        mac->min_frag_size = 0;
        mac->trigger_frame_mac_padding_dur = 0;
        mac->multi_tid_aggregation_rx = 1;
        mac->he_link_adaptation = 0;
        mac->all_ack = 0;
        mac->trs = 0;
        mac->bsr = 0;
        mac->broadcast_twt = 0;
        mac->ba_bitmap_32bit = 0;
        mac->mu_cascading = 0;
        mac->ack_enabled_aggregation = 1;
        mac->mac_reserved24 = 0;
        mac->om_control = 0;
        mac->ofdma_ra = 0;
        mac->max_ampdu_length_exp_ext = 1;
        mac->amsdu_fragmentation = 0;
        mac->flexible_twt_schedule = 0;
        mac->rx_control_frame_to_multibss = 0;
        mac->bsrp_bqrp_ampdu_aggregation = 0;
        mac->qtp = 0;
        mac->bqr = 0;
        mac->psr_responder = 0;
        mac->ndp_feedback_report = 0;
        mac->ops = 0;
        mac->amsdu_not_under_ba_in_ack_enabled_ampdu = 0;
        mac->multi_tid_aggregation_tx = 0;
        mac->he_subchannel_selective_tx = 0;
        mac->ul_2x996_tone_ru = 0;
        mac->om_control_ul_mu_data_disable_rx = 0;
        mac->he_dynamic_sm_power_save = 0;
        mac->punctured_sounding = 0;
        mac->ht_vht_trigger_frame_rx = 0;

        phy.phy_reserved0 = 0;
        phy.channel_width_set = 0;
        phy.punctured_preamble_rx = 0;
        phy.device_class = 1;
        phy.ldpc_coding_in_payload = 0;
        phy.su_ppdu_1x_ltf_08us_gi = 0;
        phy.midamble_tx_rx_max_nsts = 0;
        phy.ndp_4x_ltf_32us_gi = 0;
        phy.stbc_tx_le_80 = 0;
        phy.stbc_rx_le_80 = 0;
        phy.doppler_tx = 0;
        phy.doppler_rx = 0;
        phy.full_bw_ul_mu_mimo = 0;
        phy.partial_bw_ul_mu_mimo = 0;
        phy.dcm_max_constellation_tx = g_wifi_nvs->byte1098;
        phy.dcm_max_nss_tx = 0;
        phy.dcm_max_constellation_rx = g_wifi_nvs->byte1099;
        phy.dcm_max_nss_rx = 0;
        phy.rx_partial_bw_su_in_20mhz_mu_ppdu = 0;
        phy.su_beamformer = 0;
        phy.su_beamformee = 0;
        phy.mu_beamformer = 0;
        phy.beamformee_sts_le_80 = 0;
        phy.beamformee_sts_gt_80 = 0;
        phy.sounding_dimensions_le_80 = 0;
        phy.sounding_dimensions_gt_80 = 0;
        phy.ng16_su_feedback = 0;
        phy.ng16_mu_feedback = 0;
        phy.codebook_size_42_su = 0;
        phy.codebook_size_75_mu = 0;
        phy.triggered_su_bf_feedback = 0;
        phy.triggered_mu_bf_feedback = 0;
        phy.triggered_cqi_feedback = 0;
        phy.partial_bw_extended_range = 0;
        phy.partial_bw_dl_mu_mimo = 0;
        phy.ppe_thresholds_present = 0;
        phy.psr_based_sr = 0;
        phy.power_boost_factor = 0;
        phy.su_mu_ppdu_4x_ltf_08us_gi = 0;
        phy.max_nc = 0;
        phy.stbc_tx_gt_80 = 0;
        phy.stbc_rx_gt_80 = 0;
        phy.er_su_ppdu_4x_ltf_08us_gi = 0;
        phy.ppdu_20mhz_in_40mhz_2g = 0;
        phy.ppdu_20mhz_in_160mhz = 0;
        phy.ppdu_80mhz_in_160mhz = 0;
        phy.er_su_ppdu_1x_ltf_08us_gi = 0;
        phy.midamble_2x_1x_ltf = 0;
        phy.dcm_max_ru = 0;
        phy.longer_than_16_sigb_symbols = 0;
        phy.non_triggered_cqi_feedback = 0;
        phy.tx_1024qam_lt_242_ru = 0;
        phy.rx_1024qam_lt_242_ru = 0;
        phy.rx_full_bw_su_compressed_sigb = 0;
        phy.rx_full_bw_su_non_compressed_sigb = 0;
        phy.nominal_packet_padding = 2;
        phy.mu_ppdu_more_than_one_ru_rx_max_ltf = 0;
        phy.phy_reserved81 = 0;
        memcpy(frm + 9, &phy, sizeof(phy));

        memset(&mcs, 0xff, sizeof(mcs));
        if (g_wifi_nvs->he_mcs9 == 1) {
            mcs.rx.nss1 = 1;
            mcs.tx.nss1 = 1;
        } else {
            mcs.rx.nss1 = 0;
            mcs.tx.nss1 = 0;
        }
    } else {
        bool twt_requester = ni->ni_vap->iv_ifidx == WIFI_IF_STA;

        mac->min_frag_size = 0;
        mac->trigger_frame_mac_padding_dur = s_mac_cap_padding_duration;
        frm[3] = twt_requester << 1 | 1;
        mac->multi_tid_aggregation_rx = 1;
        mac->he_link_adaptation = 0;
        mac->all_ack = 0;
        mac->trs = 1;
        mac->bsr = 0;
        mac->broadcast_twt = twt_requester;
        mac->ba_bitmap_32bit = 0;
        mac->mu_cascading = 0;
        mac->ack_enabled_aggregation = 1;
        mac->mac_reserved24 = 0;
        mac->om_control = 1;
        mac->ofdma_ra = 0;
        mac->max_ampdu_length_exp_ext = 1;
        mac->amsdu_fragmentation = 0;
        mac->flexible_twt_schedule = 1;
        mac->rx_control_frame_to_multibss = 0;
        mac->bsrp_bqrp_ampdu_aggregation = 0;
        mac->qtp = 0;
        mac->bqr = 0;
        mac->psr_responder = 0;
        mac->ndp_feedback_report = 1;
        mac->ops = 0;
        mac->amsdu_not_under_ba_in_ack_enabled_ampdu = 0;
        mac->multi_tid_aggregation_tx = 0;
        mac->he_subchannel_selective_tx = 0;
        mac->ul_2x996_tone_ru = 0;
        mac->om_control_ul_mu_data_disable_rx = 0;
        mac->he_dynamic_sm_power_save = 0;
        mac->punctured_sounding = 0;
        mac->ht_vht_trigger_frame_rx = 1;

        phy.phy_reserved0 = 0;
        phy.channel_width_set = 0;
        phy.punctured_preamble_rx = 0;
        phy.device_class = 1;
        phy.ldpc_coding_in_payload = 0;
        phy.su_ppdu_1x_ltf_08us_gi = 0;
        phy.midamble_tx_rx_max_nsts = 0;
        phy.ndp_4x_ltf_32us_gi = 1;
        phy.stbc_tx_le_80 = 0;
        phy.stbc_rx_le_80 = g_phy_cap_rx_stbc;
        phy.doppler_tx = 0;
        phy.doppler_rx = 0;
        phy.full_bw_ul_mu_mimo = 0;
        phy.partial_bw_ul_mu_mimo = 1;
        phy.dcm_max_constellation_tx = g_wifi_nvs->byte1098;
        phy.dcm_max_nss_tx = 0;
        phy.dcm_max_constellation_rx = g_wifi_nvs->byte1099;
        phy.dcm_max_nss_rx = 0;
        phy.rx_partial_bw_su_in_20mhz_mu_ppdu = 0;
        phy.su_beamformer = 0;
        phy.su_beamformee = !g_wifi_nvs->su_bmfmee_disabled;
        phy.mu_beamformer = 0;
        phy.beamformee_sts_le_80 = s_phy_cap_bmfmee_sts;
        phy.beamformee_sts_gt_80 = 0;
        phy.sounding_dimensions_le_80 = 0;
        phy.sounding_dimensions_gt_80 = 0;
        phy.ng16_su_feedback = 1;
        phy.ng16_mu_feedback = 1;
        phy.codebook_size_42_su = 1;
        phy.codebook_size_75_mu = 1;
        phy.triggered_su_bf_feedback = !g_wifi_nvs->byte1102;
        phy.triggered_mu_bf_feedback = !g_wifi_nvs->byte1103;
        phy.triggered_cqi_feedback = !g_wifi_nvs->byte1104;
        phy.partial_bw_extended_range = 0;
        phy.partial_bw_dl_mu_mimo = 0;
        phy.ppe_thresholds_present = 0;
        phy.psr_based_sr = 0;
        phy.power_boost_factor = 0;
        phy.su_mu_ppdu_4x_ltf_08us_gi = 0;
        phy.max_nc = 0;
        phy.stbc_tx_gt_80 = 0;
        phy.stbc_rx_gt_80 = 0;
        phy.er_su_ppdu_4x_ltf_08us_gi = 0;
        phy.ppdu_20mhz_in_40mhz_2g = 0;
        phy.ppdu_20mhz_in_160mhz = 0;
        phy.ppdu_80mhz_in_160mhz = 0;
        phy.er_su_ppdu_1x_ltf_08us_gi = 0;
        phy.midamble_2x_1x_ltf = 0;
        phy.dcm_max_ru = 0;
        phy.longer_than_16_sigb_symbols = 0;
        phy.non_triggered_cqi_feedback = 1;
        phy.tx_1024qam_lt_242_ru = 0;
        phy.rx_1024qam_lt_242_ru = 0;
        phy.rx_full_bw_su_compressed_sigb = 0;
        phy.rx_full_bw_su_non_compressed_sigb = 0;
        phy.nominal_packet_padding = 2;
        phy.mu_ppdu_more_than_one_ru_rx_max_ltf = 1;
        phy.phy_reserved81 = 0;
        memcpy(frm + 9, &phy, sizeof(phy));

        memset(&mcs, 0xff, sizeof(mcs));
        if (g_wifi_nvs->he_mcs9 == 1) {
            mcs.rx.nss1 = 1;
            mcs.tx.nss1 = 1;
        } else {
            mcs.rx.nss1 = 0;
            mcs.tx.nss1 = 0;
        }
    }

    memcpy(frm + 20, &mcs, sizeof(mcs));

    return frm + 24;
}

uint8_t *ieee80211_add_heopr(uint8_t *frm, struct ieee80211_node *ni)
{
    NET80211_ASSERT(6, ni, HE_FILE, 476);

    struct he_operation_ie *opr = (void *)frm;
    uint8_t disabled = !esp_wifi_opr_bss_color.enabled;
    uint8_t color = esp_wifi_opr_bss_color.color;
    uint16_t basic_mcs = g_wifi_nvs->he_mcs9 == 1 ? 0xfffd : 0xfffc;

    opr->id = IEEE80211_ELEMID_EXTN;
    opr->len = 7;
    opr->extension = IEEE80211_ELEMID_EXT_HE_OPERATION;
    opr->params = 0x3ff4;
    opr->bss_color = (disabled << 7) | (color & 0x3f);
    opr->basic_mcs = basic_mcs;
    return frm + sizeof(*opr);
}

uint8_t *ieee80211_add_ulmu_pwrcap(uint8_t *frm, struct ieee80211_node *ni)
{
    NET80211_ASSERT(7, ni, HE_FILE, 515);

    struct phy_max_pwr power = { { -1, -1 } };
    struct phy_max_pwr reference = { { -1, -1 } };
    struct he_ulmu_power_cap cap = {0};

    phy_get_max_pwr(WIFI_PHY_RATE_MCS0_LGI, &reference);
    phy_get_max_pwr(WIFI_PHY_RATE_MCS1_LGI, &power);
    cap.mcs1 = reference.pwr[0] - power.pwr[0];
    phy_get_max_pwr(WIFI_PHY_RATE_MCS2_LGI, &power);
    cap.mcs2 = reference.pwr[0] - power.pwr[0];
    phy_get_max_pwr(WIFI_PHY_RATE_MCS3_LGI, &power);
    cap.mcs3 = reference.pwr[0] - power.pwr[0];
    phy_get_max_pwr(WIFI_PHY_RATE_MCS4_LGI, &power);
    cap.mcs4 = reference.pwr[0] - power.pwr[0];
    phy_get_max_pwr(WIFI_PHY_RATE_MCS5_LGI, &power);
    cap.mcs5 = reference.pwr[0] - power.pwr[0];
    phy_get_max_pwr(WIFI_PHY_RATE_MCS6_LGI, &power);
    cap.mcs6 = reference.pwr[0] - power.pwr[0];
    phy_get_max_pwr(WIFI_PHY_RATE_MCS7_LGI, &power);
    cap.mcs7 = reference.pwr[0] - power.pwr[0];
    if (g_wifi_nvs->he_mcs9 == 1) {
        phy_get_max_pwr(WIFI_PHY_RATE_MCS8_LGI, &power);
        cap.mcs8 = reference.pwr[0] - power.pwr[0];
        phy_get_max_pwr(WIFI_PHY_RATE_MCS9_LGI, &power);
        cap.mcs9 = reference.pwr[0] - power.pwr[0];
    }

    cap.eid = IEEE80211_ELEMID_EXTN;
    cap.len = 12;
    cap.extension = IEEE80211_ELEMID_EXT_UL_MU_POWER_CAP;
    memcpy(frm, &cap, sizeof(cap));

    return frm + frm[1] + 2;
}

uint8_t *ieee80211_add_power_cap(uint8_t *frm, struct ieee80211_node *ni)
{
    NET80211_ASSERT(8, ni, HE_FILE, 607);

    int8_t min_pwr = hal_get_tx_min_pwr();
    int8_t max_pwr = hal_get_tx_pwr(16, 1);

    frm[0] = IEEE80211_ELEMID_PWRCAP;
    frm[1] = 2;
    frm[2] = min_pwr;
    frm[3] = max_pwr;

    return frm + 4;
}

void ieee80211_he_attach(struct ieee80211vap *vap)
{
    struct ieee80211vap *sta;
    struct ieee80211vap *ap;
    const char *name;
    uint8_t phymode;
    uint8_t band;

    NET80211_ASSERT(9, vap, HE_FILE, 631);

    sta = g_ic.ic_vap[WIFI_IF_STA];
    ap = g_ic.ic_vap[WIFI_IF_AP];
    band = chm_get_current_band();
    name = vap == sta ? "station" : "ap";
    if (band == WIFI_BAND_2G)
        phymode = vap != g_ic.ic_vap[WIFI_IF_STA] ? g_ic.ap_phymode : g_ic.sta_phymode;
    else
        phymode = vap != g_ic.ic_vap[WIFI_IF_STA] ? g_ic.ap_phymode_5g : g_ic.sta_phymode_5g;

    WIFI_LOGV(10, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0), "(he)attach, %s, phymode:%s", name,
              phymode2str(phymode, band));
    if (vap == ap) {
        ieee80211_set_phy_bw(WIFI_IF_AP, WIFI_BW20, band);
        hal_he_bssid_init(WIFI_IF_AP);
    }

    if (vap == sta)
        ieee80211_set_phy_bw(WIFI_IF_STA, WIFI_BW20, band);

    vap->word552 = 1;
    ieee80211_recv_action_register(IEEE80211_ACTION_CAT_S1G, 6, he_recv_action_twt_setup);
    ieee80211_recv_action_register(IEEE80211_ACTION_CAT_PROTECTED_S1G, 4, he_recv_action_twt_setup);
    ieee80211_send_action_register(IEEE80211_ACTION_CAT_S1G, 6, he_send_action_twt_setup);
    ieee80211_recv_action_register(IEEE80211_ACTION_CAT_S1G, 7, he_recv_action_twt_teardown);
    ieee80211_recv_action_register(IEEE80211_ACTION_CAT_PROTECTED_S1G, 5, he_recv_action_twt_teardown);
    ieee80211_send_action_register(IEEE80211_ACTION_CAT_S1G, 7, he_send_action_twt_teardown);
    ieee80211_recv_action_register(IEEE80211_ACTION_CAT_S1G, 11, he_recv_action_twt_information);
    ieee80211_recv_action_register(IEEE80211_ACTION_CAT_PROTECTED_S1G, 6, he_recv_action_twt_information);
    ieee80211_send_action_register(IEEE80211_ACTION_CAT_S1G, 11, he_send_action_twt_information);
    ieee80211_recv_action_register(IEEE80211_ACTION_CAT_PROTECTED_HE, 1, he_recv_action_muedca_reset);
    ic_register_tx_cb(he_twt_setup_txcb, 19, false);
    ic_register_tx_cb(he_twt_teardown_txcb, 18, false);
    ic_register_tx_cb(he_twt_information_txcb, 20, false);
    ieee80211_recv_action_register(IEEE80211_ACTION_CAT_WNM, IEEE80211_ACTION_WNM_EVENT_REPORT,
                                   he_recv_action_event_bsscolor);
    ieee80211_send_action_register(IEEE80211_ACTION_CAT_WNM, IEEE80211_ACTION_WNM_EVENT_REPORT,
                                   he_send_action_event_bsscolor);
}

void ieee80211_he_deattach(struct ieee80211vap *vap)
{
    struct ieee80211vap *sta;
    struct ieee80211vap *ap;
    const char *name;
    uint8_t phymode;
    uint8_t band;

    NET80211_ASSERT(11, vap, HE_FILE, 691);

    sta = g_ic.ic_vap[WIFI_IF_STA];
    ap = g_ic.ic_vap[WIFI_IF_AP];
    vap->word552 = 0;
    vap->word556 = 0;
    if (vap == ap)
        hal_he_bssid_deinit(WIFI_IF_AP);

    band = chm_get_current_band();
    name = vap == sta ? "station" : "ap";
    if (band == WIFI_BAND_2G)
        phymode = vap != g_ic.ic_vap[WIFI_IF_STA] ? g_ic.ap_phymode : g_ic.sta_phymode;
    else
        phymode = vap != g_ic.ic_vap[WIFI_IF_STA] ? g_ic.ap_phymode_5g : g_ic.sta_phymode_5g;

    WIFI_LOGV(12, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0), "(he)deattach, %s, phymode:%s", name,
              phymode2str(phymode, band));
}

void ieee80211_parse_hecap(struct ieee80211_node *ni, const uint8_t *ie)
{
    const struct he_cap_ie *cap = (const struct he_cap_ie *)ie;

    if (ieee80211_is_he_cipher())
        ni->ni_flags |= IEEE80211_NODE_HE;

    if (!memcmp(ni->ni_hecap, ie, sizeof(ni->ni_hecap)))
        return;

    if (memcmp(&ni->ni_hecap[HE_CAP_PHY], &ie[HE_CAP_PHY], HE_CAP_PHY_LEN)) {
        uint8_t exp = (ie[6] >> 3) & 3;
        int len = (1 << (exp + 20)) - 1;

        WIFI_LOGI(13, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0),
                  "(he)max.RxAMPDULenExponentExtension:%d, max.RxAMPDUpre-EOFpaddingBytes:%d(0x%x)", exp,
                  len, len);
        WIFI_LOGI(14, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0), "(mac)omc_ul_mu_data_disable_rx:%d",
                  (ie[8] >> 4) & 1);
        WIFI_LOGI(15, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0),
                  "(phy)ppe_thresholds_present:%d, nominal_packet_padding:%d", ie[15] >> 7, ie[18] >> 6);
        WIFI_LOGI(16, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0),
                  "(phy)dcm tx(constellation:%d, nss:%d), dcm rx(constellation:%d, nss:%d)", ie[12] & 3,
                  (ie[12] >> 2) & 1, (ie[12] >> 3) & 3, (ie[12] >> 5) & 1);
    }

    if (memcmp(&ni->ni_hecap[HE_CAP_MCS], &ie[HE_CAP_MCS], HE_CAP_MCS_LEN)) {
        bool peer_mcs9 = cap->rx_mcs_80.nss1;
        bool mcs9 = g_wifi_nvs->he_mcs9 == 1;
        uint8_t max_rate = mcs9 && peer_mcs9 ? HE_MAX_RATE_MCS9 : HE_MAX_RATE_MCS7;

        ni->ni_max_rate_he = max_rate;
        WIFI_LOGI(17, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0),
                  "(phy)rx_mcs_map:0x%x, tx_mcs_map:0x%x, stbc_tx:%d, bfmer(su:%d, mu:%d), ldpc:%d, max_rate:%d",
                  cap->rx_mcs_80, cap->tx_mcs_80, (ie[11] >> 2) & 1,
                  ie[12] >> 7, (ie[13] >> 1) & 1, (ie[10] >> 5) & 1, max_rate);
    }

    if (ie[15] & HE_PHY_PPE_THRESHOLDS_PRESENT) {
        if (ie[1] != ni->ni_hecap[1] || memcmp(&ni->byte852, &ie[24], ie[1] - 22)) {
            int ru_bitmap = cap->ppe_ru_index_bitmap;
            int ru_num = __builtin_popcount(ru_bitmap);
            int nsts = cap->ppe_nsts + 1;

            WIFI_LOGI(18, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0),
                      "(phy)nsts:%d, ru_index_bitmap:0x%x(242:%d, 484:%d, 996:%d, 2*996:%d)", nsts, ru_bitmap,
                      ru_bitmap & 1, (ru_bitmap >> 1) & 1, (ru_bitmap >> 2) & 1, ru_bitmap >> 3);
            WIFI_LOGI(19, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0),
                      "(phy)threshold_bits:%d, nsts_num:%d, ru_num:%d, he_cap->len:%d, ppe_threshold_len:%d(%d,%d,%d)",
                      ru_num * nsts * 6, (ie[24] & 7) + 1, ru_num, ie[1], ie[1] - 22, 6, 11, 4);
        }

        if ((ie[24] >> 3) & 1) {
            uint8_t ppe16 = cap->ppe_ppet16_ru242;

            if ((ie[25] & 0x1c) == 0x1c && !ppe16)
                ni->byte852 = 2;
            WIFI_LOGI(20, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0),
                      "(ppe)RU242, NSTS0, PPE16:%d, PPE8:%d, nominal_packet_padding:%d", ppe16, cap->ppe_ppet8_ru242,
                      ni->byte852);
        }
    } else {
        ni->byte852 = ie[18] >> 6;
    }

    hal_he_set_packet_padding_us(ni->byte852 * 8);
    memcpy(ni->ni_hecap, ie, sizeof(ni->ni_hecap));
}

void ieee80211_parse_heopr(struct ieee80211_node *ni, const uint8_t *ie)
{
    const struct he_opr_ie *opr = (const struct he_opr_ie *)ie;
    uint32_t params = (ie[5] << 16) | (ie[4] << 8) | ie[3];
    uint8_t bss_color = ie[6];
    uint16_t basic_mcs = opr->basic_mcs;
    uint8_t max_indicator;
    uint16_t threshold;
    int pos;

    if (ieee80211_sta_is_connected() && (opr->bss_color || opr->bss_color_disabled))
        hal_he_set_bss_color(0, !opr->bss_color_disabled, opr->bss_color, opr->partial_bss_color);

    if (ni->ni_heopr_params == params && ni->ni_heopr_bss_color == bss_color && ni->ni_heopr_basic_mcs == basic_mcs)
        return;

    ni->ni_heopr_params = params;
    ni->ni_heopr_bss_color = bss_color;
    ni->ni_heopr_basic_mcs = basic_mcs;

    if (opr->bss_color_disabled)
        WIFI_LOGI(21, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0), "(opr)bss color disabled:%d",
                  opr->bss_color_disabled);

    hal_he_set_default_pe(opr->default_pe);

    pos = 9;
    if (opr->vht_info_present)
        pos = 12;
    max_indicator = 0;
    if (opr->co_hosted_bss)
        max_indicator = ie[pos];
    hal_he_set_co_hosted_bss(opr->co_hosted_bss, max_indicator);

    WIFI_LOGI(22, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0),
              "(opr)len:%d, TWT Required:%d, VHT Opr Info Present:%d, 6GHz Opr Info Present:%d, "
              "Co-Hosted BSS:%d(max_indicator:%d), Basic MCS and NSS:0x%x",
              opr->len, opr->twt_required, opr->vht_info_present, opr->six_ghz_info_present, opr->co_hosted_bss,
              max_indicator, opr->basic_mcs);

    NET80211_ASSERT(23, !ni->ni_mbssid_max_indicator || !opr->co_hosted_bss, HE_FILE, 933);

    WIFI_LOGI(24, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0),
              "(opr)len:%d, Default PE Duration:%d, TXOP RTS Threshold:%d(%d us), ER-SU-Disable:%d", opr->len,
              opr->default_pe, opr->txop_rts_threshold,
              opr->txop_rts_threshold == HE_TXOP_RTS_THRESHOLD_DISABLED ? 0 : opr->txop_rts_threshold << 5,
              opr->er_su_disable);
    WIFI_LOGI(25, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0),
              "(opr)len:%d, BSS Color:%d, disabled:%d, Partial BSS Color:%d", opr->len, opr->bss_color,
              opr->bss_color_disabled, opr->partial_bss_color);

    ni->ni_txop_rts_threshold = 0;
    threshold = opr->txop_rts_threshold;
    if (threshold != 0 && threshold != HE_TXOP_RTS_THRESHOLD_DISABLED) {
        ni->ni_txop_rts_threshold = threshold;
        ic_set_he_rts_threshold_bytes_tab(threshold, ni->byte852);
    } else {
        hal_he_disable_rts_threshold();
    }

    if (ni->ni_er_su_disable != opr->er_su_disable) {
        ni->ni_er_su_disable = opr->er_su_disable;
        hal_he_set_ersu(opr->er_su_disable);
    }
}

int ieee80211_parse_he_mu_edca(struct ieee80211_node *ni, const uint8_t *ie)
{
    const uint8_t *be = ie + 4;
    const uint8_t *bk = ie + 7;
    const uint8_t *vi = ie + 10;
    const uint8_t *vo = ie + 13;

    if (ni->ni_muedca_qosinfo == ie[3] && !memcmp(ni->ni_muedca_ac[0], be, 3) &&
        !memcmp(ni->ni_muedca_ac[1], bk, 3) && !memcmp(ni->ni_muedca_ac[2], vi, 3) &&
        !memcmp(ni->ni_muedca_ac[3], vo, 3))
        return 1;

    ni->ni_muedca_qosinfo = ie[3];
    memcpy(ni->ni_muedca_ac[0], be, 3);
    memcpy(ni->ni_muedca_ac[1], bk, 3);
    memcpy(ni->ni_muedca_ac[2], vi, 3);
    memcpy(ni->ni_muedca_ac[3], vo, 3);

    return 0;
}

int cnx_sta_color_change_fn_process(void *arg)
{
    hal_he_set_bss_color(0, true, (uint8_t)(uintptr_t)arg, false);

    return 0;
}

int ieee80211_sta_parse_he_color_change_announcent(struct ieee80211_node *ni, const uint8_t *heopr,
                                                  const uint8_t *ie)
{
    if (heopr[6] & 0x80)
        return 0;

    struct ieee80211vap *sta = g_ic.ic_vap[WIFI_IF_STA];

    if ((sta->iv_bss || sta->iv_state == 3) && ie[3]) {
        uint8_t color = ie[4] & 0x3f;

        if (color) {
            g_osi_funcs_p->_timer_disarm(&color_change_timer);
            g_osi_funcs_p->_timer_done(&color_change_timer);
            g_osi_funcs_p->_timer_setfn(&color_change_timer, cnx_sta_color_change_fn,
                                       (void *)(uintptr_t)color);

            uint16_t beacon_interval = sta->iv_bss->ni_intval;

            g_osi_funcs_p->_timer_arm(&color_change_timer, beacon_interval * ie[3], false);
        }
    }
    return 0;
}

void ieee80211_parse_spatial_reuse(struct ieee80211_node *ni, const uint8_t *ie)
{
    const struct he_spr_ie *spr = (const struct he_spr_ie *)ie;
    uint8_t ctrl = ie[3];
    uint8_t len = spr->len;
    uint8_t sr_ctrl = ctrl & 0x1f;
    uint64_t color_bitmap = 0;
    uint64_t bssid_bitmap = 0;
    int8_t non_srg_max = 0;
    int8_t srg_min;
    int8_t srg_max;

    ni->ni_spr_value15_allowed = (ctrl >> 4) & 1;
    if (ctrl & SR_CTRL_NON_SRG_OFFSET_PRESENT)
        non_srg_max = ie[4] - OBSS_PD_MIN;

    if (ctrl & SR_CTRL_SRG_INFO_PRESENT) {
        int pos = 4 + !!(ctrl & SR_CTRL_NON_SRG_OFFSET_PRESENT);

        srg_min = ie[pos] - OBSS_PD_MIN;
        srg_max = ie[pos + 1] - OBSS_PD_MIN;
        memcpy(&color_bitmap, &ie[pos + 2], sizeof(color_bitmap));
        memcpy(&bssid_bitmap, &ie[pos + 10], sizeof(bssid_bitmap));
    } else {
        srg_min = 0;
        srg_max = 0;
    }

    if (ni->ni_spr_control == sr_ctrl && ni->ni_spr_non_srg_obss_pd_max == non_srg_max &&
        ni->ni_spr_srg_obss_pd_min == srg_min && ni->ni_spr_srg_obss_pd_max == srg_max &&
        ni->ni_spr_srg_bss_color_bitmap == color_bitmap && ni->ni_spr_srg_partial_bssid_bitmap == bssid_bitmap)
        return;

    ni->ni_spr_control = sr_ctrl;
    ni->ni_spr_non_srg_obss_pd_max = non_srg_max;
    ni->ni_spr_srg_obss_pd_min = srg_min;
    ni->ni_spr_srg_obss_pd_max = srg_max;
    ni->ni_spr_srg_bss_color_bitmap = color_bitmap;
    ni->ni_spr_srg_partial_bssid_bitmap = bssid_bitmap;

    WIFI_LOGI(26, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0),
              "(spr)len:%d, ctrl:0x%x, PSR Disallowed:%d, Non-SRG OBSS PD SR Disallowed:%d", len, sr_ctrl,
              spr->psr_disallowed, spr->non_srg_obss_pd_sr_disallowed);
    WIFI_LOGI(27, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0),
              "(spr)len:%d, ctrl:0x%x, Non-SRG Offset Present:%d, SRG Info Present:%d", spr->len, sr_ctrl,
              spr->non_srg_offset_present, spr->srg_info_present);
    if (spr->non_srg_offset_present)
        WIFI_LOGI(28, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0), "(spr)Non-SRG OBSS PD Max Offset:%d, PD:%d(dB)",
                  non_srg_max + OBSS_PD_MIN, non_srg_max);
    if (spr->srg_info_present) {
        WIFI_LOGI(29, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0), "(spr)SRG OBSS PS Min Offset:%d, min PD:%d(dB)",
                  srg_min + OBSS_PD_MIN, srg_min);
        WIFI_LOGI(30, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0), "(spr)SRG OBSS PS Max Offset:%d, max PD:%d(dB)",
                  srg_max + OBSS_PD_MIN, srg_max);
        WIFI_LOGI(31, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0), "(spr)SRG BSS Color Bitmap:0x%x", color_bitmap);
        WIFI_LOGI(32, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0), "(spr)SRG Partial BSSID Bitmap:0x%x",
                  bssid_bitmap);
    }
}

void ieee80211_parse_uora(struct ieee80211_node *ni, const uint8_t *ie)
{
    if (ni->ni_uora_ocw_range == ie[3])
        return;

    ni->ni_uora_ocw_range = ie[3];
    hal_he_set_uora_parameter(ie + 3);
    WIFI_LOGI(33, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0), "(uora)len:%d, EOCWMin:%d, EOCWMax:%d", ie[1],
              ie[3] & 7, (ie[3] >> 3) & 7);
}

void ieee80211_he_updateparams(struct ieee80211_node *ni, const uint8_t *hecap, const uint8_t *heopr,
                               const uint8_t *muedca, const uint8_t *sr, const uint8_t *uora, const uint8_t *bcca)
{
    ieee80211_parse_hecap(ni, hecap);
    ieee80211_parse_heopr(ni, heopr);
    if (muedca && !ieee80211_parse_he_mu_edca(ni, muedca))
        ieee80211_muedca_updateparams(ni, muedca);
    if (bcca)
        ieee80211_sta_parse_he_color_change_announcent(ni, heopr, bcca);
    if (sr)
        ieee80211_parse_spatial_reuse(ni, sr);
    if (uora)
        ieee80211_parse_uora(ni, uora);
}

void ieee80211_he_updatecaps(struct ieee80211_node *ni, const uint8_t *hecap, const uint8_t *heopr,
                             const uint8_t *mu_edca)
{
    ieee80211_parse_hecap(ni, hecap);
}

void ieee80211_setup_he_rates(void)
{
}

void ieee80211_he_node_cleanup(struct ieee80211_node *ni)
{
    NET80211_ASSERT(34, ni, HE_FILE, 1164);

    ni->ni_flags &= ~IEEE80211_NODE_HE;
    memset(ni->ni_hecap, 0, sizeof(ni->ni_hecap));
    ni->ni_heopr_params = 0;
    ni->ni_txop_rts_threshold = 0;
    ni->ni_muedca_qosinfo = 0xff;
    ni->ni_heopr_bss_color = 0;
    ni->ni_heopr_basic_mcs = 0;
}

void ieee80211_he_node_init(struct ieee80211_node *ni)
{
    NET80211_ASSERT(35, ni, HE_FILE, 1176);

    if (ni->ni_flags & IEEE80211_NODE_HE)
        ieee80211_he_node_cleanup(ni);
    ni->ni_flags |= IEEE80211_NODE_HE;
    ni->byte902 = 0;
    ni->ni_htc_uph = ni->ni_vap == g_ic.ic_vap[WIFI_IF_STA];
}

int ieee80211_event_report_bsscolor_collision(struct ieee80211_node *ni)
{
    struct wnm_event_report_bsscolor ev;
    uint64_t bitmap;

    if (!ni)
        return 1;

    bitmap = hal_mac_color_get_bitmap();
    if (!bitmap) {
        WIFI_LOGW(36, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(5),
                  "(color)collision detected by mistake, color_bitmap:0x%08llx", bitmap);
        return 0;
    }

    memset(&ev, 0, sizeof(ev));
    ev.category = IEEE80211_ACTION_CAT_WNM;
    ev.action = IEEE80211_ACTION_WNM_EVENT_REPORT;
    ev.dialog_token = 0;
    ev.eid = IEEE80211_ELEMID_EVENT_REPORT;
    ev.len = 19;
    ev.event_token = 0;
    ev.event_type = IEEE80211_EVENT_BSS_COLOR_COLLISION;
    ev.event_status = 0;
    ev.tsf = hal_get_tsf_time(0);
    ev.bitmap = bitmap;
    hal_mac_color_clr_bitmap();

    return ieee80211_send_action(ni, IEEE80211_ACTION_CAT_WNM, IEEE80211_ACTION_WNM_EVENT_REPORT, &ev);
}

int ieee80211_event_report_bsscolor_inuse(struct ieee80211_node *ni)
{
    struct wnm_event_report_bsscolor ev;

    if (!ni)
        return 1;

    memset(&ev, 0, sizeof(ev));
    ev.category = IEEE80211_ACTION_CAT_WNM;
    ev.action = IEEE80211_ACTION_WNM_EVENT_REPORT;
    ev.dialog_token = 0;
    ev.eid = IEEE80211_ELEMID_EVENT_REPORT;
    ev.len = 19;
    ev.event_token = 0;
    ev.event_type = IEEE80211_EVENT_BSS_COLOR_IN_USE;
    ev.event_status = 0;
    ev.tsf = hal_get_tsf_time(0);
    ev.bitmap = 0;

    return ieee80211_send_action(ni, IEEE80211_ACTION_CAT_WNM, IEEE80211_ACTION_WNM_EVENT_REPORT, &ev);
}

void bsscolor_event_dump(const struct wnm_event_report_bsscolor *ev, const char *path)
{
    WIFI_LOGW(37, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "%s", path);
    WIFI_LOGW(38, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "Category           :%d", ev->category);
    WIFI_LOGW(39, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "WNM Action         :%d", ev->action);
    WIFI_LOGW(40, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "DialogToken        :%d", ev->dialog_token);
    WIFI_LOGW(41, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "Event Report Elements:");
    WIFI_LOGW(42, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "Element ID         :%d", ev->eid);
    WIFI_LOGW(43, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "Length             :%d", ev->len);
    WIFI_LOGW(44, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "Event Token        :%d", ev->event_token);
    WIFI_LOGW(45, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "Event Type         :%d", ev->event_type);
    WIFI_LOGW(46, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "Event Report Status:%d", ev->event_status);
    WIFI_LOGW(47, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "Event TSF          :0x%llx", ev->tsf);
    WIFI_LOGW(48, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "Event Report       :0x%llx", ev->bitmap);
}

int he_send_action_bsscolor_collision(struct ieee80211_node *ni, int category, int action, void *arg)
{
    uint8_t *frm = NULL;
    struct esf_buf *eb = ieee80211_get_robustmgtframe(&frm, sizeof(struct ieee80211_frame),
                                                    sizeof(struct wnm_event_report_bsscolor), ni);

    if (!eb) {
        WIFI_LOGW(49, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10), "malloc size:%d fail",
                  sizeof(struct wnm_event_report_bsscolor));
        return 1;
    }

    memcpy(frm, arg, sizeof(struct wnm_event_report_bsscolor));
    if (ni->byte764)
        eb->txinfo->flags |= 1;
    frm += sizeof(struct wnm_event_report_bsscolor);
    eb->prefix_len = sizeof(struct ieee80211_frame);
    eb->payload_len = sizeof(struct wnm_event_report_bsscolor);

    return ht_action_output(ni, eb);
}

int he_send_action_bsscolor_inuse(struct ieee80211_node *ni, int category, int action, void *arg)
{
    uint8_t *frm = NULL;
    struct esf_buf *eb = ieee80211_get_robustmgtframe(&frm, sizeof(struct ieee80211_frame),
                                                    sizeof(struct wnm_event_report_bsscolor), ni);

    if (!eb) {
        WIFI_LOGW(50, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10), "malloc size:%d fail",
                  sizeof(struct wnm_event_report_bsscolor));
        return 1;
    }

    memcpy(frm, arg, sizeof(struct wnm_event_report_bsscolor));
    bsscolor_event_dump((const struct wnm_event_report_bsscolor *)frm, "TX Path");
    if (ni->byte764)
        eb->txinfo->flags |= 1;
    frm += sizeof(struct wnm_event_report_bsscolor);
    eb->prefix_len = sizeof(struct ieee80211_frame);
    eb->payload_len = sizeof(struct wnm_event_report_bsscolor);

    return ht_action_output(ni, eb);
}

int he_send_action_event_bsscolor(struct ieee80211_node *ni, int category, int action, void *arg)
{
    struct wnm_event_report_bsscolor *ev = arg;

    if (!ni)
        return 1;

    if (ev->event_type == IEEE80211_EVENT_BSS_COLOR_COLLISION)
        return he_send_action_bsscolor_collision(ni, category, action, arg);
    if (ev->event_type == IEEE80211_EVENT_BSS_COLOR_IN_USE)
        return he_send_action_bsscolor_inuse(ni, category, action, arg);

    return 0;
}

bool is_bss_color_collision(uint8_t color, uint64_t bitmap)
{
    if (!color)
        return false;

    return (bitmap >> color) & 1;
}

uint8_t softap_choose_bss_color_without_conflict(uint64_t bitmap)
{
    uint8_t station_color = hal_he_get_bss_color(WIFI_IF_STA);
    uint64_t available = ~(bitmap | (UINT64_C(1) << station_color) | UINT64_C(1));
    uint32_t count = __builtin_popcountll(available);

    if (!available) {
        WIFI_LOGW(51, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10),
                  "(softap)All bss color has value assigned, no need to switch to another value");
        return 1;
    }

    uint8_t remaining = g_osi_funcs_p->_random() % count + 1;

    for (unsigned int color = 0; color < 64; color++) {
        if ((available >> color) & 1) {
            if (--remaining == 0)
                return color;
        }
    }
    return 1;
}

int wifi_softap_process_bsscolor_collision(uint64_t bitmap)
{
    uint8_t color;

    if (esp_wifi_opr_bss_color.countdown &&
        (!esp_wifi_opr_bss_color.color || !((bitmap >> esp_wifi_opr_bss_color.color) & 1)))
        return 0;

    color = hal_he_get_bss_color(WIFI_IF_AP);
    if (!color || !((bitmap >> color) & 1)) {
        WIFI_LOGW(52, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10),
                  "(softap)bss color collision processed, color:%d, bitmap_hi:0x%08x, bitmap_lw:0x%08x", color,
                  (uint32_t)(bitmap >> 32), (uint32_t)bitmap);
        hal_mac_color_clr_bitmap();
    } else {
        color = softap_choose_bss_color_without_conflict(bitmap);
        esp_wifi_opr_bss_color.countdown = 10;
        esp_wifi_opr_bss_color.enabled = false;
        esp_wifi_opr_bss_color.color = color;
        hal_mac_color_clr_bitmap();
        g_ic.byte540 = 1;
    }

    return 0;
}

int he_recv_action_bsscolor_collision(struct ieee80211_node *ni, const struct ieee80211_frame *wh,
                                      const uint8_t *frm, const uint8_t *efrm)
{
    const struct wnm_event_report_bsscolor *ev = (const struct wnm_event_report_bsscolor *)frm;

    bsscolor_event_dump(ev, "RX Path");
    wifi_softap_process_bsscolor_collision(ev->bitmap);

    return 0;
}

int he_recv_action_event_bsscolor(struct ieee80211_node *ni, const struct ieee80211_frame *wh, const uint8_t *frm,
                                  const uint8_t *efrm)
{
    const struct wnm_event_report_bsscolor *ev = (const struct wnm_event_report_bsscolor *)frm;

    if (ev->event_type == IEEE80211_EVENT_BSS_COLOR_COLLISION)
        he_recv_action_bsscolor_collision(ni, wh, frm, efrm);
    else if (ev->event_type == IEEE80211_EVENT_BSS_COLOR_IN_USE)
        he_recv_action_bsscolor_inuse(ni, wh, frm, efrm);

    return 0;
}

int he_recv_action_bsscolor_inuse(struct ieee80211_node *ni, const struct ieee80211_frame *wh, const uint8_t *frm,
                                  const uint8_t *efrm)
{
    bsscolor_event_dump((const struct wnm_event_report_bsscolor *)frm, "RX Path");

    return 0;
}

esp_err_t esp_wifi_sta_report_bsscolor_collision(void)
{
    if (!g_ic.ic_vap[WIFI_IF_STA] || !ieee80211_sta_is_connected())
        return ESP_FAIL;

    ieee80211_event_report_bsscolor_collision(g_ic.ic_vap[WIFI_IF_STA]->iv_bss);

    return ESP_OK;
}

int wifi_process_bsscolor_collision(void)
{
    uint32_t mode = g_wifi_nvs->mode;
    uint8_t station_color = hal_he_get_bss_color(WIFI_IF_STA);
    uint8_t ap_color = hal_he_get_bss_color(WIFI_IF_AP);
    uint64_t bitmap = hal_mac_color_get_bitmap();

    if (mode == WIFI_MODE_STA || mode == WIFI_MODE_APSTA) {
        if (station_color && ((bitmap >> station_color) & 1) &&
            g_bss_color_collision_detection_enabled[WIFI_IF_STA])
            esp_wifi_sta_report_bsscolor_collision();
    }
    if (mode - WIFI_MODE_AP <= 1u) {
        if (ap_color && ((bitmap >> ap_color) & 1) &&
            g_bss_color_collision_detection_enabled[WIFI_IF_AP])
            wifi_softap_process_bsscolor_collision(bitmap);
    }
    return 0;
}

esp_err_t esp_wifi_sta_report_bsscolor_inuse(void)
{
    if (!g_ic.ic_vap[WIFI_IF_STA] || !ieee80211_sta_is_connected())
        return ESP_FAIL;

    ieee80211_event_report_bsscolor_inuse(g_ic.ic_vap[WIFI_IF_STA]->iv_bss);

    return ESP_OK;
}

int ieee80211_parse_extcap(struct ieee80211_node *ni, const uint8_t *ie, uint8_t subtype, const uint8_t *sender)
{
    struct ieee80211_he_extcap caps;
    uint8_t len;

    if (!ie)
        return 0;

    memset(&caps, 0, sizeof(caps));

    len = ie[1];
    if (g_ic.word580 & 1) {
        ni->ni_ht2040_coex = 0;
        if (ie[2] & EXTCAP_2040_COEX) {
            ni->ni_ht2040_coex = 1;
            WIFI_LOGD(54, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "ap support 2040 coexit");
        }
    }

    if (len > 1) {
        if (ie[4] & 0x40)
            caps.mbssid = 1;
        if (len > 7 && (ie[9] & 0x40))
            caps.opmode_notif = 1;
        if (len > 9) {
            if (ie[11] & 0x20)
                caps.twt_requester = 1;
            if (ie[11] & 0x40)
                caps.twt_responder = 1;
            if (ie[11] & 0x80)
                caps.obss_narrow_bw_ru = 1;
        }
        if (len > 10) {
            if (ie[12] & 0x01)
                caps.complete_nontx_bssid = 1;
            if (ie[12] & 0x08)
                caps.ema = 1;
        }
        if (len > 11 && (ie[13] & 0x02))
            caps.twt_parameters_range = 1;
    }

    if (subtype == IEEE80211_FC0_SUBTYPE_ASSOC_RESP) {
        WIFI_LOGI(55, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3),
                  "(assoc)RESP, Extended Capabilities length:%d, operating_mode_notification:%d", len,
                  ni->ni_he_extcap.opmode_notif);
        WIFI_LOGI(56, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3),
                  "(assoc)RESP, Extended Capabilities, MBSSID:%d, TWT Responder:%d, OBSS Narrow Bandwidth RU In "
                  "OFDMA Tolerance:%d",
                  ni->ni_he_extcap.mbssid, ni->ni_he_extcap.twt_responder, ni->ni_he_extcap.obss_narrow_bw_ru);
    }

    if (!memcmp(&ni->ni_he_extcap, &caps, sizeof(caps)))
        return 0;

    ni->ni_he_extcap = caps;
    if (subtype != IEEE80211_FC0_SUBTYPE_ASSOC_RESP)
        return 0;

    if (caps.mbssid)
        WIFI_LOGI(57, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3),
                  "Extended Capabilities length:%d, subtype:0x%x, %02x:%02x:%02x:%02x:%02x:%02x, Multiple BSSID Support",
                  len, subtype, sender[0], sender[1], sender[2], sender[3], sender[4], sender[5]);
    WIFI_LOGI(58, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3),
              "Extended Capabilities length:%d, operating_mode_notification:%d", len, ni->ni_he_extcap.opmode_notif);
    if (ni->ni_he_extcap.obss_narrow_bw_ru)
        WIFI_LOGI(59, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3),
                  "Extended Capabilities length:%d, subtype:0x%x, %02x:%02x:%02x:%02x:%02x:%02x, OBSS Narrow Bandwidth "
                  "RU In OFDMA Tolerance Support",
                  len, subtype, sender[0], sender[1], sender[2], sender[3], sender[4], sender[5]);
    if (ni->ni_he_extcap.complete_nontx_bssid)
        WIFI_LOGI(60, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3),
                  "Extended Capabilities length:%d, subtype:0x%x, %02x:%02x:%02x:%02x:%02x:%02x, Complete List of "
                  "NonTxBSSID Profiles",
                  len, subtype, sender[0], sender[1], sender[2], sender[3], sender[4], sender[5]);
    if (ni->ni_he_extcap.ema)
        WIFI_LOGI(61, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3),
                  "Extended Capabilities length:%d, subtype:0x%x, %02x:%02x:%02x:%02x:%02x:%02x, Enhanced Multi-BSSID "
                  "Advertisement Support",
                  len, subtype, sender[0], sender[1], sender[2], sender[3], sender[4], sender[5]);
    if (ni->ni_he_extcap.twt_parameters_range)
        WIFI_LOGI(62, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3),
                  "Extended Capabilities length:%d, subtype:0x%x, %02x:%02x:%02x:%02x:%02x:%02x, TWT Parameters Range "
                  "Support",
                  len, subtype, sender[0], sender[1], sender[2], sender[3], sender[4], sender[5]);

    return 0;
}

void sta_recv_ctl(struct ieee80211_node *ni, struct esf_buf *eb, int subtype)
{
    uint8_t *frm = (uint8_t *)eb->desc->buf;
    struct wdev_rx_ctrl *rx_ctrl;
    uint32_t info_len;

    if (eb->bit13)
        frm += 8;
    rx_ctrl = eb->buf;

    char name[5] = { 0 };

    info_len = rx_ctrl->sig_len - NDPA_HE_OVERHEAD;

    switch (subtype) {
    case IEEE80211_FC0_SUBTYPE_TRIGGER:
        strcpy(name, "TRIG");
        break;
    case IEEE80211_FC0_SUBTYPE_BFRP:
        strcpy(name, "BFRP");
        break;
    case IEEE80211_FC0_SUBTYPE_NDPA: {
        strcpy(name, "NDPA");

        const struct ndpa_sounding_token *token = (const struct ndpa_sounding_token *)&frm[16];

        if (token->he) {
            uint8_t count = info_len >> 2;
            const uint8_t *info = &frm[17];

            WIFI_LOGD(63, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0),
                      "(NDPA)HE:%d, Dialog Token:%d, sig_len:%d, sta_list_count_he:%d", token->he, token->number,
                      rx_ctrl->sig_len, count);
            do {
                const struct ndpa_he_sta_info *sta = (const struct ndpa_he_sta_info *)info;

                if (sta->aid11 == NDPA_AID_DISALLOWED_SUBCHANNELS) {
                    /* These reads start one byte into the STA Info field, eight bits off the standard layout. */
                    const struct ndpa_he_disallowed_info *dis = (const struct ndpa_he_disallowed_info *)(info + 1);

                    WIFI_LOGD(64, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0),
                              "(NDPA)Disallowed Subchannel Bitmap:0x%x, Disambiguation:%d", dis->bitmap,
                              dis->disambiguation);
                }
                info += 4;
            } while (--count);
        } else {
            uint8_t count = info_len >> 1;

            WIFI_LOGD(65, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0),
                      "(NDPA)VHT, Dialog Token:%d, sig_len:%d, sta_list_count_vht:%d", token->number,
                      rx_ctrl->sig_len, count);
        }
        break;
    }
    case IEEE80211_FC0_SUBTYPE_BAR:
        ieee80211_recv_bar(ni, eb);
        break;
    }

    if (name[0])
        WIFI_LOGD(66, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0),
                  "(%s)subtype:0x%x, fc:0x%x, dur:%d, RA:%02x:%02x:%02x:%02x:%02x:%02x, "
                  "TA:%02x:%02x:%02x:%02x:%02x:%02x, sig_len:%d\n",
                  name, subtype, frm[0] | (frm[1] << 8), frm[2] | (frm[3] << 8), frm[4], frm[5], frm[6], frm[7],
                  frm[8], frm[9], frm[10], frm[11], frm[12], frm[13], frm[14], frm[15], rx_ctrl->sig_len);
}

esp_err_t esp_wifi_enable_htc_uph(bool enable)
{
    int err = 0;
    struct ieee80211_node *ni = ieee80211_search_node(WIFI_IF_STA, NULL, &err);

    if (!ni)
        return err;

    ni->ni_htc_uph = enable;

    return ESP_OK;
}

int wifi_set_htc_omc(const esp_wifi_htc_omc_t *om)
{
    int error = -1;
    struct ieee80211_node *ni = ieee80211_search_node(WIFI_IF_STA, NULL, &error);

    if (!ni)
        return error;
    if (ni->ni_phymode != IEEE80211_PHYMODE_11AX) {
        WIFI_LOGW(68, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0), "(omc)phy mode is not 11ax");
        return ESP_ERR_INVALID_STATE;
    }
    if (om) {
        esp_wifi_htc_omc_t omc = *om;

        if (omc.ul_mu_data_disable && !(ni->ni_hecap[8] & 0x10)) {
            WIFI_LOGW(69, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0),
                      "(omc)the associated AP does not support interpretation UL MU Data Disable subfield of the OMC");
            return ESP_ERR_INVALID_STATE;
        }
        ni->byte902 = 1;
        ni->ni_htc_omc = omc;
        pp_register_tx_cb(wifi_htc_omc_txcb, 17, true);
    } else {
        ni->byte902 = 0;
    }
    ni->byte903 = 0;

    struct esf_buf *eb = ieee80211_encap_null_data(false, true, 0, 1);

    if (!eb)
        return -1;
    return ppTxPkt(eb, 1) ? -1 : 0;
}

WIFI_IRAM_SECTION(70) int ieee80211_encap_esfbuf_htc(struct ieee80211_node *ni,
                                                  struct esf_buf *eb, const uint8_t *qos)
{
    uint8_t *frame = (uint8_t *)eb->desc->buf;

    if (eb->half36 & 0x2000)
        frame += 8;
    frame[26] = 0;
    frame[27] = 0;
    frame[1] |= IEEE80211_FC1_ORDER;
    frame[28] = 0;
    frame[29] = 0;
    if (ni->byte902 && !(*qos & 0x60) && !ni->byte903) {
        esp_wifi_htc_omc_t *om = (void *)(frame + sizeof(struct ieee80211_qosframe));
        const esp_wifi_htc_omc_t *saved = &ni->ni_htc_omc;

        om->id = 3;
        om->ctrl_id = 1;
        om->rx_nss = saved->rx_nss;
        om->bw = saved->bw;
        om->ul_mu_disable = saved->ul_mu_disable;
        om->tx_nsts = saved->tx_nsts;
        om->er_su_disable = saved->er_su_disable;
        om->dl_mu_mimo_resounding_recommendation = saved->dl_mu_mimo_resounding_recommendation;
        om->ul_mu_data_disable = saved->ul_mu_data_disable;
        ni->byte903 = 1;

        eb->txinfo->he_flags.omc = 1;
        eb->txinfo->tx_cb_bitmap |= 1u << 17;
    } else if (ni->ni_htc_uph) {
        esp_wifi_htc_omc_t *uph = (void *)(frame + sizeof(struct ieee80211_qosframe));

        uph->id = 3;
        uph->ctrl_id = 4;
    }
    return 0;
}

int ieee80211_parse_htc(struct ieee80211_node *ni, struct esf_buf *eb)
{
    uint8_t *frame = (uint8_t *)eb->desc->buf;
    struct wdev_rx_ctrl *rx_ctrl;
    const struct htc_he *htc;

    if (eb->bit13)
        frame += 8;

    if (!(frame[1] & IEEE80211_FC1_ORDER))
        return 0;

    uint8_t fc0 = frame[0];
    uint8_t type = fc0 & IEEE80211_FC0_TYPE_MASK;

    rx_ctrl = eb->buf;
    if (rx_ctrl->cur_bb_format != RX_BB_FORMAT_HT && rx_ctrl->cur_bb_format < RX_BB_FORMAT_VHT)
        return 0;

    if (type == IEEE80211_FC0_TYPE_DATA) {
        if ((fc0 & (IEEE80211_FC0_SUBTYPE_QOS | 0x30)) != IEEE80211_FC0_SUBTYPE_QOS)
            return 0;
    } else if (type != IEEE80211_FC0_TYPE_MGT) {
        return 0;
    }

    htc = (const void *)(frame + sizeof(struct ieee80211_qosframe));
    if (htc->id != HTC_HE_VARIANT) {
        WIFI_LOGW(71, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0), "(htc)id:%d", htc->id);
        NET80211_ASSERT(72, 0, HE_FILE, 2068);
    }

    uint8_t ctrl_id = htc->ctrl_id;

    if (htc->ctrl_id != HTC_CTRL_TRS && htc->ctrl_id != HTC_CTRL_OM && htc->ctrl_id != HTC_CTRL_BSR &&
        htc->ctrl_id != HTC_CTRL_UPH) {
        WIFI_LOGW(73, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0), "(htc)id:%d, ctrl_id:%d", htc->id, ctrl_id);
        NET80211_ASSERT(74, 0, HE_FILE, 2073);
    }

    switch (ctrl_id) {
    case HTC_CTRL_TRS:
        esp_test_rx_trs_count++;
        break;
    case HTC_CTRL_UPH: {
        const struct htc_uph_om *uph = (const void *)htc;

        WIFI_LOGD(75, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0),
                  "(uph)UL_Power_Headroom:%d, Min_Transmit_Power_Flag:%d, Reserved:%d", uph->ul_power_headroom,
                  uph->min_tx_power_flag, uph->reserved);
        if (uph->ctrl_id == HTC_CTRL_OM)
            WIFI_LOGD(76, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0),
                      "(omc)control_id:%d,rx_nss:%d, bw:%d, ul_mu_disable:%d,tx_nsts:%d, er_su_disable:%d, "
                      "dl_mu_mimo_resounding:%d, ul_mu_data_disable:%d",
                      uph->ctrl_id, uph->rx_nss, uph->bw, uph->ul_mu_disable, uph->tx_nsts, uph->er_su_disable,
                      uph->dl_mu_mimo_resounding, uph->ul_mu_data_disable);
        break;
    }
    case HTC_CTRL_OM: {
        const esp_wifi_htc_omc_t *om = (const void *)htc;

        WIFI_LOGD(77, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0),
                  "(omc)control_id:%d, rx_nss:%d,bw:%d, ul_mu_disable:%d,tx_nsts:%d, er_su_disable:%d, "
                  "dl_mu_mimo_resounding:%d, ul_mu_data_disable:%d",
                  HTC_CTRL_OM, om->rx_nss, om->bw, om->ul_mu_disable, om->tx_nsts, om->er_su_disable,
                  om->dl_mu_mimo_resounding_recommendation, om->ul_mu_data_disable);
        break;
    }
    case HTC_CTRL_BSR: {
        const struct htc_bsr *bsr = (const void *)htc;

        WIFI_LOGD(78, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0),
                  "(bsr)control_id:%d, aci_bitmap:%d, delta_tid:%d, aci_high:%d,scaling_factor:%d,queue_size_high:%d, "
                  "queue_size_all:%d\n",
                  HTC_CTRL_BSR, bsr->aci_bitmap, bsr->delta_tid, bsr->aci_high, bsr->scaling_factor,
                  bsr->queue_size_high, bsr->queue_size_all);
        break;
    }
    }

    return 0;
}

void ieee80211_update_bandwidth(struct ieee80211vap *vap)
{
    uint8_t band;

    if (g_osi_funcs_p->_wifi_disable_ac_ax())
        return;

    band = chm_get_current_band();
    if (vap == g_ic.ic_vap[WIFI_IF_AP]) {
        vap = g_ic.ic_vap[WIFI_IF_STA];
        if (!(g_ic.ic_band_mode & WIFI_BAND_MODE_2G_ONLY))
            return;

        if (g_ic.ap_bandwidth == WIFI_BW40) {
            if (g_ic.sta_phymode != IEEE80211_PHYMODE_11AX)
                return;

            vap->iv_phymode = IEEE80211_PHYMODE_11BGN;
            g_ic.sta_phymode = IEEE80211_PHYMODE_11BGN;
            if (band == WIFI_BAND_2G)
                ieee80211_he_deattach(vap);
            WIFI_LOGW(79, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1),
                      "11ax/11ac mode can not work under phy bw 40M, the sta 2G phymode changed to 11N");
        } else {
            if (g_ic.sta_phymode != IEEE80211_PHYMODE_11BGN || g_ic.sta_bandwidth != WIFI_BW40 ||
                g_ic.ap_phymode != IEEE80211_PHYMODE_11AX)
                return;

            if (band == WIFI_BAND_2G) {
                vap->iv_channel.second = WIFI_SECOND_CHAN_NONE;
                vap->word324 &= ~(BIT(24) | BIT(27));
            }
            g_ic.sta_bandwidth = WIFI_BW20;
            WIFI_LOGW(80, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1),
                      "11ax/11ac mode can not work under phy bw 40M, the sta 2G bandwidth changed to 20M");
        }
    } else {
        if (!(g_ic.ic_band_mode & WIFI_BAND_MODE_2G_ONLY))
            return;

        vap = g_ic.ic_vap[WIFI_IF_AP];
        if (g_ic.sta_bandwidth == WIFI_BW40 &&
            (g_ic.ap_phymode == IEEE80211_PHYMODE_11AC || g_ic.ap_phymode == IEEE80211_PHYMODE_11AX)) {
            g_ic.ap_phymode = IEEE80211_PHYMODE_11BGN;
            vap->iv_phymode = IEEE80211_PHYMODE_11BGN;
            if (band == WIFI_BAND_2G) {
                ieee80211_he_deattach(vap);
                g_ic.byte540 = 1;
            }
            WIFI_LOGW(81, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1),
                      "11ax/11ac mode can not work under phy bw 40M, the softap 2G phymode changed to 11n");
        } else {
            if (g_ic.ap_bandwidth != WIFI_BW40 ||
                (g_ic.sta_phymode != IEEE80211_PHYMODE_11AC && g_ic.sta_phymode != IEEE80211_PHYMODE_11AX))
                return;

            g_ic.ap_bandwidth = WIFI_BW20;
            if (band == WIFI_BAND_2G) {
                vap->iv_channel.second = WIFI_SECOND_CHAN_NONE;
                vap->word324 &= ~(BIT(24) | BIT(27));
                g_ic.byte540 = 1;
            }
            WIFI_LOGW(82, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1),
                      "11ax/11ac mode can not work under phy bw 40M, the softap 2G bandwidth changed to 20M");
        }
    }
}
