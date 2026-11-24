#pragma once

#include <stdint.h>

/* Layouts recovered from the offsets libpp uses. Field names follow vendor
 * log strings and the esp32c6-open-mac decoding; unknown fields keep their
 * bit position as their name. */

/* txinfo_format value for which hal_mac_txq_enable() records HE
 * trigger-based state. */
#define PP_TXINFO_FORMAT_HE_TB 3

/* Masks of esf_tx_info.byte47, which also holds gi_ltf, bit3 and format. */
#define PP_TXINFO_BYTE47_BIT3 0x08
#define PP_TXINFO_BYTE47_FORMAT_M 0x70
#define PP_TXINFO_BYTE47_FORMAT_S 4

/* Bits of esf_tx_info.flags. mac_tx_set_plcp1() selects the HE signal mode
 * from bit 31, and mac_tx_set_htsig() copies bit 22 to the HT-SIG
 * aggregation bit. mac_tx_set_txop_q() copies bit 8 to the queue's
 * protection enable, which hal_he_set_tx_protection() also sets. */
#define PP_TXINFO_FLAG_BIT1 0x00000002
#define PP_TXINFO_FLAG_BITS6_M 0x000000c0
#define PP_TXINFO_FLAG_BIT7 0x00000080
#define PP_TXINFO_FLAG_PROTECTION 0x00000100
#define PP_TXINFO_FLAG_BIT10 0x00000400
#define PP_TXINFO_FLAG_BIT14 0x00004000
#define PP_TXINFO_FLAG_BIT18 0x00040000
#define PP_TXINFO_FLAG_BIT19_S 19
#define PP_TXINFO_FLAG_BIT19 0x00080000
#define PP_TXINFO_FLAG_BIT20 0x00100000
#define PP_TXINFO_FLAG_BIT24 0x01000000
#define PP_TXINFO_FLAG_BIT30 0x40000000
#define PP_TXINFO_FLAG_AMPDU_S 22
#define PP_TXINFO_FLAG_AMPDU 0x00400000
#define PP_TXINFO_FLAG_HE 0x80000000

/* The per-frame transmit descriptor the vendor calls txinfo, 0x48 bytes. */
struct esf_tx_info {
    uint32_t flags;
    uint32_t tid : 4;
    uint32_t : 28;
    uint32_t word8;
    uint8_t rate;
    uint8_t pad13[3];
    uint32_t keyslot : 8;
    uint32_t key_type : 4;
    uint32_t bits12 : 4;
    uint32_t : 2;
    uint32_t bit18 : 1;
    uint32_t ifidx : 1;
    uint32_t ac : 4;
    uint32_t : 8;
    uint8_t pad20[12];
    uint8_t pti;
    uint8_t pad33;
    uint16_t half34;
    uint8_t pad36[4];
    uint16_t half40;
    uint8_t byte42;
    uint8_t pad43[3];
    uint8_t byte46;
    union {
        struct {
            uint8_t gi_ltf : 2;
            uint8_t : 1;
            uint8_t bit3 : 1;
            uint8_t format : 3;
            uint8_t : 1;
        };
        uint8_t byte47;
    };
    uint32_t : 3;
    uint32_t txop_duration_rts_threshold : 10;
    uint32_t bit13 : 1;
    uint32_t : 1;
    uint32_t dcm : 1;
    uint32_t bit16 : 1;
    uint32_t is_qosnull : 1;
    uint32_t : 1;
    uint32_t bit19 : 1;
    uint32_t : 12;
    uint32_t rts_threshold;
    uint8_t pad56[8];
    uint64_t timeout;
};

/* The first word of what esf_dma_desc.buf points to. Its low 14 bits are
 * the frame length that mac_tx_set_len() and mac_tx_set_htsig() take, and
 * mac_tx_set_plcp0() logs bit 24 as "single". mac_tx_set_hesig() copies
 * bits 25 to 28 to the HE-SIG-A2 pre-FEC padding and PE disambiguity. */
union esf_buf_head {
    struct {
        uint32_t len : 14;
        uint32_t : 10;
        uint32_t single : 1;
        uint32_t pre_fec_padding : 3;
        uint32_t pe_disambiguity : 1;
        uint32_t : 3;
    };
    uint32_t word;
};

/* mac_tx_set_mplen() logs bit 30 of a descriptor's ctrl word as "eof". */
#define ESF_DMA_DESC_EOF_S 30

struct esf_dma_desc {
    uint32_t ctrl;
    union esf_buf_head *buf;
    struct esf_dma_desc *next;
};

/* The esf_buf (eb) the pp and lmac schedulers pass around. */
struct esf_buf {
    uint32_t word0;
    struct esf_dma_desc *desc;
    struct esf_dma_desc *last_desc;
    uint8_t pad12[8];
    uint16_t prefix_len;
    uint16_t payload_len;
    uint8_t pad24[3];
    uint8_t winsize;
    uint8_t pad28[6];
    uint16_t msdu_len;
    uint16_t seqno : 12;
    uint16_t bit12 : 1;
    uint16_t bit13 : 1;
    uint16_t : 2;
    uint8_t ampdu_count;
    uint8_t byte39;
    uint8_t pad40[4];
    struct trc *trc;
    struct esf_buf *next;
    struct esf_tx_info *txinfo;
};

/* The rate control context of a frame (esf_buf.trc). Only the fields
 * hal_mac_tx reads are recovered. */
struct trc {
    uint8_t pad0[3];
    uint8_t rssi;
    uint8_t pad4[126];
    uint16_t half130;
    uint8_t pad132[2];
    uint8_t byte134;
    uint8_t pad135[4];
    uint8_t byte139;
    uint8_t pad140;
    uint8_t byte141;
    uint8_t byte142;
};

/* One entry of our_instances, as returned by GetAccess(). */
struct lmac_txq {
    struct esf_buf *eb;
    uint8_t queue;
    uint8_t aifs;
    uint16_t backoff;
    uint8_t pad8[20];
    uint8_t txop_count;
    uint8_t txop_index;
    uint8_t pad30[10];
    uint8_t : 1;
    uint8_t muedca : 1;
    uint8_t bit2 : 1;
    uint8_t : 5;
    uint8_t pad41[9];
    uint16_t tb_final;
};

/* The per-AC part of the context pTxRx points to, 52 bytes per AC.
 * lmacDiscardMSDU() keeps its pending list here; the length and EOF count
 * names come from the (he)unexpected log of mac_tx_set_hesig(). */
struct tx_rx_ac {
    struct esf_buf *pending_head;
    struct esf_buf *pending_tail;
    uint8_t pad8[24];
    uint8_t ht20_eof_num;
    uint8_t ht40_eof_num;
    uint8_t pad34[2];
    uint32_t ht20_len;
    uint8_t pad40[12];
};

/* The context pTxRx points to. pp.o uses fields past 1 KB, which are not
 * recovered yet. */
struct tx_rx_cxt {
    uint8_t head[32];
    struct tx_rx_ac ac[];
};

/* The block ack state hal_mac_tx_get_blockack() reads for one queue. */
struct hal_mac_tx_blockack {
    uint8_t tid;
    uint16_t ssn;
    uint32_t bitmap1;
    uint32_t bitmap0;
};

/* The PMD word of one transmit queue, as hal_mac_get_txq_pmd() returns it. */
struct hal_txq_pmd {
    uint32_t bits0 : 16;
    uint32_t bits16 : 9;
    uint32_t cbw : 2;
    uint32_t bit27 : 1;
    uint32_t bits28 : 4;
};

/* What hal_mac_get_txq_complete() reports for a queue, named after its
 * logs. byte4 is a signed 7-bit value. */
struct hal_txq_complete {
    uint8_t error;
    uint8_t match : 4;
    uint8_t state : 4;
    uint8_t byte2;
    uint8_t cbw;
    int8_t byte4;
    uint8_t byte5;
};

/* The trigger-based part of a completion, which the vendor log calls end. */
struct hal_txq_end {
    uint32_t : 13;
    uint32_t tb_sent : 7;
    uint32_t last_tb : 1;
    uint32_t tb_times : 7;
    uint32_t bits28 : 4;
    uint32_t ack : 1;
    uint32_t ba : 1;
    uint32_t tb_sent_last : 8;
    uint32_t : 22;
};

/* Kinds of queue state that hal_mac_get_txq_state() and
 * hal_mac_clr_txq_state() take. */
enum hal_txq_state_kind {
    HAL_TXQ_STATE_ERROR = 0,
    HAL_TXQ_STATE_ERROR_HIGH = 1,
    HAL_TXQ_STATE_COMPLETE = 2,
};

