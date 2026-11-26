#include <stdbool.h>
#include <stdint.h>

#include "esp_coex_i154.h"
#include "esp_coexist.h"
#include "freertos/FreeRTOS.h"
#include "private/esp_coexist_adapter.h"
#include "private/esp_coexist_debug.h"
#include "private/esp_coexist_internal.h"

#include "coex_internal.h"
#include "coex_log.h"
#include "wifi_mac_reg.h"

#define COEX_SCHM_WEAK __attribute__((weak))

/* The Wi-Fi status bits in which the scheduler repeats the phases of a
 * scheme. Their meaning is unknown. */
#define COEX_SCHM_WIFI_ST_LOOPS(st) ((st) == 0x40 || (st) == 1 || (st) == 2)

extern void coex_dbg_output(int evt, coex_gpio_debug_sig_t sig);

COEX_SCHM_WEAK const struct coex_schm coex_schm_all_default = {
    2, 1, { { 40, 0x03, 0x00, 0x00 }, { 60, 0x00, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_default_bt_a2dp_wifi_conn = {
    2, 1, { { 30, 0x03, 0x00, 0x00 }, { 70, 0x00, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_default_bt_a2dp_wifi_connecting = {
    2, 33, { { 30, 0x02, 0x00, 0x00 }, { 70, 0x00, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_default_bt_a2dp_wifi_default = {
    2, 1, { { 30, 0x03, 0x00, 0x00 }, { 70, 0x00, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_default_bt_a2dp_wifi_scan = {
    2, 34, { { 30, 0x02, 0x00, 0x00 }, { 70, 0x00, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_default_bt_default_wifi_conn = {
    2, 1, { { 40, 0x03, 0x00, 0x00 }, { 60, 0x00, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_default_bt_default_wifi_connecting = {
    2, 25, { { 40, 0x02, 0x00, 0x00 }, { 60, 0x00, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_default_bt_default_wifi_scan = {
    2, 30, { { 40, 0x02, 0x00, 0x00 }, { 60, 0x00, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_default_bt_idle_wifi_conn = {
    2, 1, { { 50, 0x03, 0x00, 0x00 }, { 50, 0x00, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_default_bt_idle_wifi_connecting = {
    2, 20, { { 50, 0x02, 0x00, 0x00 }, { 50, 0x00, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_default_bt_idle_wifi_default = {
    2, 1, { { 50, 0x03, 0x00, 0x00 }, { 50, 0x00, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_default_bt_idle_wifi_scan = {
    2, 24, { { 50, 0x02, 0x00, 0x00 }, { 50, 0x00, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_idle_bt_idle_wifi_default = {
    1, 1, { { 100, 0x00, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_config_bt_a2dp_paused_wifi_conn = {
    3, 1, { { 25, 0x03, 0x00, 0x00 }, { 20, 0x00, 0x20, 0x04 }, { 55, 0x00, 0x02, 0x40 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_config_bt_a2dp_paused_wifi_connecting = {
    3, 10, { { 25, 0x02, 0x00, 0x00 }, { 20, 0x00, 0x20, 0x04 }, { 55, 0x00, 0x02, 0x40 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_config_bt_a2dp_paused_wifi_scan = {
    3, 12, { { 25, 0x02, 0x00, 0x00 }, { 20, 0x00, 0x20, 0x04 }, { 55, 0x00, 0x02, 0x40 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_config_bt_a2dp_wifi_conn = {
    3, 1, { { 25, 0x03, 0x00, 0x00 }, { 20, 0x00, 0x20, 0x04 }, { 55, 0x00, 0x02, 0x40 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_config_bt_a2dp_wifi_connecting = {
    3, 10, { { 25, 0x02, 0x00, 0x00 }, { 20, 0x00, 0x20, 0x04 }, { 55, 0x00, 0x02, 0x40 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_config_bt_a2dp_wifi_scan = {
    3, 12, { { 25, 0x02, 0x00, 0x00 }, { 20, 0x00, 0x20, 0x04 }, { 55, 0x00, 0x02, 0x40 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_config_bt_conn_wifi_conn = {
    3, 1, { { 25, 0x03, 0x00, 0x00 }, { 20, 0x00, 0x20, 0x04 }, { 55, 0x00, 0x02, 0x40 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_config_bt_conn_wifi_connecting = {
    3, 10, { { 25, 0x02, 0x00, 0x00 }, { 20, 0x00, 0x20, 0x04 }, { 55, 0x00, 0x02, 0x40 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_config_bt_conn_wifi_scan = {
    3, 12, { { 25, 0x02, 0x00, 0x00 }, { 20, 0x00, 0x20, 0x04 }, { 55, 0x00, 0x02, 0x40 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_config_bt_default_wifi_conn = {
    3, 1, { { 25, 0x03, 0x00, 0x00 }, { 20, 0x00, 0x20, 0x04 }, { 55, 0x00, 0x02, 0x40 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_config_bt_default_wifi_connecting = {
    3, 10, { { 25, 0x02, 0x00, 0x00 }, { 20, 0x00, 0x20, 0x04 }, { 55, 0x00, 0x02, 0x40 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_config_bt_default_wifi_scan = {
    3, 12, { { 25, 0x02, 0x00, 0x00 }, { 20, 0x00, 0x20, 0x04 }, { 55, 0x00, 0x02, 0x40 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_config_bt_piscan_wifi_conn = {
    2, 1, { { 45, 0x03, 0x20, 0x02 }, { 55, 0x00, 0x02, 0x20 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_config_bt_piscan_wifi_connecting = {
    2, 10, { { 45, 0x02, 0x20, 0x02 }, { 55, 0x00, 0x02, 0x20 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_config_bt_piscan_wifi_scan = {
    2, 12, { { 45, 0x02, 0x20, 0x02 }, { 55, 0x00, 0x02, 0x20 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_config_bt_sniff_sco_wifi_conn = {
    2, 1, { { 45, 0x03, 0x20, 0x00 }, { 55, 0x00, 0x02, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_config_bt_sniff_sco_wifi_connecting = {
    2, 10, { { 45, 0x02, 0x20, 0x00 }, { 55, 0x00, 0x02, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_config_bt_sniff_sco_wifi_scan = {
    2, 12, { { 45, 0x02, 0x20, 0x00 }, { 55, 0x00, 0x02, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_config_wifi_conn = {
    2, 1, { { 45, 0x03, 0x00, 0x00 }, { 55, 0x00, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_config_wifi_connecting = {
    2, 10, { { 45, 0x02, 0x00, 0x00 }, { 55, 0x00, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_config_wifi_scan = {
    2, 12, { { 40, 0x02, 0x00, 0x00 }, { 60, 0x00, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_standby_bt_a2dp_paused_wifi_conn = {
    3, 2, { { 58, 0x03, 0x00, 0x00 }, { 30, 0x00, 0x20, 0x04 }, { 12, 0x00, 0x02, 0x40 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_standby_bt_a2dp_paused_wifi_connecting = {
    3, 20, { { 45, 0x02, 0x00, 0x00 }, { 30, 0x00, 0x20, 0x04 }, { 25, 0x00, 0x02, 0x40 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_standby_bt_a2dp_paused_wifi_scan = {
    3, 30, { { 40, 0x02, 0x00, 0x00 }, { 30, 0x00, 0x20, 0x04 }, { 30, 0x00, 0x02, 0x40 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_standby_bt_a2dp_wifi_conn = {
    3, 2, { { 28, 0x03, 0x00, 0x00 }, { 60, 0x00, 0x20, 0x04 }, { 12, 0x00, 0x02, 0x40 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_standby_bt_a2dp_wifi_connecting = {
    5, 30, {
        { 30, 0x02, 0x00, 0x00 },
        { 25, 0x00, 0x20, 0x04 },
        { 10, 0x00, 0x02, 0x40 },
        { 25, 0x00, 0x20, 0x04 },
        { 10, 0x00, 0x02, 0x40 },
    },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_standby_bt_a2dp_wifi_scan = {
    5, 25, {
        { 40, 0x02, 0x00, 0x00 },
        { 25, 0x00, 0x20, 0x04 },
        { 5, 0x00, 0x02, 0x40 },
        { 25, 0x00, 0x20, 0x04 },
        { 5, 0x00, 0x02, 0x40 },
    },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_standby_bt_conn_wifi_conn = {
    3, 2, { { 63, 0x03, 0x00, 0x00 }, { 25, 0x00, 0x20, 0x04 }, { 12, 0x00, 0x02, 0x40 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_standby_bt_conn_wifi_connecting = {
    3, 20, { { 45, 0x02, 0x00, 0x00 }, { 30, 0x00, 0x20, 0x04 }, { 25, 0x00, 0x02, 0x40 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_standby_bt_conn_wifi_scan = {
    3, 30, { { 40, 0x02, 0x00, 0x00 }, { 30, 0x00, 0x20, 0x04 }, { 30, 0x00, 0x02, 0x40 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_standby_bt_default_wifi_conn = {
    3, 2, { { 38, 0x03, 0x00, 0x00 }, { 50, 0x00, 0x20, 0x04 }, { 12, 0x00, 0x02, 0x40 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_standby_bt_default_wifi_connecting = {
    5, 30, {
        { 34, 0x02, 0x00, 0x00 },
        { 23, 0x00, 0x20, 0x04 },
        { 10, 0x00, 0x02, 0x40 },
        { 23, 0x00, 0x20, 0x04 },
        { 10, 0x00, 0x02, 0x40 },
    },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_standby_bt_default_wifi_scan = {
    5, 30, {
        { 40, 0x02, 0x00, 0x00 },
        { 25, 0x00, 0x20, 0x04 },
        { 5, 0x00, 0x02, 0x40 },
        { 25, 0x00, 0x20, 0x04 },
        { 5, 0x00, 0x02, 0x40 },
    },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_standby_bt_piscan_wifi_conn = {
    2, 2, { { 88, 0x03, 0x20, 0x20 }, { 12, 0x00, 0x02, 0x20 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_standby_bt_piscan_wifi_connecting = {
    2, 10, { { 70, 0x02, 0x20, 0x02 }, { 30, 0x00, 0x02, 0x20 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_standby_bt_piscan_wifi_scan = {
    2, 17, { { 70, 0x02, 0x20, 0x02 }, { 30, 0x00, 0x02, 0x20 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_standby_bt_sniff_sco_wifi_conn = {
    2, 2, { { 88, 0x03, 0x20, 0x00 }, { 12, 0x00, 0x02, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_standby_bt_sniff_sco_wifi_connecting = {
    2, 10, { { 70, 0x02, 0x20, 0x00 }, { 30, 0x00, 0x02, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_standby_bt_sniff_sco_wifi_scan = {
    2, 20, { { 60, 0x02, 0x20, 0x00 }, { 40, 0x00, 0x02, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_standby_wifi_conn = {
    2, 2, { { 80, 0x03, 0x00, 0x00 }, { 20, 0x00, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_standby_wifi_connecting = {
    2, 10, { { 70, 0x02, 0x00, 0x00 }, { 30, 0x00, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_standby_wifi_scan = {
    2, 20, { { 60, 0x02, 0x00, 0x00 }, { 40, 0x00, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_traffic_bt_a2dp_paused_wifi_conn = {
    3, 1, { { 40, 0x03, 0x00, 0x00 }, { 30, 0x00, 0x20, 0x04 }, { 30, 0x00, 0x02, 0x40 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_traffic_bt_a2dp_paused_wifi_connecting = {
    3, 25, { { 40, 0x02, 0x00, 0x00 }, { 30, 0x00, 0x20, 0x04 }, { 30, 0x00, 0x02, 0x40 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_traffic_bt_a2dp_paused_wifi_scan = {
    3, 30, { { 40, 0x02, 0x00, 0x00 }, { 30, 0x00, 0x20, 0x04 }, { 30, 0x00, 0x02, 0x40 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_traffic_bt_a2dp_wifi_conn = {
    3, 1, { { 20, 0x03, 0x00, 0x00 }, { 50, 0x00, 0x20, 0x04 }, { 30, 0x00, 0x02, 0x40 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_traffic_bt_a2dp_wifi_connecting = {
    5, 30, {
        { 30, 0x02, 0x00, 0x00 },
        { 25, 0x00, 0x20, 0x04 },
        { 10, 0x00, 0x02, 0x40 },
        { 25, 0x00, 0x20, 0x04 },
        { 10, 0x00, 0x02, 0x40 },
    },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_traffic_bt_a2dp_wifi_scan = {
    5, 34, {
        { 30, 0x02, 0x00, 0x00 },
        { 25, 0x00, 0x20, 0x04 },
        { 10, 0x00, 0x02, 0x40 },
        { 25, 0x00, 0x20, 0x04 },
        { 10, 0x00, 0x02, 0x40 },
    },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_traffic_bt_conn_wifi_conn = {
    3, 1, { { 40, 0x03, 0x00, 0x00 }, { 30, 0x00, 0x20, 0x04 }, { 30, 0x00, 0x02, 0x40 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_traffic_bt_conn_wifi_connecting = {
    3, 25, { { 40, 0x02, 0x00, 0x00 }, { 30, 0x00, 0x20, 0x04 }, { 30, 0x00, 0x02, 0x40 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_traffic_bt_conn_wifi_scan = {
    3, 30, { { 40, 0x02, 0x00, 0x00 }, { 30, 0x00, 0x20, 0x04 }, { 30, 0x00, 0x02, 0x40 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_traffic_bt_default_wifi_conn = {
    3, 1, { { 40, 0x03, 0x00, 0x00 }, { 30, 0x00, 0x20, 0x04 }, { 30, 0x00, 0x02, 0x40 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_traffic_bt_default_wifi_connecting = {
    5, 30, {
        { 34, 0x02, 0x00, 0x00 },
        { 23, 0x00, 0x20, 0x04 },
        { 10, 0x00, 0x02, 0x40 },
        { 23, 0x00, 0x20, 0x04 },
        { 10, 0x00, 0x02, 0x40 },
    },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_traffic_bt_default_wifi_scan = {
    5, 30, {
        { 40, 0x02, 0x00, 0x00 },
        { 20, 0x00, 0x20, 0x04 },
        { 10, 0x00, 0x02, 0x40 },
        { 20, 0x00, 0x20, 0x04 },
        { 10, 0x00, 0x02, 0x40 },
    },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_traffic_bt_piscan_wifi_conn = {
    2, 1, { { 70, 0x03, 0x20, 0x02 }, { 30, 0x00, 0x02, 0x20 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_traffic_bt_piscan_wifi_connecting = {
    2, 10, { { 70, 0x02, 0x20, 0x02 }, { 30, 0x00, 0x02, 0x20 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_traffic_bt_piscan_wifi_scan = {
    2, 20, { { 60, 0x02, 0x20, 0x02 }, { 40, 0x00, 0x02, 0x20 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_traffic_bt_sniff_sco_wifi_conn = {
    2, 1, { { 70, 0x03, 0x20, 0x00 }, { 30, 0x00, 0x02, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_traffic_bt_sniff_sco_wifi_connecting = {
    2, 10, { { 70, 0x02, 0x20, 0x00 }, { 30, 0x00, 0x02, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_traffic_bt_sniff_sco_wifi_scan = {
    2, 24, { { 50, 0x02, 0x20, 0x00 }, { 50, 0x00, 0x02, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_traffic_wifi_conn = {
    2, 1, { { 60, 0x03, 0x00, 0x00 }, { 40, 0x00, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_traffic_wifi_connecting = {
    2, 10, { { 70, 0x02, 0x00, 0x00 }, { 30, 0x00, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_ble_mesh_traffic_wifi_scan = {
    2, 24, { { 50, 0x02, 0x00, 0x00 }, { 50, 0x00, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_bt_a2dp_paused_wifi_conn = {
    2, 1, { { 70, 0x03, 0x00, 0x00 }, { 30, 0x00, 0x00, 0x04 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_bt_a2dp_paused_wifi_connecting = {
    2, 10, { { 70, 0x02, 0x00, 0x00 }, { 30, 0x00, 0x00, 0x04 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_bt_a2dp_paused_wifi_scan = {
    2, 17, { { 70, 0x02, 0x00, 0x00 }, { 30, 0x00, 0x00, 0x04 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_bt_a2dp_wifi_conn = {
    2, 1, { { 40, 0x03, 0x00, 0x00 }, { 60, 0x00, 0x00, 0x04 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_bt_a2dp_wifi_connecting = {
    2, 25, { { 40, 0x02, 0x00, 0x00 }, { 60, 0x00, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_bt_a2dp_wifi_scan = {
    2, 20, { { 50, 0x02, 0x00, 0x00 }, { 50, 0x00, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_bt_conn_wifi_conn = {
    2, 1, { { 70, 0x03, 0x00, 0x00 }, { 30, 0x00, 0x00, 0x04 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_bt_conn_wifi_connecting = {
    2, 10, { { 70, 0x02, 0x00, 0x00 }, { 30, 0x00, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_bt_conn_wifi_scan = {
    2, 17, { { 70, 0x02, 0x00, 0x00 }, { 30, 0x00, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_bt_default_wifi_conn = {
    2, 1, { { 50, 0x03, 0x00, 0x00 }, { 50, 0x00, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_bt_default_wifi_connecting = {
    2, 20, { { 50, 0x02, 0x00, 0x00 }, { 50, 0x00, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_bt_default_wifi_scan = {
    2, 24, { { 50, 0x02, 0x00, 0x00 }, { 50, 0x00, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_bt_idle_wifi_conn = {
    1, 1, { { 100, 0x02, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_bt_idle_wifi_connecting = {
    1, 10, { { 100, 0x02, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_bt_idle_wifi_scan = {
    1, 12, { { 100, 0x02, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_bt_inq_wifi_conn = {
    2, 1, { { 40, 0x02, 0x00, 0x00 }, { 60, 0x00, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_bt_inq_wifi_connecting = {
    2, 20, { { 50, 0x02, 0x00, 0x00 }, { 50, 0x00, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_bt_inq_wifi_scan = {
    2, 30, { { 40, 0x02, 0x00, 0x00 }, { 60, 0x00, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_bt_page_wifi_conn = {
    2, 1, { { 30, 0x02, 0x00, 0x00 }, { 70, 0x00, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_bt_page_wifi_connecting = {
    2, 20, { { 50, 0x02, 0x00, 0x00 }, { 50, 0x00, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_bt_page_wifi_scan = {
    2, 40, { { 30, 0x02, 0x00, 0x00 }, { 70, 0x00, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_bt_piscan_wifi_conn = {
    1, 1, { { 100, 0x02, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_bt_piscan_wifi_connecting = {
    1, 10, { { 100, 0x02, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_bt_piscan_wifi_scan = {
    1, 12, { { 100, 0x02, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_bt_sniff_sco_wifi_conn = {
    1, 1, { { 100, 0x02, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_bt_sniff_sco_wifi_connecting = {
    1, 10, { { 100, 0x02, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_bt_sniff_sco_wifi_scan = {
    1, 12, { { 100, 0x02, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_external_coex_wifi_connecting = {
    1, 10, { { 100, 0x02, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_external_coex_wifi_default = {
    2, 1, { { 50, 0x03, 0x00, 0x00 }, { 50, 0x00, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_external_coex_wifi_default_rxonly = {
    2, 1, { { 50, 0x02, 0x00, 0x00 }, { 50, 0x04, 0x00, 0x00 } },
};

COEX_SCHM_WEAK const struct coex_schm coex_schm_external_coex_wifi_scan = {
    1, 12, { { 100, 0x02, 0x00, 0x00 } },
};

struct coex_schm_env coex_schm_env = {
    .flexible_period = 1,
};

static void coex_schm_status_change(void)
{
    uint16_t wifi_st = coex_schm_env.wifi_st;
    uint16_t ble_st = coex_schm_env.ble_st;
    uint16_t bt_st = coex_schm_env.bt_st;
    uint16_t external_coex_st = coex_schm_env.external_coex_st;
    uint16_t i154_st = coex_schm_env.i154_st;

    coex_schm_env.scheme = &coex_schm_all_default;
    if (external_coex_st & BIT(0)) {
        if (wifi_st & BIT(0))
            coex_schm_env.scheme = &coex_schm_external_coex_wifi_scan;
        else if (wifi_st & BIT(1))
            coex_schm_env.scheme = &coex_schm_external_coex_wifi_connecting;
        else if (external_coex_st & BIT(1))
            coex_schm_env.scheme = &coex_schm_external_coex_wifi_default_rxonly;
        else
            coex_schm_env.scheme = &coex_schm_external_coex_wifi_default;
        return;
    }

    if (!ble_st && !i154_st) {
        if (wifi_st & BIT(0)) {
            if (!bt_st)
                coex_schm_env.scheme = &coex_schm_bt_idle_wifi_scan;
            else if (bt_st & BIT(6))
                coex_schm_env.scheme = &coex_schm_bt_page_wifi_scan;
            else if (bt_st & BIT(1))
                coex_schm_env.scheme = &coex_schm_bt_inq_wifi_scan;
            else if (bt_st & BIT(5))
                coex_schm_env.scheme = &coex_schm_bt_a2dp_paused_wifi_scan;
            else if (bt_st & BIT(4))
                coex_schm_env.scheme = &coex_schm_bt_a2dp_wifi_scan;
            else if (bt_st & (BIT(3) | BIT(7)))
                coex_schm_env.scheme = &coex_schm_bt_sniff_sco_wifi_scan;
            else if (bt_st & BIT(2))
                coex_schm_env.scheme = &coex_schm_bt_conn_wifi_scan;
            else if (bt_st & BIT(0))
                coex_schm_env.scheme = &coex_schm_bt_piscan_wifi_scan;
            else
                coex_schm_env.scheme = &coex_schm_bt_default_wifi_scan;
        } else if (wifi_st & BIT(1)) {
            if (!bt_st)
                coex_schm_env.scheme = &coex_schm_bt_idle_wifi_connecting;
            else if (bt_st & BIT(5))
                coex_schm_env.scheme = &coex_schm_bt_a2dp_paused_wifi_connecting;
            else if (bt_st & BIT(4))
                coex_schm_env.scheme = &coex_schm_bt_a2dp_wifi_connecting;
            else if (bt_st & BIT(6))
                coex_schm_env.scheme = &coex_schm_bt_page_wifi_connecting;
            else if (bt_st & BIT(1))
                coex_schm_env.scheme = &coex_schm_bt_inq_wifi_connecting;
            else if (bt_st & (BIT(3) | BIT(7)))
                coex_schm_env.scheme = &coex_schm_bt_sniff_sco_wifi_connecting;
            else if (bt_st & BIT(2))
                coex_schm_env.scheme = &coex_schm_bt_conn_wifi_connecting;
            else if (bt_st & BIT(0))
                coex_schm_env.scheme = &coex_schm_bt_piscan_wifi_connecting;
            else
                coex_schm_env.scheme = &coex_schm_bt_default_wifi_connecting;
        } else if (wifi_st & BIT(2)) {
            if (!bt_st)
                coex_schm_env.scheme = &coex_schm_bt_idle_wifi_conn;
            else if (bt_st & BIT(6))
                coex_schm_env.scheme = &coex_schm_bt_page_wifi_conn;
            else if (bt_st & BIT(1))
                coex_schm_env.scheme = &coex_schm_bt_inq_wifi_conn;
            else if (bt_st & BIT(5))
                coex_schm_env.scheme = &coex_schm_bt_a2dp_paused_wifi_conn;
            else if (bt_st & BIT(4))
                coex_schm_env.scheme = &coex_schm_bt_a2dp_wifi_conn;
            else if (bt_st & (BIT(3) | BIT(7)))
                coex_schm_env.scheme = &coex_schm_bt_sniff_sco_wifi_conn;
            else if (bt_st & BIT(2))
                coex_schm_env.scheme = &coex_schm_bt_conn_wifi_conn;
            else if (bt_st & BIT(0))
                coex_schm_env.scheme = &coex_schm_bt_piscan_wifi_conn;
            else
                coex_schm_env.scheme = &coex_schm_bt_default_wifi_conn;
        }
        return;
    }

    if (ble_st & BIT(3)) {
        if (wifi_st & BIT(0)) {
            if (!bt_st)
                coex_schm_env.scheme = &coex_schm_ble_mesh_config_wifi_scan;
            else if (bt_st & BIT(5))
                coex_schm_env.scheme = &coex_schm_ble_mesh_config_bt_a2dp_paused_wifi_scan;
            else if (bt_st & BIT(4))
                coex_schm_env.scheme = &coex_schm_ble_mesh_config_bt_a2dp_wifi_scan;
            else if (bt_st & (BIT(3) | BIT(7)))
                coex_schm_env.scheme = &coex_schm_ble_mesh_config_bt_sniff_sco_wifi_scan;
            else if (bt_st & BIT(2))
                coex_schm_env.scheme = &coex_schm_ble_mesh_config_bt_conn_wifi_scan;
            else if (bt_st & BIT(0))
                coex_schm_env.scheme = &coex_schm_ble_mesh_config_bt_piscan_wifi_scan;
            else
                coex_schm_env.scheme = &coex_schm_ble_mesh_config_bt_default_wifi_scan;
        } else if (wifi_st & BIT(1)) {
            if (!bt_st)
                coex_schm_env.scheme = &coex_schm_ble_mesh_config_wifi_connecting;
            else if (bt_st & BIT(5))
                coex_schm_env.scheme = &coex_schm_ble_mesh_config_bt_a2dp_paused_wifi_connecting;
            else if (bt_st & BIT(4))
                coex_schm_env.scheme = &coex_schm_ble_mesh_config_bt_a2dp_wifi_connecting;
            else if (bt_st & (BIT(3) | BIT(7)))
                coex_schm_env.scheme = &coex_schm_ble_mesh_config_bt_sniff_sco_wifi_connecting;
            else if (bt_st & BIT(2))
                coex_schm_env.scheme = &coex_schm_ble_mesh_config_bt_conn_wifi_connecting;
            else if (bt_st & BIT(0))
                coex_schm_env.scheme = &coex_schm_ble_mesh_config_bt_piscan_wifi_connecting;
            else
                coex_schm_env.scheme = &coex_schm_ble_mesh_config_bt_default_wifi_connecting;
        } else if (wifi_st & BIT(2)) {
            if (!bt_st)
                coex_schm_env.scheme = &coex_schm_ble_mesh_config_wifi_conn;
            else if (bt_st & BIT(5))
                coex_schm_env.scheme = &coex_schm_ble_mesh_config_bt_a2dp_paused_wifi_conn;
            else if (bt_st & BIT(4))
                coex_schm_env.scheme = &coex_schm_ble_mesh_config_bt_a2dp_wifi_conn;
            else if (bt_st & (BIT(3) | BIT(7)))
                coex_schm_env.scheme = &coex_schm_ble_mesh_config_bt_sniff_sco_wifi_conn;
            else if (bt_st & BIT(2))
                coex_schm_env.scheme = &coex_schm_ble_mesh_config_bt_conn_wifi_conn;
            else if (bt_st & BIT(0))
                coex_schm_env.scheme = &coex_schm_ble_mesh_config_bt_piscan_wifi_conn;
            else
                coex_schm_env.scheme = &coex_schm_ble_mesh_config_bt_default_wifi_conn;
        }
        return;
    }

    if ((ble_st & BIT(4)) || (ble_st & 0x3a) == 2) {
        if (wifi_st & BIT(0)) {
            if (!bt_st)
                coex_schm_env.scheme = &coex_schm_ble_mesh_traffic_wifi_scan;
            else if (bt_st & BIT(5))
                coex_schm_env.scheme = &coex_schm_ble_mesh_traffic_bt_a2dp_paused_wifi_scan;
            else if (bt_st & BIT(4))
                coex_schm_env.scheme = &coex_schm_ble_mesh_traffic_bt_a2dp_wifi_scan;
            else if (bt_st & (BIT(3) | BIT(7)))
                coex_schm_env.scheme = &coex_schm_ble_mesh_traffic_bt_sniff_sco_wifi_scan;
            else if (bt_st & BIT(2))
                coex_schm_env.scheme = &coex_schm_ble_mesh_traffic_bt_conn_wifi_scan;
            else if (bt_st & BIT(0))
                coex_schm_env.scheme = &coex_schm_ble_mesh_traffic_bt_piscan_wifi_scan;
            else
                coex_schm_env.scheme = &coex_schm_ble_mesh_traffic_bt_default_wifi_scan;
        } else if (wifi_st & BIT(1)) {
            if (!bt_st)
                coex_schm_env.scheme = &coex_schm_ble_mesh_traffic_wifi_connecting;
            else if (bt_st & BIT(5))
                coex_schm_env.scheme = &coex_schm_ble_mesh_traffic_bt_a2dp_paused_wifi_connecting;
            else if (bt_st & BIT(4))
                coex_schm_env.scheme = &coex_schm_ble_mesh_traffic_bt_a2dp_wifi_connecting;
            else if (bt_st & (BIT(3) | BIT(7)))
                coex_schm_env.scheme = &coex_schm_ble_mesh_traffic_bt_sniff_sco_wifi_connecting;
            else if (bt_st & BIT(2))
                coex_schm_env.scheme = &coex_schm_ble_mesh_traffic_bt_conn_wifi_connecting;
            else if (bt_st & BIT(0))
                coex_schm_env.scheme = &coex_schm_ble_mesh_traffic_bt_piscan_wifi_connecting;
            else
                coex_schm_env.scheme = &coex_schm_ble_mesh_traffic_bt_default_wifi_connecting;
        } else if (wifi_st & BIT(2)) {
            if (!bt_st)
                coex_schm_env.scheme = &coex_schm_ble_mesh_traffic_wifi_conn;
            else if (bt_st & BIT(5))
                coex_schm_env.scheme = &coex_schm_ble_mesh_traffic_bt_a2dp_paused_wifi_conn;
            else if (bt_st & BIT(4))
                coex_schm_env.scheme = &coex_schm_ble_mesh_traffic_bt_a2dp_wifi_conn;
            else if (bt_st & (BIT(3) | BIT(7)))
                coex_schm_env.scheme = &coex_schm_ble_mesh_traffic_bt_sniff_sco_wifi_conn;
            else if (bt_st & BIT(2))
                coex_schm_env.scheme = &coex_schm_ble_mesh_traffic_bt_conn_wifi_conn;
            else if (bt_st & BIT(0))
                coex_schm_env.scheme = &coex_schm_ble_mesh_traffic_bt_piscan_wifi_conn;
            else
                coex_schm_env.scheme = &coex_schm_ble_mesh_traffic_bt_default_wifi_conn;
        }
        return;
    }

    if (ble_st & BIT(5)) {
        if (wifi_st & BIT(0)) {
            if (!bt_st)
                coex_schm_env.scheme = &coex_schm_ble_mesh_standby_wifi_scan;
            else if (bt_st & BIT(5))
                coex_schm_env.scheme = &coex_schm_ble_mesh_standby_bt_a2dp_paused_wifi_scan;
            else if (bt_st & BIT(4))
                coex_schm_env.scheme = &coex_schm_ble_mesh_standby_bt_a2dp_wifi_scan;
            else if (bt_st & (BIT(3) | BIT(7)))
                coex_schm_env.scheme = &coex_schm_ble_mesh_standby_bt_sniff_sco_wifi_scan;
            else if (bt_st & BIT(2))
                coex_schm_env.scheme = &coex_schm_ble_mesh_standby_bt_conn_wifi_scan;
            else if (bt_st & BIT(0))
                coex_schm_env.scheme = &coex_schm_ble_mesh_standby_bt_piscan_wifi_scan;
            else
                coex_schm_env.scheme = &coex_schm_ble_mesh_standby_bt_default_wifi_scan;
        } else if (wifi_st & BIT(1)) {
            if (!bt_st)
                coex_schm_env.scheme = &coex_schm_ble_mesh_standby_wifi_connecting;
            else if (bt_st & BIT(5))
                coex_schm_env.scheme = &coex_schm_ble_mesh_standby_bt_a2dp_paused_wifi_connecting;
            else if (bt_st & BIT(4))
                coex_schm_env.scheme = &coex_schm_ble_mesh_standby_bt_a2dp_wifi_connecting;
            else if (bt_st & (BIT(3) | BIT(7)))
                coex_schm_env.scheme = &coex_schm_ble_mesh_standby_bt_sniff_sco_wifi_connecting;
            else if (bt_st & BIT(2))
                coex_schm_env.scheme = &coex_schm_ble_mesh_standby_bt_conn_wifi_connecting;
            else if (bt_st & BIT(0))
                coex_schm_env.scheme = &coex_schm_ble_mesh_standby_bt_piscan_wifi_connecting;
            else
                coex_schm_env.scheme = &coex_schm_ble_mesh_standby_bt_default_wifi_connecting;
        } else if (wifi_st & BIT(2)) {
            if (!bt_st)
                coex_schm_env.scheme = &coex_schm_ble_mesh_standby_wifi_conn;
            else if (bt_st & BIT(5))
                coex_schm_env.scheme = &coex_schm_ble_mesh_standby_bt_a2dp_paused_wifi_conn;
            else if (bt_st & BIT(4))
                coex_schm_env.scheme = &coex_schm_ble_mesh_standby_bt_a2dp_wifi_conn;
            else if (bt_st & (BIT(3) | BIT(7)))
                coex_schm_env.scheme = &coex_schm_ble_mesh_standby_bt_sniff_sco_wifi_conn;
            else if (bt_st & BIT(2))
                coex_schm_env.scheme = &coex_schm_ble_mesh_standby_bt_conn_wifi_conn;
            else if (bt_st & BIT(0))
                coex_schm_env.scheme = &coex_schm_ble_mesh_standby_bt_piscan_wifi_conn;
            else
                coex_schm_env.scheme = &coex_schm_ble_mesh_standby_bt_default_wifi_conn;
        }
        return;
    }

    if (!ble_st && !bt_st && i154_st == 1) {
        if (wifi_st & BIT(0))
            coex_schm_env.scheme = &coex_schm_ble_default_bt_idle_wifi_scan;
        else if (wifi_st & BIT(1))
            coex_schm_env.scheme = &coex_schm_ble_default_bt_idle_wifi_connecting;
        else if (wifi_st & BIT(2))
            coex_schm_env.scheme = &coex_schm_ble_default_bt_idle_wifi_conn;
        return;
    }

    if (wifi_st & BIT(0)) {
        if (!bt_st)
            coex_schm_env.scheme = &coex_schm_ble_default_bt_idle_wifi_scan;
        else if (bt_st & BIT(4))
            coex_schm_env.scheme = &coex_schm_ble_default_bt_a2dp_wifi_scan;
        else
            coex_schm_env.scheme = &coex_schm_ble_default_bt_default_wifi_scan;
    } else if (wifi_st & BIT(1)) {
        if (!bt_st)
            coex_schm_env.scheme = &coex_schm_ble_default_bt_idle_wifi_connecting;
        else if (bt_st & BIT(4))
            coex_schm_env.scheme = &coex_schm_ble_default_bt_a2dp_wifi_connecting;
        else
            coex_schm_env.scheme = &coex_schm_ble_default_bt_default_wifi_connecting;
    } else if (wifi_st & BIT(2)) {
        if (!bt_st)
            coex_schm_env.scheme = &coex_schm_ble_default_bt_idle_wifi_conn;
        else if (bt_st & BIT(4))
            coex_schm_env.scheme = &coex_schm_ble_default_bt_a2dp_wifi_conn;
        else
            coex_schm_env.scheme = &coex_schm_ble_default_bt_default_wifi_conn;
    }
}

static int coex_schm_is_loop_allowed(void)
{
    uint8_t active = coex_schm_env.wifi_st != 0;

    if (coex_schm_env.ble_st || coex_schm_env.bt_st)
        active++;
    if (coex_schm_env.external_coex_st)
        active++;
    if (coex_schm_env.i154_st)
        active++;

    return active > 1;
}

COEX_IRAM_SECTION(1) int coex_schm_lock(void)
{
    if (!coex_schm_env.semphr)
        return ESP_ERR_INVALID_STATE;

    return g_coa_funcs_p->_semphr_take(coex_schm_env.semphr, COEX_ADAPTER_FUNCS_TIME_BLOCKING) == pdTRUE ? ESP_OK
                                                                                                       : ESP_FAIL;
}

COEX_IRAM_SECTION(2) int coex_schm_unlock(void)
{
    if (!coex_schm_env.semphr)
        return ESP_ERR_INVALID_STATE;

    return g_coa_funcs_p->_semphr_give(coex_schm_env.semphr) == pdTRUE ? ESP_OK : ESP_FAIL;
}

static int coex_schm_change_phase(int restart)
{
    int ret = ESP_FAIL;
    void (*wifi_cb)(int arg);
    void (*bt_cb)(int arg);

    if (coex_schm_lock())
        return ret;

    const struct coex_schm *scheme = coex_schm_env.scheme;

    if (!scheme)
        goto fail;

    ret = ESP_OK;
    if (!restart && coex_schm_env.phase_idx >= scheme->phase_num - 1) {
        if (!COEX_SCHM_WIFI_ST_LOOPS(coex_schm_env.wifi_st))
            goto fail;
        restart = coex_schm_is_loop_allowed();
        if (!restart)
            goto fail;
    }

    g_coa_funcs_p->_timer_disarm(&coex_schm_env.timer);

    uint8_t idx = 0;

    if (!restart)
        idx = coex_schm_env.phase_idx + 1;
    coex_schm_env.phase_idx = idx;
    if (idx != scheme->phase_num - 1 ||
        (COEX_SCHM_WIFI_ST_LOOPS(coex_schm_env.wifi_st) && coex_schm_is_loop_allowed()))
        g_coa_funcs_p->_timer_arm_us(&coex_schm_env.timer,
                                     scheme->period * coex_schm_env.interval * scheme->phases[idx].percent, false);

    const struct coex_schm_phase *phase = &coex_schm_env.scheme->phases[coex_schm_env.phase_idx];

    wifi_cb = phase->wifi ? coex_schm_env.wifi_cb : NULL;
    bt_cb = phase->byte2 || phase->byte3 ? coex_schm_env.bt_cb : NULL;
    goto out;

fail:
    wifi_cb = NULL;
    bt_cb = NULL;
    ret = ESP_FAIL;

out:
    coex_schm_unlock();
    coex_dbg_output(4, COEX_GPIO_DEBUG_SIG_NEGA + 1);
    if (wifi_cb)
        wifi_cb(0);
    if (bt_cb)
        bt_cb(0);

    return ret;
}

static void coex_schm_timeout_process(void *arg)
{
    coex_schm_change_phase(0);
}

void coex_schm_status_bit_set(uint32_t type, uint32_t status)
{
    if (coex_schm_lock())
        return;

    bool loop_allowed = coex_schm_is_loop_allowed();
    bool changed = false;

    switch (type) {
    case COEX_SCHM_ST_TYPE_WIFI:
        if (!(~coex_schm_env.wifi_st & status))
            break;
        coex_schm_env.wifi_st |= status;
        changed = true;
        break;
    case COEX_SCHM_ST_TYPE_BLE:
        if (!(~coex_schm_env.ble_st & status))
            break;
        coex_schm_env.ble_st |= status;
        changed = true;
        break;
    case COEX_SCHM_ST_TYPE_BT:
        if (!(~coex_schm_env.bt_st & status))
            break;
        coex_schm_env.bt_st |= status;
        changed = true;
        break;
    case COEX_SCHM_ST_TYPE_I154:
        if (!(~coex_schm_env.i154_st & status))
            break;
        coex_schm_env.i154_st |= status;
        changed = true;
        break;
    case COEX_SCHM_ST_TYPE_EXTERNAL_COEX:
        if (!(~coex_schm_env.external_coex_st & status))
            break;
        coex_schm_env.external_coex_st |= status;
        changed = true;
        break;
    }

    bool loop_allowed_now = coex_schm_is_loop_allowed();

    if (changed)
        coex_schm_status_change();
    coex_schm_unlock();
    if (changed && !loop_allowed && loop_allowed_now && COEX_SCHM_WIFI_ST_LOOPS(coex_schm_env.wifi_st))
        coex_schm_change_phase(1);
}

void coex_schm_status_bit_clear(uint32_t type, uint32_t status)
{
    if (coex_schm_lock())
        return;

    switch (type) {
    case COEX_SCHM_ST_TYPE_WIFI:
        if (!(coex_schm_env.wifi_st & status))
            goto out;
        coex_schm_env.wifi_st &= ~status;
        break;
    case COEX_SCHM_ST_TYPE_BLE:
        if (!(coex_schm_env.ble_st & status))
            goto out;
        coex_schm_env.ble_st &= ~status;
        break;
    case COEX_SCHM_ST_TYPE_BT:
        if (!(coex_schm_env.bt_st & status))
            goto out;
        coex_schm_env.bt_st &= ~status;
        break;
    case COEX_SCHM_ST_TYPE_I154:
        if (!(coex_schm_env.i154_st & status))
            goto out;
        coex_schm_env.i154_st &= ~status;
        break;
    case COEX_SCHM_ST_TYPE_EXTERNAL_COEX:
        if (!(coex_schm_env.external_coex_st & status))
            goto out;
        coex_schm_env.external_coex_st &= ~status;
        break;
    default:
        goto out;
    }
    coex_schm_status_change();

out:
    coex_schm_unlock();
}

uint16_t coex_schm_status_get(uint32_t type)
{
    uint16_t status = 0;

    if (coex_schm_lock())
        return status;

    switch (type) {
    case COEX_SCHM_ST_TYPE_WIFI:
        status = coex_schm_env.wifi_st;
        break;
    case COEX_SCHM_ST_TYPE_BLE:
        status = coex_schm_env.ble_st;
        break;
    case COEX_SCHM_ST_TYPE_BT:
        status = coex_schm_env.bt_st;
        break;
    }
    coex_schm_unlock();

    return status;
}

COEX_IRAM_SECTION(3) uint32_t coex_schm_status_bitmap_get(void)
{
    uint32_t bitmap = (coex_schm_env.ble_st != 0) << COEX_SCHM_ST_TYPE_BLE;
    uint32_t status;

    bitmap |= (coex_schm_env.bt_st != 0) << COEX_SCHM_ST_TYPE_BT;
    bitmap |= (coex_schm_env.wifi_st != 0) << COEX_SCHM_ST_TYPE_WIFI;

    status = bitmap | (coex_schm_env.external_coex_st != 0) << COEX_SCHM_ST_TYPE_EXTERNAL_COEX;
    status |= (coex_schm_env.i154_st != 0) << COEX_SCHM_ST_TYPE_I154;

    return status;
}


int coex_schm_curr_phase_idx_set(int idx)
{
    int ret;

    if (coex_schm_lock())
        return ESP_FAIL;

    const struct coex_schm *scheme = coex_schm_env.scheme;

    if (!scheme)
        goto fail;
    if (coex_schm_env.wifi_st == 0x40 && idx == scheme->phase_num)
        idx = 0;
    if (idx >= scheme->phase_num)
        goto fail;
    coex_schm_env.phase_idx = idx;
    ret = ESP_OK;
    goto out;

fail:
    ret = ESP_FAIL;

out:;
    void (*bt_cb)(int arg) = coex_schm_env.bt_cb;

    coex_schm_unlock();
    if (ret)
        return ESP_FAIL;
    if (bt_cb)
        bt_cb(0);

    return ESP_OK;
}

COEX_IRAM_SECTION(4) int coex_schm_curr_phase_idx_get(void)
{
    int idx = ESP_FAIL;

    if (!coex_schm_lock()) {
        idx = coex_schm_env.phase_idx;
        coex_schm_unlock();
    }

    return idx;
}

uint32_t coex_schm_interval_get(void)
{
    uint32_t interval = 0;

    if (!coex_schm_lock()) {
        interval = coex_schm_env.interval;
        coex_schm_unlock();
    }

    return interval;
}

COEX_IRAM_SECTION(5) int coex_schm_interval_set(uint32_t interval)
{
    int ret = ESP_FAIL;

    if (!coex_schm_lock()) {
        coex_schm_env.interval = interval;
        coex_schm_unlock();
        ret = ESP_OK;
    }

    return ret;
}

uint8_t coex_schm_curr_period_get(void)
{
    uint8_t period = 1;

    if (!coex_schm_lock()) {
        if (coex_schm_env.scheme)
            period = coex_schm_env.scheme->period;
        coex_schm_unlock();
    }

    return period;
}

void *coex_schm_curr_phase_get(void)
{
    const struct coex_schm_phase *phase = NULL;

    if (coex_schm_lock())
        return (void *)phase;

    const struct coex_schm *scheme = coex_schm_env.scheme;

    if (scheme) {
        if (coex_schm_env.phase_idx < scheme->phase_num)
            phase = &scheme->phases[coex_schm_env.phase_idx];
        else
            phase = NULL;
    }
    coex_schm_unlock();

    return (void *)phase;
}

void *coex_schm_get_phase_by_idx(int idx)
{
    const struct coex_schm_phase *phase = NULL;

    if (coex_schm_lock())
        return (void *)phase;

    const struct coex_schm *scheme = coex_schm_env.scheme;

    if (scheme) {
        if (idx < scheme->phase_num)
            phase = &scheme->phases[idx];
        else
            phase = NULL;
    }
    coex_schm_unlock();

    return (void *)phase;
}

int coex_schm_register_callback(coex_schm_callback_type_t type, void *callback)
{
    int ret = ESP_FAIL;

    if (!coex_schm_lock()) {
        ret = ESP_OK;
        if (type == COEX_SCHM_CALLBACK_TYPE_WIFI)
            coex_schm_env.wifi_cb = callback;
        else if (type == COEX_SCHM_CALLBACK_TYPE_BT)
            coex_schm_env.bt_cb = callback;
        else
            ret = ESP_FAIL;
        coex_schm_unlock();
    }

    return ret;
}

int coex_wifi_channel_set(uint8_t primary, uint8_t secondary)
{
    int ret = ESP_FAIL;

    if (!coex_schm_lock()) {
        void (*cb)(uint8_t primary, uint8_t secondary) = coex_schm_env.wifi_channel_change_cb;

        coex_schm_env.wifi_channel_primary = primary;
        coex_schm_env.wifi_channel_secondary = secondary;
        coex_schm_unlock();
        ret = ESP_OK;
        if (cb)
            cb(primary, secondary);
    }

    return ret;
}

int coex_wifi_channel_get(uint8_t *primary, uint8_t *secondary)
{
    int ret;

    if (!primary || !secondary) {
        ret = ESP_ERR_INVALID_ARG;
        COEX_LOG(6, "Invalid argument for %s\n", __func__);
        return ret;
    }

    ret = coex_schm_lock();
    if (ret)
        return ESP_FAIL;

    *primary = coex_schm_env.wifi_channel_primary;
    *secondary = coex_schm_env.wifi_channel_secondary;
    coex_schm_unlock();

    return ret;
}

int coex_register_wifi_channel_change_callback(void (*callback)(uint8_t primary, uint8_t secondary))
{
    int ret = ESP_FAIL;

    if (!coex_schm_lock()) {
        coex_schm_env.wifi_channel_change_cb = callback;
        coex_schm_unlock();
        ret = ESP_OK;
    }

    return ret;
}

int coex_schm_process_restart(void)
{
    return coex_schm_change_phase(1);
}

int coex_schm_flexible_period_set(uint8_t period)
{
    int ret = ESP_FAIL;

    if (!coex_schm_lock()) {
        coex_schm_env.flexible_period = period;
        coex_schm_unlock();
        ret = ESP_OK;
    }

    return ret;
}

uint8_t coex_schm_flexible_period_get(void)
{
    return coex_schm_env.flexible_period;
}

esp_err_t coex_schm_init(void)
{
    if (!coex_schm_env.semphr) {
        coex_schm_env.semphr = g_coa_funcs_p->_semphr_create(1, 1);
        if (!coex_schm_env.semphr) {
            COEX_LOG(7, "CO: create schm semaphore error!\n");
            return ESP_ERR_NO_MEM;
        }
    }

    coex_schm_env.scheme = &coex_schm_all_default;
    g_coa_funcs_p->_timer_setfn(&coex_schm_env.timer, coex_schm_timeout_process, NULL);

    return ESP_OK;
}

void coex_schm_deinit(void)
{
    g_coa_funcs_p->_timer_done(&coex_schm_env.timer);
}
