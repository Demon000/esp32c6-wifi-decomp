#pragma once

#include <stdint.h>

#include "rom/ets_sys.h"

#include "net80211_types.h"

/* Auth modes of scanned APs that also offer DPP; wifi_copy_ap_record() reports them
 * as the plain mode with akm_dpp set. */
#define SCAN_AUTH_WPA2_PSK_DPP 19
#define SCAN_AUTH_WPA3_PSK_DPP 20
#define SCAN_AUTH_WPA2_WPA3_PSK_DPP 21

/* An SSID that scan_update_scan_history() remembers, with the number of
 * updates since it was last seen. */
struct scan_history {
    uint8_t ssid[33];
    uint8_t age;
    uint8_t chan;
    uint8_t byte35;
};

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
     * overlaps probe_ssid_type and whose type overlaps probe_index. */
    struct wifi_ssid probe_ssid[2];
    uint8_t probe_ssid_type[2];
    /* The probe_ssid entry that scan_send_probe() sends next. */
    uint8_t probe_index;
    uint8_t des_chan;
    uint8_t bssid[6];
    uint8_t bssid_set;
    uint8_t byte163;
    struct scan_history history[3];
    uint8_t history_num;
    uint8_t pad273[3];
    uint32_t scan_id;
    uint8_t home_chan_dwell_time;
    uint8_t byte281;
    uint8_t pad282[2];
};
