#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "pp_types.h"

/* The wdev state in wDevCtrl. Only the fields the decompiled code uses. */
struct wdev_ctrl {
    struct esf_dma_desc *rx_base;
    uint8_t pad4[42];
    uint8_t byte46;
    uint8_t pad47[2];
    uint8_t enabled_ifs;
};

extern struct wdev_ctrl wDevCtrl;

/* The internal Wi-Fi configuration in g_wifi_menuconfig. It holds fields of
 * wifi_init_config_t of ESP-IDF in another order: nvs_enable comes before
 * nano_enable, an unknown word precedes rx_ba_win, and amsdu_tx_enable
 * follows sta_disconnected_pm. The offsets agree with the functions that
 * read them, such as wifi_nvs_init() at 36, ht_recv_action_ba_addba_request()
 * at 48 and ieee80211_encap_amsdu() at 76. */
struct wifi_menuconfig {
    int static_rx_buf_num;
    int dynamic_rx_buf_num;
    int tx_buf_type;
    int static_tx_buf_num;
    int dynamic_tx_buf_num;
    int cache_tx_buf_num;
    int csi_enable;
    int ampdu_rx_enable;
    int ampdu_tx_enable;
    int nvs_enable;
    int nano_enable;
    int word44;
    int rx_ba_win;
    int wifi_task_core_id;
    int beacon_max_len;
    int mgmt_sbuf_num;
    uint64_t feature_caps;
    bool sta_disconnected_pm;
    int amsdu_tx_enable;
};

extern struct wifi_menuconfig g_wifi_menuconfig;
