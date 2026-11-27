#pragma once

#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

#include "trc_types.h"

struct if_ctrl {
    uint8_t addr[6];
    uint8_t byte6;
    bool byte7;
    uint8_t ptk_alg;
    uint8_t gtk_alg;
};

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
#define PP_TXINFO_FLAG_BIT0 0x00000001
#define PP_TXINFO_FLAG_BIT1 0x00000002
#define PP_TXINFO_FLAG_BIT2 0x00000004
#define PP_TXINFO_FLAG_BIT4 0x00000010
#define PP_TXINFO_FLAG_BITS6_M 0x000000c0
#define PP_TXINFO_FLAG_BIT7 0x00000080
#define PP_TXINFO_FLAG_PROTECTION 0x00000100
#define PP_TXINFO_FLAG_BIT10 0x00000400
#define PP_TXINFO_FLAG_BIT13 0x00002000
#define PP_TXINFO_FLAG_BIT14 0x00004000
#define PP_TXINFO_FLAG_BIT15 0x00008000
#define PP_TXINFO_FLAG_BIT16 0x00010000
#define PP_TXINFO_FLAG_DISCARD 0x00020000
#define PP_TXINFO_FLAG_BIT18 0x00040000
#define PP_TXINFO_FLAG_BIT19_S 19
#define PP_TXINFO_FLAG_BIT19 0x00080000
#define PP_TXINFO_FLAG_BIT20 0x00100000
#define PP_TXINFO_FLAG_BIT24 0x01000000
#define PP_TXINFO_FLAG_BIT25 0x02000000
#define PP_TXINFO_FLAG_BIT28 0x10000000
#define PP_TXINFO_FLAG_BIT29 0x20000000
#define PP_TXINFO_FLAG_BIT30 0x40000000
#define PP_TXINFO_FLAG_AMPDU_S 22
#define PP_TXINFO_FLAG_AMPDU 0x00400000
#define PP_TXINFO_FLAG_HE 0x80000000

/* The per-frame transmit descriptor the vendor calls txinfo, 0x48 bytes. */
struct esf_tx_info {
    uint32_t flags;
    union {
        struct {
            uint32_t tid : 4;
            uint32_t lmac_ac : 4;
            uint32_t tries : 8;
            uint32_t byte6 : 8;
            uint32_t byte7 : 8;
            union {
                uint32_t word8;
                struct {
                    uint16_t half8;
                    /* lmacRetryTxFrame() copies it into the Duration field of the frame. */
                    uint16_t duration;
                };
            };
        };
        /* ppResortTxAMPDU() accesses tries, byte6 and byte7 as bytes. */
        struct {
            uint8_t byte4;
            uint8_t tries;
            uint8_t byte6;
            uint8_t byte7;
        } bytes;
        /* A pointer member: ppMapWaitTxq() reloads lmac_ac after a queue tail store. */
        void *ptr4;
    };
    uint32_t rate : 8;
    uint32_t ack_rssi : 8;
    uint32_t : 16;
    uint32_t keyslot : 8;
    uint32_t key_type : 4;
    uint32_t bits12 : 4;
    uint32_t word16_bit16 : 1;
    uint32_t word16_bit17 : 1;
    uint32_t bit18 : 1;
    uint32_t ifidx : 1;
    uint32_t ac : 4;
    uint32_t byte19 : 8;
    uint32_t tx_cb_bitmap;
    uint32_t timestamp;
    struct rc_sched *sched;
    uint8_t pti;
    uint8_t pad33;
    uint16_t half34;
    /* A void pointer: ppTxPkt() reloads the bitfield words after it stores an esf_buf pointer. */
    void *ptr36;
    uint16_t half40;
    uint8_t byte42;
    uint8_t pad43;
    union {
        struct {
            uint16_t half44;
            uint8_t byte46;
            union {
                struct {
                    uint8_t gi_ltf : 2;
                    uint8_t bit2 : 1;
                    uint8_t bit3 : 1;
                    uint8_t format : 3;
                    uint8_t : 1;
                };
                struct {
                    uint8_t : 3;
                    uint8_t tx_format : 4;
                    uint8_t : 1;
                };
                uint8_t byte47;
            };
        };
        /* The same word as hal_debug.c reads it, with a 32-bit load. */
        struct {
            uint32_t : 27;
            uint32_t tx_format_word : 4;
            uint32_t : 1;
        };
    };
    union {
        struct {
            uint32_t bits0 : 2;
            uint32_t : 1;
            uint32_t txop_duration_rts_threshold : 10;
            uint32_t bit13 : 1;
            uint32_t : 1;
            uint32_t dcm : 1;
            uint32_t bit16 : 1;
            uint32_t is_qosnull : 1;
            uint32_t he_smpdu : 1;
            uint32_t bit19 : 1;
            uint32_t : 12;
        };
        struct {
            uint8_t byte48;
            struct {
                uint8_t : 7;
                uint8_t dcm : 1;
            } he_dcm;
            union {
                struct {
                    uint8_t omc : 1;
                    uint8_t qos_null : 1;
                    uint8_t smpdu : 1;
                    uint8_t bss_color : 1;
                    uint8_t : 4;
                };
                uint8_t byte50;
            } he_flags;
            uint8_t byte51;
        };
        struct esf_tx_txop {
            uint16_t : 3;
            uint16_t txop_duration_rts_threshold : 10;
        } __attribute__((packed)) txop;
        uint32_t word48;
    };
    uint32_t rts_threshold;
    uint8_t byte56;
    /* The flow ID of a TWT Teardown frame, 8 for all flows. */
    uint8_t byte57;
    uint8_t pad58[6];
    uint64_t timeout;
};

/* The first word of what esf_dma_desc.buf points to. Its low 14 bits are
 * the frame length that mac_tx_set_len() and mac_tx_set_htsig() take, and
 * mac_tx_set_plcp0() logs bit 24 as "single". mac_tx_set_hesig() copies
 * bits 25 to 28 to the HE-SIG-A2 pre-FEC padding and PE disambiguity. */
union esf_buf_head {
    struct {
        uint32_t len : 14;
        uint32_t : 2;
        uint32_t seqno : 8;
        uint32_t single : 1;
        uint32_t pre_fec_padding : 3;
        uint32_t pe_disambiguity : 1;
        uint32_t bits29 : 3;
    };
    uint32_t word;
    void *ptr0;
};

/* The head of a frame to transmit. ppEmptyDelimiterLength() counts four
 * bytes for each delimiter. */
struct esf_tx_head {
    union esf_buf_head head;
    uint32_t delimiters : 8;
    uint32_t byte5 : 8;
    uint32_t byte6 : 8;
    uint32_t omc : 1;
    uint32_t : 7;
};

/* mac_tx_set_mplen() logs bit 30 of a descriptor's ctrl word as "eof". */
#define ESF_DMA_DESC_EOF_S 30

struct esf_dma_desc {
    union {
        struct {
            volatile uint32_t size : 14;
            volatile uint32_t length : 14;
            volatile uint32_t bit28 : 1;
            volatile uint32_t sosf : 1;
            volatile uint32_t eof : 1;
            volatile uint32_t owner : 1;
        };
        uint32_t ctrl;
    };
    union {
        union esf_buf_head *buf;
        struct wdev_rx_ctrl *rx_ctrl;
        /* The type of buf in lldesc_t, esp_rom_lldesc.h. */
        volatile const uint8_t *data;
    };
    union {
        struct esf_dma_desc *next;
        volatile uint32_t empty;
    };
};

/* The esf_buf (eb) the pp and lmac schedulers pass around. */
struct esf_buf {
    uint32_t word0;
    struct esf_dma_desc *desc;
    struct esf_dma_desc *last_desc;
    uint16_t desc_count;
    uint8_t pad14[2];
    void *buf;
    uint16_t prefix_len;
    uint16_t payload_len;
    int16_t rx_interval;
    uint8_t type;
    uint8_t winsize;
    /* The sequence number of a received frame, and the mesh bit that
     * ieee80211_output() and the softAP receive path test. */
    uint32_t half28 : 16;
    uint32_t word28_bit16 : 1;
    uint32_t : 15;
    uint8_t byte32;
    uint8_t pad33;
    uint16_t msdu_len;
    union {
        struct {
            uint16_t seqno : 12;
            uint16_t bit12 : 1;
            uint16_t bit13 : 1;
            uint16_t bit14 : 1;
            uint16_t : 1;
        };
        uint16_t half36;
    };
    uint8_t ampdu_count;
    uint8_t byte39;
    bool byte40;
    uint8_t pad41[3];
    struct trc *trc;
    struct esf_buf *next;
    union {
        struct esf_tx_info *txinfo;
        struct esf_rx_info *rxinfo;
    };
    union {
        uint16_t half56;
        bool byte56;
        struct {
            uint8_t pad56_0;
            /* Set on a broadcast TWT Setup frame. */
            uint8_t byte57;
        };
    };
    bool byte58;
    uint8_t pad59;
};

_Static_assert(offsetof(struct esf_buf, rx_interval) == 24, "esf_buf layout");
_Static_assert(offsetof(struct esf_buf, byte32) == 32, "esf_buf layout");
_Static_assert(offsetof(struct esf_buf, msdu_len) == 34, "esf_buf layout");

/* The per-frame receive information of a received esf_buf. wDev hands a
 * frame to lmacRxDone() with the receive time and the channel. */
struct esf_rx_info {
    uint32_t flags : 12;
    uint32_t : 20;
    uint32_t timestamp;
    uint8_t channel;
    uint8_t second_channel;
};

/* Bits of esf_rx_info.flags. wDev sets the block bits after the number of
 * descriptors a frame took. */
#define ESF_RX_INFO_AMPDU 0x010
#define ESF_RX_INFO_MULTI_BLOCK 0x080
#define ESF_RX_INFO_SINGLE_BLOCK 0x100

/* One entry of our_instances, as returned by GetAccess(). */
/* The completion state of a transmit queue, as WIFI_TXQ_RESULT_REG holds
 * it: the error code, the wait result (esp_test_tx_fail_match_t) and the
 * failed step (esp_test_tx_fail_state_t). */
struct test_txq_result {
    uint8_t error;
    uint8_t match : 4;
    uint8_t state : 4;
    uint8_t byte2;
    uint8_t byte3;
    uint8_t byte4;
    uint8_t byte5;
};

struct lmac_txq {
    struct esf_buf *eb;
    uint8_t queue;
    uint8_t aifs;
    uint16_t backoff;
    uint8_t cw;
    uint8_t cwmin;
    uint8_t cwmax;
    uint8_t short_retry;
    uint8_t long_retry;
    uint8_t byte13;
    uint8_t pad14;
    uint8_t byte15;
    uint8_t pad16[2];
    uint8_t state;
    uint8_t byte19;
    uint8_t pad20[4];
    uint16_t txop_limit;
    uint8_t pad26[2];
    uint8_t txop_count;
    uint8_t txop_index;
    uint8_t pad30[2];
    uint32_t word32;
    uint32_t word36;
    uint8_t : 1;
    uint8_t muedca : 1;
    uint8_t bit2 : 1;
    uint8_t : 5;
    uint8_t mu_aifsn;
    uint8_t mu_ecw_min;
    uint8_t mu_ecw_max;
    uint8_t mu_timer;
    /* lmacProcessTxComplete() copies these from the last completion. */
    bool byte45;
    uint8_t last_tb;
    uint8_t tb_sent_last;
    uint8_t tb_sent;
    uint8_t tb_times;
    uint16_t tb_final;
};

/* The per-AC part of the context pTxRx points to, 52 bytes per AC.
 * lmacDiscardMSDU() keeps its pending list here; the length and EOF count
 * names come from the (he)unexpected log of mac_tx_set_hesig(). */
struct tx_rx_ac {
    struct esf_buf *pending_head;
    struct esf_buf **pending_tail;
    uint8_t bar_rrc;
    uint8_t ampdu_paused;
    uint16_t half10;
    uint8_t tid;
    uint8_t byte13;
    uint8_t ifidx;
    uint8_t winsize;
    uint8_t blocked;
    uint8_t byte17;
    uint8_t pad18[2];
    struct esf_buf *ampdu;
    uint32_t word24;
    uint32_t word28;
    uint8_t ht20_eof_num;
    uint8_t ht40_eof_num;
    uint8_t pad34[2];
    uint32_t ht20_len;
    uint8_t pad40[4];
    bool ampdu_limit_reached;
    /* What hal_mac_tx_is_cbw40() returned for the last block ack. */
    bool cbw40;
    uint8_t pad46[6];
};

#define PP_TXQ_NUM 16
#define PP_TX_CB_NUM 21

/* The context pTxRx points to, TxRxCxt of pp.o. ppEnableQueue() sets the
 * bit of a queue in enabled_queues and in one word of queue_bitmaps. The
 * three lists link esf_buf.next like a BSD STAILQ. */
struct tx_rx_cxt {
    uint32_t enabled_queues;
    uint32_t queue_bitmaps[5];
    uint8_t cur_queue[5];
    uint8_t byte29;
    uint8_t byte30;
    uint8_t byte31;
    struct tx_rx_ac ac[PP_TXQ_NUM];
    struct esf_buf *bar_eb[4];
    uint32_t word880;
    struct {
        struct esf_buf *head;
        struct esf_buf **tail;
    } wait_txq[2];
    struct esf_buf *txdone_head;
    struct esf_buf **txdone_tail;
    struct esf_buf *rxq_head;
    struct esf_buf **rxq_tail;
    uint32_t tx_cb_bitmap;
    uint16_t half920;
    uint8_t pad922[2];
    void (*tx_cb[PP_TX_CB_NUM])(struct esf_buf *eb);
    int (*rx_cb[2])(struct esf_buf *eb, int rssi, uint8_t noise);
    void (*promis_rx_cb)(void *buf, uint32_t type);
    uint32_t sig_count;
    uint32_t word1024;
    uint32_t tx_cb_bitmap2;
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

/* The key slot description wDev_Insert_KeyEntry() passes. */
struct hal_crypto_key_entry {
    uint8_t ifidx;
    uint8_t alg;
    uint8_t keyidx;
    uint8_t addr[6];
};

struct ieee80211_lr_rateset;

/* The station record that ic_set_sta() passes to ic_set_trc(), 32 bytes. */
struct ic_trc_config {
    uint8_t enable;
    uint8_t ifidx;
    uint8_t pad2[2];
    const uint8_t *addr;
    uint8_t index;
    uint8_t pad9;
    uint16_t aid;
    uint8_t phy_type;
    uint8_t pad13[3];
    int32_t rssi;
    const struct ieee80211_lr_rateset *lr_rateset;
    uint8_t max_rate;
    uint8_t rate_sig;
    uint8_t ampdu_param;
    uint8_t phymode;
    uint8_t he_packet_padding;
    int8_t noise;
    union {
        struct {
            uint16_t ht_ampdu_factor : 2;
            uint16_t ht_mpdu_density : 3;
        };
        uint16_t ht_ampdu_params : 5;
    };
};
