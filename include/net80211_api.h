#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "pp_types.h"

/* Functions that libnet80211 objects call across object boundaries, and the
 * if_hwctrl interface of libpp they use. Where no header or log names the
 * parameters, their number comes from the call sites (tools/callsig.py). */

uint32_t roundup2(uint32_t x, uint32_t y);
struct esf_buf *ic_ebuf_alloc(void *data, uint32_t type, uint32_t len);
void ic_ebuf_recycle_tx(struct esf_buf *eb, uint32_t type);
void ic_ebuf_recycle_rx(void *pkt);
