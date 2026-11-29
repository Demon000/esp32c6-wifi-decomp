#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "ieee80211.h"
#include "lmac_types.h"
#include "pp_api.h"
#include "pp_types.h"
#include "wdev_types.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"
#include "wifi_osi.h"

/* States of lmac_txq.state. */
#define LMAC_TXQ_IDLE 0
#define LMAC_TXQ_TXOP 2
#define LMAC_TXQ_DONE 5

/* lmac_txq.txop_index when the queue holds no hardware TXOP queue. */
#define LMAC_TXOP_QUEUE_NONE 3
#define LMAC_TXOP_QUEUE_NUM 3

#define WIFI_ASSERT(cond, line) wifi_assert((cond), "lmac.c", __FUNCTION__, (line))

extern void wifi_assert(bool expr, const char *file, const char *func, int line) __attribute__((weak));
extern bool is_use_muedca(uint8_t ac);
extern void rx11AXRate2AMPDULimit_update(uint32_t ac, uint32_t txop);
extern void RC_SetBasicRate(uint16_t rate, uint32_t arg1);
extern void rcAttach(void);
extern uint32_t hal_now(void);
extern void ppProcessLifeTime(struct esf_buf *eb, uint32_t now, uint32_t *lifetime);
extern void ppEnqueueRxq(struct esf_buf *eb);
void lmacDiscardMSDU(struct lmac_txq *txq, struct esf_buf *eb, uint8_t reason, bool next);
extern void ets_delay_us(uint32_t us);
extern void hal_mac_tx_set_cca(uint32_t cca);
extern bool hal_mac_is_txq_valid(uint8_t ac);
extern void hal_mac_set_txq_invalid(uint8_t ac);
extern void hal_mac_txq_disable(uint8_t ac);
extern void hal_mac_tx_clr_mplen(struct esf_buf *eb, uint8_t ac);
extern void esp_test_tx_count_timeout(uint8_t ac);
extern void esp_test_tx_count_collision(uint8_t ac);
void lmacProcessCollision(uint8_t ac);
void lmacDisableTransmit(uint8_t ac);
void lmacStopTransmit(uint8_t ac);
uint8_t lmacProcessTxopQComplete(struct lmac_txq *txq, uint8_t queue);
void lmacEndFrameExchangeSequence(struct lmac_txq *txq, bool next, bool retry);
void lmacProcessShortRetryFail(struct lmac_txq *txq, bool arg1, bool arg2, uint32_t tx_eb);
void lmacProcessLongRetryFail(struct lmac_txq *txq, bool arg1, uint32_t tx_eb);
void lmacProcessAckTimeout(uint8_t ac, uint32_t arg1);
void lmacProcessCtsTimeout(uint8_t ac, uint32_t arg1);
extern void lmacReleaseTxopQueue(uint8_t ac);
extern void ppProcTxCallback(struct esf_buf *eb, uint32_t arg1);
extern void ppEnqueueTxDone(struct esf_buf *eb);
extern void ppProcTxDone(uint32_t arg0);
extern void ppProcessTxQ(uint8_t ac);
extern struct esf_buf *ppDequeueTxQ(uint8_t ac);
extern bool trc_isTxAmpduOperational(struct trc *trc);
extern void ppRegressAmpdu(struct esf_buf *eb, uint32_t arg1);
extern void ppRecycleAmpdu(struct esf_buf *eb, uint32_t arg);
extern void ppRecordBarRRC(uint8_t ac, uint8_t count);
extern void ppResortTxAMPDU(uint8_t ac);
extern void ppFillAMPDUBar(uint8_t tid, const uint8_t *addr1, const uint8_t *addr2, uint16_t seqno);
extern void ppReSendBar(uint8_t tid, uint8_t ac);
extern void lmac_record_txtime(struct esf_buf *eb);
extern void rcGetRate(struct trc *trc, struct esf_tx_info *txinfo);
extern int ppRemoveHTC(struct esf_buf *eb);
void lmacTxFrame(struct esf_buf *eb, uint8_t ac);
extern bool is_off_channel(void);
extern bool ic_interface_enabled(uint32_t ifidx);
extern uint16_t ppCalTxopDur(struct esf_buf *eb, uint16_t txop_limit);
extern int hal_mac_tx_config_timeout(struct lmac_txq *txq, int timeout);
extern int hal_mac_tx_set_ppdu(struct lmac_txq *txq, struct tx_rx_cxt *cxt);
bool lmacRequestTxopQueue(uint8_t ac);
extern uint32_t hal_random(void);
extern int hal_mac_tx_config_edca(struct lmac_txq *txq);
extern void hal_mac_txq_enable(uint32_t queue);
extern void wifi_gpio_debug(int event, int level);
extern void wDev_ftm_set_t1t4(struct esf_buf *eb);
extern int hal_mac_get_txq_complete(struct lmac_txq *txq, uint8_t queue, struct hal_txq_complete *complete,
                                    struct hal_txq_end *end);
extern void esp_test_tx_tb_complete(uint8_t aci, const struct hal_txq_complete *complete,
                                    const struct hal_txq_end *end);
void lmacProcessTxSuccess(uint8_t ac, uint8_t ack_rssi);
void lmacProcessTxRtsError(uint8_t ac, uint32_t match, uint8_t error, uint32_t arg);
void lmacProcessTxError(uint8_t ac, uint32_t status, uint32_t arg);
void lmacProcessTBSuccess(uint32_t ac, uint8_t ack_rssi);
extern bool rcReachRetryLimit(struct esf_tx_info *txinfo);
extern void esp_test_tx_count_retry(uint32_t aci, bool tb, uint32_t count);
extern bool hal_mac_tx_is_cbw40(uint32_t queue);
extern void ppTxqUpdateBitmap(uint8_t q, uint16_t ssn, uint32_t word28, uint32_t word24, uint8_t count);

extern bool offchan_tx_progress_in;
extern uint8_t g_mesh_is_started;
extern struct esf_buf *our_tx_eb;
extern struct esf_buf *our_wait_eb;
extern struct tx_rx_cxt *pTxRx;
extern struct wifi_menuconfig g_wifi_menuconfig;

void lmacTxDone(struct esf_buf *eb, bool next);
void lmacRecycleMPDU(struct lmac_txq *txq, struct esf_buf *eb, bool next);
int hal_mac_get_txq_pmd(uint32_t queue, struct hal_txq_pmd *pmd);
static void lmacDebugTxDrop(struct esf_buf *eb);

bool g_txop_queue_status[LMAC_TXOP_QUEUE_NUM] = {true, true, true};

struct lmac_conf_mib lmacConfMib = {
    .half24 = 0x100,
    .long_ampdu = 1,
    .short_ampdu = 1,
};

uint8_t txopstart_index = 5;

void lmacRetryTxFrame(struct lmac_txq *txq, bool keep);
bool lmacMSDUAged(struct esf_buf *eb);

static bool __attribute__((noinline)) offchan_in_progress(void)
{
    return offchan_tx_progress_in;
}

bool lmacIsIdle(uint8_t ac)
{
    return our_instances[ac].state == LMAC_TXQ_IDLE;
}

struct esf_buf *lmacGetTxFrame(uint8_t ac)
{
    struct lmac_txq *txq = our_instances;

    txq += ac;
    if (txq->state == LMAC_TXQ_IDLE)
        return NULL;

    return txq->eb;
}

bool lmacReachShortLimit(uint32_t count)
{
    return count >= lmacConfMib.short_retry_limit;
}

bool lmacReachLongLimit(uint32_t count)
{
    return count >= lmacConfMib.long_retry_limit;
}

bool lmacIsLongFrame(struct esf_buf *eb)
{
    struct esf_tx_info *txinfo = eb->txinfo;
    int len = eb->payload_len + eb->prefix_len;

    if ((txinfo->flags & PP_TXINFO_FLAG_HE) && txinfo->rts_threshold)
        return (int)txinfo->rts_threshold < len;

    return lmacConfMib.rts_threshold < len;
}

WIFI_IRAM_SECTION(2) void lmacProcessLongFrameSuccess(struct lmac_txq *txq)
{
    if ((txq->eb->txinfo->flags & PP_TXINFO_FLAG_HE) && is_use_muedca(txq->queue))
        txq->cw = txq->mu_ecw_min;
    else
        txq->cw = txq->cwmin;
    txq->long_retry = 0;
}

WIFI_IRAM_SECTION(3) void lmacProcessShortFrameSuccess(struct lmac_txq *txq)
{
    if ((txq->eb->txinfo->flags & PP_TXINFO_FLAG_HE) && is_use_muedca(txq->queue))
        txq->cw = txq->mu_ecw_min;
    else
        txq->cw = txq->cwmin;
    txq->short_retry = 0;
}

bool lmacRequestTxopQueue(uint8_t ac)
{
    struct lmac_txq *txq = &our_instances[ac];

    for (uint8_t i = 0; i < LMAC_TXOP_QUEUE_NUM; i++) {
        if (g_txop_queue_status[i]) {
            g_txop_queue_status[i] = false;
            txq->txop_index = i;
            return true;
        }
    }

    return false;
}

void lmacReleaseTxopQueue(uint8_t ac)
{
    struct lmac_txq *txq = our_instances;

    txq += ac;
    g_txop_queue_status[txq->txop_index] = 1;
    txq->txop_index = LMAC_TXOP_QUEUE_NONE;
}

WIFI_EXTRA_IRAM_SECTION(4) void lmacSetTxFrame(struct lmac_txq *txq, bool wait)
{
    struct esf_buf *eb;
    struct esf_tx_info *txinfo;
    uint32_t flags;
    uint8_t ac;
    uint32_t now;
    uint32_t remaining;
    uint32_t timeout;

    if (wait)
        eb = our_wait_eb;
    else
        eb = txq->eb;

    txinfo = eb->txinfo;
    ac = txinfo->ac;
    flags = txinfo->flags;
    if (!(flags & PP_TXINFO_FLAG_AMPDU)) {
        if (flags & BIT(7)) {
            txq->txop_count = 0;
            if (!(flags & BIT(6))) {
                struct esf_buf *next;

                for (next = eb->next; next; next = next->next)
                    txq->txop_count++;
            }
        } else if (!txq->byte13 && !txq->byte15 && txq->txop_limit && !txq->txop_count && !pTxRx->ac[ac].blocked &&
                   (flags & (PP_TXINFO_FLAG_BIT30 | PP_TXINFO_FLAG_AMPDU | PP_TXINFO_FLAG_BIT19)) !=
                       PP_TXINFO_FLAG_AMPDU &&
                   !(flags & PP_TXINFO_FLAG_HE) &&
                   !(flags &
                     (PP_TXINFO_FLAG_BIT24 | PP_TXINFO_FLAG_BIT18 | PP_TXINFO_FLAG_BIT10 | PP_TXINFO_FLAG_BIT1)) &&
                   (txinfo->flags & BIT(3)) && !(txinfo->flags & BIT(7)) && eb->trc && eb->trc->byte134 == 1 &&
                   lmacRequestTxopQueue(txinfo->lmac_ac)) {
            txq->txop_count = ppCalTxopDur(eb, txq->txop_limit);
            if (txq->txop_count)
                eb->txinfo->flags |= PP_TXINFO_FLAG_PROTECTION;
            else
                lmacReleaseTxopQueue(eb->txinfo->lmac_ac);
        }
    }

    txinfo = eb->txinfo;
    if (lmacConfMib.plcp46) {
        if (lmacConfMib.plcp45) {
            if (txinfo->rate >= 4 && txinfo->rate <= 7)
                txinfo->rate -= 4;
        } else {
            if (txinfo->rate >= 1 && txinfo->rate <= 3)
                txinfo->rate += 4;
        }
    }

    now = WIFI_MAC_REG(0x600ad000);
    if (g_mesh_is_started) {
        timeout = lmacConfMib.word8;
        remaining = timeout - ((now - txinfo->timestamp) >> 10);
        if (remaining <= timeout) {
            timeout = remaining;
            if (!timeout)
                timeout = 1;
        }
    } else {
        uint32_t lifetime;

        if (txinfo->flags & PP_TXINFO_FLAG_AMPDU)
            lifetime = lmacConfMib.word0;
        else
            lifetime = lmacConfMib.word8;
        lifetime <<= 10;
        ppProcessLifeTime(eb, now, &lifetime);
        remaining = lifetime - now + eb->txinfo->timestamp;
        timeout = 10;
        if (remaining < lifetime) {
            timeout = remaining >> 10;
            if (!timeout)
                timeout = 1;
        }
    }

    hal_mac_tx_config_timeout(txq, timeout);
    hal_mac_tx_set_ppdu(txq, pTxRx);
}

void lmacSetAcParam(uint32_t ac, uint8_t aifs, uint8_t cwmin, uint8_t cwmax, uint32_t txop)
{
    struct lmac_txq *txq = &our_instances[ac];

    txq->aifs = aifs;
    txq->cwmin = cwmin;
    txq->cwmax = cwmax;
    if (txq->cw > cwmax)
        txq->cw = cwmax;
    else if (txq->cw < cwmin)
        txq->cw = cwmin;
    our_instances[ac].txop_limit = txop;
    rx11AXRate2AMPDULimit_update(ac, txop);
}

void lmacSetMuEDCAParam(uint32_t ac, uint32_t aifsn, uint32_t ecw_min, uint32_t ecw_max, uint32_t timer)
{
    struct lmac_txq *txq = our_instances;

    txq += ac;
    txq->mu_aifsn = aifsn;
    txq->mu_ecw_min = ecw_min;
    txq->mu_ecw_max = ecw_max;
    txq->mu_timer = timer;
}

void lmacInitAc(uint32_t ac, uint8_t aifs, uint8_t cwmin, uint8_t cwmax, uint16_t txop)
{
    struct lmac_txq *txq = &our_instances[ac];

    txq->queue = ac;
    txq->aifs = aifs;
    txq->cwmin = cwmin;
    txq->cwmax = cwmax;
    txq->cw = cwmin;
    txq->txop_limit = txop;
    txq->short_retry = 0;
    txq->long_retry = 0;
    txq->state = LMAC_TXQ_IDLE;
    txq->word32 = 0;
    txq->word36 = 0;
    txq->txop_count = 0;
    txq->txop_index = LMAC_TXOP_QUEUE_NONE;
    txq->mu_aifsn = aifs;
    txq->mu_ecw_min = cwmin;
    txq->mu_ecw_max = cwmax;
    txq->mu_timer = 0;
    rx11AXRate2AMPDULimit_update(ac, txop);
}

void lmacInit(void)
{
    lmacConfMib.half28 = 9;
    lmacConfMib.word0 = 1536;
    lmacConfMib.word4 = 1024;
    lmacConfMib.word8 = 1024;
    lmacConfMib.word12 = 512;
    lmacConfMib.word16 = 512;
    lmacConfMib.long_retry_limit = 32;
    lmacConfMib.short_retry_limit = 32;
    lmacConfMib.rts_threshold = 2346;
    lmacConfMib.half24 = 256;
    lmacConfMib.basic_rate = 0x015f;
    lmacConfMib.half38 = 0x0fff;
    lmacInitAc(2, 3, 4, 10, 0);
    lmacInitAc(3, 7, 4, 10, 0);
    lmacInitAc(1, 2, 3, 4, 3008);
    lmacInitAc(0, 2, 2, 3, 1504);
    lmacInitAc(4, 1, 0, 0, 0);
    RC_SetBasicRate(lmacConfMib.basic_rate, 1);
    rcAttach();
}

uint8_t lmacProcessTxopQComplete(struct lmac_txq *txq, uint8_t queue)
{
    struct hal_txq_pmd pmd = {0};
    struct esf_buf *eb;
    uint32_t ac;
    uint32_t count;

    hal_mac_get_txq_pmd(queue, &pmd);
    eb = txq->eb;
    count = pmd.bits28;
    ac = eb->txinfo->ac;
    if (count) {
        struct esf_buf *next = eb->next;

        eb->txinfo->ack_rssi = 127;
        lmacRecycleMPDU(txq, eb, false);
        for (uint8_t i = 1; i < count; i++) {
            struct esf_buf *remaining;

            WIFI_ASSERT(true, 554);
            remaining = next->next;
            next->txinfo->ack_rssi = 127;
            lmacRecycleMPDU(txq, next, false);
            next = remaining;
        }
        txq->eb = next;
    }
    WIFI_ASSERT(txq->eb != NULL, 562);
    eb = txq->eb;
    if (!(eb->txinfo->flags & BIT(7))) {
        if (count < txq->txop_count) {
            struct esf_buf *remaining = eb->next;
            struct esf_buf *last;
            struct tx_rx_ac *pending;

            eb->next = NULL;
            WIFI_ASSERT(remaining != NULL, 567);
            last = remaining;
            while (last->next)
                last = last->next;
            pending = &pTxRx->ac[ac];
            last->next = pending->pending_head;
            if (!last->next)
                pending->pending_tail = &last->next;
            pTxRx->ac[ac].pending_head = remaining;
        }
        lmacReleaseTxopQueue(txq->eb->txinfo->lmac_ac);
        txq->txop_count = 0;
    }
    return count;
}

void lmacProcessTxopSuccess(uint32_t ac, uint8_t ack_rssi)
{
    struct lmac_txq *txq;
    uint32_t flags;

    if (ac == 10)
        ac = our_tx_eb->txinfo->lmac_ac;

    WIFI_ASSERT(ac < LMAC_TXQ_NUM, 635);
    txq = &our_instances[ac];
    WIFI_ASSERT(txq->state == LMAC_TXQ_TXOP, 638);
    WIFI_ASSERT(1, 639);
    WIFI_ASSERT(our_tx_eb != NULL, 640);
    flags = our_tx_eb->txinfo->flags;
    if ((flags & (PP_TXINFO_FLAG_BIT1 | PP_TXINFO_FLAG_BIT10)) ||
        (flags & (PP_TXINFO_FLAG_BIT30 | PP_TXINFO_FLAG_AMPDU | PP_TXINFO_FLAG_BIT19)) == PP_TXINFO_FLAG_AMPDU) {
        if (lmacIsLongFrame(our_tx_eb))
            lmacProcessLongFrameSuccess(txq);
        else
            lmacProcessShortFrameSuccess(txq);
        our_tx_eb->txinfo->ack_rssi = 127;
    } else {
        if (!(flags & PP_TXINFO_FLAG_PROTECTION)) {
            lmacProcessShortFrameSuccess(txq);
            our_tx_eb->txinfo->ack_rssi = ack_rssi;
        } else {
            lmacProcessShortFrameSuccess(txq);
            lmacProcessLongFrameSuccess(txq);
            our_tx_eb->txinfo->ack_rssi = ack_rssi;
        }
    }

    txq->state = LMAC_TXQ_DONE;
}

WIFI_IRAM_SECTION(5) void lmacProcessTBSuccess(uint32_t ac, uint8_t ack_rssi)
{
    struct lmac_txq *txq;

    WIFI_ASSERT(ac < 4, 669);
    txq = &our_instances[ac];
    txq->state = LMAC_TXQ_DONE;
    lmacEndFrameExchangeSequence(txq, true, false);
}

WIFI_EXTRA_IRAM_SECTION(6) void lmacProcessTxSuccess(uint8_t ac, uint8_t ack_rssi)
{
    struct lmac_txq *txq;
    uint32_t flags;

    WIFI_ASSERT(ac < LMAC_TXQ_NUM, 684);
    txq = &our_instances[ac];
    if (txq->txop_index < LMAC_TXOP_QUEUE_NONE)
        lmacProcessTxopQComplete(txq, ac);

    flags = txq->eb->txinfo->flags;
    if ((flags & (PP_TXINFO_FLAG_BIT1 | PP_TXINFO_FLAG_BIT10)) ||
        (flags & (PP_TXINFO_FLAG_BIT30 | PP_TXINFO_FLAG_AMPDU | PP_TXINFO_FLAG_BIT19)) == PP_TXINFO_FLAG_AMPDU) {
        if (lmacIsLongFrame(txq->eb))
            lmacProcessLongFrameSuccess(txq);
        else
            lmacProcessShortFrameSuccess(txq);
        txq->eb->txinfo->ack_rssi = 127;
    } else {
        if (!(flags & PP_TXINFO_FLAG_PROTECTION)) {
            lmacProcessShortFrameSuccess(txq);
        } else {
            lmacProcessShortFrameSuccess(txq);
            lmacProcessLongFrameSuccess(txq);
        }
        txq->eb->txinfo->ack_rssi = ack_rssi;
    }

    txq->state = LMAC_TXQ_DONE;
    txq->eb->txinfo->byte19 = 1;
    lmacEndFrameExchangeSequence(txq, true, false);
}

WIFI_IRAM_SECTION(7) struct lmac_txq *GetAccess(uint8_t ac)
{
    return &our_instances[ac];
}

void lmacEndRetryAMPDUFail(struct lmac_txq *txq, struct esf_buf *eb)
{
    struct esf_tx_info *txinfo;
    struct ieee80211_frame *wh;

    txq->state = LMAC_TXQ_IDLE;
    if (trc_isTxAmpduOperational(eb->trc)) {
        wh = (struct ieee80211_frame *)eb->desc->buf;
        if (eb->bit13)
            wh = (struct ieee80211_frame *)((uint8_t *)wh + 8);

        ppRecordBarRRC(eb->txinfo->ac, 1);
        txinfo = eb->txinfo;
        if (!(txinfo->flags & PP_TXINFO_FLAG_BIT19)) {
            ppResortTxAMPDU(txinfo->ac);
        } else {
            ppFillAMPDUBar(txinfo->tid, wh->i_addr1, wh->i_addr2, wh->i_seq >> 4);
            ppReSendBar(eb->txinfo->tid, eb->txinfo->ac);
        }
    } else {
        ppRegressAmpdu(eb, 1);
    }
    txq->byte19 = 8;
}

void lmacDiscardMSDU(struct lmac_txq *txq, struct esf_buf *eb, uint8_t reason, bool next)
{
    struct esf_buf *more;

    if (txq->txop_index < LMAC_TXOP_QUEUE_NONE && eb->next) {
        struct esf_buf *last;
        struct tx_rx_ac *pending;

        more = eb->next;
        for (last = more; last->next; last = last->next)
            ;

        pending = &pTxRx->ac[eb->txinfo->ac];
        last->next = pending->pending_head;
        if (!last->next)
            pending->pending_tail = &last->next;
        pTxRx->ac[eb->txinfo->ac].pending_head = more;
    }

    while (1) {
        uint8_t ac;

        lmacDebugTxDrop(eb);
        txq->word36++;
        eb->txinfo->byte19 = reason;
        ac = eb->txinfo->ac;
        if ((eb->txinfo->flags & PP_TXINFO_FLAG_BITS6_M) == PP_TXINFO_FLAG_BIT7) {
            lmacTxDone(eb, false);
            eb = ppDequeueTxQ(ac);
            if (!eb)
                return;
        } else {
            lmacTxDone(eb, next);
            return;
        }
    }
}

WIFI_IRAM_SECTION(8) void lmacDiscardAgedMSDU(struct lmac_txq *txq, struct esf_buf *eb, bool next)
{
    lmacDiscardMSDU(txq, eb, 4, next);
}

WIFI_IRAM_SECTION(9) void lmacRecycleMPDU(struct lmac_txq *txq, struct esf_buf *eb, bool next)
{
    txq->word32++;
    eb->txinfo->byte19 = 1;
    lmacTxDone(eb, next);
}

WIFI_EXTRA_IRAM_SECTION(10) void lmacDiscardFrameExchangeSequence(struct lmac_txq *txq)
{
    struct esf_buf *eb = txq->eb;
    struct esf_tx_info *txinfo;

    WIFI_ASSERT(txq->state == 6, 815);
    txq->state = LMAC_TXQ_IDLE;
    txq->eb = NULL;
    txinfo = eb->txinfo;
    if (txinfo->flags & BIT(21)) {
        ppRecordBarRRC(txinfo->ac, txinfo->tries + 2);
        ppResortTxAMPDU(eb->txinfo->ac);
    } else if (txinfo->flags & PP_TXINFO_FLAG_AMPDU) {
        ppRecycleAmpdu(eb, 1);
    } else if (txinfo->byte6 >= lmacConfMib.short_retry_limit) {
        lmacDiscardMSDU(txq, eb, 2, true);
    } else if (txinfo->byte7 >= lmacConfMib.long_retry_limit) {
        lmacDiscardMSDU(txq, eb, 3, true);
    } else {
        lmacDiscardMSDU(txq, eb, 4, true);
    }
}

WIFI_IRAM_SECTION(11) void lmacEndFrameExchangeSequence(struct lmac_txq *txq, bool next, bool retry)
{
    struct esf_buf *eb = txq->eb;
    struct esf_tx_info *txinfo;

    if (!retry) {
        if (txq->state == 6) {
            txq->state = LMAC_TXQ_IDLE;
            if (next) {
                txq->byte19 = 10;
            } else {
                WIFI_ASSERT(eb != NULL, 1162);
                txq->byte19 = 9;
            }

            txinfo = eb->txinfo;
            if (txinfo->flags & BIT(21)) {
                ppRecordBarRRC(txinfo->ac, txinfo->tries + 2);
                ppResortTxAMPDU(eb->txinfo->ac);
            } else if (txinfo->flags & PP_TXINFO_FLAG_AMPDU) {
                ppRecycleAmpdu(eb, 1);
            } else if (txinfo->byte6 >= lmacConfMib.short_retry_limit) {
                lmacDiscardMSDU(txq, eb, 2, txq->state == LMAC_TXQ_IDLE);
            } else if (txinfo->byte7 >= lmacConfMib.long_retry_limit) {
                lmacDiscardMSDU(txq, eb, 3, txq->state == LMAC_TXQ_IDLE);
            } else {
                lmacDiscardMSDU(txq, eb, 4, txq->state == LMAC_TXQ_IDLE);
            }
        } else if (txq->state == LMAC_TXQ_DONE) {
            txq->state = LMAC_TXQ_IDLE;
            WIFI_ASSERT(true, 1194);
            txinfo = eb->txinfo;
            if (txinfo->flags & PP_TXINFO_FLAG_BIT30) {
                txq->byte19 = 3;
                ppResortTxAMPDU(txinfo->ac);
                return;
            }

            txinfo = txq->eb->txinfo;
            if (txinfo->flags & PP_TXINFO_FLAG_BIT19) {
                struct hal_mac_tx_blockack ba = { .tid = txinfo->tid };

                hal_mac_tx_get_blockack(txq->queue, &ba);
                txinfo = txq->eb->txinfo;
                if (!(txinfo->flags & BIT(21))) {
                    pTxRx->ac[txinfo->ac].cbw40 = hal_mac_tx_is_cbw40(txq->queue);
                    ppTxqUpdateBitmap(txq->eb->txinfo->ac, ba.ssn, ba.bitmap1, ba.bitmap0, 0);
                } else {
                    ppTxqUpdateBitmap(txinfo->ac, ba.ssn, ba.bitmap1, ba.bitmap0, txinfo->tries + 1);
                }

                eb = txq->eb;
                if ((eb->txinfo->flags & PP_TXINFO_FLAG_DISCARD) && eb->type != 5)
                    ppRecycleAmpdu(eb, 1);
                else
                    ppResortTxAMPDU(eb->txinfo->ac);
                txq->byte19 = 1;
            } else if (txinfo->flags & PP_TXINFO_FLAG_AMPDU) {
                WIFI_ASSERT(false, 1225);
                txq->byte19 = 2;
                if (trc_isTxAmpduOperational(txq->eb->trc))
                    ppReSendBar(txq->eb->txinfo->tid, txq->eb->txinfo->ac);
                else
                    ppRegressAmpdu(txq->eb, 1);
            } else {
                txq->byte19 = 3;
                lmacRecycleMPDU(txq, txq->eb, true);
            }
        } else {
            WIFI_ASSERT(false, 1240);
        }
    } else {
        WIFI_ASSERT(txq->state == 1 || txq->state == LMAC_TXQ_TXOP, 1243);
        if (!next) {
            txq->state = 3;
            lmacRetryTxFrame(txq, false);
            txq->byte19 = 5;
            return;
        }

        if ((eb->txinfo->flags & PP_TXINFO_FLAG_BIT30) || !(txq->eb->txinfo->flags & PP_TXINFO_FLAG_AMPDU) ||
            txq->eb->txinfo->tries < lmacConfMib.long_ampdu ||
            (!lmacIsLongFrame(txq->eb) && txq->eb->txinfo->tries < lmacConfMib.short_ampdu)) {
            txq->state = 3;
            lmacRetryTxFrame(txq, false);
            txq->byte19 = 7;
        } else {
            lmacEndRetryAMPDUFail(txq, txq->eb);
        }
    }
}

void lmacProcessCollision(uint8_t ac)
{
    struct lmac_txq *txq;

    WIFI_ASSERT(ac < LMAC_TXQ_NUM, 1327);
    txq = &our_instances[ac];
    WIFI_ASSERT(txq->eb != NULL, 1329);
    WIFI_ASSERT(txq->state == 1, 1330);
    if ((txq->eb->txinfo->flags & (PP_TXINFO_FLAG_PROTECTION | BIT(9))) || !lmacIsLongFrame(txq->eb))
        lmacProcessShortRetryFail(txq, true, true, 0);
    else
        lmacProcessLongRetryFail(txq, true, false);
}

void lmacProcessCollisions_task(void)
{
    uint32_t state = hal_mac_get_txq_state(HAL_TXQ_STATE_ERROR);

    if (!state)
        return;

    do {
        int ac = __builtin_ctz(state);

        esp_test_tx_count_collision(ac);
        hal_mac_txq_disable(ac);
        hal_mac_tx_clr_mplen(our_instances[ac].eb, ac);
        state &= ~(1 << ac);
        hal_mac_clr_txq_state(HAL_TXQ_STATE_ERROR, ac);
        lmacProcessCollision(ac);
    } while (state);
}

static void lmacDebugTxDrop(struct esf_buf *eb)
{
    struct esf_tx_info *txinfo;
    int ac;

    if (!eb)
        return;

    txinfo = eb->txinfo;
    ac = txinfo->lmac_ac;
    if (ac >= LMAC_TXQ_NUM)
        return;

    if (txinfo->byte6 >= lmacConfMib.short_retry_limit)
        g_lmac_cnt.tx[ac].src++;
    else if (txinfo->byte7 >= lmacConfMib.long_retry_limit)
        g_lmac_cnt.tx[ac].lrc++;
    else if (lmacMSDUAged(eb))
        g_lmac_cnt.tx[ac].age++;
    else
        g_lmac_cnt.tx[ac].to++;
}

void dbg_cnt_lmac_drop(struct esf_buf *eb)
{
    struct esf_tx_info *txinfo;
    int ac;

    if (!eb)
        return;

    txinfo = eb->txinfo;
    ac = txinfo->lmac_ac;
    if (ac >= LMAC_TXQ_NUM)
        return;

    if (txinfo->byte6 >= lmacConfMib.short_retry_limit)
        g_lmac_cnt.tx[ac].src++;
    else if (txinfo->byte7 >= lmacConfMib.long_retry_limit)
        g_lmac_cnt.tx[ac].lrc++;
    else if (lmacMSDUAged(eb))
        g_lmac_cnt.tx[ac].age++;
    else
        g_lmac_cnt.tx[ac].to++;
}

IRAM_SECTION(12) void lmacProcessCollisions(void)
{
    pp_post(24, 0);
}

IRAM_SECTION(13) void lmacProcessAllTxTimeout(void)
{
    pp_post(22, 0);
}

IRAM_SECTION(14) void lmacPostTxComplete(void)
{
    pp_post(23, 0);
}

IRAM_SECTION(15) void lmacProcessRxSucData(void)
{
    pp_post(25, 0);
    wDevCtrl.word56++;
}

IRAM_SECTION(16) void lmacProcessModemStateRxBeacon(uint32_t raw)
{
    pp_post(32, raw);
}

WIFI_EXTRA_IRAM_SECTION(17) void lmacProcessTxComplete(void)
{
    uint32_t state = hal_mac_get_txq_state(HAL_TXQ_STATE_COMPLETE);
    struct hal_txq_complete complete = { 0 };
    struct hal_txq_end end = { 0 };

    while (state) {
        int i = __builtin_ctz(state);
        uint8_t ac = i;

        state &= ~(1 << i);
        if (i >= LMAC_TXQ_NUM || our_instances[i].state != 1) {
            hal_mac_clr_txq_state(HAL_TXQ_STATE_COMPLETE, ac);
            WIFI_LOGI(18, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "int: state=%d i=%d", our_instances[i].state, i);
            continue;
        }

        hal_mac_get_txq_complete(&our_instances[i], ac, &complete, &end);
        our_instances[i].byte45 = !complete.state;
        our_instances[i].last_tb = end.last_tb;
        our_instances[i].tb_sent_last = end.tb_sent_last;
        our_instances[i].tb_sent = end.tb_sent;
        our_instances[i].tb_times = end.tb_times;
        esp_test_tx_tb_complete(ac, &complete, &end);
        hal_mac_clr_txq_state(HAL_TXQ_STATE_COMPLETE, ac);
        wifi_gpio_debug(10, complete.state ? 3 : 2);

        switch (complete.state) {
        case 0:
            lmacProcessTxSuccess(ac, complete.byte2);
            break;

        case 1:
            lmacProcessTxRtsError(ac, complete.match, complete.error, 0);
            break;

        case 2:
            lmacProcessCtsTimeout(ac, 0);
            break;

        case 5:
            lmacProcessAckTimeout(ac, 0);
            break;

        case 4:
            lmacProcessTxError(ac, complete.error, 0);
            break;

        default:
            WIFI_LOGW(19, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
                      "txq:%d, complete.state:%d%s, match:%d, CONF2:0x%08x, Thres:0x%08x, last_tx_is_tb:%d", i,
                      complete.state, complete.state == 3 ? "(AUTOTX_CTS_ERR)" : "", complete.match,
                      WIFI_TXQ_CONF0_REG(i), WIFI_MAC_TXQ_REG_5330(i), end.last_tb);
            WIFI_ASSERT(false, 1575);
            break;
        }
    }
}

WIFI_IRAM_SECTION(20) bool lmacMSDUAged(struct esf_buf *eb)
{
    uint32_t now = hal_now();
    uint32_t lifetime;
    uint32_t age;

    if (eb->txinfo->flags & PP_TXINFO_FLAG_AMPDU)
        lifetime = lmacConfMib.word0;
    else
        lifetime = lmacConfMib.word8;
    lifetime <<= 10;
    ppProcessLifeTime(eb, now, &lifetime);
    age = now - eb->txinfo->timestamp;
    if (age > lifetime)
        return true;

    return age > lifetime - 5120;
}

int esp_wifi_internal_set_retry_counter(uint8_t short_limit, uint8_t long_limit)
{
    lmacConfMib.short_retry_limit = short_limit;
    lmacConfMib.long_retry_limit = long_limit;

    return 0;
}

int esp_wifi_internal_set_msdu_lifetime(uint32_t word16, uint32_t lifetime)
{
    lmacConfMib.word16 = word16;
    lmacConfMib.word8 = lifetime;

    return 0;
}

int esp_wifi_internal_get_mib(struct lmac_conf_mib *mib)
{
    if (!mib)
        return 0x102;

    memcpy(mib, &lmacConfMib, sizeof(lmacConfMib));

    return 0;
}

void lmacProcessShortRetryFail(struct lmac_txq *txq, bool arg1, bool arg2, uint32_t tx_eb)
{
    struct esf_buf *eb;
    struct esf_tx_info *txinfo;
    int count;

    if (!tx_eb || arg2 || arg1)
        eb = txq->eb;
    else
        eb = our_tx_eb;

    WIFI_ASSERT(eb != NULL, 1613);
    if (txq->short_retry < lmacConfMib.short_retry_limit)
        txq->short_retry++;

    if (!txq->last_tb) {
        if (txq->short_retry < lmacConfMib.short_retry_limit) {
            int cw = txq->cw;
            int cwmax;

            if ((txq->eb->txinfo->flags & PP_TXINFO_FLAG_HE) && is_use_muedca(txq->queue))
                cwmax = txq->mu_ecw_max;
            else
                cwmax = txq->cwmax;
            if (cw < cwmax)
                txq->cw++;
        } else {
            if ((txq->eb->txinfo->flags & PP_TXINFO_FLAG_HE) && is_use_muedca(txq->queue))
                txq->cw = txq->mu_ecw_min;
            else
                txq->cw = txq->cwmin;
        }
    }

    eb->txinfo->byte6++;
    if (!arg1 && !arg2)
        eb->txinfo->tries++;

    WIFI_ASSERT(txq->state == 1 || txq->state == LMAC_TXQ_TXOP, 1650);
    count = txq->tb_sent + (txq->last_tb ? txq->tb_sent_last : 0);
    if (!arg1 && count) {
        lmacProcessTBSuccess(txq->queue, 127);
        return;
    }

    if (rcReachRetryLimit(eb->txinfo) || eb->txinfo->byte6 >= lmacConfMib.short_retry_limit || lmacMSDUAged(eb) ||
        (eb->txinfo->flags & BIT(28))) {
        txinfo = eb->txinfo;
        if ((txinfo->flags & (PP_TXINFO_FLAG_AMPDU | PP_TXINFO_FLAG_BIT14 | PP_TXINFO_FLAG_PROTECTION)) ==
            (PP_TXINFO_FLAG_AMPDU | PP_TXINFO_FLAG_PROTECTION)) {
            if (lmacIsLongFrame(eb))
                txinfo->tries = lmacConfMib.long_ampdu;
            else
                txinfo->tries = lmacConfMib.short_ampdu;
            txq->eb = NULL;
            lmacEndRetryAMPDUFail(txq, eb);
            return;
        }

        txq->state = 6;
        if (!arg1) {
            if (!tx_eb || arg2)
                lmacEndFrameExchangeSequence(txq, true, false);
        } else {
            lmacDiscardFrameExchangeSequence(txq);
        }
        return;
    }

    if (!arg1) {
        if (!arg2) {
            if (!(eb->txinfo->flags & (PP_TXINFO_FLAG_AMPDU | BIT(21) | PP_TXINFO_FLAG_BIT1))) {
                struct ieee80211_frame *wh = (struct ieee80211_frame *)eb->desc->buf;

                if (eb->bit13)
                    wh = (struct ieee80211_frame *)((uint8_t *)wh + 8);
                wh->i_fc[1] |= IEEE80211_FC1_RETRY;
                count = 1;
            } else if (eb->txinfo->flags & PP_TXINFO_FLAG_AMPDU) {
                count = 0;
                do {
                    struct ieee80211_frame *wh = (struct ieee80211_frame *)eb->desc->buf;

                    if (eb->bit13)
                        wh = (struct ieee80211_frame *)((uint8_t *)wh + 8);
                    wh->i_fc[1] |= IEEE80211_FC1_RETRY;
                    count++;
                    eb = eb->next;
                } while (eb);
            } else {
                count = 0;
            }

            esp_test_tx_count_retry(txq->queue, false, count);
        }
        if (!tx_eb || arg2)
            lmacEndFrameExchangeSequence(txq, true, true);
    } else {
        WIFI_ASSERT(txq->state == 1, 1721);
        txq->state = 4;
        lmacRetryTxFrame(txq, false);
    }
}

void lmacProcessLongRetryFail(struct lmac_txq *txq, bool arg1, uint32_t tx_eb)
{
    struct esf_buf *eb = tx_eb ? our_tx_eb : txq->eb;
    int count;

    if (txq->long_retry < lmacConfMib.long_retry_limit)
        txq->long_retry++;

    if (!txq->last_tb) {
        if (txq->long_retry < lmacConfMib.long_retry_limit) {
            int cw = txq->cw;
            int cwmax;

            if ((txq->eb->txinfo->flags & PP_TXINFO_FLAG_HE) && is_use_muedca(txq->queue))
                cwmax = txq->mu_ecw_max;
            else
                cwmax = txq->cwmax;
            if (cw < cwmax)
                txq->cw++;
        } else {
            if ((txq->eb->txinfo->flags & PP_TXINFO_FLAG_HE) && is_use_muedca(txq->queue))
                txq->cw = txq->mu_ecw_min;
            else
                txq->cw = txq->cwmin;
        }
    }

    eb->txinfo->byte7++;
    if (!arg1)
        eb->txinfo->tries++;

    WIFI_ASSERT(txq->state == 1 || txq->state == LMAC_TXQ_TXOP, 1863);
    count = txq->tb_sent + (txq->last_tb ? txq->tb_sent_last : 0);
    if (!arg1 && count) {
        lmacProcessTBSuccess(txq->queue, 127);
        return;
    }

    if (rcReachRetryLimit(eb->txinfo) || eb->txinfo->byte7 >= lmacConfMib.long_retry_limit || lmacMSDUAged(eb)) {
        txq->state = 6;
        if (arg1)
            lmacDiscardFrameExchangeSequence(txq);
        else if (!tx_eb)
            lmacEndFrameExchangeSequence(txq, true, false);
        return;
    }

    if (!arg1) {
        if (!(eb->txinfo->flags & (PP_TXINFO_FLAG_AMPDU | PP_TXINFO_FLAG_BIT1))) {
            struct ieee80211_frame *wh = (struct ieee80211_frame *)eb->desc->buf;

            if (eb->bit13)
                wh = (struct ieee80211_frame *)((uint8_t *)wh + 8);
            wh->i_fc[1] |= IEEE80211_FC1_RETRY;
            count = 1;
        } else if (eb->txinfo->flags & PP_TXINFO_FLAG_AMPDU) {
            count = 0;
            do {
                struct ieee80211_frame *wh = (struct ieee80211_frame *)eb->desc->buf;

                if (eb->bit13)
                    wh = (struct ieee80211_frame *)((uint8_t *)wh + 8);
                wh->i_fc[1] |= IEEE80211_FC1_RETRY;
                count++;
                eb = eb->next;
            } while (eb);
        } else {
            count = 0;
        }

        esp_test_tx_count_retry(txq->queue, false, count);
        if (!tx_eb)
            lmacEndFrameExchangeSequence(txq, true, true);
    } else {
        WIFI_ASSERT(txq->state == 1, 1910);
        txq->state = 4;
        lmacRetryTxFrame(txq, false);
    }
}

void lmacProcessCtsTimeout(uint8_t ac, uint32_t arg1)
{
    struct lmac_txq *txq;

    if (ac == 10)
        ac = our_tx_eb->txinfo->lmac_ac;

    txq = our_instances;
    txq += ac;
    WIFI_ASSERT(txq->state == 1 || txq->state == LMAC_TXQ_TXOP, 1929);
    lmacProcessShortRetryFail(txq, false, true, arg1);
}

void lmacProcessAckTimeout(uint8_t ac, uint32_t arg)
{
    lmac_txqs_t *txqs;
    struct lmac_txq *txq;
    struct esf_buf *eb;
    uint8_t queue = ac;
    uint8_t done = 0;

    WIFI_ASSERT(ac != 10, 1945);
    if (ac == 10)
        queue = our_tx_eb->txinfo->lmac_ac;

    WIFI_ASSERT(queue < LMAC_TXQ_NUM, 1948);
    txqs = our_instances_ptr;
    txq = &(*txqs)[queue];
    eb = arg ? our_tx_eb : txq->eb;
    WIFI_ASSERT(eb != NULL, 1959);
    if ((*txqs)[queue].txop_index < LMAC_TXOP_QUEUE_NONE)
        done = lmacProcessTxopQComplete(txq, ac);

    if (eb->txinfo->flags & PP_TXINFO_FLAG_PROTECTION) {
        if (done)
            lmacProcessLongFrameSuccess(txq);
        lmacProcessShortFrameSuccess(txq);
        lmacProcessLongRetryFail(txq, false, arg);
    } else {
        if (done)
            lmacProcessShortFrameSuccess(txq);
        lmacProcessShortRetryFail(txq, false, false, arg);
    }
}

void lmacProcessTxRtsError(uint8_t ac, uint32_t match, uint8_t error, uint32_t arg)
{
    struct lmac_txq *txq;
    uint8_t queue = ac;

    if (ac == 10)
        queue = our_tx_eb->txinfo->lmac_ac;

    WIFI_ASSERT(queue < LMAC_TXQ_NUM, 1995);
    switch (error) {
    case 192:
        txq = &our_instances[queue];
        txq->state = 6;
        if (!arg)
            lmacEndFrameExchangeSequence(txq, true, false);
        break;

    case 1:
    case 160 ... 173:
        is_off_channel();
        WIFI_LOGW(22, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
                  "(tx)rts error, aci:%d, state:1, match:%d, error:0x%x\n", ac, match, error);
        /* fall through */
    case 3:
    case 4:
    case 5:
        lmacProcessCollision(queue);
        break;

    default:
        txq = &our_instances[queue];
        if (!txq || ic_interface_enabled(txq->eb->txinfo->ifidx))
            WIFI_LOGW(23, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
                      "(tx)rts error, aci:%d, state:1, match:%d, error:0x%x\n", ac, match, error);
        break;
    }
}

void lmacProcessTxseckiderr(struct lmac_txq *txq, uint8_t queue)
{
    if (txq->txop_index < LMAC_TXOP_QUEUE_NONE)
        lmacProcessTxopQComplete(txq, queue);

    lmacEndFrameExchangeSequence(txq, true, false);
}

void lmacRetryTxFrame(struct lmac_txq *txq, bool keep)
{
    struct esf_buf *eb = txq->eb;
    struct esf_tx_info *txinfo = eb->txinfo;
    struct ieee80211_frame *wh = (struct ieee80211_frame *)eb->desc->buf;

    if (!(txinfo->flags & PP_TXINFO_FLAG_DISCARD)) {
        if (keep || txq->byte13)
            return;

        if (txq->byte15) {
            txq->byte15 = 0;
            txq->byte13 = 0;
        }

        if (eb->bit13)
            wh = (struct ieee80211_frame *)((uint8_t *)wh + 8);

        if (txq->state != 4) {
            rcGetRate(eb->trc, txinfo);
            if ((eb->txinfo->flags & PP_TXINFO_FLAG_AMPDU) && txq->eb->txinfo->rate < 16)
                ppRemoveHTC(txq->eb);
        }

        if (txq->eb->txinfo->flags & BIT(6)) {
            ppCalFrameTimes(txq->eb);
            wh->i_dur = txq->eb->txinfo->duration;
        }

        lmacTxFrame(txq->eb, txq->queue);
    } else {
        txq->eb = NULL;
        txq->state = LMAC_TXQ_IDLE;
        WIFI_LOGI(21, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "discard flag");
        if (!(eb->txinfo->flags & PP_TXINFO_FLAG_AMPDU))
            lmacDiscardAgedMSDU(txq, eb, true);
        else
            ppRecycleAmpdu(eb, 1);
    }
}

void lmacProcessTxError(uint8_t ac, uint32_t status, uint32_t arg)
{
    struct lmac_txq *txq;
    uint8_t queue = ac;

    if (ac == 10)
        queue = our_tx_eb->txinfo->lmac_ac;

    WIFI_ASSERT(queue < LMAC_TXQ_NUM, 2057);
    txq = our_instances;

    switch (status) {
    case 192:
        txq += queue;
        txq->state = 6;
        if (!arg)
            lmacProcessTxseckiderr(txq, ac);
        break;

    case 1:
    case 3:
    case 4:
    case 5:
        if (!arg)
            lmacProcessCollision(queue);
        else
            lmacProcessAckTimeout(ac, 1);
        break;

    default:
        lmacProcessAckTimeout(ac, arg);
        break;

    case 0:
        lmacProcessCtsTimeout(ac, arg);
        break;
    }
}

int esp_wifi_internal_set_rts(const struct lmac_rts_config *config)
{
    if (!config)
        return 0x102;

    lmacConfMib.rts_threshold = config->threshold;
    lmacConfMib.mpdu_retry = config->mpdu_retry;
    lmacConfMib.long_ampdu = config->long_ampdu;
    lmacConfMib.short_ampdu = config->short_ampdu;
    WIFI_LOGI(24, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(0),
              "threshold: %d mpdu_retry: %d long_ampdu:%d short_ampdu:%d", config->threshold, config->mpdu_retry,
              config->long_ampdu, config->short_ampdu);

    return 0;
}

int esp_wifi_internal_get_rts(struct lmac_rts_config *config)
{
    if (!config)
        return 0x102;

    config->threshold = lmacConfMib.rts_threshold;
    config->mpdu_retry = lmacConfMib.mpdu_retry;
    config->long_ampdu = lmacConfMib.long_ampdu;
    config->short_ampdu = lmacConfMib.short_ampdu;

    return 0;
}

WIFI_IRAM_SECTION(25) void lmacAdjustTimestamp(struct esf_buf *eb)
{
    struct esf_tx_info *txinfo;
    uint32_t now;
    uint32_t limit;

    if (g_mesh_is_started)
        return;

    txinfo = eb->txinfo;
    if (txinfo->flags & BIT(5))
        return;

    now = WIFI_MAC_REG(0x600ad000);
    if (txinfo->flags & PP_TXINFO_FLAG_AMPDU)
        limit = (lmacConfMib.word0 - lmacConfMib.word4) << 10;
    else
        limit = (lmacConfMib.word8 - lmacConfMib.word12) << 10;
    if (now - txinfo->timestamp > limit)
        txinfo->timestamp = now - limit;
}

void lmac_record_txtime(struct esf_buf *eb)
{
    uint8_t *frame = (uint8_t *)eb->desc->buf;
    struct esf_tx_info *txinfo;
    uint64_t t1;
    uint64_t t4;
    uint32_t q;
    uint32_t hi;
    uint64_t lo;
    uint32_t frac;

    if (eb->bit13)
        frame += 8;

    if ((*(uint16_t *)frame & 0xf0) != 0xd0 || frame[24] != 4 || frame[25] != 33)
        return;

    txinfo = eb->txinfo;
    if (!(txinfo->flags & BIT(29)))
        return;

    if (txinfo->byte19 != 1) {
        wDev_ftm_record_t1t4(frame + 4, frame[26], 0, 0, 0);
        return;
    }

    q = txinfo->lmac_ac;
    t1 = ((uint64_t)WIFI_TXQ_SLOT_REG(0x600a54f0, q) * 80 + (WIFI_TXQ_SLOT_REG(0x600a54f4, q) & 0x7f) - 640) << 3;
    hi = WIFI_TXQ_SLOT_REG(0x600a54f8, q) >> 18 | (WIFI_TXQ_SLOT_REG(0x600a54f4, q) & 0xffffc000);
    lo = WIFI_TXQ_SLOT_REG(0x600a54f8, q) & 0x7f;
    frac = (WIFI_TXQ_SLOT_REG(0x600a54f8, q) >> 7) & 0x7ff;
    if (frac & 0x400)
        frac = 0x800 - frac;
    t4 = (uint64_t)hi * 640 + ((lo << 3) - 13312) + frac;
    wDev_ftm_record_t1t4(frame + 4, frame[26], t1, t4, txinfo->ack_rssi);
}

void lmac_update_tx_statistic(void)
{
}

WIFI_IRAM_SECTION(26) void lmacTxFrame(struct esf_buf *eb, uint8_t ac)
{
    lmac_txqs_t *txqs = our_instances_ptr;
    struct lmac_txq *txq = &(*txqs)[ac];
    struct esf_tx_info *txinfo;

    if ((eb->txinfo->flags & BIT(16)) && !offchan_in_progress()) {
        txq->eb = NULL;
        txq->state = LMAC_TXQ_IDLE;
        WIFI_LOGD(27, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "discard flag");
        if (!(eb->txinfo->flags & PP_TXINFO_FLAG_AMPDU))
            lmacDiscardAgedMSDU(txq, eb, false);
        else
            ppRecycleAmpdu(eb, 0);
        pp_post(ac, 0);
        return;
    }

    WIFI_ASSERT((*txqs)[ac].state == LMAC_TXQ_IDLE || (*txqs)[ac].state == 3 || (*txqs)[ac].state == 4, 2230);
    if ((*txqs)[ac].state == 4) {
        WIFI_ASSERT((*txqs)[ac].eb == eb, 2238);
    } else {
        (*txqs)[ac].eb = eb;
        WIFI_ASSERT(true, 2247);
        txinfo = eb->txinfo;
        if ((txinfo->flags & (PP_TXINFO_FLAG_BIT13 | PP_TXINFO_FLAG_PROTECTION | PP_TXINFO_FLAG_BIT1)) ==
            PP_TXINFO_FLAG_BIT13)
            txinfo->flags |= BIT(12);

        if (lmacIsLongFrame(eb) && !(txinfo->flags & PP_TXINFO_FLAG_BIT1)) {
            txinfo->flags &= ~BIT(12);
            txinfo->flags |= PP_TXINFO_FLAG_PROTECTION;
        }

        if ((txinfo->flags & BIT(12)) && (*txqs)[ac].state == 3 && txinfo->tries >= lmacConfMib.mpdu_retry) {
            txinfo->flags &= ~BIT(12);
            txinfo->flags |= PP_TXINFO_FLAG_PROTECTION;
            txinfo->byte7 = txinfo->byte6;
            txinfo->byte6 = 0;
        }

        if (txinfo->flags & BIT(29))
            wDev_ftm_set_t1t4(eb);

        lmacSetTxFrame(txq, false);
    }

    g_lmac_cnt.tx[eb->txinfo->lmac_ac].tx_all++;
    txq->backoff = hal_random() & ~(-1 << txq->cw);
    hal_mac_tx_config_edca(txq);
    (*txqs)[ac].state = 1;
    wifi_gpio_debug(9, 2);
    hal_mac_txq_enable(txq->queue);
}

WIFI_IRAM_SECTION(28) void lmacTxDone(struct esf_buf *eb, bool next)
{
    uint8_t ac = eb->txinfo->lmac_ac;
    struct esf_tx_info *txinfo;
    struct lmac_txq *txqs;

    ppProcTxCallback(eb, 1);
    ppEnqueueTxDone(eb);
    if (g_wifi_menuconfig.feature_caps & BIT(3))
        lmac_record_txtime(eb);
    txinfo = eb->txinfo;
    if ((txinfo->flags & BIT(3)) &&
        (txinfo->flags & (PP_TXINFO_FLAG_BIT30 | PP_TXINFO_FLAG_AMPDU)) != PP_TXINFO_FLAG_AMPDU &&
        !(txinfo->flags & PP_TXINFO_FLAG_BIT14))
        rcUpdateTxDone(eb->trc, txinfo);
    pp_post(16, 0);
    if (!next)
        return;
    txqs = our_instances;
    WIFI_ASSERT(lmacIsIdle(ac), 2487);
    if (txqs[ac].txop_index < LMAC_TXOP_QUEUE_NONE)
        lmacReleaseTxopQueue(ac);
    if (eb->txinfo->flags & BIT(6))
        ppProcTxDone(1);
    ppProcessTxQ(ac);
}

void lmacRxDone(struct esf_buf *eb)
{
    ppEnqueueRxq(eb);
    pp_post(17, 0);
}

void lmacDisableTransmit(uint8_t ac)
{
    lmac_txqs_t *txqs = our_instances_ptr;
    struct lmac_txq *txq;
    bool valid;

    hal_mac_tx_set_cca(3);
    ets_delay_us(16);
    valid = hal_mac_is_txq_valid(ac);
    hal_mac_set_txq_invalid(ac);
    hal_mac_tx_set_cca(0);
    if (valid) {
        hal_mac_txq_disable(ac);
        txq = &(*txqs)[ac];
        txq->state = 6;
        if (txq->eb) {
            hal_mac_tx_clr_mplen(txq->eb, ac);
            lmacDiscardFrameExchangeSequence(txq);
        }
    } else {
        txq = &(*txqs)[ac];
        if (txq->eb)
            txq->eb->txinfo->flags |= PP_TXINFO_FLAG_DISCARD;
    }
}

void lmacProcessTxTimeout(void)
{
    uint32_t state = hal_mac_get_txq_state(HAL_TXQ_STATE_ERROR_HIGH);

    if (!state)
        return;

    do {
        int ac = __builtin_ctz(state);

        esp_test_tx_count_timeout(ac);
        lmacDisableTransmit(ac);
        hal_mac_clr_txq_state(HAL_TXQ_STATE_ERROR_HIGH, ac);
        state &= ~(1 << ac);
    } while (state);
}

void lmacStopTransmit(uint8_t ac)
{
    lmac_txqs_t *txqs = our_instances_ptr;
    struct lmac_txq *txq = &(*txqs)[ac];
    struct esf_buf *eb;
    bool valid;

    hal_mac_tx_set_cca(3);
    ets_delay_us(16);
    valid = hal_mac_is_txq_valid(ac);
    hal_mac_set_txq_invalid(ac);
    hal_mac_tx_set_cca(0);
    eb = txq->eb;
    if (valid) {
        hal_mac_txq_disable(ac);
        if (!eb)
            return;

        WIFI_LOGW(29, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
                  "force sw txq[%d] state(%d) to idle, ebuf flag:0x%x, seqno:%d, ampdu_count:%d", ac, txq->state,
                  eb->txinfo->flags, eb->seqno, eb->ampdu_count);
        hal_mac_tx_clr_mplen(eb, ac);
        if (eb->txinfo->flags & PP_TXINFO_FLAG_AMPDU) {
            ppDirectRecycleAmpdu(eb);
        } else if (eb->type == 5) {
            if (pTxRx->ac[eb->txinfo->ac].ampdu)
                ppDirectRecycleAmpdu(pTxRx->ac[eb->txinfo->ac].ampdu);
        } else {
            esf_buf_recycle(eb);
        }
        txq->eb = NULL;
        (*txqs)[ac].state = LMAC_TXQ_IDLE;
    } else if (eb) {
        eb->txinfo->flags |= PP_TXINFO_FLAG_DISCARD;
        if (eb->type == 5 && pTxRx->ac[eb->txinfo->ac].ampdu)
            ppDirectRecycleAmpdu(pTxRx->ac[eb->txinfo->ac].ampdu);
    }
}

struct lmac_txq *dbg_lmac_get_acs(void)
{
    return our_instances;
}

int lmac_stop_hw_txq(void)
{
    uint32_t ac;

    WIFI_LOGI(30, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(0), "lmac stop hw txq");
    for (ac = 0; ac < LMAC_TXQ_NUM; ac++) {
        if (our_instances[ac].state != LMAC_TXQ_IDLE) {
            WIFI_LOGW(31, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "sw txq[%d] state(%d) is not idle", ac);
            lmacStopTransmit(ac);
        }
    }

    return 0;
}

WIFI_IRAM_SECTION(32) bool is_lmac_idle(void)
{
    uint32_t ac;

    for (ac = 0; ac < LMAC_TXQ_NUM; ac++) {
        if (!lmacIsIdle(ac))
            return false;
    }

    return true;
}

void esp_wifi_set_11b_tx_plcp(uint8_t plcp46, uint8_t plcp45)
{
    lmacConfMib.plcp45 = plcp45;
    lmacConfMib.plcp46 = plcp46;
}
