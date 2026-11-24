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

WIFI_IRAM_SECTION(33) int hal_mac_tx_config_edca(struct lmac_txq *txq)
{
    WIFI_SET_FIELD(WIFI_TXQ_CONF_REG(txq->queue), WIFI_TXQ_CONF_AIFS, txq->aifs);
    WIFI_SET_FIELD(WIFI_TXQ_CONF_REG(txq->queue), WIFI_TXQ_CONF_BACKOFF, txq->backoff);
    WIFI_SET_FIELD(WIFI_TXQ_CONF_REG(txq->queue), WIFI_TXQ_CONF_HE, txq->frame->info->he);

    return 0;
}

WIFI_IRAM_SECTION(34) void hal_mac_txq_enable(uint32_t queue)
{
    WIFI_TXQ_PLCP0_REG(queue) |= WIFI_TXQ_PLCP0_START_M;

    struct lmac_txq *txq = GetAccess(queue);
    struct pp_frame *frame = txq->frame;

    txq->muedca = 0;
    if (frame->info->format == PP_FRAME_FORMAT_HE_TB &&
        ((wifi_he_get_hetb_tid_bitmap() >> frame->info->tid) & 1)) {
        complete_ena_tb_seqno = frame->seqno;
        complete_ena_tb_final = txq->tb_final;
        complete_ena_tb_count = frame->tb_count;
        txq->muedca = is_use_muedca(queue) & 1;
    }
    esp_test_tx_enab_statistics(queue);
}

void hal_mac_txq_disable(int queue)
{
    WIFI_TXQ_PLCP0_REG(queue) &= ~WIFI_TXQ_PLCP0_START_M;
}
