#include <stdbool.h>
#include <stdint.h>

#include "pp_types.h"
#include "wifi_mac_reg.h"

extern struct lmac_txq *GetAccess(uint32_t queue);
extern uint32_t wifi_he_get_hetb_tid_bitmap(void);
extern int is_use_muedca(uint32_t queue);
extern void esp_test_tx_enab_statistics(uint32_t queue);

extern uint32_t complete_ena_tb_seqno;
extern uint32_t complete_ena_tb_final;
extern uint32_t complete_ena_tb_count;

struct phy_max_pwr {
    int8_t pwr;
    int8_t reserved;
};

static struct phy_max_pwr s_phy_get_max_pwr[43];

void hal_set_tx_pwr(uint32_t rate, int8_t pwr)
{
    s_phy_get_max_pwr[rate].pwr = pwr;
}

int8_t hal_get_tx_pwr(uint32_t rate)
{
    if (rate > 25)
        return s_phy_get_max_pwr[rate - 10].pwr;

    return s_phy_get_max_pwr[rate].pwr;
}

void hal_set_tx_min_pwr(uint32_t pwr)
{
    WIFI_SET_FIELD(WIFI_TX_MIN_PWR_REG, WIFI_TX_MIN_PWR, pwr);
}

int8_t hal_get_tx_min_pwr(void)
{
    return (WIFI_TX_MIN_PWR_REG >> WIFI_TX_MIN_PWR_S) | WIFI_TX_MIN_PWR_SIGN;
}

int mac_tx_set_plcp2(struct lmac_txq *txq)
{
    volatile uint32_t *plcp2 = &WIFI_TXQ_PLCP2_REG(txq->queue);

    if (txq->eb->txinfo->bits12 == 1)
        *plcp2 |= WIFI_TXQ_PLCP2_BIT4_M;
    else
        *plcp2 &= ~WIFI_TXQ_PLCP2_BIT4_M;

    return 0;
}

int mac_tx_set_duration2(struct lmac_txq *txq)
{
    return 0;
}

WIFI_IRAM_SECTION(33) int hal_mac_tx_config_edca(struct lmac_txq *txq)
{
    WIFI_SET_FIELD(WIFI_TXQ_CONF_REG(txq->queue), WIFI_TXQ_CONF_AIFS, txq->aifs);
    WIFI_SET_FIELD(WIFI_TXQ_CONF_REG(txq->queue), WIFI_TXQ_CONF_BACKOFF, txq->backoff);
    WIFI_SET_FIELD(WIFI_TXQ_CONF_REG(txq->queue), WIFI_TXQ_CONF_IFIDX, txq->eb->txinfo->ifidx);

    return 0;
}

WIFI_IRAM_SECTION(34) void hal_mac_txq_enable(uint32_t queue)
{
    WIFI_TXQ_PLCP0_REG(queue) |= WIFI_TXQ_PLCP0_START_M;

    struct lmac_txq *txq = GetAccess(queue);
    struct esf_buf *eb = txq->eb;

    txq->muedca = 0;
    if (eb->txinfo->format == PP_TXINFO_FORMAT_HE_TB &&
        ((wifi_he_get_hetb_tid_bitmap() >> eb->txinfo->tid) & 1)) {
        complete_ena_tb_seqno = eb->seqno;
        complete_ena_tb_final = txq->tb_final;
        complete_ena_tb_count = eb->ampdu_count;
        txq->muedca = is_use_muedca(queue) & 1;
    }
    esp_test_tx_enab_statistics(queue);
}

void hal_mac_txq_disable(int queue)
{
    WIFI_TXQ_PLCP0_REG(queue) &= ~WIFI_TXQ_PLCP0_START_M;
}

WIFI_IRAM_SECTION(35) int hal_mac_tx_get_blockack(uint32_t queue, struct hal_mac_tx_blockack *ba)
{
    uint32_t info = WIFI_TXQ_BA_INFO_REG(queue);

    ba->tid = (info >> WIFI_TXQ_BA_INFO_TID_S) & 0xf;
    ba->ssn = (info & WIFI_TXQ_BA_INFO_SSN_M) >> WIFI_TXQ_BA_INFO_SSN_S;
    ba->bitmap1 = WIFI_TXQ_BA_BITMAP1_REG(queue);
    ba->bitmap0 = WIFI_TXQ_BA_BITMAP0_REG(queue);

    return 0;
}

WIFI_IRAM_SECTION(36) void hal_mac_fill_hwtxop(struct esf_buf *eb, int txop, int index)
{
    volatile uint32_t *entry = &WIFI_TXOP_ENTRY_REG(txop, index);

    *entry = (*entry & ~WIFI_TXOP_ENTRY_DESC_M) | ((uint32_t)eb->desc & WIFI_TXOP_ENTRY_DESC_M);
    *entry = (*entry & WIFI_TXOP_ENTRY_DESC_M) | (*eb->desc->buf << WIFI_TXOP_ENTRY_FC_S);
}

WIFI_IRAM_SECTION(38) bool hal_mac_tx_is_cbw40(uint32_t queue)
{
    return ((WIFI_TXQ_PMD_REG(queue) >> WIFI_TXQ_PMD_CBW_S) & 3) != 0;
}

WIFI_IRAM_SECTION(41) int hal_mac_clr_txq_state(enum hal_txq_state_kind kind, uint32_t queue)
{
    switch (kind) {
    case HAL_TXQ_STATE_ERROR:
        WIFI_TXQ_ERROR_CLR_REG = 1 << queue;
        break;

    case HAL_TXQ_STATE_ERROR_HIGH:
        WIFI_TXQ_ERROR_CLR_REG = 1 << (queue + WIFI_TXQ_ERROR_HIGH_S);
        break;

    case HAL_TXQ_STATE_COMPLETE:
        WIFI_TXQ_COMPLETE_CLR_REG |= 1 << queue;
        break;
    }

    return 0;
}

void hal_attenna_init(void)
{
    for (int queue = 0; queue < WIFI_TXQ_SLOTS; queue++)
        WIFI_TXQ_PLCP2_REG(queue) &= ~WIFI_TXQ_PLCP2_ANT_M;

    for (int queue = 0; queue < WIFI_TXQ_SLOTS; queue++) {
        WIFI_TXQ_PLCP2_REG(queue) &= ~WIFI_TXQ_PLCP2_BIT3_M;
        WIFI_TXQ_PLCP2_REG(queue) |= WIFI_TXQ_PLCP2_BIT5_M;
        WIFI_TXQ_PLCP2_REG(queue) &= ~WIFI_TXQ_PLCP2_BIT4_M;
    }

    WIFI_ANT_CONF_REG &= ~WIFI_ANT_CONF_ANT_M;
    WIFI_ANT_CONF_REG |= WIFI_ANT_CONF_BIT5_M;
}

void hal_mac_rate_autoack_init(void)
{
}
