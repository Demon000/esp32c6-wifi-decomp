#include <stdbool.h>
#include <stdint.h>

#include "wifi_log.h"
#include "wifi_mac_reg.h"
#include "wifi_osi.h"
#include "wifi_pwr_reg.h"

#define HE_TXQ_NUM 8
#define HE_RATE_MCS0 16
#define HE_RATE_MCS_COUNT 10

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

uint16_t hal_he_get_multi_bssid(void)
{
    if (!(WIFI_MAC_HE_BSS_CONF_REG(0) & WIFI_MAC_HE_BSS_MULTI_BSSID_M))
        return 0xffff;

    return WIFI_MAC_HE_BSS_CONF_REG(0) & WIFI_MAC_HE_BSS_TRANSMITTED_BSSID_M;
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

uint32_t hal_he_get_aid(void)
{
    return WIFI_REG_GET_FIELD(WIFI_MAC_HE_AID_REG, WIFI_MAC_HE_AID);
}

void hal_he_set_tid_bitmap(uint8_t tid)
{
    uint8_t bitmap = 1 << tid | WIFI_MAC_TID_BITMAP_REG >> WIFI_MAC_TID_BITMAP_S;

    WIFI_MAC_TID_BITMAP_REG = (WIFI_MAC_TID_BITMAP_REG & ~WIFI_MAC_TID_BITMAP_M) | bitmap << WIFI_MAC_TID_BITMAP_S;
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

void hal_init_tb_tx(void)
{
    WIFI_MAC_REG_0DF8 &= ~0x00008000;
    WIFI_MAC_REG_0DF8 &= ~0x00004000;
}

void hal_he_disable_rts_threshold(void)
{
    WIFI_MAC_TXQ_REG_5330(0) |= WIFI_MAC_TXQ_RTS_THRESHOLD_DIS_M;
    WIFI_MAC_TXQ_REG_5330(1) |= WIFI_MAC_TXQ_RTS_THRESHOLD_DIS_M;
    WIFI_MAC_TXQ_REG_5330(2) |= WIFI_MAC_TXQ_RTS_THRESHOLD_DIS_M;
    WIFI_MAC_TXQ_REG_5330(3) |= WIFI_MAC_TXQ_RTS_THRESHOLD_DIS_M;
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

void hal_mac_color_clr_bitmap(void)
{
    WIFI_MAC_REG_0048 |= WIFI_MAC_COLOR_BITMAP_CLR_M;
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