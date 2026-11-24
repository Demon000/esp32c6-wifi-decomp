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

/* The internal Wi-Fi configuration in g_wifi_menuconfig. Its fields follow
 * wifi_init_config_t of ESP-IDF from static_rx_buf_num on, without the two
 * management buffer fields: csi_enable sits at 24 and sta_disconnected_pm at
 * 72, where hal_mac_set_csi() and ic_init() read them. */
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
    int amsdu_tx_enable;
    int nvs_enable;
    int nano_enable;
    int rx_ba_win;
    int wifi_task_core_id;
    int beacon_max_len;
    int mgmt_sbuf_num;
    uint64_t feature_caps;
    bool sta_disconnected_pm;
};

extern struct wifi_menuconfig g_wifi_menuconfig;
