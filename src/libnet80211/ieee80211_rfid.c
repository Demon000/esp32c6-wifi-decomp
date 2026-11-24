#include <stddef.h>
#include <stdint.h>

#include "net80211_api.h"
#include "net80211_types.h"

#define ESP_OK 0
#define ESP_FAIL -1

#define WIFI_MODE_AP 2
#define WIFI_MODE_APSTA 3
#define WIFI_MODE_MAX 4

typedef void (*rfid_locp_recv_cb_t)(void *frame, uint32_t arg1, uint32_t arg2);

int ieee80211_rfid_locp_recv_open(void)
{
    uint8_t mode = g_wifi_nvs->mode;

    if (mode > WIFI_MODE_MAX)
        return ESP_OK;

    return (mode == WIFI_MODE_AP || mode == WIFI_MODE_APSTA) ? ESP_OK : ESP_FAIL;
}

void ieee80211_rfid_locp_recv_close(void)
{
}

void ieee80211_rfid_locp_recv_reset(void)
{
    g_ic.rfid_locp_recv_cb = NULL;
}

void ieee80211_rfid_locp_recv(void *frame, uint32_t arg1, uint32_t arg2)
{
    if ((((uint8_t *)frame)[4] & 1) && g_ic.rfid_locp_recv_cb)
        g_ic.rfid_locp_recv_cb(frame, arg1, arg2);
}

int register_ieee80211_rfid_locp_recv_cb(rfid_locp_recv_cb_t cb)
{
    if (!cb)
        return ESP_FAIL;

    g_ic.rfid_locp_recv_cb = cb;

    return ESP_OK;
}

void unregister_ieee80211_rfid_locp_recv_cb(void)
{
    g_ic.rfid_locp_recv_cb = NULL;
}
