#pragma once

#include <stdint.h>

#include "esp_bit_defs.h"

/* ESP-IDF places IRAM functions in ".<name>.<__COUNTER__>" sections, so the
 * suffix is the counter value in the vendor's translation unit. */
#define WIFI_IRAM_SECTION(n) __attribute__((section(".wifi0iram." #n)))

#define WIFI_SLP_RX_IRAM_SECTION(n) __attribute__((section(".wifislprxiram." #n)))

#define WIFI_RX_IRAM_SECTION(n) __attribute__((section(".wifirxiram." #n)))

#define WIFI_SLP_IRAM_SECTION(n) __attribute__((section(".wifislpiram." #n)))

#define WIFI_EXTRA_IRAM_SECTION(n) __attribute__((section(".wifiextrairam." #n)))

#define IRAM_SECTION(n) __attribute__((section(".iram1." #n)))

#define DRAM_SECTION(n) __attribute__((section(".dram1." #n)))

#define WIFI_MAC_REG(addr) (*(volatile uint32_t *)(addr))

#define WIFI_MAC_BASE 0x600a4000

#define WIFI_MAC_IMRSP_SIG_MODE_M 0x00c00000
#define WIFI_MAC_IMRSP_SIG_MODE_S 22
#define WIFI_MAC_IMRSP_RATE_CODE_M 0x003f0000
#define WIFI_MAC_IMRSP_RATE_CODE_S 16

#define WIFI_MAC_ACK_SCCK_RATE_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x448)
#define WIFI_MAC_CTS_SCCK_RATE_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x454)
#define WIFI_MAC_TXTB2_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x4e0)
#define WIFI_MAC_TXTB3_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x4e4)
#define WIFI_MAC_CNT_RX_MPDU_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x30c)
#define WIFI_MAC_CNT_BRX_AGC_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x310)
#define WIFI_MAC_CNT_BRX_ERR_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x314)
#define WIFI_MAC_CNT_NRX_ABORT_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x31c)
#define WIFI_MAC_CNT_NRX_AGCEXIT_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x320)
#define WIFI_MAC_CNT_NRX_BBOFF_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x324)
#define WIFI_MAC_CNT_NRX_FDM_WDG_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x328)
#define WIFI_MAC_CNT_NRX_PWRDROP_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x32c)
#define WIFI_MAC_CNT_NRX_RESTART_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x330)
#define WIFI_MAC_CNT_NRX_SERV_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x334)
#define WIFI_MAC_CNT_NRX_TXOVER_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x338)
#define WIFI_MAC_CNT_NRX_HEUNSUPPORT_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x33c)
#define WIFI_MAC_CNT_NRX_HESIGA_CRC_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x340)
#define WIFI_MAC_CNT_NRX_HESIGB_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x344)
#define WIFI_MAC_CNT_NRX_HTSIG_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x348)
#define WIFI_MAC_CNT_NRX_UNSUPPORT_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x34c)
#define WIFI_MAC_CNT_RX_BTBLOCK_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x384)
#define WIFI_MAC_HUNG_STAT_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0xc64)
#define WIFI_MAC_TXRX_TAB_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0xca0)
#define WIFI_MAC_RX_DUMP_CONF_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x0a4)
#define WIFI_MAC_RX_DUMP_MODE_M 0x0000f000
#define WIFI_MAC_RX_DUMP_MODE_S 12
#define WIFI_MAC_RX_DUMP_ERR_MASK_M 0x0007fe00
#define WIFI_MAC_RX_DUMP_ERR_MASK_S 9

/* Field helpers in the style of ESP-IDF's REG_SET_FIELD(), for a field
 * described by its _M mask, _V width mask and _S shift. */
#define WIFI_REG_SET_FIELD(reg, field, value) ((reg) = ((reg) & ~field##_M) | (((value) & field##_V) << field##_S))
#define WIFI_REG_GET_FIELD(reg, field) (((reg) >> field##_S) & field##_V)

/* The same with the mask applied after the shift, which some vendor code uses. */
#define WIFI_REG_SET_FIELD_M(reg, field, value) ((reg) = ((reg) & ~field##_M) | (((value) << field##_S) & field##_M))

/* Up to four BSSIDs, each split between a low and a high register 8 bytes
 * apart. hal_he_set_mmss_and_aid() writes the AID and the MMSS of a BSSID;
 * hal_set_sta_beacon_filter() writes the AID of BSSID 0. */
#define WIFI_MAC_BSSID_LO_REG(n) WIFI_MAC_REG(WIFI_MAC_BASE + 0x000 + (n) * 8)
#define WIFI_MAC_BSSID_HI_REG(n) WIFI_MAC_REG(WIFI_MAC_BASE + 0x004 + (n) * 8)
#define WIFI_MAC_BSSID_VALID_M 0x80000000
#define WIFI_MAC_BSSID_BIT30_M 0x40000000
#define WIFI_MAC_BSSID_MMSS_M 0x38000000
#define WIFI_MAC_BSSID_MMSS_V 0x7
#define WIFI_MAC_BSSID_MMSS_S 27
#define WIFI_MAC_BSSID_AID_M 0x07ff0000
#define WIFI_MAC_BSSID_AID_V 0x7ff
#define WIFI_MAC_BSSID_AID_S 16
#define WIFI_MAC_BSSID_HI_M 0x0000ffff
#define WIFI_MAC_BSSID_HI_V 0xffff
#define WIFI_MAC_BSSID_HI_S 0

/* The station address of each interface, split the same way. */
#define WIFI_MAC_ADDR_LO_REG(n) WIFI_MAC_REG(WIFI_MAC_BASE + 0x05c + (n) * 8)
#define WIFI_MAC_ADDR_HI_REG(n) WIFI_MAC_REG(WIFI_MAC_BASE + 0x060 + (n) * 8)
#define WIFI_MAC_ADDR_VALID_M 0x00010000

#define WIFI_MAC_REG_007C WIFI_MAC_REG(WIFI_MAC_BASE + 0x07c)
#define WIFI_MAC_REG_007C_BITS0_M 0x000000ff

/* Receive descriptor ring. The last descriptor's address is split: its low
 * 20 bits in RX_LAST_DSCR, its high 12 bits in RX_LAST_DSCR_HI. */
#define WIFI_MAC_RX_CTRL_REG WIFI_MAC_REG(0x600a4080)
#define WIFI_MAC_RX_CTRL_DSCR_RELOAD_M 0x00000001
#define WIFI_MAC_RX_EN_M 0x80000000
#define WIFI_MAC_RXBUF_RELOAD_USE_HW_BEACON_EN_M 0x08000000
#define WIFI_MAC_RX_BEACON_MEMORY_ADDR_MAP_M 0x000003fc
#define WIFI_MAC_RX_BEACON_MEMORY_ADDR_MAP_V 0xff
#define WIFI_MAC_RX_BEACON_MEMORY_ADDR_MAP_S 2
#define WIFI_MAC_RX_BASE_DSCR_REG WIFI_MAC_REG(0x600a4084)
#define WIFI_MAC_RX_NEXT_DSCR_REG WIFI_MAC_REG(0x600a4088)
#define WIFI_MAC_RX_LAST_DSCR_REG WIFI_MAC_REG(0x600a408c)
#define WIFI_MAC_RX_LAST_DSCR_LO_M 0x000fffff
#define WIFI_MAC_RX_LAST_DSCR_HI_REG WIFI_MAC_REG(0x600a4c70)
#define WIFI_MAC_REG_0090 WIFI_MAC_REG(0x600a4090)
#define WIFI_MAC_REG_0094 WIFI_MAC_REG(0x600a4094)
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
#define WIFI_MPLEN_ENTRY_ADDR(i) (0x600a55f0 + (i) * 4)
#define WIFI_MPLEN_ENTRY_REG(i) WIFI_MAC_REG(WIFI_MPLEN_ENTRY_ADDR(i))
#define WIFI_MPLEN_ENTRY_NEXT_S 14
#define WIFI_MPLEN_ENTRY_NEXT_M 0x7f
#define WIFI_MPLEN_ENTRY_NONE 0x7f

union wifi_mplen_entry {
    struct {
        uint32_t len : 14;
        uint32_t next : 7;
    };
    uint32_t val;
};

#define WIFI_TXQ_PLCP0_REG(q) WIFI_MAC_REG(0x600a4d6c - (q) * 16)
#define WIFI_TXQ_PLCP0_START_M 0xc0000000
#define WIFI_TXQ_PLCP0_ENABLED_M 0x80000000
#define WIFI_TXQ_PLCP0_VALID_M 0x40000000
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

/* The duration field of the frame, in both halves. */
#define WIFI_TXQ_DURATION_REG(q) WIFI_TXQ_SLOT_REG(0x600a54c0, q)
#define WIFI_TXQ_DURATION_HI_S 16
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
#define WIFI_TXQ_TB_SENT_S 13
#define WIFI_TXQ_TB_SENT_V 0x7f
#define WIFI_TXQ_LAST_TB_S 20
#define WIFI_TXQ_LAST_TB_V 0x1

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
#define WIFI_TXQ_ACK_TID_S 16
#define WIFI_TXQ_ACK_TID_V 0xf
#define WIFI_TXQ_ACK_S 20
#define WIFI_TXQ_ACK_V 0x1
#define WIFI_TXQ_BA_S 21
#define WIFI_TXQ_BA_V 0x1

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

/* dbg_read_tx_sig() prints bits 22 and 23 as the EOF number and bits 24 to
 * 27 as the TXOP number. mac_tx_set_len() writes them as one field. */
union wifi_txq_txlen_reg {
    struct {
        uint32_t len : 22;
        uint32_t eof_num : 6;
        uint32_t mcs : 4;
    };
    uint32_t val;
};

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

/* Beacon filter of the station, set up by hal_pwr and hal_mac. */
#define WIFI_MAC_REG_02D0 WIFI_MAC_REG(WIFI_MAC_BASE + 0x02d0)
#define WIFI_MAC_BEACON_FILTER_ABORT_LENGTH_M 0x0000fff0
#define WIFI_MAC_BEACON_FILTER_ABORT_LENGTH_V 0xfff
#define WIFI_MAC_BEACON_FILTER_ABORT_LENGTH_S 4
#define WIFI_MAC_BEACON_FILTER_ABORT_EN_M 0x00000008
#define WIFI_MAC_BEACON_FILTER_ABORT_EN_V 1
#define WIFI_MAC_BEACON_FILTER_ABORT_EN_S 3
#define WIFI_MAC_BEACON_FILTER_UNICAST_WAKEUP_EN_M 0x00000004
#define WIFI_MAC_BEACON_FILTER_UNICAST_WAKEUP_EN_V 1
#define WIFI_MAC_BEACON_FILTER_UNICAST_WAKEUP_EN_S 2
#define WIFI_MAC_BEACON_FILTER_BROADCAST_WAKEUP_EN_M 0x00000002
#define WIFI_MAC_BEACON_FILTER_BROADCAST_WAKEUP_EN_V 1
#define WIFI_MAC_BEACON_FILTER_BROADCAST_WAKEUP_EN_S 1
#define WIFI_MAC_BEACON_FILTER_EN_M 0x00000001
#define WIFI_MAC_BEACON_FILTER_EN_V 1
#define WIFI_MAC_BEACON_FILTER_EN_S 0

#define WIFI_MAC_REG_02D4 WIFI_MAC_REG(WIFI_MAC_BASE + 0x02d4)
#define WIFI_MAC_BEACON_FILTER_FRAME_CRC_STATE_M 0xc0000000
#define WIFI_MAC_BEACON_FILTER_FRAME_CRC_STATE_V 0x3
#define WIFI_MAC_BEACON_FILTER_FRAME_CRC_STATE_S 30

/* Registers of hal_mac whose fields are unknown, named by offset. */
#define WIFI_MAC_REG_0098 WIFI_MAC_REG(WIFI_MAC_BASE + 0x098)
#define WIFI_MAC_CSI_EN_M 0x00800000
#define WIFI_MAC_REG_0098_BITS8_M 0x0000ff00
#define WIFI_MAC_REG_0098_BITS8_V 0xff
#define WIFI_MAC_REG_0098_BITS8_S 8
#define WIFI_MAC_REG_0098_BITS0_M 0x000000ff
#define WIFI_MAC_REG_0098_BITS0_V 0xff
#define WIFI_MAC_REG_0098_BITS0_S 0

/* The receive policy of each interface. */
#define WIFI_MAC_RX_POLICY_REG(n) WIFI_MAC_REG(WIFI_MAC_BASE + 0x0d8 + (n) * 4)
#define WIFI_MAC_RX_POLICY_NUM 3
#define WIFI_MAC_RX_POLICY_BSSID_CHECK_M 0x00000002

#define WIFI_MAC_REG_00F8 WIFI_MAC_REG(WIFI_MAC_BASE + 0x0f8)
#define WIFI_MAC_REG_00FC WIFI_MAC_REG(WIFI_MAC_BASE + 0x0fc)
#define WIFI_MAC_REG_0100 WIFI_MAC_REG(WIFI_MAC_BASE + 0x100)
#define WIFI_MAC_REG_0104 WIFI_MAC_REG(WIFI_MAC_BASE + 0x104)
#define WIFI_MAC_REG_0110 WIFI_MAC_REG(WIFI_MAC_BASE + 0x110)
#define WIFI_MAC_REG_0114 WIFI_MAC_REG(WIFI_MAC_BASE + 0x114)
#define WIFI_MAC_REG_011C WIFI_MAC_REG(WIFI_MAC_BASE + 0x11c)

/* Six filters that pick received frames for the last receive buffer. A
 * filter compares the payload after the LLC header at OFFSET with VALUE under
 * MASK. */
#define WIFI_MAC_RXBUF_FILTER_CONF_REG(n) WIFI_MAC_REG(WIFI_MAC_BASE + 0x120 + (n) * 4)
#define WIFI_MAC_RXBUF_FILTER_VALUE_REG(n) WIFI_MAC_REG(WIFI_MAC_BASE + 0x13c + (n) * 4)
#define WIFI_MAC_RXBUF_FILTER_MASK_REG(n) WIFI_MAC_REG(WIFI_MAC_BASE + 0x158 + (n) * 4)
#define WIFI_MAC_RXBUF_FILTER_BITS12 0x00023000
#define WIFI_MAC_RXBUF_FILTER_OFFSET_M 0x000000ff

#define WIFI_MAC_BEACON_IE_CRC_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x300)
#define WIFI_MAC_REG_0308 WIFI_MAC_REG(WIFI_MAC_BASE + 0x308)
#define WIFI_MAC_REG_0440 WIFI_MAC_REG(WIFI_MAC_BASE + 0x440)
#define WIFI_MAC_REG_0444 WIFI_MAC_REG(WIFI_MAC_BASE + 0x444)
#define WIFI_MAC_REG_044C WIFI_MAC_REG(WIFI_MAC_BASE + 0x44c)
#define WIFI_MAC_REG_0450 WIFI_MAC_REG(WIFI_MAC_BASE + 0x450)

#define WIFI_MAC_CTRL_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0xc00)
#define WIFI_MAC_DISABLE_M 0x000000f0

#define WIFI_MAC_REG_0C1C WIFI_MAC_REG(WIFI_MAC_BASE + 0xc1c)
#define WIFI_MAC_REG_0C20 WIFI_MAC_REG(WIFI_MAC_BASE + 0xc20)
#define WIFI_MAC_REG_0C24 WIFI_MAC_REG(WIFI_MAC_BASE + 0xc24)
#define WIFI_MAC_REG_0C30 WIFI_MAC_REG(WIFI_MAC_BASE + 0xc30)

/* The MAC interrupt. INT_ENA is also what hal_enable_mac() restores. */
#define WIFI_MAC_INT_ENA_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0xc40)
#define WIFI_MAC_BEACON_FILTER_INT_M 0x00008000
#define WIFI_MAC_INT_ENA_DEFAULT 0x19a879e0
#define WIFI_MAC_REG_0C44 WIFI_MAC_REG(WIFI_MAC_BASE + 0xc44)
#define WIFI_MAC_INT_ST_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0xc48)
#define WIFI_MAC_INT_CLR_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0xc4c)
#define WIFI_MAC_WATCHDOG_INT_M 0x00000800

#define WIFI_MAC_TX_CCA_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0xc5c)
#define WIFI_MAC_TX_CCA_M 0xc0000000
#define WIFI_MAC_TX_CCA_V 0x3
#define WIFI_MAC_TX_CCA_S 30

#define WIFI_MAC_REG_0C60 WIFI_MAC_REG(WIFI_MAC_BASE + 0xc60)
#define WIFI_MAC_REG_0C8C WIFI_MAC_REG(WIFI_MAC_BASE + 0xc8c)
#define WIFI_MAC_REG_0C98 WIFI_MAC_REG(WIFI_MAC_BASE + 0xc98)
#define WIFI_MAC_REG_0C9C WIFI_MAC_REG(WIFI_MAC_BASE + 0xc9c)
#define WIFI_MAC_REG_0CA4 WIFI_MAC_REG(WIFI_MAC_BASE + 0xca4)

/* hal_mac_deinit() logs RXING and TXING as g_mac_deinit_rxing and
 * g_mac_deinit_txing, and sets STOP to stop the transmit blocks that
 * pm_get_tx_blocks_retention_mask() reports. */
#define WIFI_MAC_TX_BLOCKS_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0xca8)
#define WIFI_MAC_TX_BLOCKS_STOP_M 0x00ff0000
#define WIFI_MAC_RXING_M 0x00004000
#define WIFI_MAC_RXING_S 14
#define WIFI_MAC_TXING_M 0x00002000
#define WIFI_MAC_TXING_S 13
#define WIFI_MAC_TX_BLOCKS_BIT12_M 0x00001000

#define WIFI_MAC_RESET_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0xddc)
#define WIFI_MAC_RESET_DONE_M 0x00000001
#define WIFI_MAC_RESET_M 0x00000002

/* Counters and diagnostics that pp_debug prints, named after its columns. */
#define WIFI_MAC_CNT_RXSF_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x350)
#define WIFI_MAC_CNT_RX_ABORT_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x354)
#define WIFI_MAC_CNT_RX_FCS_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x358)
#define WIFI_MAC_CNT_FIFOFULL_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x35c)
#define WIFI_MAC_CNT_FULL1_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x360)
#define WIFI_MAC_CNT_RX_OTH_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x364)
#define WIFI_MAC_CNT_TKIPERR_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x368)
#define WIFI_MAC_CNT_SAMEBM_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x36c)
#define WIFI_MAC_CNT_ACK_INT_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x370)
#define WIFI_MAC_CNT_RTS_INT_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x374)
#define WIFI_MAC_CNT_CTS_INT_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x378)
#define WIFI_MAC_CNT_RX_SUC_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x37c)
#define WIFI_MAC_CNT_RX_END_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x380)
#define WIFI_MAC_CNT_HOPERR_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x388)
#define WIFI_MAC_CNT_FULL2_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x38c)
#define WIFI_MAC_CNT_TRIGGER_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x390)
#define WIFI_MAC_DIAG4_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x3a8)
#define WIFI_MAC_DIAG5_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x3ac)
#define WIFI_MAC_DIAG6_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x3b0)
#define WIFI_MAC_DIAG7_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x3b4)
#define WIFI_MAC_DIAG8_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x4c4)
#define WIFI_MAC_DIAG9_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x4c8)
#define WIFI_MAC_DIAG10_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x4cc)
#define WIFI_MAC_DIAG12_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x4d0)
#define WIFI_MAC_CNT_TXRTS_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0xdfc)
#define WIFI_MAC_CNT_TXCTS_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0xe00)
#define WIFI_MAC_CNT_TRACK_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0xe04)
#define WIFI_MAC_CNT_TRCTS_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0xe08)
#define WIFI_MAC_CNT_TXHUNG_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0xe0c)
#define WIFI_MAC_CNT_PANIC_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0xe10)
#define WIFI_MAC_DIAG0_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0xe44)
#define WIFI_MAC_DIAG1_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0xe48)
#define WIFI_MAC_DIAG2_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0xe4c)
#define WIFI_MAC_DIAG3_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0xe54)
#define WIFI_MAC_DIAGSEL_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0xe58)

/* HE configuration of the BSS of an interface, 12 bytes apart: the
 * multiple BSSID indicator, the BSS color and the enable. CONF2 holds the
 * index of the BSS in a multiple BSSID set. */
#define WIFI_MAC_HE_BSS_CONF_REG(n) WIFI_MAC_REG(WIFI_MAC_BASE + 0x020 + (n) * 12)
#define WIFI_MAC_HE_BSS_EN_M 0x80000000
#define WIFI_MAC_HE_BSS_BITS29_M 0x60000000
#define WIFI_MAC_HE_BSS_BIT28_M 0x10000000
#define WIFI_MAC_HE_BSS_COLOR_EN_M 0x08000000
#define WIFI_MAC_HE_BSS_COLOR_M 0x07e00000
#define WIFI_MAC_HE_BSS_COLOR_V 0x3f
#define WIFI_MAC_HE_BSS_COLOR_S 21
#define WIFI_MAC_HE_BSS_CO_HOSTED_M 0x00020000
#define WIFI_MAC_HE_BSS_BITMASK_M 0x0001fe00
#define WIFI_MAC_HE_BSS_BITMASK_V 0xff
#define WIFI_MAC_HE_BSS_BITMASK_S 9
#define WIFI_MAC_HE_BSS_MULTI_BSSID_M 0x00000100
#define WIFI_MAC_HE_BSS_TRANSMITTED_BSSID_M 0x000000ff
#define WIFI_MAC_HE_BSS_TRANSMITTED_BSSID_V 0xff
#define WIFI_MAC_HE_BSS_TRANSMITTED_BSSID_S 0
#define WIFI_MAC_HE_BSS_CONF2_REG(n) WIFI_MAC_REG(WIFI_MAC_BASE + 0x028 + (n) * 12)
#define WIFI_MAC_HE_BSS_INDEX_M 0x00ff0000
#define WIFI_MAC_HE_BSS_INDEX_V 0xff
#define WIFI_MAC_HE_BSS_INDEX_S 16

/* The AID and broadcast RU of the station. */
#define WIFI_MAC_HE_AID_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x038)
#define WIFI_MAC_HE_AID_EN_M 0x00400000
#define WIFI_MAC_HE_BCAST_RU0_M 0x003ff800
#define WIFI_MAC_HE_BCAST_RU0_V 0x7ff
#define WIFI_MAC_HE_BCAST_RU0_S 11
#define WIFI_MAC_HE_AID_M 0x000007ff
#define WIFI_MAC_HE_AID_V 0x7ff
#define WIFI_MAC_HE_AID_S 0
#define WIFI_MAC_HE_BCAST_RU_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x03c)
#define WIFI_MAC_HE_BCAST_RU_EN_M 0x00800000
#define WIFI_MAC_HE_BCAST_RU2_M 0x007ff000
#define WIFI_MAC_HE_BCAST_RU2_V 0x7ff
#define WIFI_MAC_HE_BCAST_RU2_S 12
#define WIFI_MAC_HE_BCAST_RU1_EN_M 0x00000800
#define WIFI_MAC_HE_BCAST_RU1_M 0x000007ff
#define WIFI_MAC_HE_BCAST_RU1_V 0x7ff
#define WIFI_MAC_HE_BCAST_RU1_S 0

/* BSS colors seen by the receiver, and the bit that clears them. */
#define WIFI_MAC_COLOR_BITMAP_LO_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x040)
#define WIFI_MAC_COLOR_BITMAP_HI_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x044)
#define WIFI_MAC_REG_0048 WIFI_MAC_REG(WIFI_MAC_BASE + 0x048)
#define WIFI_MAC_COLOR_BITMAP_CLR_M 0x00000001
#define WIFI_MAC_COLOR_IND_S 1
#define WIFI_MAC_COLOR_IND_V 0x1
#define WIFI_MAC_COLOR_TIMEOUT_SEC_S 2
#define WIFI_MAC_COLOR_TIMEOUT_SEC_V 0x3f
#define WIFI_MAC_COLOR_THRESHOLD_S 8
#define WIFI_MAC_COLOR_THRESHOLD_V 0xf

#define WIFI_MAC_TXBA_BITMAP_HI_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x2b8)
#define WIFI_MAC_TXBA_BITMAP_LO_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x2bc)
#define WIFI_MAC_TXBA_TA_HI_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x2c0)
#define WIFI_MAC_TXBA_TA_LO_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x2c4)
#define WIFI_MAC_TXBA_SSC_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x2c8)
#define WIFI_MAC_TXBA_TID_S 16
#define WIFI_MAC_TXBA_TID_V 0xf
#define WIFI_MAC_TXBA_SSC_M 0x0000ffff

#define WIFI_MAC_BFR_AVGSNR_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x1f94)
#define WIFI_MAC_BFR_AVGSNR_M 0x000000ff

#define WIFI_MAC_REG_009C WIFI_MAC_REG(WIFI_MAC_BASE + 0x09c)
#define WIFI_MAC_REG_00A0 WIFI_MAC_REG(WIFI_MAC_BASE + 0x0a0)
#define WIFI_MAC_HE_POWER_SAVE1_M 0x20000000
#define WIFI_MAC_HE_POWER_SAVE0_M 0x10000000
#define WIFI_MAC_REG_00E8(n) WIFI_MAC_REG(WIFI_MAC_BASE + 0x0e8 + (n) * 4)
#define WIFI_MAC_BB_ERR_M 0x00000100
#define WIFI_MAC_REG_010C WIFI_MAC_REG(WIFI_MAC_BASE + 0x10c)
#define WIFI_MAC_CSI_FILTER_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x118)
#define WIFI_MAC_HE_RX_TRIGGER_CNT_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x394)
#define WIFI_MAC_HE_TB_CNT_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x398)
#define WIFI_MAC_REG_0400 WIFI_MAC_REG(WIFI_MAC_BASE + 0x400)
#define WIFI_MAC_IMRSP_PWR_REG(n) WIFI_MAC_REG(WIFI_MAC_BASE + 0x408 + (n) * 4)
#define WIFI_MAC_TB_PWR_REG(n) WIFI_MAC_REG(WIFI_MAC_BASE + 0x430 + (n) * 4)
#define WIFI_MAC_BF_REPORT_RATE_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x458)
#define WIFI_MAC_BF_REPORT_RATE3_M 0x0fe00000
#define WIFI_MAC_BF_REPORT_RATE3_S 21
#define WIFI_MAC_BF_REPORT_RATE2_M 0x001fc000
#define WIFI_MAC_BF_REPORT_RATE2_S 14
#define WIFI_MAC_BF_REPORT_RATE1_M 0x00003f80
#define WIFI_MAC_BF_REPORT_RATE1_S 7
#define WIFI_MAC_BF_REPORT_RATE0_M 0x0000007f
#define WIFI_MAC_BF_REPORT_RATE0_S 0
#define WIFI_MAC_REG_0470 WIFI_MAC_REG(WIFI_MAC_BASE + 0x470)
#define WIFI_MAC_REG_0474 WIFI_MAC_REG(WIFI_MAC_BASE + 0x474)
#define WIFI_MAC_REG_0C2C WIFI_MAC_REG(WIFI_MAC_BASE + 0xc2c)
#define WIFI_MAC_BSS_COLOR_INT_M 0x00001000
#define WIFI_MAC_REG_0C34 WIFI_MAC_REG(WIFI_MAC_BASE + 0xc34)
#define WIFI_MAC_REG_0C38 WIFI_MAC_REG(WIFI_MAC_BASE + 0xc38)
#define WIFI_MAC_HE_MAC_DELAY0_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0xc54)
#define WIFI_MAC_HE_MAC_DELAY1_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0xc58)
#define WIFI_MAC_REG_0C78 WIFI_MAC_REG(WIFI_MAC_BASE + 0xc78)
#define WIFI_MAC_HE_CTRL_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0xc7c)
#define WIFI_MAC_HE_BSR_EN_M 0x00008000
#define WIFI_MAC_HE_ERSU_DIS_M 0x00000400
#define WIFI_MAC_HE_BSR_ACIHIGH_COMP_METHOD_M 0x00000003
#define WIFI_MAC_HE_BSR_ACIHIGH_COMP_METHOD_V 0x3
#define WIFI_MAC_HE_BSR_ACIHIGH_COMP_METHOD_S 0
#define WIFI_MAC_HE_CONF_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0xc80)

/* The HE diagnostic registers WDEVAXDIAG0 to WDEVAXDIAG9 and WDEVAXPSDUDIAGn. */
#define WIFI_MAC_AXDIAG_REG(n) WIFI_MAC_REG(WIFI_MAC_BASE + 0x4ec + (n) * 4)
#define WIFI_MAC_AXPSDUDIAG_REG(n) WIFI_MAC_REG(WIFI_MAC_BASE + 0x524 + (n) * 4)
#define WIFI_MAC_HE_UL_MU_EN_M 0x80000000
#define WIFI_MAC_HE_BIT30_M 0x40000000
#define WIFI_MAC_HE_DEFAULT_PE_M 0x00000007
#define WIFI_MAC_HE_DEFAULT_PE_V 0x7
#define WIFI_MAC_HE_DEFAULT_PE_S 0
#define WIFI_MAC_HE_UORA_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0xc84)
#define WIFI_MAC_HE_OCW_MIN_M 0xfe000000
#define WIFI_MAC_HE_OCW_MIN_V 0x7f
#define WIFI_MAC_HE_OCW_MIN_S 25
#define WIFI_MAC_HE_OCW_MAX_M 0x01fc0000
#define WIFI_MAC_HE_OCW_MAX_V 0x7f
#define WIFI_MAC_HE_OCW_MAX_S 18
#define WIFI_MAC_REG_0C88 WIFI_MAC_REG(WIFI_MAC_BASE + 0xc88)
#define WIFI_MAC_HE_PADDING_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0xc90)
#define WIFI_MAC_HE_PADDING0_M 0x0000001f
#define WIFI_MAC_HE_PADDING0_S 0
#define WIFI_MAC_HE_PADDING1_M 0x000003e0
#define WIFI_MAC_HE_PADDING1_S 5
#define WIFI_MAC_HE_PADDING2_M 0x00007c00
#define WIFI_MAC_HE_PADDING2_S 10
#define WIFI_MAC_HE_PADDING3_M 0x000f8000
#define WIFI_MAC_HE_PADDING3_S 15
#define WIFI_MAC_HE_PADDING4_M 0x01f00000
#define WIFI_MAC_HE_PADDING4_S 20
#define WIFI_MAC_REG_0CBC WIFI_MAC_REG(WIFI_MAC_BASE + 0xcbc)

/* Per AC registers that follow the transmit queues, 16 bytes apart from
 * 0x600a4d64 down. */
#define WIFI_MAC_TXQ_REG_4D64(q) WIFI_MAC_REG(0x600a4d64 - (q) * 16)
#define WIFI_MAC_TXQ_MULTI_BSSID_M 0x00000004

/* MU EDCA parameters of each AC: AIFSN and the timer. */
#define WIFI_MAC_MUEDCA_REG(ac) WIFI_MAC_REG(WIFI_MAC_BASE + 0xdb8 + (ac) * 4)
#define WIFI_MAC_MUEDCA_BIT18_M 0x00040000
#define WIFI_MAC_MUEDCA_EN_M 0x00000100
#define WIFI_MAC_MUEDCA_AIFSN_M 0x00780000
#define WIFI_MAC_MUEDCA_AIFSN_V 0xf
#define WIFI_MAC_MUEDCA_AIFSN_S 19
#define WIFI_MAC_MUEDCA_TIMER_M 0x000000ff
#define WIFI_MAC_MUEDCA_TIMER_V 0xff
#define WIFI_MAC_MUEDCA_TIMER_S 0
#define WIFI_MAC_MUEDCA_TIMER_RESET_M 0x00000200
#define WIFI_MAC_MUEDCA_CUR_COUNT_S 10
#define WIFI_MAC_MUEDCA_CUR_COUNT_V 0xff
#define WIFI_MAC_TID_BITMAP_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0xdb4)
#define WIFI_MAC_TID_BITMAP_M 0x001fe000
#define WIFI_MAC_TID_BITMAP_V 0xff
#define WIFI_MAC_TID_BITMAP_S 13
#define WIFI_MAC_REG_0DE0 WIFI_MAC_REG(WIFI_MAC_BASE + 0xde0)
#define WIFI_MAC_REG_0DF4 WIFI_MAC_REG(WIFI_MAC_BASE + 0xdf4)
#define WIFI_MAC_REG_0DF8 WIFI_MAC_REG(WIFI_MAC_BASE + 0xdf8)
#define WIFI_MAC_REG_7128 WIFI_MAC_REG(0x600a7128)

/* Transmit power of trigger based PPDUs and of immediate responses, 6 bits
 * per field. */
#define WIFI_MAC_PWR0_M 0x0000003f
#define WIFI_MAC_PWR0_S 0
#define WIFI_MAC_PWR1_M 0x00003f00
#define WIFI_MAC_PWR1_S 8
#define WIFI_MAC_PWR2_M 0x003f0000
#define WIFI_MAC_PWR2_S 16
#define WIFI_MAC_PWR3_M 0x3f000000
#define WIFI_MAC_PWR3_S 24
#define WIFI_MAC_IMRSP_RATE_M 0x00ff0000
#define WIFI_MAC_IMRSP_RATE_S 16

/* More registers of hal_mac_ctl. */
#define WIFI_MAC_RX_TRIGGER_CNT_M 0x0000ffff
#define WIFI_MAC_RX_TRIGGER_CNT_V 0xffff
#define WIFI_MAC_RX_TRIGGER_CNT_S 0
#define WIFI_MAC_TB_QOSNULL_CNT_M 0xffff0000
#define WIFI_MAC_TB_QOSNULL_CNT_V 0xffff
#define WIFI_MAC_TB_QOSNULL_CNT_S 16
#define WIFI_MAC_TB_TIMES_CNT_M 0x0000ffff
#define WIFI_MAC_TB_TIMES_CNT_V 0xffff
#define WIFI_MAC_TB_TIMES_CNT_S 0
#define WIFI_MAC_TXQ_REG_5330(q) WIFI_TXQ_SLOT_REG(0x600a548c, q)
#define WIFI_MAC_TXQ_RTS_THRESHOLD_DIS_M 0x00020000
#define WIFI_MAC_TXQ_RTS_THRESHOLD_EN_M 0x00010000
#define WIFI_MAC_TXQ_RTS_THRESHOLD_M 0x0000ffff
/* hal_he_set_bbrxhung_time() writes the receive hang time to the low bits of
 * WIFI_MAC_REG_0C1C. */
#define WIFI_MAC_BBRXHUNG_TIME_M 0x00000fff
#define WIFI_MAC_BBRXHUNG_TIME_S 0

/* Registers that hal_debug reads and clears. TXTB0 and TXTB1 describe the
 * last trigger based PPDU, named after the get_txtb_*() readers. */
#define WIFI_MAC_TXTB0_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x4d8)
#define WIFI_MAC_TXTB_SYM_NUM_M 0x03ff0000
#define WIFI_MAC_TXTB_SYM_NUM_V 0x3ff
#define WIFI_MAC_TXTB_SYM_NUM_S 16
#define WIFI_MAC_TXTB1_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x4dc)
#define WIFI_MAC_TXTB_TIME_PE_S 27
#define WIFI_MAC_TXTB_MIN_SUBFRAME_M 0x07fe0000
#define WIFI_MAC_TXTB_MIN_SUBFRAME_V 0x3ff
#define WIFI_MAC_TXTB_MIN_SUBFRAME_S 17
#define WIFI_MAC_TXTB_PSDU_LEN_M 0x0001ffff
#define WIFI_MAC_HW_STAT_CLR_M 0x00010000
/* WIFI_MAC_REG_00F8 and WIFI_MAC_REG_00FC by interface; the high half is the
 * control frame dump configuration of hal_get_dump_ctrl_frame_cfg(). */
#define WIFI_MAC_RX_FILTER_REG(n) WIFI_MAC_REG(WIFI_MAC_BASE + 0x0f8 + (n) * 4)
#define WIFI_MAC_RX_FILTER_CTRL_S 16
#define WIFI_MAC_REG_0308_CLR_M 0x00000001
#define WIFI_MAC_REG_0318 WIFI_MAC_REG(WIFI_MAC_BASE + 0x318)
#define WIFI_MAC_BB_ERR_CODE_EN_M 0x00010000
#define WIFI_MAC_BB_ERR_CODE_M 0x0000fc00
#define WIFI_MAC_BB_ERR_CODE_S 10
#define WIFI_MAC_HE_TB_CNT2_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x39c)
#define WIFI_MAC_TB_CCA_CANCEL_CNT_S 16
#define WIFI_MAC_TB_SIFS_ABORT_CNT_M 0x0000ffff
#define WIFI_MAC_TB_PWR_OUTOF_RANGE_CNT_M 0x000003ff
#define WIFI_MAC_TB_IGNORE_CCA_M 0x00001000
/* dbg_disable_report_cbf() logs this bit of WIFI_MAC_REG_0C78 as WDEV_HE_BEAM_ENA. */
#define WIFI_MAC_HE_BEAM_ENA_M 0x00100000
#define WIFI_MAC_HE_BEAM_ENA_S 20

/* Bits of WIFI_MAC_CSI_FILTER_REG, named after the fields of
 * wifi_csi_acquire_config_t that hal_mac_get_csi_filter() fills from them. */
#define WIFI_MAC_CSI_FILTER_BEAMFORMED_M 0x00000001
#define WIFI_MAC_CSI_FILTER_DCM_M 0x00000002
#define WIFI_MAC_CSI_FILTER_LEGACY_M 0x00000004
#define WIFI_MAC_CSI_FILTER_HT20_M 0x00000008
#define WIFI_MAC_CSI_FILTER_HT40_M 0x00000010
#define WIFI_MAC_CSI_FILTER_SU_M 0x00000020
#define WIFI_MAC_CSI_FILTER_MU_M 0x00000040
#define WIFI_MAC_CSI_FILTER_BIT7_M 0x00000080
#define WIFI_MAC_CSI_FILTER_BIT8_M 0x00000100
#define WIFI_MAC_CSI_FILTER_HE_STBC_M 0x00000200
#define WIFI_MAC_REG_0C78_BITS1_M 0x000000fe
#define WIFI_MAC_REG_0C78_BITS1_V 0x7f
#define WIFI_MAC_REG_0C78_BITS1_S 1

/* Receive filters of hal_sniffer. hal_sniffer_enable() clears the low bits
 * of SNIFFER_CONF and sets bit 17; hal_sniffer_disable() undoes it. */
#define WIFI_MAC_SNIFFER_CONF_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x0e4)
#define WIFI_MAC_SNIFFER_EN_M 0x00020000
#define WIFI_MAC_PROMIS_MISC_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x0f4)
#define WIFI_MAC_PROMIS_MISC_M 0x0007fe00
#define WIFI_MAC_PROMIS_MISC_S 9
#define WIFI_MAC_PROMIS_STAT_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0xe1c)
#define WIFI_MAC_PROMIS_STAT_CLR_M 0x80000000
#define WIFI_MAC_INT_RX_PROMIS_M 0x00000004

/* Receive block ack agreements of hal_ampdu, 8 entries 40 bytes apart from
 * 0x600a4290 down. TA_LO and TA_HI hold the transmitter address, which
 * hal_agreement_add_rx_ba() logs as TALO and TAHI. hal_ba_session_store()
 * saves CUR_SSN and the two CUR_BITMAP words of each enabled entry, and
 * hal_ba_session_restore() writes them back to SSN and BITMAP. Setting the
 * bit of an entry in RX_BA_UPDATE makes the MAC take the new SSN. */
#define WIFI_RX_BA_NUM 8
#define WIFI_RX_BA_REG(n, offset) WIFI_MAC_REG(WIFI_MAC_BASE + 0x290 + (offset) + (n) * -40)
#define WIFI_RX_BA_CONF_REG(n) WIFI_RX_BA_REG(n, 0x00)
#define WIFI_RX_BA_CONF_EN_M 0x80000000
#define WIFI_RX_BA_CONF_BIT30_M 0x40000000
#define WIFI_RX_BA_CONF_TID_M 0x0000f000
#define WIFI_RX_BA_CONF_TID_V 0xf
#define WIFI_RX_BA_CONF_TID_S 12
#define WIFI_RX_BA_CONF_BITS0_M 0x00000007
#define WIFI_RX_BA_CONF_BITS0_S 0
#define WIFI_RX_BA_TA_HI_REG(n) WIFI_RX_BA_REG(n, 0x04)
#define WIFI_RX_BA_WIN_M 0x01fc0000
#define WIFI_RX_BA_WIN_V 0x7f
#define WIFI_RX_BA_WIN_S 18
#define WIFI_RX_BA_IFIDX_M 0x00030000
#define WIFI_RX_BA_IFIDX_V 0x3
#define WIFI_RX_BA_IFIDX_S 16
#define WIFI_RX_BA_TA_LO_REG(n) WIFI_RX_BA_REG(n, 0x08)
#define WIFI_RX_BA_CUR_SSN_REG(n) WIFI_RX_BA_REG(n, 0x0c)
#define WIFI_RX_BA_SSN_REG(n) WIFI_RX_BA_REG(n, 0x10)
#define WIFI_RX_BA_SSN_M 0x00000fff
#define WIFI_RX_BA_SSN_V 0xfff
#define WIFI_RX_BA_SSN_S 0
#define WIFI_RX_BA_CUR_BITMAP0_REG(n) WIFI_RX_BA_REG(n, 0x14)
#define WIFI_RX_BA_BITMAP0_REG(n) WIFI_RX_BA_REG(n, 0x18)
#define WIFI_RX_BA_CUR_BITMAP1_REG(n) WIFI_RX_BA_REG(n, 0x1c)
#define WIFI_RX_BA_BITMAP1_REG(n) WIFI_RX_BA_REG(n, 0x20)
#define WIFI_RX_BA_UPDATE_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x2b4)

/* Crypto engine of hal_crypto: a configuration register per interface, a
 * bitmap of valid key slots, and key slots of 40 bytes holding the peer
 * address, the slot configuration and up to 32 key bytes. */
#define WIFI_CRYPTO_CONF_REG(n) WIFI_MAC_REG(WIFI_MAC_BASE + 0x800 + (n) * 4)
#define WIFI_CRYPTO_CONF_BITS30_M 0xc0000000
#define WIFI_CRYPTO_CONF_BIT31_M 0x80000000
#define WIFI_CRYPTO_CONF_BIT28_M 0x10000000
#define WIFI_CRYPTO_CONF_MGMT_RX_EN_M 0x00020000
#define WIFI_CRYPTO_CONF_MGMT_RX_EN_S 17
#define WIFI_CRYPTO_CONF_BIT16_M 0x00010000
#define WIFI_CRYPTO_CONF_BIT9_M 0x00000200
#define WIFI_CRYPTO_CONF_BIT8_M 0x00000100
#define WIFI_CRYPTO_CONF_BITS0_M 0x00000003
#define WIFI_CRYPTO_CONF_DEFAULT (WIFI_CRYPTO_CONF_MGMT_RX_EN_M | WIFI_CRYPTO_CONF_BIT16_M)
#define WIFI_CRYPTO_REG_0808 WIFI_MAC_REG(WIFI_MAC_BASE + 0x808)
#define WIFI_CRYPTO_REG_080C WIFI_MAC_REG(WIFI_MAC_BASE + 0x80c)
#define WIFI_CRYPTO_REG_0810 WIFI_MAC_REG(WIFI_MAC_BASE + 0x810)
#define WIFI_CRYPTO_REG_0810_BITS6_M 0x003fffc0
#define WIFI_CRYPTO_KEY_VALID_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x810 + 4)
#define WIFI_CRYPTO_KEY_SLOT_SIZE 40
#define WIFI_CRYPTO_KEY_ADDR_REG(n) WIFI_MAC_REG(0x600a5800 + (n) * WIFI_CRYPTO_KEY_SLOT_SIZE)
#define WIFI_CRYPTO_KEY_CONF_REG(n) WIFI_MAC_REG(0x600a5804 + (n) * WIFI_CRYPTO_KEY_SLOT_SIZE)
#define WIFI_CRYPTO_KEY_DATA_REG(n, i) WIFI_MAC_REG(0x600a5808 + (i) * 4 + (n) * WIFI_CRYPTO_KEY_SLOT_SIZE)
#define WIFI_CRYPTO_KEY_DATA(n) ((void *)(0x600a5808 + (n) * WIFI_CRYPTO_KEY_SLOT_SIZE))
#define WIFI_CRYPTO_KEY_DATA_WORDS 8
#define WIFI_CRYPTO_KEY_IDX_S 30
#define WIFI_CRYPTO_KEY_CIPHER_M 0x001c0000
#define WIFI_CRYPTO_KEY_CIPHER_S 18

/* Coexistence priorities (PTI) of the MAC, set by hal_coex. The top four
 * bits of each queue's CONF register hold the PTI of the queue. */
#define WIFI_TXQ_CONF_PTI_M 0xf0000000
#define WIFI_TXQ_CONF_PTI_V 0xf
#define WIFI_TXQ_CONF_PTI_S 28
#define WIFI_TXQ_PTI_REG(q) WIFI_TXQ_SLOT_REG(0x600a5490, q)
#define WIFI_TXQ_PTI_BITS20_M 0xfff00000
#define WIFI_TXQ_PTI_BITS20_V 0xfff
#define WIFI_TXQ_PTI_BITS20_S 20
#define WIFI_TXQ_PTI_BITS16_M 0x000f0000
#define WIFI_TXQ_PTI_BITS16_V 0xf
#define WIFI_TXQ_PTI_BITS16_S 16
#define WIFI_TXQ_PTI_BITS12_M 0x0000f000
#define WIFI_TXQ_PTI_BITS12_V 0xf
#define WIFI_TXQ_PTI_BITS12_S 12
#define WIFI_TXQ_PTI_BITS8_M 0x00000f00
#define WIFI_TXQ_PTI_BITS8_V 0xf
#define WIFI_TXQ_PTI_BITS8_S 8
#define WIFI_TXQ_PTI_BITS4_M 0x000000f0
#define WIFI_TXQ_PTI_BITS4_V 0xf
#define WIFI_TXQ_PTI_BITS4_S 4
#define WIFI_MAC_RX_PTI_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0x2fc)
#define WIFI_MAC_RX_ACK_PTI_M 0x000000f0
#define WIFI_MAC_RX_ACK_PTI_V 0xf
#define WIFI_MAC_RX_ACK_PTI_S 4
#define WIFI_MAC_RX_ACTIVE_PTI_M 0x0000000f
#define WIFI_MAC_RX_ACTIVE_PTI_V 0xf
#define WIFI_MAC_RX_ACTIVE_PTI_S 0
/* hal_set_ofdma_sequence_pti() logs PTI0 and PTI1 as WDEVAX_PTI0 and
 * WDEVAX_PTI1. */
#define WIFI_MAC_AX_PTI0_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0xdd0)
#define WIFI_MAC_AX_PTI0_BEAMF_M 0xf0000000
#define WIFI_MAC_AX_PTI0_BEAMF_V 0xf
#define WIFI_MAC_AX_PTI0_BEAMF_S 28
#define WIFI_MAC_AX_PTI0_BITS24_M 0x0f000000
#define WIFI_MAC_AX_PTI0_BITS24_V 0xf
#define WIFI_MAC_AX_PTI0_BITS24_S 24
#define WIFI_MAC_AX_PTI0_BITS20_M 0x00f00000
#define WIFI_MAC_AX_PTI0_BITS20_V 0xf
#define WIFI_MAC_AX_PTI0_BITS20_S 20
#define WIFI_MAC_AX_PTI0_BITS16_M 0x000f0000
#define WIFI_MAC_AX_PTI0_BITS16_V 0xf
#define WIFI_MAC_AX_PTI0_BITS16_S 16
#define WIFI_MAC_AX_PTI0_BITS12_M 0x0000f000
#define WIFI_MAC_AX_PTI0_BITS12_V 0xf
#define WIFI_MAC_AX_PTI0_BITS12_S 12
#define WIFI_MAC_AX_PTI0_BITS8_M 0x00000f00
#define WIFI_MAC_AX_PTI0_BITS8_V 0xf
#define WIFI_MAC_AX_PTI0_BITS8_S 8
#define WIFI_MAC_AX_PTI0_BITS4_M 0x000000f0
#define WIFI_MAC_AX_PTI0_BITS4_V 0xf
#define WIFI_MAC_AX_PTI0_BITS4_S 4
#define WIFI_MAC_AX_PTI0_BITS0_M 0x0000000f
#define WIFI_MAC_AX_PTI0_BITS0_V 0xf
#define WIFI_MAC_AX_PTI0_BITS0_S 0
#define WIFI_MAC_AX_PTI1_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0xdd4)
#define WIFI_MAC_AX_PTI1_BEAMF_MT_BITS12_M 0x003ff000
#define WIFI_MAC_AX_PTI1_BEAMF_MT_BITS12_V 0x3ff
#define WIFI_MAC_AX_PTI1_BEAMF_MT_BITS12_S 12
#define WIFI_MAC_AX_PTI1_BEAMF_MT_BITS8_M 0x00000f00
#define WIFI_MAC_AX_PTI1_BEAMF_MT_BITS8_V 0xf
#define WIFI_MAC_AX_PTI1_BEAMF_MT_BITS8_S 8
#define WIFI_MAC_AX_PTI1_BEAMF_BITS4_M 0x000000f0
#define WIFI_MAC_AX_PTI1_BEAMF_BITS4_V 0xf
#define WIFI_MAC_AX_PTI1_BEAMF_BITS4_S 4
#define WIFI_MAC_AX_PTI1_BEAMF_BITS0_M 0x0000000f
#define WIFI_MAC_AX_PTI1_BEAMF_BITS0_V 0xf
#define WIFI_MAC_AX_PTI1_BEAMF_BITS0_S 0
#define WIFI_MAC_COEX_PTI_CONF_REG WIFI_MAC_REG(WIFI_MAC_BASE + 0xdd8)
#define WIFI_MAC_COEX_PTI_BIT5_M 0x00000020
#define WIFI_MAC_DEFAULT_PTI_M 0x0000000f
#define WIFI_MAC_DEFAULT_PTI_V 0xf
#define WIFI_MAC_DEFAULT_PTI_S 0
