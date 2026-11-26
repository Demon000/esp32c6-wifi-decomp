#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "rom/ets_sys.h"

/* The channel manager of wl_chm.o. g_chm, a pointer in ROM data, points to
 * gChmCxt. */

#define CHM_CHAN_NONE 0xff

/* A primary channel and the position of the secondary channel, as ESP-IDF's
 * wifi_second_chan_t: 0 none, 1 above, 2 below. */
struct chm_chan {
    uint8_t chan;
    uint8_t second;
};

/* A channel of the 2.4 GHz band, filled by chm_init(). */
struct chm_chan_info {
    uint8_t chan;
    uint8_t pad1;
    uint16_t freq;
    uint32_t word4;
    uint32_t flags;
};

typedef void (*chm_op_cb_t)(void *arg, int status);

/* A channel operation of chm_start_op(): stay on chan for at least min_dur
 * and at most max_dur. */
struct chm_op {
    struct chm_chan chan;
    uint32_t min_dur;
    uint32_t max_dur;
    void *arg;
    chm_op_cb_t start_cb;
    chm_op_cb_t end_cb;
};

/* gChmCxt in wl_chm.o, 592 bytes. */
struct chm_context {
    uint32_t word0;
    struct chm_op op;
    chm_op_cb_t lock_cb;
    void *lock_arg;
    ETSTimer min_timer;
    ETSTimer max_timer;
    bool locked;
    uint8_t lock_prio;
    uint8_t byte78;
    uint8_t chan_num;
    struct chm_chan home;
    struct chm_chan cur;
    struct chm_chan_info chan_info[14];
    uint8_t pad252[340];
};
