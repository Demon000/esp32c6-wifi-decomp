#pragma once

#include <stdint.h>

/* ESP-IDF places IRAM functions in ".<name>.<__COUNTER__>" sections, so the
 * suffix is the counter value in the vendor's translation unit. */
#define WIFI_IRAM_SECTION(n) __attribute__((section(".wifi0iram." #n)))

#define WIFI_SLP_RX_IRAM_SECTION(n) __attribute__((section(".wifislprxiram." #n)))

#define WIFI_SLP_IRAM_SECTION(n) __attribute__((section(".wifislpiram." #n)))

#define WIFI_EXTRA_IRAM_SECTION(n) __attribute__((section(".wifiextrairam." #n)))

#define IRAM_SECTION(n) __attribute__((section(".iram1." #n)))

#define WIFI_MAC_REG(addr) (*(volatile uint32_t *)(addr))

/* Field helpers in the style of ESP-IDF's REG_SET_FIELD(), for a field
 * described by its _M mask, _V width mask and _S shift. */
#define WIFI_REG_SET_FIELD(reg, field, value) ((reg) = ((reg) & ~field##_M) | (((value) & field##_V) << field##_S))
#define WIFI_REG_GET_FIELD(reg, field) (((reg) >> field##_S) & field##_V)

/* Receive descriptor ring. The last descriptor's address is split: its low
 * 20 bits in RX_LAST_DSCR, its high 12 bits in RX_LAST_DSCR_HI. */
#define WIFI_MAC_RX_CTRL_REG WIFI_MAC_REG(0x600a4080)
#define WIFI_MAC_RX_CTRL_DSCR_RELOAD_M 0x00000001
#define WIFI_MAC_RX_BASE_DSCR_REG WIFI_MAC_REG(0x600a4084)
#define WIFI_MAC_RX_NEXT_DSCR_REG WIFI_MAC_REG(0x600a4088)
#define WIFI_MAC_RX_LAST_DSCR_REG WIFI_MAC_REG(0x600a408c)
#define WIFI_MAC_RX_LAST_DSCR_LO_M 0x000fffff
#define WIFI_MAC_RX_LAST_DSCR_HI_REG WIFI_MAC_REG(0x600a4c70)
#define WIFI_MAC_RX_LAST_DSCR_HI_M 0xfff00000

/* Receive end status. wdev logs the upper half as rxend_state. */
#define WIFI_MAC_RX_END_REG WIFI_MAC_REG(0x600a40a8)
#define WIFI_MAC_RX_END_STATE_S 16
#define WIFI_MAC_RX_END_INFO_M 0x000000ff

/* Read together by hal_mac_rx_get_end_info(); their fields are unknown. */
#define WIFI_MAC_RX_END_INFO0_REG WIFI_MAC_REG(0x600a4e24)
#define WIFI_MAC_RX_END_INFO1_REG WIFI_MAC_REG(0x600a4e28)
#define WIFI_MAC_RX_END_INFO3_REG WIFI_MAC_REG(0x600a43b0)
#define WIFI_MAC_RX_END_INFO4_REG WIFI_MAC_REG(0x600a43ac)
#define WIFI_MAC_RX_END_INFO5_REG WIFI_MAC_REG(0x600a43a8)

/* Per transmit queue registers, 16 bytes apart, queue 0 highest. */
#define WIFI_TXQ_CONF_REG(q) WIFI_MAC_REG(0x600a4d68 - (q) * 16)
#define WIFI_TXQ_CONF_AIFS_M 0x0f000000
#define WIFI_TXQ_CONF_AIFS_S 24
#define WIFI_TXQ_CONF_IFIDX_M 0x00c00000
#define WIFI_TXQ_CONF_IFIDX_S 22
#define WIFI_TXQ_CONF_BACKOFF_M 0x003ff000
#define WIFI_TXQ_CONF_BACKOFF_S 12
#define WIFI_TXQ_CONF_TIMEOUT_M 0x00000fff
#define WIFI_TXQ_CONF_TIMEOUT_S 0

#define WIFI_TXQ_CONF0_REG(q) WIFI_MAC_REG(0x600a4d60 - (q) * 16)
#define WIFI_TXQ_CONF0_BITS0_M 0x000003ff
#define WIFI_TXQ_CONF0_BITS0_S 0
#define WIFI_TXQ_CONF0_BITS10_M 0x000ffc00
#define WIFI_TXQ_CONF0_BITS10_S 10
#define WIFI_TXQ_CONF0_BITS20_M 0x3ff00000
#define WIFI_TXQ_CONF0_BITS20_S 20
#define WIFI_TXQ_CONF0_PROTECTION_M 0x80000000

union wifi_txq_conf0 {
    struct {
        uint32_t bits0 : 10;
        uint32_t bits10 : 10;
        uint32_t bits20 : 10;
        uint32_t : 1;
        uint32_t protection : 1;
    };
    uint32_t val;
};

#define WIFI_TXQ_CONF0(q) (*(volatile union wifi_txq_conf0 *)(0x600a4d60 - (q) * 16))

/* A-MPDU length entries of one queue. hal_mac_tx_clr_mplen() checks the
 * start index against hal_he_get_mplen_addr_start() and clears bit 3. */
#define WIFI_TXQ_MPLEN_REG(q) WIFI_MAC_REG(0x600a4d64 - (q) * 16)
#define WIFI_TXQ_MPLEN_BIT2_M 0x00000004
#define WIFI_TXQ_MPLEN_SET_M 0x00000008

union wifi_txq_mplen {
    struct {
        uint32_t : 2;
        uint32_t bit2 : 1;
        uint32_t set : 1;
        uint32_t bits4 : 2;
        uint32_t start : 7;
        uint32_t tid : 4;
        uint32_t : 15;
    };
    uint32_t val;
};
#define WIFI_TXQ_MPLEN_START_S 6
#define WIFI_TXQ_MPLEN_START_M 0x7f

/* Registers mac_tx_set_tb() writes for an HE trigger-based queue. */
#define WIFI_TXQ_REG_4D74(q) WIFI_MAC_REG(0x600a4d74 + (q) * 8)
#define WIFI_TXQ_REG_4D74_BITS0_M 0x000fffff
#define WIFI_TXQ_REG_4D74_BITS0_S 0
#define WIFI_TB_QUEUES_REG WIFI_MAC_REG(0x600a4db4)
#define WIFI_TB_REG_4DB8(n) WIFI_MAC_REG(0x600a4db8 + (n) * 4)
#define WIFI_TB_REG_4DB8_BIT8_M 0x00000100
#define WIFI_TB_REG_4DB8_RESET_S 9
#define WIFI_TB_REG_4DB8_REACH_S 18
#define WIFI_TXQ_REG_4D70(q) WIFI_MAC_REG(0x600a4d70 + (q) * 8)

/* The two wdev timers, 8 bytes apart. */
#define WIFI_MAC_WDEV_TIMER_CONF_REG(n) WIFI_MAC_REG(0x600a4de4 + (n) * 8)
#define WIFI_MAC_WDEV_TIMER_EN_M 0x00000001
#define WIFI_MAC_WDEV_TIMER_TARGET_REG(n) WIFI_MAC_REG(0x600a4de8 + (n) * 8)

/* A-MPDU length table, one word per entry, linked by the next index. */
#define WIFI_MPLEN_ENTRY_REG(i) WIFI_MAC_REG(0x600a55f0 + (i) * 4)
#define WIFI_MPLEN_ENTRY_NEXT_S 14
#define WIFI_MPLEN_ENTRY_NEXT_M 0x7f
#define WIFI_MPLEN_ENTRY_NONE 0x7f

#define WIFI_TXQ_PLCP0_REG(q) WIFI_MAC_REG(0x600a4d6c - (q) * 16)
#define WIFI_TXQ_PLCP0_START_M 0xc0000000
#define WIFI_TXQ_PLCP0_BIT22_M 0x00400000

union wifi_txq_plcp0 {
    struct {
        uint32_t desc : 20;
        uint32_t bit20 : 1;
        uint32_t bit21 : 1;
        uint32_t bit22 : 1;
        uint32_t bit23 : 1;
        uint32_t ack_type : 3;
        uint32_t bits27 : 3;
        uint32_t start : 2;
    };
    uint32_t val;
};

/* Per transmit queue registers, 116 bytes apart, queue 0 highest. */
#define WIFI_TXQ_SLOT_REG(base, q) WIFI_MAC_REG((base) + (q) * -116)
#define WIFI_TXQ_PLCP1_REG(q) WIFI_TXQ_SLOT_REG(0x600a5488, q)
#define WIFI_TXQ_PLCP1_SIG_MODE_HT 1
#define WIFI_TXQ_PLCP1_SIG_MODE_HE 2

union wifi_txq_plcp1 {
    struct {
        uint32_t len : 12;
        uint32_t rate : 5;
        uint32_t keyslot : 8;
        uint32_t sig_mode : 2;
        uint32_t : 2;
        uint32_t bit29 : 1;
        uint32_t : 2;
    };
    uint32_t val;
};
/* The HT-SIG fields of IEEE 802.11 (HT-SIG1 in the low 24 bits, the
 * first 8 bits of HT-SIG2 above them). */
#define WIFI_TXQ_HTSIG_REG(q) WIFI_TXQ_SLOT_REG(0x600a5494, q)

union wifi_txq_htsig {
    struct {
        uint32_t mcs : 7;
        uint32_t cbw40 : 1;
        uint32_t length : 16;
        uint32_t smoothing : 1;
        uint32_t not_sounding : 1;
        uint32_t reserved : 1;
        uint32_t aggregation : 1;
        uint32_t stbc : 2;
        uint32_t fec_coding : 1;
        uint32_t short_gi : 1;
    };
    uint32_t val;
};

#define WIFI_TXQ_REG_54B0(q) WIFI_TXQ_SLOT_REG(0x600a54b0, q)
#define WIFI_TXQ_REG_54B0_BITS0_M 0x0000007f
#define WIFI_TXQ_REG_54B0_BITS0_S 0
#define WIFI_TXQ_REG_54B0_BITS7_M 0x00003f80
#define WIFI_TXQ_REG_54B0_BITS7_S 7
#define WIFI_TXQ_REG_54B0_BITS14_M 0x001fc000
#define WIFI_TXQ_REG_54B0_BITS14_S 14
/* Transmit power of a queue's frame: the s_phy_get_max_pwr entry of the
 * data rate in the low half, the entry of the RTS rate in the high half. */
#define WIFI_TXQ_TX_PWR_REG(q) WIFI_TXQ_SLOT_REG(0x600a54ac, q)
#define WIFI_TXQ_TX_PWR_PWR1_S 8
#define WIFI_TXQ_TX_PWR_RTS_PWR0_S 16
#define WIFI_TXQ_TX_PWR_RTS_PWR1_S 24
/* HE-SIG-A1 of IEEE 802.11ax for an HE SU PPDU, with bits 26 to 31 set. */
#define WIFI_TXQ_HESIG_A1_REG(q) WIFI_TXQ_SLOT_REG(0x600a54a0, q)

union wifi_txq_hesig_a1 {
    struct {
        uint32_t format : 1;
        uint32_t beam_change : 1;
        uint32_t ul_dl : 1;
        uint32_t mcs : 4;
        uint32_t dcm : 1;
        uint32_t bss_color : 6;
        uint32_t reserved : 1;
        uint32_t spatial_reuse : 4;
        uint32_t bandwidth : 2;
        uint32_t gi_ltf : 2;
        uint32_t nsts : 3;
        uint32_t bits26 : 6;
    };
    uint32_t val;
};

/* HE-SIG-A2 for an HE SU PPDU. The register takes its bits 6 to 15 at bit 0. */
struct wifi_hesig_a2 {
    uint8_t txop : 7;
    uint8_t coding : 1;
    uint8_t ldpc_extra : 1;
    uint8_t stbc : 1;
    uint8_t beamformed : 1;
    uint8_t pre_fec_padding : 2;
    uint8_t pe_disambiguity : 1;
    uint8_t reserved : 1;
    uint8_t doppler : 1;
};

#define WIFI_TXQ_HESIG_A2_REG(q) WIFI_TXQ_SLOT_REG(0x600a54a4, q)
#define WIFI_TXQ_HESIG_A2_SIG_SHIFT 6
#define WIFI_TXQ_HESIG_A2_SIG_M 0x000003ff
#define WIFI_TXQ_HESIG_A2_BIT10_S 10
#define WIFI_TXQ_HESIG_A2_LEN_S 11
#define WIFI_TXQ_HESIG_A2_BIT28_S 28

#define WIFI_TXQ_REG_54A8(q) WIFI_TXQ_SLOT_REG(0x600a54a8, q)
#define WIFI_TXQ_REG_54A8_BITS0_M 0x0000007f
#define WIFI_TXQ_REG_54A8_BITS0_S 0
#define WIFI_TXQ_PLCP2_REG(q) WIFI_TXQ_SLOT_REG(0x600a54bc, q)

#define WIFI_TXQ_SLOT(type, base, q) (*(volatile type *)((base) + (q) * -116))

/* Completion registers of a queue, read by hal_mac_get_txq_complete(). */
union wifi_txq_tb_status {
    struct {
        uint32_t : 13;
        uint32_t tb_sent : 7;
        uint32_t last_tb : 1;
        uint32_t : 4;
        uint32_t tb_times : 7;
    };
    uint32_t val;
};
#define WIFI_TXQ_TB_STATUS(q) WIFI_TXQ_SLOT(union wifi_txq_tb_status, 0x600a54d0, q)

union wifi_txq_tb_ack {
    struct {
        uint32_t : 16;
        uint32_t bits16 : 4;
        uint32_t ack : 1;
        uint32_t ba : 1;
        uint32_t : 10;
    };
    uint32_t val;
};
#define WIFI_TXQ_TB_ACK(q) WIFI_TXQ_SLOT(union wifi_txq_tb_ack, 0x600a54e0, q)

/* Completion state of a queue: error in bits 0 to 7, match in 8 to 11, state
 * from bit 12, with the PMD word holding the same layout for non-TB frames. */
#define WIFI_TXQ_RESULT_REG(q) WIFI_TXQ_SLOT_REG(0x600a54ec, q)
#define WIFI_TXQ_RESULT_MATCH_S 8
#define WIFI_TXQ_RESULT_STATE_S 12
#define WIFI_TXQ_RESULT_BITS16_S 16
#define WIFI_TXQ_RESULT_BITS24_S 24
#define WIFI_TXQ_RESULT_BITS24_M 0x7f
#define WIFI_TXQ_PMD_BITS16_S 16
#define WIFI_TXQ_PLCP1(q) WIFI_TXQ_SLOT(union wifi_txq_plcp1, 0x600a5488, q)
#define WIFI_TXQ_PLCP0(q) (*(volatile union wifi_txq_plcp0 *)(0x600a4d6c - (q) * 16))

union wifi_txq_tb_last {
    struct {
        uint32_t : 7;
        uint32_t tb_sent_last : 7;
        uint32_t : 18;
    };
    uint32_t val;
};
#define WIFI_TXQ_TB_LAST(q) WIFI_TXQ_SLOT(union wifi_txq_tb_last, 0x600a54f4, q)
#define WIFI_TXQ_PLCP2_BIT1_S 1
#define WIFI_TXQ_PLCP2_BIT2_M 0x00000004
#define WIFI_TXQ_PLCP2_RTS_RATE_S 6
#define WIFI_TXQ_PLCP2_BITS22_S 22
#define WIFI_TXQ_PLCP2_TXOP_COUNT_M 0x0f000000
#define WIFI_TXQ_PLCP2_TXOP_COUNT_S 24
#define WIFI_TXQ_PLCP2_TXOP_INDEX_M 0x30000000
#define WIFI_TXQ_PLCP2_TXOP_INDEX_S 28
#define WIFI_TXQ_TXLEN_REG(q) WIFI_TXQ_SLOT_REG(0x600a54b8, q)
#define WIFI_TXQ_TXLEN_LEN_M 0x00003fff
#define WIFI_TXQ_TXLEN_BITS22_S 22
#define WIFI_TXQ_TXLEN_MCS_M 0xf
#define WIFI_TXQ_TXLEN_MCS_S 28
#define WIFI_TXQ_PLCP2_ANT_M 0x00000007
#define WIFI_TXQ_PLCP2_BIT3_M 0x00000008
#define WIFI_TXQ_PLCP2_BIT4_M 0x00000010
#define WIFI_TXQ_PLCP2_BIT5_M 0x00000020
#define WIFI_TXQ_BA_BITMAP0_REG(q) WIFI_TXQ_SLOT_REG(0x600a54d4, q)
#define WIFI_TXQ_BA_BITMAP1_REG(q) WIFI_TXQ_SLOT_REG(0x600a54d8, q)
#define WIFI_TXQ_BA_INFO_REG(q) WIFI_TXQ_SLOT_REG(0x600a54dc, q)
#define WIFI_TXQ_BA_INFO_TID_M 0x000f0000
#define WIFI_TXQ_BA_INFO_TID_S 16
#define WIFI_TXQ_BA_INFO_SSN_M 0x0000fff0
#define WIFI_TXQ_BA_INFO_SSN_S 4
#define WIFI_TXQ_PMD_REG(q) WIFI_TXQ_SLOT_REG(0x600a54e8, q)
#define WIFI_TXQ_PMD_CBW_M 0x06000000
#define WIFI_TXQ_PMD_CBW_S 25
#define WIFI_TXQ_SLOTS 8

/* Hardware TXOP entries: 60 bytes per TXOP queue, 4 bytes per entry, entry 1
 * at the base and later entries below it. */
#define WIFI_TXOP_ENTRY_REG(txop, index) WIFI_MAC_REG(0x600a5534 + (txop) * 60 - ((index) - 1) * 4)
#define WIFI_TXOP_ENTRY_DESC_M 0x000fffff
#define WIFI_TXOP_ENTRY_LEN_S 20

/* Transmit queue state, cleared by writing ones. */
#define WIFI_TXQ_ERROR_REG WIFI_MAC_REG(0x600a4cb0)
#define WIFI_TXQ_COMPLETE_REG WIFI_MAC_REG(0x600a4cb8)
#define WIFI_TXQ_ERROR_CLR_REG WIFI_MAC_REG(0x600a4cac)
#define WIFI_TXQ_COMPLETE_CLR_REG WIFI_MAC_REG(0x600a4cb4)
#define WIFI_TXQ_STATE_M 0x000007ff
#define WIFI_TXQ_ERROR_HIGH_M 0x00ff0000
#define WIFI_TXQ_ERROR_HIGH_S 16

/* Minimum transmit power, a 6-bit field the hardware treats as negative. */
#define WIFI_TX_MIN_PWR_REG WIFI_MAC_REG(0x600a4400)
#define WIFI_TX_MIN_PWR_M 0x000003f0
#define WIFI_TX_MIN_PWR_S 4
#define WIFI_TX_MIN_PWR_SIGN 0xc0

/* Antenna configuration outside the per-queue blocks. */
#define WIFI_ANT_CONF_REG WIFI_MAC_REG(0x600a42cc)
#define WIFI_ANT_CONF_ANT_M 0x00000007
#define WIFI_ANT_CONF_BIT5_M 0x00000020

/* The vendor shifts the value before masking it, and the order of those two
 * steps decides the instruction sequence. */
#define WIFI_SET_FIELD(reg, field, value) \
    ((reg) = ((reg) & ~(field##_M)) | (((uint32_t)(value) << (field##_S)) & (field##_M)))
