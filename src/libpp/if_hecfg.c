#include <stdint.h>

#include "esp_private/esp_wifi_he_types_private.h"
#include "esp_wifi_he_types.h"

#include "pp_api.h"
#include "wdev_types.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"

#define TID_TO_ACI(tid)                                                                                        \
    ((tid) == 0 || (tid) == 3 ? ESP_WIFI_ACI_BE                                                                \
                              : (tid) < 3 ? ESP_WIFI_ACI_BK : (tid) < 6 ? ESP_WIFI_ACI_VI : ESP_WIFI_ACI_VO)

static inline uint8_t config_get_wifi_ampdu_tx_hetb_tid_limit(void)
{
    return g_wifi_menuconfig.tx_hetb_queue_num;
}

WIFI_IRAM_SECTION(2) uint8_t wifi_he_get_hetb_tid_bitmap(void)
{
    uint8_t queue_num = config_get_wifi_ampdu_tx_hetb_tid_limit();

    switch (queue_num) {
    case 1:
        return 0x01;
    case 2:
        return 0x81;
    case 3:
        return 0xa1;
    case 4:
        return 0xa3;
    default:
        WIFI_LOGW(3, WIFI_LOG_MODULE_5, WIFI_LOG_SUBMODULE(0),
                  "(cfg)invalid config_get_wifi_ampdu_tx_hetb_tid_limit:%d, should be [1, 4]",
                  queue_num);
        return 0xa1;
    }
}

WIFI_IRAM_SECTION(4) uint8_t wifi_he_get_hetb_tid_bawin(uint32_t tid)
{
    uint8_t bawin_one_queue[ESP_WIFI_ACI_MAX] = { 0x12, 0x12, 0x40, 0x12 };
    uint8_t bawin[ESP_WIFI_ACI_MAX] = { 0x20, 0x20, 0x20, 0x18 };
    esp_wifi_aci_t aci = TID_TO_ACI(tid);

    if (config_get_wifi_ampdu_tx_hetb_tid_limit() == 1)
        return bawin_one_queue[aci];

    return bawin[aci];
}
