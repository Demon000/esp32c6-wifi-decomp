#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "esp_private/esp_wifi_he_private.h"

#include "ieee80211.h"
#include "pp_api.h"
#include "pp_types.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"
#include "wifi_phy_rate.h"

/* A failed internal check logs the function and the vendor's source line. */
#define HAL_IPENCIL(n, line) \
    WIFI_LOGW(n, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(13), "ipencil %s %d\n", __func__, line)

extern void test_disable_edca_tx(uint32_t queue);
extern void esp_test_tx_process_txq_state(enum hal_txq_state_kind kind, uint32_t *state);
extern int hal_he_get_mplen_addr_start(uint32_t queue);
extern int hal_he_get_mplen_addr_end(uint32_t queue, uint8_t winsize);
extern void dbg_hal_check_set_mplen_bitmap(struct esf_buf *eb, uint32_t queue, uint32_t *txq_bitmap,
                                           uint32_t be_high_bitmap);
extern void dbg_hal_check_clr_mplen_bitmap(struct esf_buf *eb, uint32_t queue, uint32_t *txq_bitmap,
                                           uint32_t be_high_bitmap);
extern void hal_he_set_tx_protection(uint32_t queue, uint32_t enable, uint32_t bit13,
                                     uint32_t txop_duration_rts_threshold, uint32_t rts_threshold);
extern uint32_t hal_he_get_bss_color(uint32_t ifidx);
extern uint32_t esp_wifi_cert_tx_bcc;
extern struct lmac_txq *GetAccess(uint32_t queue);
extern int is_use_muedca(uint32_t queue);
extern void esp_test_tx_enab_statistics(uint32_t queue);

extern uint32_t complete_ena_tb_seqno;
extern uint32_t complete_ena_tb_final;
extern uint32_t complete_ena_tb_count;
extern uint8_t esp_test_is_disable_edca[8];
extern uint8_t esp_test_tx_statistics_aci_bitmap;

int mac_tx_set_plcp0(struct lmac_txq *txq);
int mac_tx_set_plcp1(struct lmac_txq *txq);
int mac_tx_get_rts_rate(int rate);
int mac_tx_set_mplen(struct esf_buf *eb, uint32_t queue, int first);
int mac_tx_set_hesig(struct lmac_txq *txq, struct tx_rx_cxt *cxt);
int mac_tx_set_legacysig(struct lmac_txq *txq, struct tx_rx_cxt *cxt);
int mac_tx_set_txop_q(struct lmac_txq *txq);
extern int mac_tx_set_pti(struct lmac_txq *txq);
int mac_tx_set_len(struct lmac_txq *txq, struct tx_rx_cxt *cxt);

static uint32_t s_mplen_be_high_bitmap;
static uint32_t s_mplen_txq_bitmap[4];
static struct phy_max_pwr s_phy_get_max_pwr[WIFI_PHY_RATE_MAX];

void hal_init_tx_pwr(void)
{
    for (int rate = 0; rate < WIFI_PHY_RATE_MAX; rate++)
        phy_get_max_pwr(rate, &s_phy_get_max_pwr[rate]);

    hal_init_tb_power();
    hal_init_imrsp_power();
}

void hal_set_tx_pwr(wifi_phy_rate_t rate, int8_t pwr)
{
    s_phy_get_max_pwr[rate].pwr[0] = pwr;
}

int8_t hal_get_tx_pwr(uint32_t rate, uint32_t arg1)
{
    if (rate > 25)
        return s_phy_get_max_pwr[rate - 10].pwr[0];

    return s_phy_get_max_pwr[rate].pwr[0];
}

void hal_set_tx_min_pwr(uint32_t pwr)
{
    WIFI_SET_FIELD(WIFI_TX_MIN_PWR_REG, WIFI_TX_MIN_PWR, pwr);
}

int8_t hal_get_tx_min_pwr(void)
{
    return (WIFI_TX_MIN_PWR_REG >> WIFI_TX_MIN_PWR_S) | WIFI_TX_MIN_PWR_SIGN;
}

WIFI_IRAM_SECTION(2) int mac_tx_set_plcp0(struct lmac_txq *txq)
{
    struct esf_buf *eb = txq->eb;
    union esf_buf_head *head = eb->desc->buf;
    union wifi_txq_plcp0 plcp0 = { .val = 0 };

    plcp0.desc = (uint32_t)eb->desc;
    plcp0.bit20 = 0;
    plcp0.bit21 = 1;
    plcp0.bit22 = 1;
    plcp0.bit23 = 0;
    plcp0.ack_type = 0;
    plcp0.bits27 = 0;
    plcp0.start = 0;

    uint32_t flags = eb->txinfo->flags;

    if (!(flags & (PP_TXINFO_FLAG_BIT10 | PP_TXINFO_FLAG_BIT1)) &&
        (flags & (PP_TXINFO_FLAG_BIT30 | PP_TXINFO_FLAG_AMPDU | PP_TXINFO_FLAG_BIT19)) != PP_TXINFO_FLAG_AMPDU) {
        if (flags & PP_TXINFO_FLAG_BIT20) {
            plcp0.ack_type = 3;
        } else {
            plcp0.ack_type = ((flags >> PP_TXINFO_FLAG_BIT19_S) & 1) + 1;
            if (flags & PP_TXINFO_FLAG_HE) {
                if (flags & PP_TXINFO_FLAG_BIT30) {
                    if (eb->ampdu_count != 1)
                        HAL_IPENCIL(3, 210);
                    plcp0.ack_type = eb->bit12 ? 5 : 1;
                } else {
                    plcp0.ack_type = 2;
                }
            }
        }
    }

    WIFI_TXQ_PLCP0_REG(txq->queue) = plcp0.val;

    if (!(eb->txinfo->flags & PP_TXINFO_FLAG_HE) &&
        (eb->txinfo->txop_duration_rts_threshold || eb->txinfo->rts_threshold)) {
        WIFI_LOGW(4, WIFI_LOG_MODULE_5, WIFI_LOG_SUBMODULE(0),
                  "(tx)unexpected, non-he, txop_duration_rts_threshold:%d(unit:32us), rts_threshold:%d(bytes), "
                  "seqno:%d, ampdu_count:%d, ampdu:%d, single:%d, ",
                  eb->txinfo->txop_duration_rts_threshold, eb->txinfo->rts_threshold, eb->seqno, eb->ampdu_count,
                  (eb->txinfo->flags & (PP_TXINFO_FLAG_BIT24 | PP_TXINFO_FLAG_BIT18)) != 0, head->single);
        HAL_IPENCIL(5, 262);
    }

    hal_he_set_tx_protection(txq->queue, (eb->txinfo->flags & PP_TXINFO_FLAG_PROTECTION) != 0, eb->txinfo->bit13,
                             eb->txinfo->txop_duration_rts_threshold, eb->txinfo->rts_threshold);

    return 0;
}

WIFI_IRAM_SECTION(6) int mac_tx_set_plcp1(struct lmac_txq *txq)
{
    struct esf_buf *eb = txq->eb;
    union esf_buf_head *frame = eb->desc->buf;
    union wifi_txq_plcp1 plcp1 = { .val = 0 };
    struct esf_tx_info *txinfo = eb->txinfo;
    uint8_t rate = txinfo->rate;
    uint32_t flags = txinfo->flags;
    uint8_t mcs_rate = rate - WIFI_PHY_RATE_MCS0_LGI;

    if (mcs_rate < WIFI_PHY_RATE_MCS_COUNT) {
        if (flags & PP_TXINFO_FLAG_HE)
            plcp1.sig_mode = WIFI_TXQ_PLCP1_SIG_MODE_HE;
        else
            plcp1.sig_mode = WIFI_TXQ_PLCP1_SIG_MODE_HT;
    }
    plcp1.keyslot = txinfo->keyslot;
    plcp1.rate = rate >= WIFI_PHY_RATE_LORA_250K ? mcs_rate : rate;
    if (mcs_rate >= WIFI_PHY_RATE_MCS_COUNT)
        plcp1.len = frame->word;
    if ((flags & PP_TXINFO_FLAG_BIT14) && txinfo->bit18 && !(flags & PP_TXINFO_FLAG_HE))
        plcp1.bit29 = 1;

    WIFI_TXQ_PLCP1_REG(txq->queue) = plcp1.val;

    return 0;
}

WIFI_IRAM_SECTION(7) int mac_tx_get_rts_rate(int rate)
{
    if (rate >= WIFI_PHY_RATE_MCS0_LGI && rate <= WIFI_PHY_RATE_MCS9_SGI) {
        if ((rate > WIFI_PHY_RATE_MCS9_LGI ? rate - WIFI_PHY_RATE_MCS0_SGI : rate - WIFI_PHY_RATE_MCS0_LGI) == 0)
            return WIFI_PHY_RATE_6M;
        if ((rate > WIFI_PHY_RATE_MCS9_LGI ? rate - WIFI_PHY_RATE_MCS0_SGI : rate - WIFI_PHY_RATE_MCS0_LGI) <= 2)
            return WIFI_PHY_RATE_12M;
        if ((rate > WIFI_PHY_RATE_MCS9_LGI ? rate - WIFI_PHY_RATE_MCS0_SGI : rate - WIFI_PHY_RATE_MCS0_LGI) >= 3)
            return WIFI_PHY_RATE_24M;
    }

    if (rate >= WIFI_PHY_RATE_48M) {
        switch (rate) {
        case WIFI_PHY_RATE_48M:
        case WIFI_PHY_RATE_24M:
        case WIFI_PHY_RATE_54M:
        case WIFI_PHY_RATE_36M:
            return WIFI_PHY_RATE_24M;

        case WIFI_PHY_RATE_6M:
        case WIFI_PHY_RATE_9M:
            return WIFI_PHY_RATE_6M;

        case WIFI_PHY_RATE_12M:
        case WIFI_PHY_RATE_18M:
            return WIFI_PHY_RATE_12M;

        default:
            break;
        }
    } else if (rate == WIFI_PHY_RATE_1M_L) {
        return WIFI_PHY_RATE_1M_L;
    }

    if (rate >= WIFI_PHY_RATE_2M_L && rate <= WIFI_PHY_RATE_11M_L)
        return WIFI_PHY_RATE_2M_L;
    if (rate >= WIFI_PHY_RATE_2M_S && rate <= WIFI_PHY_RATE_11M_S)
        return WIFI_PHY_RATE_2M_S;

    return WIFI_PHY_RATE_1M_L;
}

WIFI_IRAM_SECTION(8) int mac_tx_set_len(struct lmac_txq *txq, struct tx_rx_cxt *cxt)
{
    struct esf_buf *eb = txq->eb;
    union esf_buf_head *head = eb->desc->buf;
    struct esf_tx_info *txinfo = eb->txinfo;
    uint8_t rate = txinfo->rate;
    uint32_t ac = txinfo->ac;
    bool bit1 = txinfo->bits12 == 1;
    uint8_t rts_rate = mac_tx_get_rts_rate(rate);
    uint8_t mcs_rate = rate - WIFI_PHY_RATE_MCS0_LGI;
    uint32_t bits22 = 1;

    if (mcs_rate < WIFI_PHY_RATE_MCS_COUNT)
        bits22 = cxt->ac[ac].ht20_eof_num & 3;

    uint32_t plcp2 = bits22 << WIFI_TXQ_PLCP2_BITS22_S | bit1 << WIFI_TXQ_PLCP2_BIT1_S |
                     rts_rate << WIFI_TXQ_PLCP2_RTS_RATE_S | WIFI_TXQ_PLCP2_BIT2_M;

    WIFI_TXQ_PLCP2_REG(txq->queue) = plcp2;

    if (!(txinfo->flags & PP_TXINFO_FLAG_HE)) {
        rate = txinfo->rate;
        mcs_rate = rate - WIFI_PHY_RATE_MCS0_LGI;
        if (mcs_rate < WIFI_PHY_RATE_MCS_COUNT) {
            union wifi_txq_txlen_reg txlen;

            txlen = (union wifi_txq_txlen_reg){
                .len = txinfo->flags & PP_TXINFO_FLAG_AMPDU ? eb->payload_len + eb->prefix_len : head->len,
                .eof_num = cxt->ac[ac].ht40_eof_num & 3,
                .mcs = rate > WIFI_PHY_RATE_MCS9_LGI ? rate - WIFI_PHY_RATE_MCS0_SGI : mcs_rate,
            };
            WIFI_TXQ_TXLEN_REG(txq->queue) = txlen.val;
        }
    }

    return 0;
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

WIFI_IRAM_SECTION(9) int mac_tx_set_htsig(struct lmac_txq *txq, struct tx_rx_cxt *cxt)
{
    struct esf_buf *eb = txq->eb;
    struct trc *trc = eb->trc;
    uint32_t bit14 = eb->txinfo->flags & PP_TXINFO_FLAG_BIT14;

    if (!trc && !bit14) {
        WIFI_LOGW(10, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "<trc>invalid trc:%p, eb:%p, tx_desc:%p", trc, eb,
                  eb->txinfo);
        HAL_IPENCIL(11, 523);
        return 0;
    }

    uint32_t ac = eb->txinfo->ac;
    uint32_t ampdu = (eb->txinfo->flags >> PP_TXINFO_FLAG_AMPDU_S) & 1;
    union esf_buf_head *frame = eb->desc->buf;
    union wifi_txq_htsig htsig = { .val = 0 };
    uint16_t half130 = 0;

    if (trc) {
        half130 = trc->half130;
        htsig.cbw40 = (uint8_t)(trc->byte134 - 4) < 2;
    }
    if (bit14) {
        if (eb->txinfo->bit18)
            htsig.cbw40 = 1;
        else
            htsig.cbw40 = 0;
    }

    uint8_t rate = eb->txinfo->rate;

    htsig.mcs = rate > WIFI_PHY_RATE_MCS9_LGI ? rate - WIFI_PHY_RATE_MCS0_SGI : rate - WIFI_PHY_RATE_MCS0_LGI;
    if (ampdu)
        htsig.length = cxt->ac[ac].ht20_len;
    else
        htsig.length = frame->len;
    htsig.smoothing = 1;
    htsig.not_sounding = 1;
    htsig.reserved = 1;
    htsig.aggregation = ampdu;
    htsig.short_gi = rate >= WIFI_PHY_RATE_MCS0_SGI;

    WIFI_TXQ_HTSIG_REG(txq->queue) = htsig.val;

    if (ampdu && eb->payload_len + eb->prefix_len == cxt->ac[ac].ht20_len && cxt->ac[ac].ht40_eof_num != 1)
        HAL_IPENCIL(12, 567);

    volatile uint32_t *reg_54b0 = &WIFI_TXQ_REG_54B0(txq->queue);

    WIFI_SET_FIELD(*reg_54b0, WIFI_TXQ_REG_54B0_BITS0, eb->txinfo->byte42);
    WIFI_SET_FIELD(*reg_54b0, WIFI_TXQ_REG_54B0_BITS7, eb->txinfo->byte46);
    WIFI_SET_FIELD(*reg_54b0, WIFI_TXQ_REG_54B0_BITS14, eb->txinfo->byte42);

    volatile uint32_t *conf0 = &WIFI_TXQ_CONF0_REG(txq->queue);

    WIFI_SET_FIELD(*conf0, WIFI_TXQ_CONF0_BITS0, half130);
    WIFI_SET_FIELD(*conf0, WIFI_TXQ_CONF0_BITS10, half130);
    WIFI_SET_FIELD(*conf0, WIFI_TXQ_CONF0_BITS20, half130);

    mac_tx_set_len(txq, cxt);

    return 0;
}

WIFI_IRAM_SECTION(13) void hal_mac_tx_clr_mplen(struct esf_buf *eb, uint32_t queue)
{
    volatile uint32_t *mplen = &WIFI_TXQ_MPLEN_REG(queue);

    if (!(*mplen & WIFI_TXQ_MPLEN_SET_M))
        return;

    uint8_t index = (*mplen >> WIFI_TXQ_MPLEN_START_S) & WIFI_TXQ_MPLEN_START_M;
    int start = (int8_t)hal_he_get_mplen_addr_start(queue);

    if (eb && (index < start || index >= hal_he_get_mplen_addr_end(queue, eb->winsize)))
        HAL_IPENCIL(14, 600);

    int slot;

    if (queue == 2)
        slot = 0;
    else if (queue == 1)
        slot = 2;
    else if (queue == 0)
        slot = 1;
    else
        slot = 3;

    int count = 0;

    do {
        count++;
        if (wifi_he_get_hetb_tid_bitmap() == 1 && index >= 32)
            s_mplen_be_high_bitmap &= ~(1 << (index - 32));
        else
            s_mplen_txq_bitmap[slot] &= ~(1 << (index - start));

        uint32_t entry = WIFI_MPLEN_ENTRY_REG(index);

        if (index == WIFI_MPLEN_ENTRY_NONE)
            break;
        index = (entry >> WIFI_MPLEN_ENTRY_NEXT_S) & WIFI_MPLEN_ENTRY_NEXT_M;
    } while (index != WIFI_MPLEN_ENTRY_NONE);

    if (eb && eb->ampdu_count != count)
        HAL_IPENCIL(15, 654);

    *mplen &= ~WIFI_TXQ_MPLEN_SET_M;
    dbg_hal_check_clr_mplen_bitmap(eb, queue, s_mplen_txq_bitmap, s_mplen_be_high_bitmap);
}

WIFI_IRAM_SECTION(16) int mac_tx_set_mplen(struct esf_buf *eb, uint32_t queue, int first)
{
    union wifi_mplen_entry entry = { .len = eb->desc->buf->len };
    int start = hal_he_get_mplen_addr_start(queue);
    int8_t first_index = start;
    int end = hal_he_get_mplen_addr_end(queue, eb->winsize);
    int8_t last_index = end;
    uint8_t index = start;
    uint32_t *bitmap;
    uint32_t used;
    int slot;

    if (queue == 2)
        slot = 0;
    else if (queue == 1)
        slot = 2;
    else if (queue == 0)
        slot = 1;
    else
        slot = 3;

    bitmap = &s_mplen_txq_bitmap[slot];
    used = __builtin_popcount(*bitmap);
    dbg_hal_check_set_mplen_bitmap(eb, queue, s_mplen_txq_bitmap, s_mplen_be_high_bitmap);

    if (used != 32) {
        uint32_t bits = *bitmap;
        uint8_t bit = __builtin_ffs(~bits) - 1;

        *bitmap = 1 << bit | bits;
        index = bit;
    } else if (wifi_he_get_hetb_tid_bitmap() == 1) {
        uint32_t bits = s_mplen_be_high_bitmap;
        uint8_t bit = __builtin_ffs(~bits) - 1;

        s_mplen_be_high_bitmap = 1 << bit | bits;
        index = bit + 32;
    } else {
        HAL_IPENCIL(17, 714);
    }

    index += start;

    if (index < first_index || index > last_index) {
        WIFI_LOGW(18, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
                  "(set)ac:%d, idx:%d[%d, %d], winsize:%d, ampdu_count:%d, seqno:%d, bitmap_idx:%d, "
                  "be_high:0x%x(%d), be:0x%x(%d), vo:0x%x(%d), vi:0x%x(%d), bk:0x%x(%d), is_qosnull:%d, eof:%d",
                  queue, index, first_index, last_index, eb->winsize, eb->ampdu_count, eb->seqno, index,
                  s_mplen_be_high_bitmap, __builtin_popcount(s_mplen_be_high_bitmap),
                  s_mplen_txq_bitmap[0], __builtin_popcount(s_mplen_txq_bitmap[0]),
                  s_mplen_txq_bitmap[1], __builtin_popcount(s_mplen_txq_bitmap[1]),
                  s_mplen_txq_bitmap[2], __builtin_popcount(s_mplen_txq_bitmap[2]),
                  s_mplen_txq_bitmap[3], __builtin_popcount(s_mplen_txq_bitmap[3]),
                  eb->txinfo->is_qosnull, eb->last_desc->eof);
    }
    if (index < first_index || index > last_index)
        HAL_IPENCIL(19, 731);

    if (eb->last_desc->eof) {
        WIFI_SET_FIELD(WIFI_TXQ_REG_54A8(queue), WIFI_TXQ_REG_54A8_BITS0, index);
        entry.next = WIFI_MPLEN_ENTRY_NONE;
    } else {
        entry.next = index + 1;
    }
    WIFI_MPLEN_ENTRY_REG(index) = entry.val;

    return index;
}

WIFI_IRAM_SECTION(20) int mac_tx_set_tb(struct lmac_txq *txq, struct tx_rx_cxt *cxt)
{
    struct esf_buf *eb = txq->eb;

    if (!(((uint32_t)wifi_he_get_hetb_tid_bitmap() >> eb->txinfo->tid) & 1))
        return 0;

    uint32_t queue = txq->queue;
    union wifi_txq_mplen mplen = { .val = 0 };

    mplen.set = 1;
    mplen.tid = eb->txinfo->tid;
    mplen.bits4 = queue;
    mplen.bit2 = (WIFI_TXQ_MPLEN_REG(queue) & WIFI_TXQ_MPLEN_BIT2_M) != 0;
    WIFI_TB_REG_4DB8(queue & 3) |= WIFI_TB_REG_4DB8_BIT8_M;
    mplen.start = mac_tx_set_mplen(eb, queue, 1);

    volatile uint32_t *mplen_reg = &WIFI_TXQ_MPLEN_REG(txq->queue);
    uint32_t seqno = eb->seqno;

    *mplen_reg = mplen.val;
    txq->tb_final = seqno;

    uint32_t len = eb->msdu_len;
    int count = 1;

    for (struct esf_buf *cur = eb, *next; (next = cur->next); cur = next) {
        next->ampdu_count = cur->ampdu_count;
        count++;
        mac_tx_set_mplen(next, txq->queue, 0);
        len += eb->msdu_len;
        txq->tb_final = next->seqno;
    }

    if (eb->ampdu_count != count)
        HAL_IPENCIL(21, 827);

    WIFI_SET_FIELD(WIFI_TXQ_REG_4D74(txq->queue), WIFI_TXQ_REG_4D74_BITS0, len);
    WIFI_TB_QUEUES_REG |= 1 << txq->queue;

    return 0;
}

WIFI_IRAM_SECTION(22) int mac_tx_set_hesig(struct lmac_txq *txq, struct tx_rx_cxt *cxt)
{
    struct esf_buf *eb = txq->eb;
    union esf_buf_head *head = eb->desc->buf;
    struct trc *trc = eb->trc;

    if (!trc && !(eb->txinfo->flags & PP_TXINFO_FLAG_BIT14)) {
        WIFI_LOGW(23, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "<trc>invalid trc:%p, eb:%p, tx_desc:%p", trc, eb,
                  eb->txinfo);
        HAL_IPENCIL(24, 862);
        return 0;
    }

    struct esf_tx_info *txinfo = eb->txinfo;
    uint32_t ac = txinfo->ac;
    uint8_t rate = txinfo->rate;
    union wifi_txq_hesig_a1 sig_a1 = { .val = 0 };

    sig_a1.format = 1;
    sig_a1.beam_change = 1;
    sig_a1.ul_dl = !txinfo->ifidx;
    sig_a1.mcs = rate > WIFI_PHY_RATE_MCS9_LGI ? rate - WIFI_PHY_RATE_MCS0_SGI : rate - WIFI_PHY_RATE_MCS0_LGI;
    sig_a1.dcm = txinfo->dcm;
    sig_a1.bss_color = txinfo->bit19 ? hal_he_get_bss_color(txinfo->ifidx) : 0;
    sig_a1.reserved = 1;

    if (!eb->txinfo->gi_ltf) {
        WIFI_LOGW(25, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "(he)unexpected gi_ltf, gi_ltf_size:%d, seqno:%d",
                  eb->txinfo->gi_ltf, eb->seqno);
        HAL_IPENCIL(26, 909);
    }
    sig_a1.gi_ltf = eb->txinfo->gi_ltf;

    struct wifi_hesig_a2 sig_a2 = { 0 };

    sig_a2.txop = 127;
    sig_a2.coding = esp_wifi_cert_tx_bcc != 1;
    sig_a2.ldpc_extra = 1;

    union esf_buf_head head_word = { .word = head->word };

    sig_a2.pre_fec_padding = head_word.pre_fec_padding == 4 ? 0 : head_word.pre_fec_padding;

    uint8_t queue = txq->queue;

    sig_a2.pe_disambiguity = head_word.pe_disambiguity;
    sig_a2.reserved = 1;
    sig_a1.bits26 = 0x3f;

    WIFI_TXQ_HESIG_A1_REG(queue) = sig_a1.val;

    uint32_t a2 = eb->bit12 ? 1u << WIFI_TXQ_HESIG_A2_BIT28_S : 0;

    a2 |= ((eb->txinfo->byte47 & (PP_TXINFO_BYTE47_FORMAT_M | PP_TXINFO_BYTE47_BIT3)) ==
           (PP_TXINFO_FORMAT_HE_TB << PP_TXINFO_BYTE47_FORMAT_S | PP_TXINFO_BYTE47_BIT3))
          << WIFI_TXQ_HESIG_A2_BIT10_S;
    a2 |= cxt->ac[ac].ht20_len << WIFI_TXQ_HESIG_A2_LEN_S;
    a2 |= (*(uint32_t *)&sig_a2 >> WIFI_TXQ_HESIG_A2_SIG_SHIFT) & WIFI_TXQ_HESIG_A2_SIG_M;
    WIFI_TXQ_HESIG_A2_REG(queue) = a2;

    if (cxt->ac[ac].ht40_eof_num != 1) {
        WIFI_LOGW(27, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
                  "(he)unexpected, seqno:%d, ampdu_count:%d, ht40_len:%d, ht20_len:%d, ht20_eof_num:%d, "
                  "ht40_eof_num:%d",
                  eb->seqno, eb->ampdu_count, eb->payload_len + eb->prefix_len, cxt->ac[ac].ht20_len,
                  cxt->ac[ac].ht20_eof_num, cxt->ac[ac].ht40_eof_num);
        HAL_IPENCIL(28, 978);
    }

    uint8_t count = eb->ampdu_count;
    uint32_t counts = count << WIFI_TXQ_REG_54B0_BITS14_S | count << WIFI_TXQ_REG_54B0_BITS7_S | count;

    WIFI_TXQ_REG_54B0(txq->queue) = counts;

    volatile union wifi_txq_conf0 *conf0 = &WIFI_TXQ_CONF0(txq->queue);
    uint16_t half40 = eb->txinfo->half40;

    conf0->val = half40 << WIFI_TXQ_CONF0_BITS20_S | half40 << WIFI_TXQ_CONF0_BITS10_S | half40 |
                 conf0->protection << 31;

    mac_tx_set_len(txq, cxt);

    if (head->single && count != 1)
        HAL_IPENCIL(29, 1033);

    if (!eb->txinfo->bit16)
        mac_tx_set_tb(txq, cxt);

    return 0;
}

WIFI_IRAM_SECTION(30) int hal_mac_tx_set_ppdu(struct lmac_txq *txq, struct tx_rx_cxt *cxt)
{
    struct esf_buf *eb = txq->eb;

    if ((uint32_t)eb->desc->buf & 3)
        HAL_IPENCIL(31, 1093);

    mac_tx_set_plcp0(txq);
    mac_tx_set_plcp1(txq);
    WIFI_TXQ_MPLEN_REG(txq->queue) &= ~WIFI_TXQ_MPLEN_SET_M;

    struct esf_tx_info *txinfo = eb->txinfo;
    uint8_t rate = txinfo->rate;
    int rts_rate = mac_tx_get_rts_rate(rate);
    uint32_t rts_pwr = s_phy_get_max_pwr[rts_rate].pwr[0] << WIFI_TXQ_TX_PWR_RTS_PWR0_S |
                       s_phy_get_max_pwr[rts_rate].pwr[1] << WIFI_TXQ_TX_PWR_RTS_PWR1_S;
    uint8_t mcs_rate = rate - WIFI_PHY_RATE_MCS0_LGI;

    if (mcs_rate >= WIFI_PHY_RATE_MCS_COUNT) {
        mac_tx_set_legacysig(txq, cxt);
        mac_tx_set_txop_q(txq);
        uint32_t tx_pwr = s_phy_get_max_pwr[txinfo->rate].pwr[0] | rts_pwr;

        WIFI_TXQ_TX_PWR_REG(txq->queue) = tx_pwr;
    } else {
        if (txinfo->flags & PP_TXINFO_FLAG_HE)
            mac_tx_set_hesig(txq, cxt);
        else
            mac_tx_set_htsig(txq, cxt);

        rate = eb->txinfo->rate;

        int8_t pwr0, pwr1;

        if (rate > 25) {
            pwr0 = s_phy_get_max_pwr[rate - 10].pwr[0];
            pwr1 = s_phy_get_max_pwr[rate - 10].pwr[1];
        } else {
            pwr0 = s_phy_get_max_pwr[rate].pwr[0];
            pwr1 = s_phy_get_max_pwr[rate].pwr[1];
        }

        uint32_t tx_pwr = pwr1 << WIFI_TXQ_TX_PWR_PWR1_S | (pwr0 | rts_pwr);

        WIFI_TXQ_TX_PWR_REG(txq->queue) = tx_pwr;
    }

    mac_tx_set_pti(txq);

    return 0;
}

int mac_tx_set_legacysig(struct lmac_txq *txq, struct tx_rx_cxt *cxt)
{
    mac_tx_set_len(txq, cxt);

    return 0;
}

int mac_tx_set_duration2(struct lmac_txq *txq)
{
    return 0;
}

WIFI_IRAM_SECTION(32) int hal_mac_tx_config_timeout(struct lmac_txq *txq, int timeout)
{
    if (esp_test_is_disable_edca[txq->queue]) {
        test_disable_edca_tx(txq->queue);
        return 0;
    }

    volatile uint32_t *conf = &WIFI_TXQ_CONF_REG(txq->queue);
    uint64_t value = txq->eb->txinfo->timeout >> 10;

    if (value > WIFI_TXQ_CONF_TIMEOUT_M)
        value = WIFI_TXQ_CONF_TIMEOUT_M;
    if (value < timeout)
        value = timeout;
    WIFI_SET_FIELD(*conf, WIFI_TXQ_CONF_TIMEOUT, value);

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
        (((uint32_t)wifi_he_get_hetb_tid_bitmap() >> eb->txinfo->tid) & 1)) {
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

WIFI_IRAM_SECTION(35) int hal_mac_tx_get_blockack(uint8_t queue, struct hal_mac_tx_blockack *ba)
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
    *entry = (*entry & WIFI_TXOP_ENTRY_DESC_M) | (eb->desc->buf->word << WIFI_TXOP_ENTRY_LEN_S);
}

WIFI_IRAM_SECTION(37) int mac_tx_set_txop_q(struct lmac_txq *txq)
{
    struct esf_buf *eb = txq->eb;
    struct esf_tx_info *txinfo = eb->txinfo;
    volatile uint32_t *plcp2 = &WIFI_TXQ_PLCP2_REG(txq->queue);

    if (txq->txop_index <= 2) {
        int count = txq->txop_count;

        WIFI_SET_FIELD(*plcp2, WIFI_TXQ_PLCP2_TXOP_COUNT, count);
        WIFI_SET_FIELD(*plcp2, WIFI_TXQ_PLCP2_TXOP_INDEX, txq->txop_index);

        if (!(txinfo->flags & PP_TXINFO_FLAG_PROTECTION))
            WIFI_TXQ_CONF0_REG(txq->queue) &= ~WIFI_TXQ_CONF0_PROTECTION_M;
        else
            WIFI_TXQ_CONF0_REG(txq->queue) |= WIFI_TXQ_CONF0_PROTECTION_M;

        if ((txinfo->flags & PP_TXINFO_FLAG_BITS6_M) == PP_TXINFO_FLAG_BIT7)
            WIFI_TXQ_PLCP0_REG(txq->queue) |= WIFI_TXQ_PLCP0_BIT22_M;
        else
            WIFI_TXQ_PLCP0_REG(txq->queue) &= ~WIFI_TXQ_PLCP0_BIT22_M;

        struct esf_buf *cur = eb->next;

        for (uint8_t index = 1; cur; index++, cur = cur->next) {
            hal_mac_fill_hwtxop(cur, txq->txop_index, index);
            if (index == count)
                break;
        }
    } else {
        *plcp2 &= ~WIFI_TXQ_PLCP2_TXOP_COUNT_M;
    }

    return 0;
}

WIFI_IRAM_SECTION(38) bool hal_mac_tx_is_cbw40(uint32_t queue)
{
    return ((WIFI_TXQ_PMD_REG(queue) >> WIFI_TXQ_PMD_CBW_S) & 3) != 0;
}

int hal_mac_get_txq_pmd(uint32_t queue, struct hal_txq_pmd *pmd)
{
    uint32_t value = WIFI_TXQ_PMD_REG(queue);

    memcpy(pmd, &value, sizeof(value));
    pmd->bits16 = (value >> 16) & 0xff;

    return 0;
}

WIFI_IRAM_SECTION(39) uint32_t hal_mac_get_txq_state(enum hal_txq_state_kind kind)
{
    uint32_t state = 0;

    switch (kind) {
    case HAL_TXQ_STATE_ERROR:
        state = WIFI_TXQ_ERROR_REG & WIFI_TXQ_STATE_M;
        break;

    case HAL_TXQ_STATE_ERROR_HIGH:
        state = (WIFI_TXQ_ERROR_REG & WIFI_TXQ_ERROR_HIGH_M) >> WIFI_TXQ_ERROR_HIGH_S;
        break;

    case HAL_TXQ_STATE_COMPLETE:
        state = WIFI_TXQ_COMPLETE_REG & WIFI_TXQ_STATE_M;
        break;
    }

    if (esp_test_tx_statistics_aci_bitmap) {
        if (kind == HAL_TXQ_STATE_COMPLETE)
            esp_test_tx_process_txq_state(kind, &state);
        if (state & 0xf0)
            HAL_IPENCIL(40, 1344);
    }

    return state & 0xf;
}

WIFI_IRAM_SECTION(41) int hal_mac_clr_txq_state(enum hal_txq_state_kind kind, uint8_t queue)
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

WIFI_IRAM_SECTION(42) int hal_mac_get_txq_complete(struct lmac_txq *txq, uint8_t queue,
                                                  struct hal_txq_complete *complete, struct hal_txq_end *end)
{
    memset(complete, 0, sizeof(*complete));
    if (end) {
        memset(end, 0, sizeof(*end));
        end->ba = WIFI_TXQ_TB_ACK(queue).ba;
        end->ack = WIFI_TXQ_TB_ACK(queue).ack;
        end->bits28 = WIFI_TXQ_TB_ACK(queue).bits16;
        end->tb_sent = WIFI_TXQ_TB_STATUS(queue).tb_sent;
        end->last_tb = WIFI_TXQ_TB_STATUS(queue).last_tb;
        end->tb_sent_last = WIFI_TXQ_TB_LAST(queue).tb_sent_last;
        end->tb_times = WIFI_TXQ_TB_STATUS(queue).tb_times;
    }

    volatile uint32_t *pmd = &WIFI_TXQ_PMD_REG(queue);
    volatile uint32_t *result = &WIFI_TXQ_RESULT_REG(queue);
    complete->byte2 = *pmd >> WIFI_TXQ_PMD_BITS16_S;
    complete->cbw = (*pmd >> WIFI_TXQ_PMD_CBW_S) & 3;
    struct esf_buf *eb = txq ? txq->eb : NULL;

    if (txq && end && end->last_tb) {
        complete->state = *result >> WIFI_TXQ_RESULT_STATE_S;
        if (!end->tb_sent && !txq->muedca && complete->state && is_use_muedca(txq->queue)) {
            WIFI_LOGW(43, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
                      "(tb)(txq:%d)complete, state:0x%x, match:0x%x, error:0x%x, timer(reach:%d, reset:%d), "
                      "last_tb:%d, tb_sent:%d, is_mutimer_started:%d",
                      queue, complete->state, complete->match, complete->error,
                      (WIFI_TB_REG_4DB8(txq->queue & 3) >> WIFI_TB_REG_4DB8_REACH_S) & 1,
                      (WIFI_TB_REG_4DB8(txq->queue & 3) >> WIFI_TB_REG_4DB8_RESET_S) & 1, end->last_tb,
                      end->tb_sent, txq->muedca);
            dbg_read_muedca_timer(txq->queue & 3);
            WIFI_LOGW(44, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
                      "(tb)(txq:%d)complete_ena_tb(seqno:%d-%d, ampdu_count:%d), eb(seqno:%d, ampdu_count:%d)",
                      queue, complete_ena_tb_seqno, complete_ena_tb_final, complete_ena_tb_count, eb->seqno,
                      eb->ampdu_count);
            HAL_IPENCIL(45, 1436);
        }
        complete->match = *result >> WIFI_TXQ_RESULT_MATCH_S;
        complete->error = *result;

        complete->byte4 = (*result >> WIFI_TXQ_RESULT_BITS24_S) & WIFI_TXQ_RESULT_BITS24_M;
        if (complete->byte4 & 0x40)
            complete->byte4 -= 0x80;
    } else {
        complete->state = *pmd >> WIFI_TXQ_RESULT_STATE_S;
        complete->match = *pmd >> WIFI_TXQ_RESULT_MATCH_S;
        complete->error = *pmd;
    }
    complete->byte5 = *result >> WIFI_TXQ_RESULT_BITS16_S;

    if (txq && txq->bit2)
        return 0;

    if (txq && eb) {
        uint8_t *frame = (uint8_t *)eb->desc->buf;

        if (eb->bit13)
            frame += 8;

        uint8_t rate = eb->txinfo->rate;
        uint8_t mcs = rate - WIFI_PHY_RATE_MCS0_LGI;

        if (mcs >= WIFI_PHY_RATE_MCS_COUNT && (frame[1] & IEEE80211_FC1_ORDER)) {
            WIFI_LOGW(46, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
                      "(complete)unexpected +htc in non-he, ac:%d, seqno:%d-%d, %s, state:0x%x, match:0x%x, error:0x%x, "
                      "rts:%d",
                      queue, eb->seqno, txq->tb_final, rate2str(rate), complete->state, complete->match, complete->error,
                      (eb->txinfo->flags & PP_TXINFO_FLAG_PROTECTION) != 0);
            HAL_IPENCIL(47, 1528);
        }

        volatile union wifi_txq_plcp1 *plcp1 = &WIFI_TXQ_PLCP1(queue);

        if ((eb->txinfo->flags & PP_TXINFO_FLAG_BIT30) && !complete->state && !((end->ack && !end->ba) || (!end->ack && end->ba))) {
            union wifi_txq_plcp0 plcp0 = WIFI_TXQ_PLCP0(queue);

            WIFI_LOGW(48, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
                      "(ipencil)idx:%d, seqno:%d, ampdu_count:%d, single:%d, ack_type:%d, bsr:%d/%d, msdu_len:%d, "
                      "end->ack:%d, end->ba:%d",
                      queue, eb->seqno, eb->ampdu_count, eb->desc->buf->single, plcp0.ack_type,
                      WIFI_TXQ_REG_4D74(queue) & WIFI_TXQ_REG_4D74_BITS0_M,
                      WIFI_TXQ_REG_4D70(txq->queue) & WIFI_TXQ_REG_4D74_BITS0_M, eb->msdu_len, end->ack, end->ba);
            WIFI_LOGW(49, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
                      "(complete)ac:%d, sigmode:%d, state:0x%x, match:0x%x, error:0x%x", queue, plcp1->sig_mode,
                      complete->state, complete->match, complete->error);
            WIFI_LOGW(50, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
                      "(complete)ac:%d, seqno:%d-%d, %s, state:0x%x, match:0x%x, error:0x%x, rts:%d, tb_times:%d, "
                      "last_tb:%d, tb_sent(succ:%d, last:%d)",
                      queue, eb->seqno, txq->tb_final, rate2str(eb->txinfo->rate), complete->state, complete->match,
                      complete->error, (eb->txinfo->flags & PP_TXINFO_FLAG_PROTECTION) != 0, end->tb_times,
                      end->last_tb, end->tb_sent, end->tb_sent_last);
            if (end->last_tb) {
                dbg_read_axtb_diag();
                dbg_read_ax_diag(1);
            }
            dbg_read_txq_conf1();
            dbg_read_tx_ppdu(txq, queue);
        }

        hal_mac_tx_clr_mplen(eb, queue);
    } else {
        WIFI_LOGW(51, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
                  "(complete)unexpected return, my:%p, my->tx_frame:%p, ac:%d, sigmode:%d, state:0x%x, match:0x%x, "
                  "error:0x%x",
                  txq, txq->eb, queue, WIFI_TXQ_PLCP1(queue).sig_mode, complete->state, complete->match,
                  complete->error);
        return 0;
    }

    if (WIFI_TXQ_PLCP1(queue).sig_mode == WIFI_TXQ_PLCP1_SIG_MODE_HE && end && end->last_tb)
        (void)*result;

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
