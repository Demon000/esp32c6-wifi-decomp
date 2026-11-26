#pragma once

#include <stdint.h>

#include "pp_types.h"

/* The lmac configuration in lmacConfMib, 48 bytes. lmacInit() sets the
 * defaults; esp_wifi_internal_get_mib() copies the whole structure out. The
 * retry, RTS and A-MPDU names follow the log of esp_wifi_internal_set_rts().
 * lmacMSDUAged() and lmacSetTxFrame() take the lifetime of an A-MPDU frame
 * from word0 and of any other frame from word8, in TU; lmacAdjustTimestamp()
 * subtracts word4 and word12 from them. */
struct lmac_conf_mib {
    uint32_t word0;
    uint32_t word4;
    uint32_t word8;
    uint32_t word12;
    uint32_t word16;
    uint8_t long_retry_limit;
    uint8_t short_retry_limit;
    uint16_t rts_threshold;
    uint16_t half24;
    uint8_t pad26[2];
    uint16_t half28;
    uint8_t pad30[2];
    uint32_t word32;
    uint16_t basic_rate;
    uint16_t half38;
    uint8_t pad40[2];
    uint8_t mpdu_retry;
    uint8_t long_ampdu;
    uint8_t short_ampdu;
    uint8_t plcp45;
    uint8_t plcp46;
    uint8_t pad47;
};

/* What esp_wifi_internal_set_rts() and esp_wifi_internal_get_rts() take. */
struct lmac_rts_config {
    uint16_t threshold;
    uint8_t mpdu_retry;
    uint8_t long_ampdu;
    uint8_t short_ampdu;
};

/* The transmit counters of one row of the LMAC TX table, which
 * dbg_lmac_rxtx_statis_dump() prints for each AC. */
struct lmac_tx_cnt {
    uint32_t tx_all;
    uint8_t lrc;
    uint8_t src;
    uint8_t age;
    uint8_t to;
};

/* The counters of one esf_buf type, the first member of g_lmac_cnt. */
struct esf_buf_cnt {
    uint32_t total_alloc;
    uint32_t total_free;
    uint16_t fail_oom;
    uint16_t fail_fc;
};

/* The number of esf_buf types, which g_eb_list_desc describes. */
#define ESF_BUF_TYPE_NUM 11

/* The counters that dbg_lmac_rxtx_statis_dump() and esf_buf_statis_dump()
 * print. */
struct lmac_cnt {
    struct esf_buf_cnt eb[ESF_BUF_TYPE_NUM];
    struct lmac_tx_cnt tx[5];
    uint32_t rx_ampdu;
    uint32_t rx_mpdu;
    uint32_t rx_mgmt;
    uint32_t rx_ctrl;
    uint16_t rx_frag;
};

/* Number of lmac transmit queues in our_instances: four ACs and one more. */
#define LMAC_TXQ_NUM 5

/* The lmac transmit queues sit behind a pointer, and lmac indexes them as an
 * array through it. */
typedef struct lmac_txq lmac_txqs_t[LMAC_TXQ_NUM];

extern lmac_txqs_t *our_instances_ptr;
#define our_instances (*our_instances_ptr)

extern struct lmac_conf_mib lmacConfMib;
extern struct lmac_cnt g_lmac_cnt;
