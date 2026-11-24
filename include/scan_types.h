#pragma once

#include <stdint.h>

#include "rom/ets_sys.h"

#include "net80211_types.h"

/* The scan state of ieee80211_scan.o, gScanStruct. g_scan, a pointer in ROM
 * data, points to it. */
struct scan_ctx {
    uint32_t type;
    ETSTimer inter_chan_timer;
    ETSTimer oper_chan_timer;
    uint32_t word44;
    uint32_t act_max;
    uint32_t act_min;
    uint32_t passive;
    void (*done_cb)(void *, int);
    void *done_arg;
    uint8_t byte68;
    uint8_t byte69;
    uint8_t byte70;
    uint8_t byte71;
    uint8_t chan_num;
    uint8_t pad73[3];
    uint8_t *chan_list;
    /* scan_add_probe_ssid() accepts an index of 2, whose length then
     * overlaps probe_ssid_type. */
    struct wifi_ssid probe_ssid[2];
    uint8_t probe_ssid_type[3];
    uint8_t des_chan;
    uint8_t bssid[6];
    uint8_t bssid_set;
    uint8_t byte163;
    uint8_t pad164[108];
    uint8_t history_num;
    uint8_t pad273[3];
    uint32_t scan_id;
    uint8_t home_chan_dwell_time;
    uint8_t byte281;
    uint8_t pad282[2];
};
