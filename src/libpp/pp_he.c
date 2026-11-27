#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "ieee80211.h"
#include "pp_api.h"
#include "pp_types.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"
#include "wifi_osi.h"

extern struct tx_rx_cxt *pTxRx;
extern int esp_wifi_cert_tx_mcs;
extern int esp_wifi_cert_tx_ltf;
extern int esp_wifi_cert_tx_gi;
extern int esp_wifi_cert_tx_ersu;

/* The vendor's assertion: it logs the file and line, then hangs. */
#define PP_HE_ASSERT_FAIL(n, line)                                                                      \
    do {                                                                                                \
        WIFI_LOGE(n, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(11), "%s %u\n", "pp_he.c", line);           \
        while (1)                                                                                       \
            ;                                                                                           \
    } while (0)

int roundup2(int x, int n);
void ppResumeTxAMPDU(uint8_t q);
int ppCalDeliNum(struct esf_buf *eb, int len, struct esf_buf *eb2);
void rcGetSMPDURate(struct esf_tx_info *txinfo);
int ppRemoveHTC(struct esf_buf *eb);
void lmacAdjustTimestamp(struct esf_buf *eb);
void ppPauseTxAMPDU(uint8_t q);
void ppAdd2AMPDUTail(struct esf_buf *head, struct esf_buf *eb);
void ppAssembleAMPDU(struct esf_buf *eb, struct esf_buf *last, uint16_t len);
void ppSelectTxFormat(struct esf_buf *eb, bool single);
uint16_t ic_get_he_rts_threshold_bytes(bool su, uint8_t gi_ltf, uint8_t mcs, bool dcm);

extern void *g_wifi_global_lock;

uint32_t estimated_rts_cts_len[10] = { 130, 234, 336, 379, 568, 758, 852, 947, 1136, 1262 };

WIFI_IRAM_SECTION(2) int get_estimated_batime(uint8_t mcs)
{
    int time;

    if (mcs == 0)
        time = 68;
    else if (mcs <= 2)
        time = 44;
    else
        time = 32;

    return time;
}

uint32_t get_estimated_rts_cts(int index)
{
    return estimated_rts_cts_len[index];
}

WIFI_IRAM_SECTION(3) int ppCalDeliNum(struct esf_buf *eb, int length, struct esf_buf *next)
{
    struct esf_tx_info *txinfo = eb->txinfo;
    uint8_t rate = txinfo->rate;
    uint8_t mcs = rate - 16;

    if (mcs >= 20)
        return 0;

    if (txinfo->flags & PP_TXINFO_FLAG_HE) {
        uint8_t gi_ltf = 0;
        uint16_t min_len;
        struct esf_tx_head *head;

        if (txinfo->gi_ltf > 1)
            gi_ltf = txinfo->gi_ltf - 1;
        if (rate > 25)
            mcs = rate - 26;
        min_len = he_get_min_subframe_len_static(gi_ltf, mcs, txinfo->dcm);
        next->txinfo->half40 = min_len;
        head = (struct esf_tx_head *)next->desc->buf;
        if (length < min_len) {
            int difference = min_len - length;
            int delimiters = (uint8_t)(difference >> 2);

            if (difference & 3)
                delimiters++;
            head->delimiters = delimiters;
        } else {
            head->delimiters = 0;
        }
    } else {
        next->txinfo->half40 = ht_get_min_subframe_len();
        next->txinfo->half44 = ht_get_min_subframe_len();
    }
    return 0;
}

WIFI_IRAM_SECTION(4) uint16_t ppCalSubFrameLength(struct esf_buf *eb)
{
    struct esf_tx_head *head = (struct esf_tx_head *)eb->desc->buf;

    return roundup2(head->head.len, 4) + (head->delimiters + 1) * 4;
}

WIFI_IRAM_SECTION(5) uint16_t ppEmptyDelimiterLength(struct esf_buf *eb)
{
    struct esf_tx_head *head = (struct esf_tx_head *)eb->desc->buf;
    uint8_t pad = head->head.len & 3;

    if (pad)
        pad = 4 - pad;

    return head->delimiters * 4 + pad;
}

WIFI_IRAM_SECTION(6) void ppRemoveHEAMPDUflags(struct esf_buf *eb)
{
    struct esf_tx_info *txinfo;

    if (!eb)
        return;

    txinfo = eb->txinfo;
    txinfo->flags &= ~(PP_TXINFO_FLAG_BIT18 | PP_TXINFO_FLAG_BIT19 | PP_TXINFO_FLAG_AMPDU | PP_TXINFO_FLAG_BIT30 |
                       PP_TXINFO_FLAG_HE);
    eb->bit12 = 0;
    eb->ampdu_count = 0;
    txinfo->txop_duration_rts_threshold = 0;
    txinfo->he_smpdu = 0;
    txinfo->rts_threshold = 0;
    pTxRx->ac[txinfo->ac].ampdu = NULL;
    ppResumeTxAMPDU(txinfo->ac);
}

WIFI_IRAM_SECTION(7) int ppRemoveHTC(struct esf_buf *eb)
{
    struct esf_dma_desc *desc;
    struct esf_tx_head *head;
    struct esf_tx_head saved;
    uint8_t *frm;
    uint8_t wh[30];

    ppRemoveHEAMPDUflags(eb);
    desc = eb->desc;
    if (eb->bit13)
        frm = (uint8_t *)((struct esf_tx_head *)desc->buf + 1);
    else
        frm = (uint8_t *)desc->data;
    if (!(frm[1] & IEEE80211_FC1_ORDER))
        return 0;

    head = (struct esf_tx_head *)desc->buf;
    frm[1] &= ~IEEE80211_FC1_ORDER;
    memcpy(wh, frm, sizeof(wh));
    saved = *head;
    desc->buf = (union esf_buf_head *)((uint8_t *)head + 12);
    memcpy(desc->buf, wh, sizeof(wh) - 4);
    eb->desc->buf = (union esf_buf_head *)((uint8_t *)eb->desc->buf - 8);
    memcpy(eb->desc->buf, &saved, sizeof(saved));

    desc = eb->desc;
    desc->buf->len -= 4;
    desc->buf->single = 0;
    eb->prefix_len -= 4;
    desc->size -= 4;
    desc->length -= 4;

    return 0;
}

WIFI_IRAM_SECTION(8) void ppHEAMPDU2Normal(struct esf_buf *eb)
{
    struct esf_dma_desc *desc = eb->desc;

    eb->payload_len = desc->buf->len - eb->prefix_len + 4;
    desc->sosf = 0;
    eb->txinfo->flags &= 0xffb3feff;
    rcGetSched(eb->trc, eb->txinfo);
    ppCalFrameTimes(eb);
    eb->last_desc->eof = 1;
    if (eb->bit14) {
        eb->txinfo->tries = 0;
        eb->txinfo->byte6 = 0;
        eb->txinfo->byte7 = 0;
        uint8_t *flags = &eb->txinfo->he_flags.byte50;

        *flags &= ~4;
        return;
    }
    struct esf_tx_info *txinfo = eb->txinfo;
    uint8_t *flags = &txinfo->he_flags.byte50;

    if ((txinfo->flags & PP_TXINFO_FLAG_HE) && (uint8_t)(txinfo->rate - 16) < 20) {
        *flags |= 4;
        ppCalTxHEAMPDULength(eb);
        return;
    }
    if ((txinfo->flags & PP_TXINFO_FLAG_BIT24) && (uint8_t)(txinfo->rate - 16) < 20) {
        *flags |= 4;
        ppCalTxAMPDULength(eb);
        return;
    }
    txinfo->tries = 0;
    txinfo->byte6 = 0;
    txinfo->byte7 = 0;
    *flags &= ~4;
    ppRemoveHTC(eb);
}

WIFI_IRAM_SECTION(9) uint16_t ppCheckTxRTS(struct esf_buf *eb, uint32_t length)
{
    struct esf_tx_info *txinfo = eb->txinfo;
    uint16_t total = length;

    if (txinfo->txop_duration_rts_threshold) {
        if (txinfo->rts_threshold < length)
            txinfo->flags |= PP_TXINFO_FLAG_PROTECTION;
    } else {
        uint16_t payload_len = eb->payload_len;

        eb->payload_len = length - eb->prefix_len;
        if (lmacIsLongFrame(eb))
            eb->txinfo->flags |= PP_TXINFO_FLAG_PROTECTION;
        eb->payload_len = payload_len;
    }

    if (eb->txinfo->flags & PP_TXINFO_FLAG_PROTECTION) {
        uint8_t mcs = eb->txinfo->rate;

        if (mcs >= 26)
            mcs -= 26;
        else
            mcs -= 16;
        total += estimated_rts_cts_len[mcs];
    }
    return total;
}

WIFI_IRAM_SECTION(10) uint16_t ppCheckTxHEAMPDUlength(struct esf_buf *eb, uint32_t length, struct esf_buf *next)
{
    uint32_t q = eb->txinfo->ac;
    struct esf_tx_head *first = (struct esf_tx_head *)eb->desc->buf;
    struct esf_tx_head *head = (struct esf_tx_head *)next->desc->buf;
    struct trc *trc = eb->trc;
    struct esf_tx_info *txinfo;
    uint8_t gi_ltf = 0;
    uint16_t len;
    uint16_t sub_len;
    uint16_t limit;

    if (!pTxRx->ac[next->txinfo->ac].winsize)
        return 0;

    if (((head->head.seqno - first->head.seqno) & 0xff) >= pTxRx->ac[q].winsize)
        return 0;

    len = roundup2(head->head.len + 4, 4);
    if (!(eb->txinfo->flags & PP_TXINFO_FLAG_BIT24)) {
        if (eb->txinfo->gi_ltf > 1)
            gi_ltf = eb->txinfo->gi_ltf - 1;
        ppCalDeliNum(eb, len, next);
    }

    sub_len = ppCalSubFrameLength(next);
    if (q != next->txinfo->ac) {
        WIFI_LOGW(11, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "qid:%d, TO_TX_DESC(curr_eb)->qid:%d", q,
                  next->txinfo->ac);
        PP_HE_ASSERT_FAIL(12, 593);
    }

    switch (trc->byte134) {
    case 2:
    case 3:
    case 4:
    case 5:
        length += sub_len;
        limit = 0;
        txinfo = eb->txinfo;
        if (!(txinfo->flags & PP_TXINFO_FLAG_BIT24)) {
            limit = rx11AXRate2AMPDULimit(0, txinfo->rate, gi_ltf, txinfo->lmac_ac);
            txinfo = eb->txinfo;
            if (txinfo->dcm)
                limit >>= 1;
            if (txinfo->flags & PP_TXINFO_FLAG_PROTECTION) {
                uint8_t mcs = txinfo->rate > 25 ? txinfo->rate - 26 : txinfo->rate - 16;

                length += estimated_rts_cts_len[mcs];
            } else {
                length = ppCheckTxRTS(eb, length);
            }
        }

        if (!pTxRx->ac[q].ampdu_limit_reached && limit < length) {
            if (trc->byte134 == 2 || trc->byte134 == 3)
                return 0;
            pTxRx->ac[q].ampdu_limit_reached = true;
        }

        if (!sub_len)
            return 0;

        return ppCalSubFrameLength(next);

    default:
        WIFI_LOGW(13, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(10), "unknown phy type:%d", trc->byte134);
        PP_HE_ASSERT_FAIL(14, 630);
    }
}

WIFI_IRAM_SECTION(15) void ppCertSetRate(struct esf_buf *eb)
{
    if (esp_wifi_cert_tx_mcs != -1)
        eb->txinfo->rate = esp_wifi_cert_tx_mcs + 16;

    if (esp_wifi_cert_tx_ltf != -1 && esp_wifi_cert_tx_gi != -1) {
        if (esp_wifi_cert_tx_ltf != 2 && esp_wifi_cert_tx_ltf != 4) {
            WIFI_LOGW(16, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(4), "(cert)unexpected ltf:%d, gi:%d",
                      esp_wifi_cert_tx_ltf, esp_wifi_cert_tx_gi);
            PP_HE_ASSERT_FAIL(17, 659);
        }

        if (esp_wifi_cert_tx_gi != 1 && esp_wifi_cert_tx_gi != 2 && esp_wifi_cert_tx_gi != 4) {
            WIFI_LOGW(18, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(4), "(cert)ltf:%d, unexpected gi:%d ",
                      esp_wifi_cert_tx_ltf, esp_wifi_cert_tx_gi);
            PP_HE_ASSERT_FAIL(19, 663);
        }

        if (esp_wifi_cert_tx_ltf == 2) {
            if (esp_wifi_cert_tx_gi == 1)
                eb->txinfo->gi_ltf = 1;
            else if (esp_wifi_cert_tx_gi == 2)
                eb->txinfo->gi_ltf = 2;
        } else if (esp_wifi_cert_tx_gi == 4) {
            eb->txinfo->gi_ltf = 3;
        }
    }

    if (esp_wifi_cert_tx_ersu == 1) {
        struct esf_tx_info *txinfo = eb->txinfo;
        txinfo->tx_format = 7;
        if (txinfo->rate > 25 ? txinfo->rate > 28 : txinfo->rate > 18)
            txinfo->rate = 18;
    }
}

WIFI_IRAM_SECTION(20) void ppSelectTxFormat(struct esf_buf *eb, bool single)
{
    struct esf_tx_info *txinfo = eb->txinfo;

    if (!(txinfo->flags & PP_TXINFO_FLAG_BIT14))
        rcGetAmpduSched(eb->trc, txinfo);

    txinfo = eb->txinfo;
    if (single) {
        txinfo->flags |= PP_TXINFO_FLAG_BIT30;
        rcGetSMPDURate(txinfo);
    } else {
        txinfo->he_dcm.dcm = 0;
        txinfo->byte47 = (txinfo->byte47 & ~(PP_TXINFO_BYTE47_BIT3 | PP_TXINFO_BYTE47_FORMAT_M)) |
                         (PP_TXINFO_FORMAT_HE_TB << PP_TXINFO_BYTE47_FORMAT_S);
    }

    txinfo = eb->txinfo;
    if (txinfo->gi_ltf != 3) {
        uint8_t gi_ltf = 1;

        if (txinfo->rate < 26)
            gi_ltf = 2;
        txinfo->gi_ltf = gi_ltf;
    }
}

uint16_t ppCalTxHESMPDULength(struct esf_buf *eb)
{
    struct esf_tx_head *head = (struct esf_tx_head *)eb->desc->buf;
    uint16_t length = roundup2(head->head.len, 4);

    ppCalDeliNum(eb, length, eb);
    length = ppCalSubFrameLength(eb);
    eb->txinfo->he_flags.smpdu = 1;
    eb->ampdu_count = 1;
    eb->txinfo->byte42 = 1;
    return length;
}

WIFI_IRAM_SECTION(21) struct esf_buf *ppCalTxHEAMPDULength(struct esf_buf *eb)
{
    struct esf_buf head;
    struct esf_buf *prev;
    struct esf_buf *cur;
    struct esf_buf *last;
    struct tx_rx_ac *ac;
    uint32_t q;
    uint32_t len;
    uint16_t sub;
    bool single;

    if (!eb)
        PP_HE_ASSERT_FAIL(22, 722);

    ppSelectTxFormat(eb, eb->txinfo->he_smpdu);
    ppCertSetRate(eb);
    memset(&head, 0, sizeof(head));
    q = eb->txinfo->ac;
    pTxRx->ac[q].ampdu_limit_reached = false;
    pTxRx->ac[q].ht20_eof_num = 1;
    pTxRx->ac[q].ht40_eof_num = 1;
    pTxRx->ac[q].ht20_len = 0;
    pTxRx->ac[q].winsize = eb->winsize;
    head.next = eb;
    eb->ampdu_count = 0;
    eb->txinfo->byte42 = 0;
    eb->txinfo->byte46 = 0;

    single = !eb->winsize || eb->txinfo->he_smpdu;
    if (single) {
        len = ppCalTxHESMPDULength(eb);
        prev = eb;
    } else {
        len = 0;
        prev = &head;
    }

    if (eb->txinfo->txop_duration_rts_threshold)
        eb->txinfo->rts_threshold = ic_get_he_rts_threshold_bytes(
            (eb->txinfo->byte47 & (PP_TXINFO_BYTE47_BIT3 | PP_TXINFO_BYTE47_FORMAT_M)) ==
                PP_TXINFO_FORMAT_HE_TB << PP_TXINFO_BYTE47_FORMAT_S,
            eb->txinfo->gi_ltf, eb->txinfo->rate >= 26 ? eb->txinfo->rate - 26 : eb->txinfo->rate - 16,
            eb->txinfo->dcm ? true : false);

    while (!single && (cur = prev->next)) {
        cur->last_desc->eof = 0;
        cur->desc->buf->single = 0;
        sub = ppCheckTxHEAMPDUlength(eb, len, cur);
        if (sub) {
            eb->ampdu_count++;
            eb->txinfo->byte42 += !pTxRx->ac[q].ampdu_limit_reached;
        }
        ac = &pTxRx->ac[q];
        if (ac->ampdu_limit_reached && !ac->ht20_len) {
            prev->last_desc->eof = 1;
            ac->ht40_eof_num = 2;
            ac->ht20_len = len - ppEmptyDelimiterLength(prev);
        }
        if (!sub) {
            if (!eb->ampdu_count)
                return NULL;

            prev->last_desc->next = NULL;
            for (last = prev; last->next; last = last->next)
                last->next->last_desc->next = NULL;
            prev->next = NULL;
            g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
            last->next = pTxRx->ac[q].pending_head;
            if (!last->next)
                pTxRx->ac[q].pending_tail = &last->next;
            pTxRx->ac[q].pending_head = cur;
            g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
            break;
        }
        len += sub;
        prev = cur;
    }

    if (!(eb->txinfo->flags & PP_TXINFO_FLAG_AMPDU))
        len = ppCalSubFrameLength(eb);

    while (!single && (cur = pTxRx->ac[q].pending_head)) {
        if (!(cur->txinfo->flags & PP_TXINFO_FLAG_HE) &&
            !(cur->txinfo->flags & (PP_TXINFO_FLAG_BIT24 | PP_TXINFO_FLAG_BIT18)))
            break;

        lmacAdjustTimestamp(cur);
        cur->last_desc->eof = 0;
        cur->desc->buf->single = 0;
        sub = ppCheckTxHEAMPDUlength(eb, len, cur);
        if (sub) {
            eb->ampdu_count++;
            eb->txinfo->byte42 += !pTxRx->ac[q].ampdu_limit_reached;
        }
        ac = &pTxRx->ac[q];
        if (ac->ampdu_limit_reached && !ac->ht20_len) {
            prev->last_desc->eof = 1;
            ac->ht40_eof_num = 2;
            ac->ht20_len = len - ppEmptyDelimiterLength(prev);
        }
        if (!sub)
            break;

        pTxRx->ac[q].pending_head = pTxRx->ac[q].pending_head->next;
        if (!pTxRx->ac[q].pending_head)
            pTxRx->ac[q].pending_tail = &pTxRx->ac[q].pending_head;
        ppAdd2AMPDUTail(prev, cur);
        len += sub;
        prev = cur;
    }

    len -= ppEmptyDelimiterLength(prev);
    ppAssembleAMPDU(eb, prev, len);
    eb->txinfo->byte46 = eb->ampdu_count;
    if (!pTxRx->ac[q].ht20_len)
        pTxRx->ac[q].ht20_len = len;
    else if (pTxRx->ac[q].ht20_len == len)
        pTxRx->ac[q].ht40_eof_num = 1;
    pTxRx->ac[q].ampdu = eb;
    ppPauseTxAMPDU(q);

    return eb;
}

bool pp_check_pending_data(void)
{
    struct esf_buf *eb = pTxRx->wait_txq[0].head;

    if (!eb)
        return false;

    return !(eb->txinfo->flags & PP_TXINFO_FLAG_BIT1);
}
