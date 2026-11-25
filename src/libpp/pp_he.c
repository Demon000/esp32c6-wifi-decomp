#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "pp_api.h"
#include "pp_types.h"
#include "wifi_mac_reg.h"

extern struct tx_rx_cxt *pTxRx;

int roundup2(int x, int n);
void ppResumeTxAMPDU(uint8_t q);
int ppCalDeliNum(struct esf_buf *eb, int len, struct esf_buf *eb2);
void rcGetAmpduSched(struct trc *trc, struct esf_tx_info *txinfo);
void rcGetSMPDURate(struct esf_tx_info *txinfo);
struct esf_buf *ppCalTxHEAMPDULength(struct esf_buf *eb);
struct esf_buf *ppCalTxAMPDULength(struct esf_buf *eb);
int ppRemoveHTC(struct esf_buf *eb);

uint32_t estimated_rts_cts_len[10] = { 130, 234, 336, 379, 568, 758, 852, 947, 1136, 1262 };

WIFI_IRAM_SECTION(2) uint32_t get_estimated_batime(uint8_t mcs)
{
    uint32_t time;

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
        uint8_t *flags = (uint8_t *)eb->txinfo + 50;

        *flags &= ~4;
        return;
    }
    struct esf_tx_info *txinfo = eb->txinfo;
    uint8_t *flags = (uint8_t *)txinfo + 50;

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
    uint32_t *retry = (uint32_t *)((uint8_t *)txinfo + 4);
    uint32_t queue = *retry & 0xff;

    *flags &= ~4;
    *retry = queue;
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

struct he_smpdu_tx_flags {
    uint8_t : 2;
    uint8_t smpdu : 1;
    uint8_t : 5;
};

struct he_dcm_tx_flags {
    uint8_t : 7;
    uint8_t dcm : 1;
};

uint16_t ppCalTxHESMPDULength(struct esf_buf *eb)
{
    struct esf_tx_head *head = (struct esf_tx_head *)eb->desc->buf;
    uint16_t length = roundup2(head->head.len, 4);

    ppCalDeliNum(eb, length, eb);
    length = ppCalSubFrameLength(eb);
    struct he_smpdu_tx_flags *flags = (void *)((uint8_t *)eb->txinfo + 50);

    flags->smpdu = 1;
    eb->ampdu_count = 1;
    eb->txinfo->byte42 = 1;
    return length;
}

bool pp_check_pending_data(void)
{
    struct esf_buf *eb = pTxRx->wait_txq[0].head;

    if (!eb)
        return false;

    return !(eb->txinfo->flags & PP_TXINFO_FLAG_BIT1);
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
        struct he_dcm_tx_flags *flags = (void *)((uint8_t *)txinfo + 49);

        flags->dcm = 0;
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
