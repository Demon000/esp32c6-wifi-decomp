#include <stdbool.h>
#include <stdint.h>

#include "esp_private/esp_wifi_he_types_private.h"
#include "esp_private/esp_wifi_he_private.h"
#include "esp_wifi.h"
#include "esp_wifi_he_types.h"

#include "pp_api.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"
#include "wifi_phy_rate.h"
#include "wifi_pwr_reg.h"

/* The UL Power Headroom control of an HE A-Control field, after the HE
 * variant bits and the control ID. */
struct he_uph_control {
    uint32_t vht_he : 2;
    uint32_t control_id : 4;
    uint32_t ul_power_headroom : 5;
    uint32_t min_transmit_power_flag : 1;
    uint32_t reserved : 2;
    uint32_t : 18;
};

/* The Trigger Dependent User Info of a Basic Trigger frame. */
struct he_trig_basic_dependent {
    uint8_t mpdu_mu_spacing_factor : 2;
    uint8_t tid_aggregation_limit : 3;
    uint8_t reserved : 1;
    uint8_t preferred_ac : 2;
};

/* The User Info field of an NDP Feedback Report Poll Trigger frame. */
struct he_trig_nfrp_user {
    uint32_t starting_aid : 12;
    uint32_t reserved : 9;
    uint32_t feedback_type : 4;
    uint32_t reserved1 : 7;
    uint8_t ul_target_rssi : 7;
    uint8_t multiplexing_flag : 1;
} __attribute__((packed));

int ets_printf(const char *format, ...);
void esp_test_clr_hw_statistics(void);

void dbg_read_wdevdelay(void)
{
    WIFI_LOGW(10, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "WDEVDELAY:0x%x, WDEV_RXCCK_DELAY:%d",
              WIFI_MAC_HE_MAC_DELAY1_REG, (WIFI_MAC_HE_MAC_DELAY1_REG >> 10) & 0x7ff);
    WIFI_LOGW(11, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "WDEVDELAY1:0x%x, WDEV_TXCCK_DELAY:%d",
              WIFI_MAC_HE_MAC_DELAY0_REG, (WIFI_MAC_HE_MAC_DELAY0_REG >> 10) & 0x7ff);
}

void dbg_dump_uph_control(const struct he_uph_control *uph)
{
    ets_printf("\n====================== UPH info ======================\n");
    ets_printf("UL Power Headroom                     :%d\nMin Transmit Power Flag               :%d\n"
               "Reserved                              :%d\n\n",
               uph->ul_power_headroom, uph->min_transmit_power_flag, uph->reserved);
}

void dbg_dump_trig_basic_dependent(const struct he_trig_basic_dependent *info)
{
    if (!info)
        return;

    ets_printf("== dependent user info:\n");
    ets_printf("MPDU MU Spacing Factor    :%d\nTID Aggregation Limit     :%d\nPreferred AC              :%d\n\n",
               info->mpdu_mu_spacing_factor, info->tid_aggregation_limit, info->preferred_ac);
}

void dbg_dump_trig_bfrp_dependent(const uint8_t *feedback_segment_retransmission_bitmap)
{
    ets_printf("== dependent user info:\n");
    ets_printf("Feedback Segment Retransmission Bitmap:0x%x\n\n", *feedback_segment_retransmission_bitmap);
}

void dbg_dump_trig_nfrp_user(const struct he_trig_nfrp_user *user)
{
    ets_printf("\n====================== user info ======================\n");
    ets_printf("Starting Aid         :%d\nReserved(9 bits)     :%d\nFeedback Type        :%d\n"
               "Reserved(7 bits)     :%d\nUL Target RSSI       :%d\nMultiplexing Flag    :%d\n\n",
               user->starting_aid, user->reserved, user->feedback_type, user->reserved1, user->ul_target_rssi,
               user->multiplexing_flag);
}

void dbg_dump_musigb_non_mimo(uint32_t idx, const esp_wifi_mu_sigb_user_non_mimo_t *user)
{
    if (user->sta_id == 2046) {
        WIFI_LOGW(14, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(14), "[%d]non-mu mimo, sta_id:%4d", idx, user->sta_id);
        return;
    }

    WIFI_LOGW(15, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(14),
              "[%d]sta_id:%4d, nsts:%d, beamformed:%d, mcs:%d, dcm:%d, coding:%d(non-mu mimo)", idx, user->sta_id,
              user->nsts, user->beamformed, user->he_mcs, user->dcm, user->coding);
}

void dbg_dump_musigb_mimo(uint32_t idx, const esp_wifi_mu_sigb_user_mimo_t *user)
{
    WIFI_LOGW(16, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(14),
              "[%d]sta_id:%4d, spatial_config:%d, mcs:%d, rsvd:%d, coding:%d(mimo)0x%x", idx, user->sta_id,
              user->spatial_config, user->he_mcs, user->rsvd, user->coding, *(const uint32_t *)user);
}

void dbg_read_internal_txba(void)
{
    WIFI_LOGW(18, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(5),
              "WDEVTXBA, ta[0x%lx, 0x%lx], tid:%ld, ssc:0x%lx, ssn:%ld, bitmap(high:0x%lx, low:0x%lx)",
              WIFI_MAC_TXBA_TA_LO_REG, WIFI_MAC_TXBA_TA_HI_REG,
              WIFI_REG_GET_FIELD(WIFI_MAC_TXBA_SSC_REG, WIFI_MAC_TXBA_TID),
              WIFI_MAC_TXBA_SSC_REG & WIFI_MAC_TXBA_SSC_M,
              (WIFI_MAC_TXBA_SSC_REG & WIFI_MAC_TXBA_SSC_M) >> 4,
              WIFI_MAC_TXBA_BITMAP_HI_REG, WIFI_MAC_TXBA_BITMAP_LO_REG);
}

int8_t get_immediate_response_txtime(uint8_t rate)
{
    switch (rate) {
    case WIFI_PHY_RATE_24M:
        return 28;
    case WIFI_PHY_RATE_12M:
        return 32;
    case WIFI_PHY_RATE_6M:
        return 44;
    default:
        return -1;
    }
}

void dbg_dump_txq_txinfo(uint32_t queue)
{
    WIFI_LOGW(48, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
              "WDEVTXQ_TXINFO(%d):0x%x, BA:%d, ACK:%d, ACK_TID:%d, LAST_TX_IS_TB:%d, TB_PACK_SENT:%d",
              queue, WIFI_TXQ_TB_STATUS(queue).val,
              WIFI_REG_GET_FIELD(WIFI_TXQ_TB_ACK(queue).val, WIFI_TXQ_BA),
              WIFI_REG_GET_FIELD(WIFI_TXQ_TB_ACK(queue).val, WIFI_TXQ_ACK),
              WIFI_REG_GET_FIELD(WIFI_TXQ_TB_ACK(queue).val, WIFI_TXQ_ACK_TID),
              WIFI_REG_GET_FIELD(WIFI_TXQ_TB_STATUS(queue).val, WIFI_TXQ_LAST_TB),
              WIFI_REG_GET_FIELD(WIFI_TXQ_TB_STATUS(queue).val, WIFI_TXQ_TB_SENT));
}

uint32_t get_txtb_sym_num(void)
{
    return WIFI_REG_GET_FIELD(WIFI_MAC_TXTB0_REG, WIFI_MAC_TXTB_SYM_NUM);
}

uint32_t get_txtb_psdu_len(void)
{
    return WIFI_MAC_TXTB1_REG & WIFI_MAC_TXTB_PSDU_LEN_M;
}

uint32_t get_txtb_min_subframe(void)
{
    return WIFI_REG_GET_FIELD(WIFI_MAC_TXTB1_REG, WIFI_MAC_TXTB_MIN_SUBFRAME);
}

uint32_t get_txtb_time_pe(void)
{
    return WIFI_MAC_TXTB1_REG >> WIFI_MAC_TXTB_TIME_PE_S;
}

void dbg_read_nav_misc(void)
{
}

void dbg_read_color_collision(void)
{
    WIFI_LOGW(73, WIFI_LOG_MODULE_5, WIFI_LOG_SUBMODULE(0),
              "RX_HE_BSS_COLOR_MAPHI:0x%x, RX_HE_BSS_COLOR_MAPLO:0x%x",
              WIFI_MAC_COLOR_BITMAP_HI_REG, WIFI_MAC_COLOR_BITMAP_LO_REG);
    WIFI_LOGW(74, WIFI_LOG_MODULE_5, WIFI_LOG_SUBMODULE(0),
              "RX_HE_BSS_COLOR_CONF:0x%x, THRESHOLD:%d times, TIMEOUT_SEC:%d, IND:%d, COLOR_BITMAP_CLR:%d",
              WIFI_MAC_REG_0048, WIFI_REG_GET_FIELD(WIFI_MAC_REG_0048, WIFI_MAC_COLOR_THRESHOLD),
              WIFI_REG_GET_FIELD(WIFI_MAC_REG_0048, WIFI_MAC_COLOR_TIMEOUT_SEC),
              WIFI_REG_GET_FIELD(WIFI_MAC_REG_0048, WIFI_MAC_COLOR_IND),
              WIFI_MAC_REG_0048 & WIFI_MAC_COLOR_BITMAP_CLR_M);
}

void dbg_tb_ignore_cca_enable(bool enable)
{
    if (!enable) {
        WIFI_MAC_HE_CTRL_REG |= WIFI_MAC_TB_IGNORE_CCA_M;
        WIFI_LOGW(101, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "tb care CCA and NAV");
    } else {
        WIFI_MAC_HE_CTRL_REG &= ~WIFI_MAC_TB_IGNORE_CCA_M;
        WIFI_LOGW(102, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "tb ignore CCA and NAV");
    }
}

void dbg_read_muedca_timer(uint8_t ac)
{
    WIFI_LOGW(113, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
              "WDEVMUEDCA_TIMER(%d):0x%x, aifs:%d, timer:%d(8TU), cur_count:%d(8TU), en:%d, reach:%d, reset:%d",
              ac, WIFI_MAC_MUEDCA_REG(ac), WIFI_REG_GET_FIELD(WIFI_MAC_MUEDCA_REG(ac), WIFI_MAC_MUEDCA_AIFSN),
              WIFI_MAC_MUEDCA_REG(ac) & WIFI_MAC_MUEDCA_TIMER_M,
              WIFI_REG_GET_FIELD(WIFI_MAC_MUEDCA_REG(ac), WIFI_MAC_MUEDCA_CUR_COUNT),
              (WIFI_MAC_MUEDCA_REG(ac) & WIFI_MAC_MUEDCA_EN_M) >> 8,
              (WIFI_MAC_MUEDCA_REG(ac) & WIFI_MAC_MUEDCA_BIT18_M) >> 18,
              (WIFI_MAC_MUEDCA_REG(ac) & WIFI_MAC_MUEDCA_TIMER_RESET_M) >> 9);
}

esp_err_t esp_test_get_hw_tb_statistics(esp_test_hw_tb_statistics_t *hw_tb_stats)
{
    if (!hw_tb_stats)
        return ESP_ERR_INVALID_ARG;

    hw_tb_stats->rx_trig = WIFI_MAC_HE_RX_TRIGGER_CNT_REG;
    hw_tb_stats->tx_bfrpt = WIFI_MAC_HE_RX_TRIGGER_CNT_REG >> 16;
    hw_tb_stats->tb_times = WIFI_MAC_HE_TB_CNT_REG;
    hw_tb_stats->tb_qos_null = WIFI_MAC_HE_TB_CNT_REG >> WIFI_MAC_TB_QOSNULL_CNT_S;
    hw_tb_stats->tb_cca_cancel = WIFI_MAC_HE_TB_CNT2_REG >> WIFI_MAC_TB_CCA_CANCEL_CNT_S;
    hw_tb_stats->tb_sifs_abort = WIFI_MAC_HE_TB_CNT2_REG;
    hw_tb_stats->tb_pwr_outof_range = WIFI_MAC_REG_0DF8 & WIFI_MAC_TB_PWR_OUTOF_RANGE_CNT_M;

    return ESP_OK;
}

void hal_bb_count_fixed_err_code(uint32_t type, uint32_t code)
{
    if (!code) {
        if (type == 2)
            WIFI_MAC_REG_0318 &= ~WIFI_MAC_BB_ERR_CODE_EN_M;
    } else if (type == 2) {
        WIFI_MAC_REG_0318 |= WIFI_MAC_BB_ERR_CODE_EN_M;
        WIFI_SET_FIELD(WIFI_MAC_REG_0318, WIFI_MAC_BB_ERR_CODE, code);
    }
}

void esp_test_clr_hw_statistics(void)
{
    WIFI_MAC_CTRL_REG |= WIFI_MAC_HW_STAT_CLR_M;
    WIFI_MAC_REG_0308 |= WIFI_MAC_REG_0308_CLR_M;
    WIFI_MAC_REG_0308 &= ~WIFI_MAC_REG_0308_CLR_M;
    WIFI_MAC_CTRL_REG &= ~WIFI_MAC_HW_STAT_CLR_M;
}

void dbg_clr_hw_count(void)
{
    esp_test_clr_hw_statistics();
}

void dbg_disable_report_cbf(bool disable)
{
    if (disable)
        WIFI_MAC_REG_0C78 &= ~WIFI_MAC_HE_BEAM_ENA_M;
    else
        WIFI_MAC_REG_0C78 |= WIFI_MAC_HE_BEAM_ENA_M;

    WIFI_LOGW(127, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "(cbf)WDEV_HE_BEAM_ENA:%d",
              (WIFI_MAC_REG_0C78 >> WIFI_MAC_HE_BEAM_ENA_S) & 1);
}

float esp_test_get_bfr_avgsnr(void)
{
    int raw_snr = WIFI_MAC_BFR_AVGSNR_REG & WIFI_MAC_BFR_AVGSNR_M;
    const char *prefix = raw_snr == 127 ? ">=" : "";
    float snr = (raw_snr + 88.0f) * 0.25f;

    WIFI_LOGW(128, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0),
              "Average SNR, addr:0x%8x, stream[0]:%s%0.2f dB(0x%02x)",
              &WIFI_MAC_BFR_AVGSNR_REG, prefix, snr, raw_snr);

    return snr;
}

uint32_t hal_get_dump_ctrl_frame_cfg(uint32_t ifidx)
{
    return WIFI_MAC_RX_FILTER_REG(ifidx) >> WIFI_MAC_RX_FILTER_CTRL_S;
}

void print_isr_regs(void)
{
    ets_printf("INT_ST_WDEV : 0x%8x\r\nINT_RAW_WDEV: 0x%8x\r\nINT_ENA_WDEV: 0x%8x\r\nINT1_ST_WDEV : 0x%8x\r\n"
               "INT1_RAW_WDEV: 0x%8x\r\nINT1_ENA_WDEV: 0x%8x\r\nINT_ST_WDEVPWR        : 0x%8x\r\n"
               "INT_RAW_WDEVPWR(using): 0x%8x\r\nINT_ENA_WDEVPWR       : 0x%8x\r\n",
               WIFI_MAC_INT_ST_REG, WIFI_MAC_REG_0C44, WIFI_MAC_INT_ENA_REG, WIFI_MAC_REG_0C34, WIFI_MAC_REG_0C30,
               WIFI_MAC_REG_0C2C, WIFI_PWR_INT_ST_REG, WIFI_PWR_INT_RAW_REG, WIFI_PWR_INT_ENA_REG);
}
