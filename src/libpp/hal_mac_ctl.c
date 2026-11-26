#include <stdbool.h>
#include <stdint.h>

#include "esp_private/esp_wifi_he_types_private.h"
#include "esp_wifi.h"
#include "esp_wifi_he_types.h"

#include "pp_api.h"
#include "wifi_log.h"
#include "wifi_phy_rate.h"
#include "wifi_mac_reg.h"
#include "wifi_osi.h"
#include "wifi_pwr_reg.h"

#define HE_TXQ_NUM 8
#define HE_RATE_MCS0 16
#define HE_RATE_MCS_COUNT 10

extern uint64_t g_bss_color_buffered_bitmap;

/* The UORA parameter set element: OCW range, EOCWmin in bits 0 to 2 and
 * EOCWmax in bits 3 to 5. */
struct he_uora_param {
    uint8_t eocw_min : 3;
    uint8_t eocw_max : 3;
    uint8_t reserved : 2;
};

uint32_t g_update_cfo_threshold = 0xffff;
uint32_t esp_test_unexpected_rfo_count;
uint8_t esp_test_dump_rfo;
float he_preamble_mu[4];
float he_time_per_sym[3] = { 13.6f, 14.4f, 16.0f };
float he_preamble_tb[5][3] = {
    { 24.8f, 28.0f, 36.0f },
    { 29.6f, 36.0f, 52.0f },
    { 39.2f, 52.0f, 84.0f },
    { 48.8f, 68.0f, 116.0f },
    { 58.4f, 84.0f, 148.0f },
};
float he_preamble_ersu[4] = { 28.0f, 31.2f, 32.0f, 40.0f };
float he_preamble_su[4] = { 20.0f, 23.2f, 24.0f, 32.0f };
float he_data_rate[4][3][10] = {
    {
        { 0.9f, 1.8f, 2.6f, 3.5f, 5.3f, 7.1f, 7.9f, 8.8f, 10.6f, 11.8f },
        { 0.8f, 1.7f, 2.5f, 3.3f, 5.0f, 6.7f, 7.5f, 8.3f, 10.0f, 11.1f },
        { 0.8f, 1.5f, 2.3f, 3.0f, 4.5f, 6.0f, 6.8f, 7.5f, 9.0f, 10.0f },
    },
    {
        { 1.8f, 3.5f, 5.3f, 7.1f, 10.6f, 14.1f, 15.9f, 17.6f, 21.2f, 23.5f },
        { 1.7f, 3.3f, 5.0f, 6.7f, 10.0f, 13.3f, 15.0f, 16.7f, 20.0f, 22.2f },
        { 1.5f, 3.0f, 4.5f, 6.0f, 9.0f, 12.0f, 13.5f, 15.0f, 18.0f, 20.0f },
    },
    {
        { 3.8f, 7.5f, 11.3f, 15.0f, 22.5f, 30.0f, 33.8f, 37.5f, 45.0f, 50.0f },
        { 3.5f, 7.1f, 10.6f, 14.2f, 21.3f, 28.3f, 31.9f, 35.4f, 42.5f, 47.2f },
        { 3.2f, 6.4f, 9.6f, 12.8f, 19.1f, 25.5f, 28.7f, 31.9f, 38.3f, 42.5f },
    },
    {
        { 8.6f, 17.2f, 25.8f, 34.4f, 51.6f, 68.8f, 77.4f, 86.0f, 103.2f, 114.7f },
        { 8.1f, 16.3f, 24.4f, 32.5f, 48.8f, 65.0f, 73.1f, 81.3f, 97.5f, 108.3f },
        { 7.3f, 14.6f, 21.9f, 29.3f, 43.9f, 58.5f, 65.8f, 73.1f, 87.8f, 97.5f },
    },
};
float he_coding_rate[10] = { 0.5f, 0.5f, 0.75f, 0.5f, 0.75f, 0.6666667f, 0.75f, 0.8333333f, 0.75f, 0.8333333f };
int he_data_bits_per_sym[4][10] = {
    { 12, 24, 36, 48, 72, 96, 108, 120, 144, 160 },
    { 24, 48, 72, 96, 144, 192, 216, 240, 288, 320 },
    { 51, 102, 153, 204, 306, 408, 459, 510, 612, 680 },
    { 117, 234, 351, 468, 702, 936, 1053, 1170, 1404, 1560 },
};
int he_coded_bits_per_sym[4][10] = {
    { 24, 48, 48, 96, 96, 144, 144, 144, 192, 192 },
    { 48, 96, 96, 192, 192, 288, 288, 288, 384, 384 },
    { 102, 204, 204, 408, 408, 612, 612, 612, 816, 816 },
    { 234, 468, 468, 936, 936, 1404, 1404, 1404, 1872, 1872 },
};
int he_coded_bits_per_subcarrier[10] = { 1, 2, 2, 4, 4, 6, 6, 6, 8, 8 };
int he_num_data_subcarriers[4] = { 24, 48, 102, 234 };
int he_num_data_subcarriers_short_dcm[4] = { 2, 6, 12, 30 };
int he_num_data_subcarriers_short[4] = { 6, 12, 24, 60 };

void hal_he_set_mac_delay(void)
{
    if (!g_osi_funcs_p->_env_is_chip()) {
        WIFI_MAC_HE_MAC_DELAY1_REG = (WIFI_MAC_HE_MAC_DELAY1_REG & 0xffe003ff) | 0x00119c00;
        WIFI_MAC_HE_MAC_DELAY1_REG = (WIFI_MAC_HE_MAC_DELAY1_REG & ~0x3ffu) | 327;
        WIFI_MAC_HE_MAC_DELAY1_REG = (WIFI_MAC_HE_MAC_DELAY1_REG & 0x801fffff) | 0x0bc00000;
        WIFI_MAC_HE_MAC_DELAY0_REG = (WIFI_MAC_HE_MAC_DELAY0_REG & 0x801fffff) | 0x29e00000;
        WIFI_MAC_HE_MAC_DELAY0_REG = (WIFI_MAC_HE_MAC_DELAY0_REG & 0xffe003ff) | 0x00094000;
    } else {
        WIFI_MAC_HE_MAC_DELAY1_REG = (WIFI_MAC_HE_MAC_DELAY1_REG & 0xffe003ff) | 0x00123400;
        WIFI_MAC_HE_MAC_DELAY1_REG = (WIFI_MAC_HE_MAC_DELAY1_REG & ~0x3ffu) | 160;
        WIFI_MAC_HE_MAC_DELAY1_REG = (WIFI_MAC_HE_MAC_DELAY1_REG & 0x801fffff) | 0x0bc00000;
        WIFI_MAC_HE_MAC_DELAY0_REG = (WIFI_MAC_HE_MAC_DELAY0_REG & 0x801fffff) | 0x14000000;
        WIFI_MAC_HE_MAC_DELAY0_REG = (WIFI_MAC_HE_MAC_DELAY0_REG & 0xffe003ff) | 0x0009d800;
    }
}

void hal_he_set_power_save(int enable)
{
    if (!enable) {
        WIFI_MAC_REG_00A0 |= WIFI_MAC_HE_POWER_SAVE1_M;
        WIFI_MAC_REG_00A0 |= WIFI_MAC_HE_POWER_SAVE0_M;
    } else {
        WIFI_MAC_REG_00A0 &= ~WIFI_MAC_HE_POWER_SAVE1_M;
        WIFI_MAC_REG_00A0 &= ~WIFI_MAC_HE_POWER_SAVE0_M;
    }
}

void hal_he_bssid_init(uint32_t ifidx)
{
    if (ifidx == 0) {
        WIFI_MAC_HE_BSS_CONF_REG(0) |= WIFI_MAC_HE_BSS_EN_M;
        WIFI_MAC_HE_BSS_CONF_REG(0) &= ~WIFI_MAC_HE_BSS_BITS29_M;
    }
    WIFI_MAC_HE_BSS_CONF_REG(1) |= WIFI_MAC_HE_BSS_EN_M;
    WIFI_MAC_HE_BSS_CONF_REG(1) &= ~WIFI_MAC_HE_BSS_BITS29_M;
    hal_he_set_power_save(ifidx);
}

void hal_he_bssid_deinit(uint32_t ifidx)
{
    if (ifidx == 0)
        WIFI_MAC_HE_BSS_CONF_REG(0) &= ~WIFI_MAC_HE_BSS_EN_M;
    else if (ifidx == 1)
        WIFI_MAC_HE_BSS_CONF_REG(1) &= ~WIFI_MAC_HE_BSS_EN_M;
}

void hal_he_set_ack_rate(int low_rate)
{
    if (low_rate) {
        WIFI_MAC_REG_0440 = 0x000b0b0b;
        WIFI_MAC_REG_044C = 0x000b0b0b;
    } else {
        WIFI_MAC_REG_0440 = 0x00090a0b;
        WIFI_MAC_REG_044C = 0x00090a0b;
    }
    WIFI_MAC_REG_0444 = 0x00050100;
    WIFI_MAC_REG_0450 = 0x00050100;
    {
        uint32_t raw = WIFI_MAC_REG_0440;
        uint32_t qam16 = WIFI_MAC_REG_0440;
        const char *qam16_text = rate2str((WIFI_MAC_REG_0440 >> 16) & 255);
        uint32_t qpsk = WIFI_MAC_REG_0440;
        const char *qpsk_text = rate2str((WIFI_MAC_REG_0440 >> 8) & 255);
        uint32_t bpsk = WIFI_MAC_REG_0440 & 255;
        const char *bpsk_text = rate2str(WIFI_MAC_REG_0440 & 255);

        WIFI_LOGD(2, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5),
                  "ACK_TAB0   :0x%8x, QAM16:0x%x (%s), QPSK:0x%x (%s), BPSK:0x%x (%s)", raw,
                  (qam16 >> 16) & 255, qam16_text, (qpsk >> 8) & 255, qpsk_text, bpsk, bpsk_text);
    }
    {
        uint32_t raw = WIFI_MAC_REG_044C;
        uint32_t qam16 = WIFI_MAC_REG_044C;
        const char *qam16_text = rate2str((WIFI_MAC_REG_044C >> 16) & 255);
        uint32_t qpsk = WIFI_MAC_REG_044C;
        const char *qpsk_text = rate2str((WIFI_MAC_REG_044C >> 8) & 255);
        uint32_t bpsk = WIFI_MAC_REG_044C & 255;
        const char *bpsk_text = rate2str(WIFI_MAC_REG_044C & 255);

        WIFI_LOGD(3, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5),
                  "CTS_TAB0   :0x%8x, QAM16:0x%x (%s), QPSK:0x%x (%s), BPSK:0x%x (%s)", raw,
                  (qam16 >> 16) & 255, qam16_text, (qpsk >> 8) & 255, qpsk_text, bpsk, bpsk_text);
    }
}

void hal_he_set_multi_bssid(uint8_t max_indicator, uint8_t index, uint8_t transmitted_bssid)
{
    for (int q = 0; q < HE_TXQ_NUM; q++) {
        if (index)
            WIFI_MAC_TXQ_REG_4D64(q) |= WIFI_MAC_TXQ_MULTI_BSSID_M;
        else
            WIFI_MAC_TXQ_REG_4D64(q) &= ~WIFI_MAC_TXQ_MULTI_BSSID_M;
    }
    uint8_t bitmask = 0xff;

    if (max_indicator) {
        WIFI_MAC_HE_BSS_CONF_REG(0) &= ~WIFI_MAC_HE_BSS_CO_HOSTED_M;
        for (uint8_t i = 0; i < max_indicator; i++)
            bitmask &= ~(1u << i);
    }
    WIFI_LOGW(4, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5),
              "(hal)multipleBSSIDs, max_indicator:%d, index:%d, transmitted_bssid[5]:0x%x, bitmask:0x%x",
              max_indicator, index, transmitted_bssid, bitmask);
    if (index) {
        WIFI_MAC_HE_BSS_CONF_REG(1) |= WIFI_MAC_HE_BSS_MULTI_BSSID_M;
        WIFI_REG_SET_FIELD(WIFI_MAC_HE_BSS_CONF_REG(1), WIFI_MAC_HE_BSS_TRANSMITTED_BSSID, transmitted_bssid);
        WIFI_REG_SET_FIELD(WIFI_MAC_HE_BSS_CONF_REG(1), WIFI_MAC_HE_BSS_BITMASK, bitmask);
        WIFI_REG_SET_FIELD(WIFI_MAC_HE_BSS_CONF2_REG(1), WIFI_MAC_HE_BSS_INDEX, index);
        WIFI_MAC_HE_BSS_CONF_REG(1) &= ~WIFI_MAC_HE_BSS_CO_HOSTED_M;
        WIFI_REG_SET_FIELD(WIFI_PWR_TSF_CONF0_REG(0), WIFI_PWR_TSF_BITS19, 5);
    } else {
        WIFI_MAC_HE_BSS_CONF_REG(0) |= WIFI_MAC_HE_BSS_MULTI_BSSID_M;
        WIFI_REG_SET_FIELD(WIFI_MAC_HE_BSS_CONF_REG(0), WIFI_MAC_HE_BSS_TRANSMITTED_BSSID, transmitted_bssid);
        for (uint8_t i = 0; i < max_indicator; i++)
            bitmask &= ~(1u << i);
        WIFI_REG_SET_FIELD(WIFI_MAC_HE_BSS_CONF_REG(0), WIFI_MAC_HE_BSS_BITMASK, bitmask);
        WIFI_MAC_HE_BSS_CONF2_REG(0) &= ~WIFI_MAC_HE_BSS_INDEX_M;
    }
}

void hal_he_clr_multi_bssid(void)
{
    if (WIFI_MAC_HE_BSS_CONF_REG(0) & WIFI_MAC_HE_BSS_CO_HOSTED_M)
        return;
    uint8_t bssid[6] = { 0 };
    uint8_t addr[6] = { 0 };

    hal_mac_set_rxq_policy(2, false);
    hal_mac_set_bssid(2, bssid);
    hal_mac_set_addr(2, addr);
    hal_mac_rx_set_policy(2, 0, 0, 0);
    WIFI_MAC_HE_BSS_CONF_REG(1) &= ~WIFI_MAC_HE_BSS_MULTI_BSSID_M;
    WIFI_MAC_HE_BSS_CONF_REG(1) |= WIFI_MAC_HE_BSS_BITMASK_M;
    WIFI_MAC_HE_BSS_CONF_REG(1) &= ~WIFI_MAC_HE_BSS_TRANSMITTED_BSSID_M;
    WIFI_MAC_HE_BSS_CONF2_REG(1) &= ~WIFI_MAC_HE_BSS_INDEX_M;
    WIFI_MAC_HE_BSS_CONF_REG(0) &= ~WIFI_MAC_HE_BSS_MULTI_BSSID_M;
    WIFI_MAC_HE_BSS_CONF_REG(0) |= WIFI_MAC_HE_BSS_BITMASK_M;
    WIFI_MAC_HE_BSS_CONF_REG(0) &= ~WIFI_MAC_HE_BSS_TRANSMITTED_BSSID_M;
    WIFI_MAC_HE_BSS_CONF2_REG(0) &= ~WIFI_MAC_HE_BSS_INDEX_M;
    for (int q = 0; q < HE_TXQ_NUM; q++)
        WIFI_MAC_TXQ_REG_4D64(q) &= ~WIFI_MAC_TXQ_MULTI_BSSID_M;
}

uint16_t hal_he_get_multi_bssid(void)
{
    if (!(WIFI_MAC_HE_BSS_CONF_REG(0) & WIFI_MAC_HE_BSS_MULTI_BSSID_M))
        return 0xffff;

    return WIFI_MAC_HE_BSS_CONF_REG(0) & WIFI_MAC_HE_BSS_TRANSMITTED_BSSID_M;
}

void hal_he_set_co_hosted_bss(bool enable, uint8_t max_indicator)
{
    if (enable) {
        WIFI_MAC_HE_BSS_CONF_REG(0) |= WIFI_MAC_HE_BSS_CO_HOSTED_M;
        uint8_t mask = UINT32_C(1) << max_indicator;

        mask = -mask;
        WIFI_MAC_HE_BSS_CONF_REG(0) = (WIFI_MAC_HE_BSS_CONF_REG(0) & ~WIFI_MAC_HE_BSS_BITMASK_M) |
                                      (mask << WIFI_MAC_HE_BSS_BITMASK_S);
    } else {
        WIFI_MAC_HE_BSS_CONF_REG(0) &= ~WIFI_MAC_HE_BSS_CO_HOSTED_M;
        WIFI_MAC_HE_BSS_CONF_REG(0) |= WIFI_MAC_HE_BSS_BITMASK_M;
    }
}

void hal_he_set_bss_color(uint8_t ifidx, bool enable, uint8_t color, bool bit28)
{
    if (!ifidx) {
        if (enable) {
            WIFI_MAC_HE_BSS_CONF_REG(0) |= WIFI_MAC_HE_BSS_COLOR_EN_M;
            WIFI_REG_SET_FIELD_M(WIFI_MAC_HE_BSS_CONF_REG(0), WIFI_MAC_HE_BSS_COLOR, color);
        } else {
            WIFI_MAC_HE_BSS_CONF_REG(0) &= ~WIFI_MAC_HE_BSS_COLOR_EN_M;
            WIFI_MAC_HE_BSS_CONF_REG(0) &= ~WIFI_MAC_HE_BSS_COLOR_M;
        }
        if (bit28)
            WIFI_MAC_HE_BSS_CONF_REG(0) |= WIFI_MAC_HE_BSS_BIT28_M;
        else
            WIFI_MAC_HE_BSS_CONF_REG(0) &= ~WIFI_MAC_HE_BSS_BIT28_M;
    } else {
        if (enable) {
            WIFI_MAC_HE_BSS_CONF_REG(1) |= WIFI_MAC_HE_BSS_COLOR_EN_M;
            WIFI_REG_SET_FIELD_M(WIFI_MAC_HE_BSS_CONF_REG(1), WIFI_MAC_HE_BSS_COLOR, color);
        } else {
            WIFI_MAC_HE_BSS_CONF_REG(1) &= ~WIFI_MAC_HE_BSS_COLOR_EN_M;
            WIFI_MAC_HE_BSS_CONF_REG(1) &= ~WIFI_MAC_HE_BSS_COLOR_M;
        }
        if (bit28)
            WIFI_MAC_HE_BSS_CONF_REG(1) |= WIFI_MAC_HE_BSS_BIT28_M;
        else
            WIFI_MAC_HE_BSS_CONF_REG(1) &= ~WIFI_MAC_HE_BSS_BIT28_M;
    }
}

WIFI_IRAM_SECTION(5) uint8_t hal_he_get_bss_color(uint32_t ifidx)
{
    uint32_t conf;

    if (ifidx == 0) {
        if (!(WIFI_MAC_HE_BSS_CONF_REG(0) & WIFI_MAC_HE_BSS_COLOR_EN_M))
            return 0;
        conf = WIFI_MAC_HE_BSS_CONF_REG(0);
    } else {
        if (!(WIFI_MAC_HE_BSS_CONF_REG(1) & WIFI_MAC_HE_BSS_COLOR_EN_M))
            return 0;
        conf = WIFI_MAC_HE_BSS_CONF_REG(1);
    }

    return WIFI_REG_GET_FIELD(conf, WIFI_MAC_HE_BSS_COLOR);
}

void hal_he_set_uora_parameter(const struct he_uora_param *uora)
{
    WIFI_REG_SET_FIELD(WIFI_MAC_HE_UORA_REG, WIFI_MAC_HE_OCW_MIN, (1 << uora->eocw_min) - 1);
    WIFI_REG_SET_FIELD(WIFI_MAC_HE_UORA_REG, WIFI_MAC_HE_OCW_MAX, (1 << uora->eocw_max) - 1);
}

void hal_he_set_ersu_ack_rate(void)
{

}

WIFI_RX_IRAM_SECTION(6) void hal_he_set_ersu(bool enable)
{
    if (enable)
        WIFI_MAC_HE_CTRL_REG &= ~WIFI_MAC_HE_ERSU_DIS_M;
    else
        WIFI_MAC_HE_CTRL_REG |= WIFI_MAC_HE_ERSU_DIS_M;
}

void hal_he_set_bcast_ru(uint32_t ru0, uint32_t ru1, uint32_t ru2)
{
    WIFI_MAC_HE_AID_REG |= WIFI_MAC_HE_AID_EN_M;
    WIFI_REG_SET_FIELD(WIFI_MAC_HE_AID_REG, WIFI_MAC_HE_BCAST_RU0, ru0);
    WIFI_MAC_HE_BCAST_RU_REG |= WIFI_MAC_HE_BCAST_RU1_EN_M;
    WIFI_REG_SET_FIELD(WIFI_MAC_HE_BCAST_RU_REG, WIFI_MAC_HE_BCAST_RU1, ru1);
    WIFI_MAC_HE_BCAST_RU_REG |= WIFI_MAC_HE_BCAST_RU_EN_M;
    WIFI_REG_SET_FIELD(WIFI_MAC_HE_BCAST_RU_REG, WIFI_MAC_HE_BCAST_RU2, ru2);
}

void hal_he_set_default_pe(uint32_t value)
{
    WIFI_REG_SET_FIELD(WIFI_MAC_HE_CONF_REG, WIFI_MAC_HE_DEFAULT_PE, value);
}

void hal_he_set_mmss_and_aid(uint32_t n, int mmss, int aid, uint32_t ru)
{
    if (mmss >= 0)
        WIFI_REG_SET_FIELD(WIFI_MAC_BSSID_HI_REG(n), WIFI_MAC_BSSID_MMSS, mmss);
    if (aid <= 0)
        return;
    WIFI_REG_SET_FIELD(WIFI_MAC_BSSID_HI_REG(n), WIFI_MAC_BSSID_AID, aid);
    WIFI_REG_SET_FIELD(WIFI_MAC_HE_AID_REG, WIFI_MAC_HE_AID, aid);
    if (WIFI_MAC_HE_BSS_CONF_REG(0) & WIFI_MAC_HE_BSS_MULTI_BSSID_M)
        hal_he_set_bcast_ru(ru, 0x7ff, 0);
    else
        hal_he_set_bcast_ru(ru, 0, 0);
}

uint32_t hal_he_get_aid(void)
{
    return WIFI_REG_GET_FIELD(WIFI_MAC_HE_AID_REG, WIFI_MAC_HE_AID);
}

void hal_he_set_tid_bitmap(uint8_t tid)
{
    uint8_t bitmap = 1 << tid | WIFI_MAC_TID_BITMAP_REG >> WIFI_MAC_TID_BITMAP_S;

    WIFI_MAC_TID_BITMAP_REG = (WIFI_MAC_TID_BITMAP_REG & ~WIFI_MAC_TID_BITMAP_M) | bitmap << WIFI_MAC_TID_BITMAP_S;
}

void hal_he_clr_tid_bitmap(uint8_t tid)
{
    uint8_t bitmap = WIFI_MAC_TID_BITMAP_REG >> WIFI_MAC_TID_BITMAP_S;

    WIFI_MAC_TID_BITMAP_REG = (WIFI_MAC_TID_BITMAP_REG & ~WIFI_MAC_TID_BITMAP_M) | (bitmap & ~(1 << tid)) << WIFI_MAC_TID_BITMAP_S;
}

void hal_he_set_packet_padding_us(uint32_t us)
{
    WIFI_REG_SET_FIELD_M(WIFI_MAC_HE_PADDING_REG, WIFI_MAC_HE_PADDING0, us);
    WIFI_REG_SET_FIELD_M(WIFI_MAC_HE_PADDING_REG, WIFI_MAC_HE_PADDING1, us);
    WIFI_REG_SET_FIELD_M(WIFI_MAC_HE_PADDING_REG, WIFI_MAC_HE_PADDING2, us);
    WIFI_REG_SET_FIELD_M(WIFI_MAC_HE_PADDING_REG, WIFI_MAC_HE_PADDING3, us);
    WIFI_REG_SET_FIELD_M(WIFI_MAC_HE_PADDING_REG, WIFI_MAC_HE_PADDING4, us);
}

WIFI_IRAM_SECTION(7) bool is_use_muedca(uint32_t ac)
{
    uint32_t muedca = WIFI_MAC_MUEDCA_REG(ac & 3);

    if (!(muedca & WIFI_MAC_MUEDCA_EN_M))
        return false;

    return !(muedca & WIFI_MAC_MUEDCA_BIT18_M);
}

void hal_he_bsr_ctrl(bool enable)
{
    if (enable)
        WIFI_MAC_HE_CTRL_REG |= WIFI_MAC_HE_BSR_EN_M;
    else
        WIFI_MAC_HE_CTRL_REG &= ~WIFI_MAC_HE_BSR_EN_M;
}

void hal_he_bsr_init(void)
{
    WIFI_MAC_HE_CTRL_REG &= ~WIFI_MAC_HE_BSR_EN_M;
    WIFI_MAC_HE_CONF_REG |= BIT(27);
    WIFI_MAC_HE_CTRL_REG |= BIT(8);
    WIFI_MAC_HE_CTRL_REG |= BIT(7);
    WIFI_MAC_HE_CTRL_REG |= BIT(6);
    WIFI_MAC_HE_CTRL_REG &= ~BIT(5);
    WIFI_MAC_HE_CTRL_REG &= ~BIT(4);
    WIFI_REG_SET_FIELD(WIFI_MAC_HE_CTRL_REG, WIFI_MAC_HE_BSR_ACIHIGH_COMP_METHOD, 1);
}

void hal_init_tb_power(void)
{
    struct phy_max_pwr pwr = { { -1, -1 } };

    WIFI_REG_SET_FIELD_M(WIFI_MAC_TB_PWR_REG(0), WIFI_MAC_PWR0, (uint8_t)hal_get_tx_pwr(WIFI_PHY_RATE_MCS0_LGI, true));
    WIFI_REG_SET_FIELD_M(WIFI_MAC_TB_PWR_REG(0), WIFI_MAC_PWR1, (uint8_t)hal_get_tx_pwr(WIFI_PHY_RATE_MCS1_LGI, true));
    WIFI_REG_SET_FIELD_M(WIFI_MAC_TB_PWR_REG(0), WIFI_MAC_PWR2, (uint8_t)hal_get_tx_pwr(WIFI_PHY_RATE_MCS2_LGI, true));
    WIFI_REG_SET_FIELD_M(WIFI_MAC_TB_PWR_REG(0), WIFI_MAC_PWR3, (uint8_t)hal_get_tx_pwr(WIFI_PHY_RATE_MCS3_LGI, true));

    WIFI_REG_SET_FIELD_M(WIFI_MAC_TB_PWR_REG(1), WIFI_MAC_PWR0, (uint8_t)hal_get_tx_pwr(WIFI_PHY_RATE_MCS4_LGI, true));
    WIFI_REG_SET_FIELD_M(WIFI_MAC_TB_PWR_REG(1), WIFI_MAC_PWR1, (uint8_t)hal_get_tx_pwr(WIFI_PHY_RATE_MCS5_LGI, true));
    WIFI_REG_SET_FIELD_M(WIFI_MAC_TB_PWR_REG(1), WIFI_MAC_PWR2, (uint8_t)hal_get_tx_pwr(WIFI_PHY_RATE_MCS6_LGI, true));
    WIFI_REG_SET_FIELD_M(WIFI_MAC_TB_PWR_REG(1), WIFI_MAC_PWR3, (uint8_t)hal_get_tx_pwr(WIFI_PHY_RATE_MCS7_LGI, true));

    WIFI_REG_SET_FIELD_M(WIFI_MAC_TB_PWR_REG(2), WIFI_MAC_PWR0, (uint8_t)hal_get_tx_pwr(WIFI_PHY_RATE_MCS8_LGI, true));
    WIFI_REG_SET_FIELD_M(WIFI_MAC_TB_PWR_REG(2), WIFI_MAC_PWR1, (uint8_t)hal_get_tx_pwr(WIFI_PHY_RATE_MCS9_LGI, true));
    phy_get_max_pwr(WIFI_PHY_RATE_MCS0_SGI, &pwr);
    WIFI_REG_SET_FIELD_M(WIFI_MAC_TB_PWR_REG(2), WIFI_MAC_PWR2, (uint8_t)pwr.pwr[0]);
    phy_get_max_pwr(WIFI_PHY_RATE_MCS1_SGI, &pwr);
    WIFI_REG_SET_FIELD_M(WIFI_MAC_TB_PWR_REG(2), WIFI_MAC_PWR3, (uint8_t)pwr.pwr[0]);
}

void hal_init_imrsp_power(void)
{
    WIFI_SET_FIELD(WIFI_MAC_IMRSP_PWR_REG(0), WIFI_MAC_IMRSP_SIG_MODE, SIG_MODE_LEGACY);
    WIFI_SET_FIELD(WIFI_MAC_IMRSP_PWR_REG(0), WIFI_MAC_IMRSP_RATE_CODE, WIFI_PHY_RATE_1M_L);
    WIFI_SET_FIELD(WIFI_MAC_IMRSP_PWR_REG(0), WIFI_MAC_PWR1, (uint8_t)hal_get_tx_pwr(WIFI_PHY_RATE_1M_L, false));

    WIFI_SET_FIELD(WIFI_MAC_IMRSP_PWR_REG(1), WIFI_MAC_IMRSP_SIG_MODE, SIG_MODE_LEGACY);
    WIFI_SET_FIELD(WIFI_MAC_IMRSP_PWR_REG(1), WIFI_MAC_IMRSP_RATE_CODE, WIFI_PHY_RATE_2M_L);
    WIFI_SET_FIELD(WIFI_MAC_IMRSP_PWR_REG(1), WIFI_MAC_PWR1, (uint8_t)hal_get_tx_pwr(WIFI_PHY_RATE_1M_L, false));

    WIFI_SET_FIELD(WIFI_MAC_IMRSP_PWR_REG(2), WIFI_MAC_IMRSP_SIG_MODE, SIG_MODE_LEGACY);
    WIFI_SET_FIELD(WIFI_MAC_IMRSP_PWR_REG(2), WIFI_MAC_IMRSP_RATE_CODE, WIFI_PHY_RATE_2M_S);
    WIFI_SET_FIELD(WIFI_MAC_IMRSP_PWR_REG(2), WIFI_MAC_PWR1, (uint8_t)hal_get_tx_pwr(WIFI_PHY_RATE_2M_S, false));

    WIFI_SET_FIELD(WIFI_MAC_IMRSP_PWR_REG(3), WIFI_MAC_IMRSP_SIG_MODE, SIG_MODE_LEGACY);
    WIFI_SET_FIELD(WIFI_MAC_IMRSP_PWR_REG(3), WIFI_MAC_IMRSP_RATE_CODE, WIFI_PHY_RATE_6M);
    WIFI_SET_FIELD(WIFI_MAC_IMRSP_PWR_REG(3), WIFI_MAC_PWR1, (uint8_t)hal_get_tx_pwr(WIFI_PHY_RATE_6M, false));

    WIFI_SET_FIELD(WIFI_MAC_IMRSP_PWR_REG(4), WIFI_MAC_IMRSP_SIG_MODE, SIG_MODE_LEGACY);
    WIFI_SET_FIELD(WIFI_MAC_IMRSP_PWR_REG(4), WIFI_MAC_IMRSP_RATE_CODE, WIFI_PHY_RATE_12M);
    WIFI_SET_FIELD(WIFI_MAC_IMRSP_PWR_REG(4), WIFI_MAC_PWR1, (uint8_t)hal_get_tx_pwr(WIFI_PHY_RATE_12M, false));

    WIFI_SET_FIELD(WIFI_MAC_IMRSP_PWR_REG(5), WIFI_MAC_IMRSP_SIG_MODE, SIG_MODE_LEGACY);
    WIFI_SET_FIELD(WIFI_MAC_IMRSP_PWR_REG(5), WIFI_MAC_IMRSP_RATE_CODE, WIFI_PHY_RATE_24M);
    WIFI_SET_FIELD(WIFI_MAC_IMRSP_PWR_REG(5), WIFI_MAC_PWR1, (uint8_t)hal_get_tx_pwr(WIFI_PHY_RATE_24M, false));

    WIFI_SET_FIELD(WIFI_MAC_IMRSP_PWR_REG(6), WIFI_MAC_IMRSP_SIG_MODE, SIG_MODE_HE);
    WIFI_SET_FIELD(WIFI_MAC_IMRSP_PWR_REG(6), WIFI_MAC_IMRSP_RATE_CODE, WIFI_PHY_RATE_MCS0_LGI);
    WIFI_SET_FIELD(WIFI_MAC_IMRSP_PWR_REG(6), WIFI_MAC_PWR1, (uint8_t)hal_get_tx_pwr(WIFI_PHY_RATE_MCS0_LGI, true));

    WIFI_SET_FIELD(WIFI_MAC_IMRSP_PWR_REG(7), WIFI_MAC_IMRSP_SIG_MODE, SIG_MODE_HE);
    WIFI_SET_FIELD(WIFI_MAC_IMRSP_PWR_REG(7), WIFI_MAC_IMRSP_RATE_CODE, WIFI_PHY_RATE_MCS1_LGI);
    WIFI_SET_FIELD(WIFI_MAC_IMRSP_PWR_REG(7), WIFI_MAC_PWR1, (uint8_t)hal_get_tx_pwr(WIFI_PHY_RATE_MCS1_LGI, true));

    WIFI_SET_FIELD(WIFI_MAC_IMRSP_PWR_REG(8), WIFI_MAC_IMRSP_SIG_MODE, SIG_MODE_HE);
    WIFI_SET_FIELD(WIFI_MAC_IMRSP_PWR_REG(8), WIFI_MAC_IMRSP_RATE_CODE, WIFI_PHY_RATE_MCS2_LGI);
    WIFI_SET_FIELD(WIFI_MAC_IMRSP_PWR_REG(8), WIFI_MAC_PWR1, (uint8_t)hal_get_tx_pwr(WIFI_PHY_RATE_MCS2_LGI, true));

    WIFI_SET_FIELD(WIFI_MAC_IMRSP_PWR_REG(9), WIFI_MAC_IMRSP_SIG_MODE, SIG_MODE_HE);
    WIFI_SET_FIELD(WIFI_MAC_IMRSP_PWR_REG(9), WIFI_MAC_IMRSP_RATE_CODE, WIFI_PHY_RATE_MCS2_LGI);
    WIFI_SET_FIELD(WIFI_MAC_IMRSP_PWR_REG(9), WIFI_MAC_PWR1, (uint8_t)hal_get_tx_pwr(WIFI_PHY_RATE_MCS2_LGI, true));
}

void hal_he_set_bf_report_rate(sig_mode_t sig_mode, wifi_phy_rate_t rate, bool ersu, bool dcm)
{
    uint8_t value = rate;

    if (sig_mode != SIG_MODE_LEGACY) {
        uint8_t mode = (sig_mode & 3) << 5;

        if (rate < WIFI_PHY_RATE_MCS0_LGI || rate > WIFI_PHY_RATE_MCS9_LGI)
            value = rate - WIFI_PHY_RATE_MCS0_SGI;
        else
            value = rate - WIFI_PHY_RATE_MCS0_LGI;
        value |= mode;
    }

    WIFI_SET_FIELD(WIFI_MAC_BF_REPORT_RATE_REG, WIFI_MAC_BF_REPORT_RATE3, value);
    WIFI_SET_FIELD(WIFI_MAC_BF_REPORT_RATE_REG, WIFI_MAC_BF_REPORT_RATE2, value);
    WIFI_SET_FIELD(WIFI_MAC_BF_REPORT_RATE_REG, WIFI_MAC_BF_REPORT_RATE1, value);
    WIFI_SET_FIELD(WIFI_MAC_BF_REPORT_RATE_REG, WIFI_MAC_BF_REPORT_RATE0, value);
}

void hal_init_bf(void)
{
    WIFI_MAC_REG_0C78 &= ~BIT(21);
    WIFI_MAC_REG_0C78 &= ~BIT(23);
    WIFI_MAC_REG_0C78 |= BIT(19);
    WIFI_MAC_REG_0C78 = (WIFI_MAC_REG_0C78 & ~0x0000ff00) | 0x71 << 8;
    WIFI_MAC_REG_0C78 = (WIFI_MAC_REG_0C78 & ~WIFI_MAC_REG_0C78_BITS1_M) | 16 << WIFI_MAC_REG_0C78_BITS1_S;
    WIFI_MAC_REG_0C78 = (WIFI_MAC_REG_0C78 & ~0x00070000) | 5 << 16;
    WIFI_MAC_REG_0474 |= BIT(31);
    WIFI_MAC_REG_0470 = (WIFI_MAC_REG_0470 & ~0x00fff000) | 0x801 << 12;

    if (g_osi_funcs_p->_env_is_chip())
        WIFI_MAC_REG_0DE0 = (WIFI_MAC_REG_0DE0 & ~0x01f00000) | ((((WIFI_MAC_REG_0DE0 >> 20) & 0x1f) + 1) << 20 & 0x01f00000);
    else
        WIFI_MAC_REG_0DE0 = (WIFI_MAC_REG_0DE0 & ~0x01f00000) | ((((WIFI_MAC_REG_0DE0 >> 20) & 0x1f) + 3) << 20 & 0x01f00000);

    WIFI_MAC_REG_009C &= ~BIT(2);
    WIFI_MAC_REG_009C |= BIT(3);
    hal_he_set_bf_report_rate(SIG_MODE_HT, WIFI_PHY_RATE_MCS0_LGI, false, false);
    WIFI_MAC_REG_7128 = (WIFI_MAC_REG_7128 & ~0xff000000) | 0xd2000000;
    (void)WIFI_MAC_REG_7128;
}

void hal_init_tb_tx(void)
{
    WIFI_MAC_REG_0DF8 &= ~0x00008000;
    WIFI_MAC_REG_0DF8 &= ~0x00004000;
}

void hal_he_init(void)
{
    WIFI_MAC_HE_CONF_REG &= ~WIFI_MAC_HE_UL_MU_EN_M;
    WIFI_MAC_HE_CONF_REG &= ~WIFI_MAC_HE_BIT30_M;
    hal_init_bf();
    WIFI_MAC_REG_010C = (WIFI_MAC_REG_010C & ~0x000c0000) | 0x00080000;
    WIFI_MAC_REG_0048 = (WIFI_MAC_REG_0048 & ~0x000000fc) | 0x000000f0;
    WIFI_MAC_REG_0C2C &= ~WIFI_MAC_BSS_COLOR_INT_M;
    hal_init_tb_tx();
    hal_init_tx_pwr();
    hal_he_set_ersu(false);
    hal_set_tx_min_pwr(-11);
    WIFI_MAC_HE_CONF_REG = (WIFI_MAC_HE_CONF_REG & ~0x00000ff8) | 0x00000be0;

    for (int i = 0; i < 120; i++)
        WIFI_MPLEN_ENTRY_REG(i) = 0;

    WIFI_TXQ_CONF0_REG(0) &= ~BIT(30);
    WIFI_TXQ_CONF0_REG(1) &= ~BIT(30);
    WIFI_TXQ_CONF0_REG(2) &= ~BIT(30);
    WIFI_TXQ_CONF0_REG(3) &= ~BIT(30);
    WIFI_MAC_REG_0C98 |= BIT(2);
    WIFI_MAC_REG_0CBC |= BIT(31);
    WIFI_MAC_REG_0C88 |= BIT(1);
    WIFI_MAC_REG_0C88 |= BIT(0);
    WIFI_MAC_REG_02D4 = (WIFI_MAC_REG_02D4 & ~0xc0000000) | BIT(30);
    hal_he_set_bcast_ru(2045, 0, 0);
    {
        struct he_uora_param uora = { .eocw_min = 3, .eocw_max = 5 };

        hal_he_set_uora_parameter(&uora);
    }
    WIFI_MAC_REG_0400 |= BIT(17);
    WIFI_MAC_HE_BSS_CONF_REG(0) &= ~WIFI_MAC_HE_BSS_MULTI_BSSID_M;
    WIFI_MAC_HE_BSS_CONF_REG(0) &= ~WIFI_MAC_HE_BSS_CO_HOSTED_M;
    hal_he_clr_multi_bssid();
    hal_he_set_co_hosted_bss(false, 0);
}

void hal_he_set_ul_mu(bool ul_mu_disable, bool ul_mu_data_disable)
{
    if (ul_mu_disable)
        WIFI_MAC_HE_CONF_REG |= WIFI_MAC_HE_UL_MU_EN_M;
    else
        WIFI_MAC_HE_CONF_REG &= ~WIFI_MAC_HE_UL_MU_EN_M;

    if (ul_mu_data_disable)
        WIFI_MAC_HE_CONF_REG |= WIFI_MAC_HE_BIT30_M;
    else
        WIFI_MAC_HE_CONF_REG &= ~WIFI_MAC_HE_BIT30_M;
}

void hal_he_set_ac_muedca_param(uint32_t ac, uint32_t aifsn, uint32_t ecw_min, uint32_t ecw_max, uint8_t timer)
{
    WIFI_SET_FIELD(WIFI_MAC_MUEDCA_REG(ac & 3), WIFI_MAC_MUEDCA_AIFSN, aifsn);
    WIFI_SET_FIELD(WIFI_MAC_MUEDCA_REG(ac & 3), WIFI_MAC_MUEDCA_TIMER, timer);
}

void hal_he_reset_muedca_timer(uint8_t aci_bitmap)
{
    if (aci_bitmap & BIT(ESP_WIFI_ACI_VO)) {
        WIFI_MAC_MUEDCA_REG(3) |= WIFI_MAC_MUEDCA_TIMER_RESET_M;
        WIFI_MAC_MUEDCA_REG(3) &= ~WIFI_MAC_MUEDCA_TIMER_RESET_M;
    }

    if (aci_bitmap & BIT(ESP_WIFI_ACI_VI)) {
        WIFI_MAC_MUEDCA_REG(2) |= WIFI_MAC_MUEDCA_TIMER_RESET_M;
        WIFI_MAC_MUEDCA_REG(2) &= ~WIFI_MAC_MUEDCA_TIMER_RESET_M;
    }

    if (aci_bitmap & BIT(ESP_WIFI_ACI_BE)) {
        WIFI_MAC_MUEDCA_REG(1) |= WIFI_MAC_MUEDCA_TIMER_RESET_M;
        WIFI_MAC_MUEDCA_REG(1) &= ~WIFI_MAC_MUEDCA_TIMER_RESET_M;
    }

    if (aci_bitmap & BIT(ESP_WIFI_ACI_BK)) {
        WIFI_MAC_MUEDCA_REG(0) |= WIFI_MAC_MUEDCA_TIMER_RESET_M;
        WIFI_MAC_MUEDCA_REG(0) &= ~WIFI_MAC_MUEDCA_TIMER_RESET_M;
    }
}

void hal_he_disable_rts_threshold(void)
{
    WIFI_MAC_TXQ_REG_5330(0) |= WIFI_MAC_TXQ_RTS_THRESHOLD_DIS_M;
    WIFI_MAC_TXQ_REG_5330(1) |= WIFI_MAC_TXQ_RTS_THRESHOLD_DIS_M;
    WIFI_MAC_TXQ_REG_5330(2) |= WIFI_MAC_TXQ_RTS_THRESHOLD_DIS_M;
    WIFI_MAC_TXQ_REG_5330(3) |= WIFI_MAC_TXQ_RTS_THRESHOLD_DIS_M;
}

WIFI_IRAM_SECTION(8) void hal_he_set_tx_protection(uint32_t q, bool protection, uint32_t arg2, bool set_rts,
                                                    uint32_t rts_threshold)
{
    if (protection)
        WIFI_TXQ_CONF0_REG(q) |= WIFI_TXQ_CONF0_PROTECTION_M;
    else
        WIFI_TXQ_CONF0_REG(q) &= ~WIFI_TXQ_CONF0_PROTECTION_M;

    if (set_rts) {
        uint32_t rts = WIFI_MAC_TXQ_RTS_THRESHOLD_EN_M | (rts_threshold & WIFI_MAC_TXQ_RTS_THRESHOLD_M);

        WIFI_MAC_TXQ_REG_5330(q) = rts;
    }
}

void hal_mac_get_csi_filter(wifi_csi_acquire_config_t *config)
{
    config->enable = (WIFI_MAC_REG_0098 & WIFI_MAC_CSI_EN_M) != 0;
    config->acquire_csi_legacy = (WIFI_MAC_CSI_FILTER_REG & WIFI_MAC_CSI_FILTER_LEGACY_M) != 0;
    config->acquire_csi_ht20 = (WIFI_MAC_CSI_FILTER_REG & WIFI_MAC_CSI_FILTER_HT20_M) != 0;
    config->acquire_csi_ht40 = (WIFI_MAC_CSI_FILTER_REG & WIFI_MAC_CSI_FILTER_HT40_M) != 0;
    config->acquire_csi_su = (WIFI_MAC_CSI_FILTER_REG & WIFI_MAC_CSI_FILTER_SU_M) != 0;
    config->acquire_csi_mu = (WIFI_MAC_CSI_FILTER_REG & WIFI_MAC_CSI_FILTER_MU_M) != 0;
    config->acquire_csi_dcm = (WIFI_MAC_CSI_FILTER_REG & WIFI_MAC_CSI_FILTER_DCM_M) != 0;
    config->acquire_csi_beamformed = (WIFI_MAC_CSI_FILTER_REG & WIFI_MAC_CSI_FILTER_BEAMFORMED_M) != 0;
    config->acquire_csi_he_stbc = (WIFI_MAC_CSI_FILTER_REG & WIFI_MAC_CSI_FILTER_HE_STBC_M) != 0;
}

IRAM_SECTION(9) uint32_t hal_mac_interrupt_get_bsscolor(void)
{
    return WIFI_MAC_REG_0C34 & WIFI_MAC_BSS_COLOR_INT_M;
}

IRAM_SECTION(10) void hal_mac_interrupt_clr_bsscolor(void)
{
    WIFI_MAC_REG_0C38 |= WIFI_MAC_BSS_COLOR_INT_M;
}

void hal_mac_color_enable_collision_isr(void)
{
    WIFI_MAC_REG_0C2C |= WIFI_MAC_BSS_COLOR_INT_M;
}

void hal_mac_color_disable_collision_isr(void)
{
    WIFI_MAC_REG_0C2C &= ~WIFI_MAC_BSS_COLOR_INT_M;
}

uint64_t hal_mac_color_get_bitmap(void)
{
    return g_bss_color_buffered_bitmap;
}

uint64_t hal_mac_color_get_hw_bitmap(void)
{
    return (uint64_t)WIFI_MAC_COLOR_BITMAP_HI_REG << 32 | WIFI_MAC_COLOR_BITMAP_LO_REG;
}

void hal_mac_color_clr_bitmap(void)
{
    WIFI_MAC_REG_0048 |= WIFI_MAC_COLOR_BITMAP_CLR_M;
}

void hal_mac_set_csi_cbw(uint32_t cbw)
{
    uint8_t bw = cbw;

    if (bw <= 1) {
        WIFI_MAC_CSI_FILTER_REG &= ~WIFI_MAC_CSI_FILTER_BIT8_M;
    } else {
        WIFI_MAC_CSI_FILTER_REG |= WIFI_MAC_CSI_FILTER_BIT8_M;
        if (cbw == 2)
            WIFI_MAC_CSI_FILTER_REG &= ~WIFI_MAC_CSI_FILTER_BIT7_M;
        else
            WIFI_MAC_CSI_FILTER_REG |= WIFI_MAC_CSI_FILTER_BIT7_M;
    }
}

void hal_mac_set_csi_filter(const wifi_csi_acquire_config_t *config)
{
    if (config->enable) {
        WIFI_MAC_REG_0098 |= WIFI_MAC_CSI_EN_M;
        if (config->acquire_csi_legacy)
            WIFI_MAC_CSI_FILTER_REG |= WIFI_MAC_CSI_FILTER_LEGACY_M;
        else
            WIFI_MAC_CSI_FILTER_REG &= ~WIFI_MAC_CSI_FILTER_LEGACY_M;
        if (config->acquire_csi_ht20)
            WIFI_MAC_CSI_FILTER_REG |= WIFI_MAC_CSI_FILTER_HT20_M;
        else
            WIFI_MAC_CSI_FILTER_REG &= ~WIFI_MAC_CSI_FILTER_HT20_M;
        if (config->acquire_csi_ht40)
            WIFI_MAC_CSI_FILTER_REG |= WIFI_MAC_CSI_FILTER_HT40_M;
        else
            WIFI_MAC_CSI_FILTER_REG &= ~WIFI_MAC_CSI_FILTER_HT40_M;
        if (config->acquire_csi_su)
            WIFI_MAC_CSI_FILTER_REG |= WIFI_MAC_CSI_FILTER_SU_M;
        else
            WIFI_MAC_CSI_FILTER_REG &= ~WIFI_MAC_CSI_FILTER_SU_M;
        if (config->acquire_csi_mu)
            WIFI_MAC_CSI_FILTER_REG |= WIFI_MAC_CSI_FILTER_MU_M;
        else
            WIFI_MAC_CSI_FILTER_REG &= ~WIFI_MAC_CSI_FILTER_MU_M;
        if (config->acquire_csi_dcm)
            WIFI_MAC_CSI_FILTER_REG |= WIFI_MAC_CSI_FILTER_DCM_M;
        else
            WIFI_MAC_CSI_FILTER_REG &= ~WIFI_MAC_CSI_FILTER_DCM_M;
        if (config->acquire_csi_beamformed)
            WIFI_MAC_CSI_FILTER_REG |= WIFI_MAC_CSI_FILTER_BEAMFORMED_M;
        else
            WIFI_MAC_CSI_FILTER_REG &= ~WIFI_MAC_CSI_FILTER_BEAMFORMED_M;
        if (config->acquire_csi_he_stbc == 2)
            WIFI_MAC_CSI_FILTER_REG &= ~WIFI_MAC_CSI_FILTER_HE_STBC_M;
        else
            WIFI_MAC_CSI_FILTER_REG |= WIFI_MAC_CSI_FILTER_HE_STBC_M;
    } else {
        WIFI_MAC_REG_0098 &= ~WIFI_MAC_CSI_EN_M;
    }
}

void hal_he_set_bbrxhung_time(bool enable)
{
    if (!enable)
        WIFI_SET_FIELD(WIFI_MAC_REG_0C1C, WIFI_MAC_BBRXHUNG_TIME, 17);
    else
        WIFI_SET_FIELD(WIFI_MAC_REG_0C1C, WIFI_MAC_BBRXHUNG_TIME, 70);
}

uint32_t hal_he_get_bsr_acihigh_comp_method(void)
{
    return WIFI_REG_GET_FIELD(WIFI_MAC_HE_CTRL_REG, WIFI_MAC_HE_BSR_ACIHIGH_COMP_METHOD);
}

void hal_he_set_bsr_acihigh_comp_method(uint32_t value)
{
    WIFI_REG_SET_FIELD(WIFI_MAC_HE_CTRL_REG, WIFI_MAC_HE_BSR_ACIHIGH_COMP_METHOD, value);
}

uint32_t hal_he_get_rx_trigger_cnt(void)
{
    return WIFI_REG_GET_FIELD(WIFI_MAC_HE_RX_TRIGGER_CNT_REG, WIFI_MAC_RX_TRIGGER_CNT);
}

uint32_t hal_he_get_tb_qosnull_cnt(void)
{
    return WIFI_REG_GET_FIELD(WIFI_MAC_HE_TB_CNT_REG, WIFI_MAC_TB_QOSNULL_CNT);
}

uint32_t hal_he_get_tb_times_cnt(void)
{
    return WIFI_REG_GET_FIELD(WIFI_MAC_HE_TB_CNT_REG, WIFI_MAC_TB_TIMES_CNT);
}

uint8_t hal_ifc_get_bb_err_bitmap(void)
{
    uint8_t bitmap = 0;

    for (int i = 0; i < 4; i++) {
        if (WIFI_MAC_REG_00E8(i) & WIFI_MAC_BB_ERR_M)
            bitmap |= BIT(i);
    }

    return bitmap;
}
