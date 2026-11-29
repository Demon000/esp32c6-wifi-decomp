#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_wifi_types.h"

#include "pp_types.h"

/* The wdev state in wDevCtrl. Only the fields the decompiled code uses. */
struct wdev_ctrl {
    struct esf_dma_desc *rx_base;
    struct esf_dma_desc *rx_last;
    struct esf_dma_desc *rx_desc_space;
    uint8_t pad12[16];
    uint32_t key_bitmap[4];
    uint8_t channel;
    uint8_t second_channel;
    uint8_t byte46;
    int8_t noise_floor;
    uint8_t sniffer_mode;
    uint8_t enabled_ifs;
    uint8_t pad50[2];
    uint32_t promis_filter;
    uint32_t word56;
    uint32_t rx_suc_count;
};

extern struct wdev_ctrl wDevCtrl;

/* The receive control header the MAC writes in front of each frame, the
 * esp_wifi_rxctrl_t of ESP-IDF for MAC versions other than 3. The MAC
 * places the channel estimate (CSI) of rx_channel_estimate_len bytes after
 * the first WDEV_RX_CTRL_HEAD_LEN bytes, then the last 8 bytes from sig_len
 * on, then the 802.11 frame. sig_mode is named after the (Discard) log. */
struct wdev_rx_ctrl {
    union {
        struct {
            signed rssi : 8;
            unsigned rate : 5;
            unsigned cur_service : 1;
            unsigned sig_mode : 2;
            unsigned legacy_length : 12;
            unsigned rxmatch0 : 1;
            unsigned rxmatch1 : 1;
            unsigned rxmatch2 : 1;
            unsigned rxmatch3 : 1;
        } __attribute__((packed));
        uint32_t header_word;
    } __attribute__((packed));
    uint32_t he_siga1;
    unsigned rxend_state : 8;
    uint16_t he_siga2;
    unsigned bits88 : 7;
    unsigned is_group : 1;
    unsigned timestamp : 32;
    unsigned : 15;
    unsigned : 15;
    unsigned : 2;
    signed noise_floor : 8;
    unsigned channel : 4;
    unsigned second : 4;
    unsigned : 8;
    unsigned : 8;
    unsigned : 32;
    unsigned : 32;
    unsigned : 2;
    unsigned : 4;
    unsigned : 2;
    unsigned rx_channel_estimate_len : 10;
    unsigned rx_channel_estimate_info_vld : 1;
    unsigned : 1;
    unsigned bits276 : 11;
    unsigned ant : 1;
    unsigned : 24;
    unsigned cur_bb_format : 4;
    unsigned cur_single_mpdu : 1;
    unsigned : 3;
    unsigned he_sigb0 : 32;
    unsigned he_sigb1 : 32;
    unsigned he_sigb2 : 32;
    unsigned he_sigb3 : 32;
    unsigned he_sigb4 : 32;
    unsigned he_sigb5 : 32;
    unsigned he_sigb6 : 32;
    unsigned he_sigb7 : 32;
    unsigned byte72 : 8;
    unsigned he_sigb_len : 6;
    unsigned : 2;
    unsigned : 8;
    unsigned : 8;
    unsigned word76 : 32;
    unsigned bits80 : 7;
    unsigned : 1;
    unsigned : 8;
    unsigned : 16;
    unsigned sig_len : 14;
    unsigned : 2;
    unsigned dump_len : 14;
    unsigned : 2;
    unsigned rx_state : 8;
    unsigned : 24;
} __attribute__((packed));

#define WDEV_RX_CTRL_HEAD_LEN 84
#define WDEV_RX_CTRL_LEN 92

/* The head the MAC writes in front of each MPDU of a received A-MPDU, laid
 * out as the last 8 bytes of struct wdev_rx_ctrl. */
struct wdev_rx_mpdu_head {
    uint32_t sig_len : 14;
    uint32_t : 2;
    uint32_t dump_len : 14;
    uint32_t : 2;
    uint32_t rx_state : 8;
    uint32_t : 24;
};

/* The internal Wi-Fi configuration in g_wifi_menuconfig. It holds fields of
 * wifi_init_config_t of ESP-IDF in another order: nvs_enable comes before
 * nano_enable, tx_ba_win precedes rx_ba_win, and amsdu_tx_enable
 * follows sta_disconnected_pm. The offsets agree with the functions that
 * read them, such as wifi_nvs_init() at 36, ht_recv_action_ba_addba_request()
 * at 48 and ieee80211_encap_amsdu() at 76. */
struct wifi_menuconfig {
    int static_rx_buf_num;
    uint32_t dynamic_rx_buf_num;
    int tx_buf_type;
    int static_tx_buf_num;
    int dynamic_tx_buf_num;
    int cache_tx_buf_num;
    int csi_enable;
    int ampdu_rx_enable;
    int ampdu_tx_enable;
    uint32_t nvs_enable;
    int nano_enable;
    int tx_ba_win;
    int rx_ba_win;
    uint32_t wifi_task_core_id;
    int beacon_max_len;
    int mgmt_sbuf_num;
    uint64_t feature_caps;
    bool sta_disconnected_pm;
    int amsdu_tx_enable;
    int espnow_max_encrypt_num;
    int rx_mgmt_buf_type;
    int rx_mgmt_buf_num;
    int tx_hetb_queue_num;
    bool dump_hesigb_enable;
    bool privacy_enhancements;
    uint8_t rmac_auto_reset_int;
};

_Static_assert(sizeof(struct wdev_rx_ctrl) == sizeof(esp_wifi_rxctrl_t), "wdev_rx_ctrl");

extern struct wifi_menuconfig g_wifi_menuconfig;

typedef void (*wdev_ftm_t1t4_cb_t)(const uint8_t *addr, uint8_t dialog_token, uint64_t t1, uint64_t t4, int8_t rssi,
                                   uint32_t arg7);
typedef void (*wdev_ftm_t2t3_cb_t)(const uint8_t *addr, uint8_t dialog_token, uint64_t t2, uint64_t t3, int8_t rssi,
                                   uint32_t arg7);
typedef void (*wdev_ftm_set_t1t4_cb_t)(void *arg);
