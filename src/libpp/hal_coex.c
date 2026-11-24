#include <stdbool.h>
#include <stdint.h>

#include "pp_api.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"
#include "wifi_osi.h"
#include "wifi_pwr_reg.h"

void hal_set_tb_pti(uint8_t pti0, uint8_t pti1, uint8_t pti2, uint8_t pti3, uint8_t pti4, uint8_t pti5,
                    uint8_t pti6);
void hal_set_beamf_pti(uint8_t pti0, uint8_t pti1, uint8_t pti2);
void hal_set_beamf_mt_pti(uint8_t pti0, uint8_t pti1);

void hal_coex_pti_init(void)
{
    WIFI_MAC_COEX_PTI_CONF_REG |= WIFI_MAC_COEX_PTI_BIT5_M;
}

void hal_set_rx_beacon_pti(uint32_t pti, uint32_t timer_pti)
{
    WIFI_REG_SET_FIELD(WIFI_PWR_REG_0A4, WIFI_PWR_RX_BEACON_PTI, pti);
    WIFI_REG_SET_FIELD(WIFI_PWR_REG_0A0, WIFI_PWR_TIMER_PTI, timer_pti);
}

void hal_set_rx_beacon_time(uint32_t timeout, uint32_t time)
{
    WIFI_REG_SET_FIELD(WIFI_PWR_REG_04C, WIFI_PWR_MAC_MODEM_BEACON_MISS_TIMEOUT, timeout);
    WIFI_REG_SET_FIELD(WIFI_PWR_REG_098, WIFI_PWR_RX_BEACON_TIME, time >> 8);
}

WIFI_RX_IRAM_SECTION(2) void hal_clear_rx_beacon_pti(void)
{
    WIFI_PWR_PTI_CLR_REG |= WIFI_PWR_RX_BEACON_PTI_CLR_M;
}

WIFI_EXTRA_IRAM_SECTION(3) void hal_set_tx_pti(uint32_t q, uint8_t pti, uint8_t pti12, uint8_t pti8, uint8_t pti4,
                                               uint8_t pti16, uint8_t pti20)
{
    WIFI_SET_FIELD(WIFI_TXQ_CONF_REG(q), WIFI_TXQ_CONF_PTI, pti);
    WIFI_SET_FIELD(WIFI_TXQ_PTI_REG(q), WIFI_TXQ_PTI_BITS12, pti12);
    WIFI_SET_FIELD(WIFI_TXQ_PTI_REG(q), WIFI_TXQ_PTI_BITS8, pti8);
    WIFI_SET_FIELD(WIFI_TXQ_PTI_REG(q), WIFI_TXQ_PTI_BITS4, pti4);
    WIFI_SET_FIELD(WIFI_TXQ_PTI_REG(q), WIFI_TXQ_PTI_BITS16, pti16);
    WIFI_SET_FIELD(WIFI_TXQ_PTI_REG(q), WIFI_TXQ_PTI_BITS20, pti20);
}

void hal_set_rx_active_pti(uint32_t pti)
{
    WIFI_REG_SET_FIELD(WIFI_MAC_RX_PTI_REG, WIFI_MAC_RX_ACTIVE_PTI, pti);
}

void hal_set_rx_ack_pti(uint32_t pti)
{
    WIFI_REG_SET_FIELD(WIFI_MAC_RX_PTI_REG, WIFI_MAC_RX_ACK_PTI, pti);
}

void hal_set_wifi_default_pti(uint32_t pti)
{
    WIFI_REG_SET_FIELD(WIFI_MAC_COEX_PTI_CONF_REG, WIFI_MAC_DEFAULT_PTI, pti);
}

void hal_set_tb_pti(uint8_t pti0, uint8_t pti1, uint8_t pti2, uint8_t pti3, uint8_t pti4, uint8_t pti5,
                    uint8_t pti6)
{
    WIFI_SET_FIELD(WIFI_MAC_AX_PTI0_REG, WIFI_MAC_AX_PTI0_BITS24, pti0);
    WIFI_SET_FIELD(WIFI_MAC_AX_PTI0_REG, WIFI_MAC_AX_PTI0_BITS20, pti1);
    WIFI_SET_FIELD(WIFI_MAC_AX_PTI0_REG, WIFI_MAC_AX_PTI0_BITS16, pti2);
    WIFI_SET_FIELD(WIFI_MAC_AX_PTI0_REG, WIFI_MAC_AX_PTI0_BITS12, pti3);
    WIFI_SET_FIELD(WIFI_MAC_AX_PTI0_REG, WIFI_MAC_AX_PTI0_BITS8, pti5);
    WIFI_SET_FIELD(WIFI_MAC_AX_PTI0_REG, WIFI_MAC_AX_PTI0_BITS4, pti6);
    WIFI_SET_FIELD(WIFI_MAC_AX_PTI0_REG, WIFI_MAC_AX_PTI0_BITS0, pti4);
}

void hal_set_beamf_pti(uint8_t pti0, uint8_t pti1, uint8_t pti2)
{
    WIFI_SET_FIELD(WIFI_MAC_AX_PTI0_REG, WIFI_MAC_AX_PTI0_BEAMF, pti0);
    WIFI_SET_FIELD(WIFI_MAC_AX_PTI1_REG, WIFI_MAC_AX_PTI1_BEAMF_BITS4, pti1);
    WIFI_SET_FIELD(WIFI_MAC_AX_PTI1_REG, WIFI_MAC_AX_PTI1_BEAMF_BITS0, pti2);
}

void hal_set_beamf_mt_pti(uint8_t pti0, uint8_t pti1)
{
    WIFI_SET_FIELD(WIFI_MAC_AX_PTI1_REG, WIFI_MAC_AX_PTI1_BEAMF_MT_BITS8, pti1);
    WIFI_SET_FIELD(WIFI_MAC_AX_PTI1_REG, WIFI_MAC_AX_PTI1_BEAMF_MT_BITS12, pti0);
}

void hal_set_ofdma_sequence_pti(void)
{
    uint8_t pti[12];

    g_osi_funcs_p->_coex_pti_get(1, &pti[0]);
    g_osi_funcs_p->_coex_pti_get(3, &pti[1]);
    g_osi_funcs_p->_coex_pti_get(3, &pti[2]);
    g_osi_funcs_p->_coex_pti_get(3, &pti[3]);
    g_osi_funcs_p->_coex_pti_get(1, &pti[4]);
    g_osi_funcs_p->_coex_pti_get(1, &pti[5]);
    g_osi_funcs_p->_coex_pti_get(1, &pti[6]);
    g_osi_funcs_p->_coex_pti_get(1, &pti[7]);
    g_osi_funcs_p->_coex_pti_get(3, &pti[8]);
    g_osi_funcs_p->_coex_pti_get(3, &pti[9]);
    g_osi_funcs_p->_coex_pti_get(10, &pti[10]);
    g_osi_funcs_p->_coex_pti_get(10, &pti[11]);

    hal_set_tb_pti(pti[0], pti[1], pti[2], pti[3], pti[4], pti[5], pti[6]);
    hal_set_beamf_pti(pti[7], pti[8], pti[9]);
    hal_set_beamf_mt_pti(pti[10], pti[11]);

    WIFI_LOGI(4, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0), "11ax coex: WDEVAX_PTI0(0x%08x), WDEVAX_PTI1(0x%08x).\n",
              WIFI_MAC_AX_PTI0_REG, WIFI_MAC_AX_PTI1_REG);
}

void hal_set_itwt_pti(uint32_t enable, uint32_t pti)
{
    WIFI_REG_SET_FIELD(WIFI_PWR_REG_09C, WIFI_PWR_ITWT_BITS0, !enable);
    WIFI_REG_SET_FIELD(WIFI_PWR_REG_0A0, WIFI_PWR_TIMER_PTI, pti);
}

void hal_clr_itwt_pti(uint32_t timer)
{
    WIFI_PWR_PTI_CLR_REG |= BIT(timer);
}
