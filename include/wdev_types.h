#pragma once

#include <stdint.h>

#include "pp_types.h"

/* The wdev state in wDevCtrl. Only the fields the decompiled code uses. */
struct wdev_ctrl {
    struct esf_dma_desc *rx_base;
};

extern struct wdev_ctrl wDevCtrl;

/* The internal Wi-Fi configuration in g_wifi_menuconfig. hal_mac_set_csi()
 * refuses to enable CSI unless csi_enable is set. */
struct wifi_menuconfig {
    uint8_t pad0[24];
    uint32_t csi_enable;
};

extern struct wifi_menuconfig g_wifi_menuconfig;
