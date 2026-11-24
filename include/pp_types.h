#pragma once

#include <stdint.h>

/* Layouts recovered from the offsets libpp uses. Field names are guesses
 * unless a vendor log string or public header confirms them. */

/* hal_mac_txq_enable() records HE trigger-based state only for this value. */
#define PP_FRAME_FORMAT_HE_TB 3

struct pp_frame_info {
    uint32_t word0;
    uint32_t tid : 4;
    uint32_t : 28;
    uint32_t word8;
    uint32_t word12;
    uint32_t : 19;
    uint32_t he : 1;
    uint32_t : 12;
    uint8_t pad20[27];
    uint8_t : 4;
    uint8_t format : 3;
    uint8_t : 1;
};

/* The esf_buf of a queued frame. */
struct pp_frame {
    uint8_t pad0[36];
    uint32_t seqno : 12;
    uint32_t : 4;
    uint32_t tb_count : 8;
    uint32_t : 8;
    uint8_t pad40[12];
    struct pp_frame_info *info;
};

/* One entry of our_instances, as returned by GetAccess(). */
struct lmac_txq {
    struct pp_frame *frame;
    uint8_t queue;
    uint8_t aifs;
    uint16_t backoff;
    uint8_t pad8[32];
    uint8_t : 1;
    uint8_t muedca : 1;
    uint8_t : 6;
    uint8_t pad41[9];
    uint16_t tb_final;
};
