#pragma once

#include <stdint.h>

/* One rate of a schedule entry and how many times to try it. */
struct rc_series {
    uint8_t rate;
    uint8_t tries;
};

#define RC_SCHED_SERIES_NUM 4

/* Bit of rc_sched.flags that rcUpSched() sets on the entry it leaves. */
#define RC_SCHED_FLAG_BIT0 0x01

/* One entry of a rate schedule table such as rc11GSchedTbl. rcBuildIndex()
 * numbers the entries of a table. */
struct rc_sched {
    struct rc_series series[RC_SCHED_SERIES_NUM];
    uint8_t max_tries;
    uint8_t byte9;
    uint8_t index;
    uint8_t flags;
};

/* Bits of trc.half12. rc_set_per_conn_fix_rate() sets or clears both fixed
 * rate bits; rcGetSched() takes byte8 as the rate under bit 0 and byte9
 * under bit 1. trc_update_def_rate() sets 0x40 for the P2P table and 0x80
 * for the 11b table. */
#define TRC_FLAG_FIX_RATE_BIT0 0x0001
#define TRC_FLAG_FIX_RATE_BIT1 0x0002
#define TRC_FLAG_FIX_RATE (TRC_FLAG_FIX_RATE_BIT0 | TRC_FLAG_FIX_RATE_BIT1)
#define TRC_FLAG_BIT2 0x0004
#define TRC_FLAG_BIT6 0x0040
#define TRC_FLAG_BIT7 0x0080

/* An SNR or RSSI average that has no sample yet. */
#define TRC_SNR_UNKNOWN 127

#define TRC_TID_NUM 8

/* The per-station rate control record, 144 bytes. g_per_conn_trc holds one
 * per connection index; indexes 17 and 18 are the default records of the
 * station and the softAP interface. */
struct trc {
    int8_t ack_snr;
    int8_t ack_snr_avg;
    int8_t rx_rssi;
    int8_t rssi;
    uint8_t highest_rate_idx;
    uint8_t lowest_rate_idx;
    uint8_t sched_table_size;
    uint8_t byte7;
    uint8_t byte8;
    uint8_t byte9;
    uint8_t byte10;
    uint8_t byte11;
    uint16_t half12;
    uint8_t ampdu_sched_offset;
    uint8_t ampdu_rate;
    uint8_t ampdu_state;
    uint8_t byte17;
    uint8_t ampdu_tid_bitmap;
    uint8_t tid_ampdu_state[TRC_TID_NUM];
    union {
        struct {
            uint8_t scan : 1;
            uint8_t state_bit1 : 1;
            uint8_t scan_bit2 : 1;
            uint8_t state_bit3 : 1;
            uint8_t : 3;
            uint8_t ampdu_on : 1;
        };
        uint8_t state;
    };
    uint8_t byte28;
    uint8_t byte29;
    uint8_t byte30;
    uint8_t byte31;
    uint8_t byte32;
    uint8_t addr[6];
    uint8_t byte39;
    uint8_t byte40;
    uint8_t pad41[3];
    uint32_t tx_tries;
    uint32_t tx_count;
    uint32_t lower_time;
    uint32_t up_time;
    uint8_t pad60[4];
    uint32_t tx_done_count;
    uint32_t word68;
    uint32_t word72;
    uint32_t word76;
    uint8_t pad80[4];
    uint32_t ampdu_lower_time;
    uint8_t pad88[4];
    uint32_t word92;
    uint32_t word96;
    struct rc_sched *sched;
    struct rc_sched *sched104;
    struct rc_sched *sched108;
    struct rc_sched *sched112;
    struct rc_sched *sched_tbl;
    uint8_t (*rate2sched_idx)(uint8_t rate);
    uint16_t max_ampdu_len;
    uint16_t half126;
    uint16_t half128;
    uint16_t half130;
    uint8_t index;
    uint8_t ifidx;
    uint8_t byte134;
    uint8_t byte135;
    uint8_t pad136[3];
    uint8_t byte139;
    uint8_t pad140;
    uint8_t byte141;
    uint8_t byte142;
    uint8_t pad143;
};

/* wifi_tx_rate_config_t of ESP-IDF. */
struct wifi_tx_rate_config {
    uint32_t phymode;
    uint32_t rate;
    bool ersu;
    bool dcm;
};
