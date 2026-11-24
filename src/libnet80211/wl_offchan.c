#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "net80211_api.h"
#include "net80211_types.h"

#define WIFI_EVENT_ACTION_TX_STATUS 19

typedef int (*wifi_action_rx_cb_t)(uint8_t *hdr, uint8_t *payload, size_t len, uint8_t channel);

typedef struct {
    wifi_interface_t ifx;
    uint32_t context;
    uint32_t status;
    uint8_t op_id;
    uint8_t channel;
} wifi_event_action_tx_status_t;

/* The off-channel operation in progress, an action frame transmission or a
 * remain-on-channel request. */
struct offchan_ctx {
    bool tx_in_progress;
    bool roc_in_progress;
    uint8_t channel;
    uint8_t pad3;
    wifi_action_rx_cb_t rx_cb;
    uint8_t pad8[4];
    uint8_t op_id;
    uint8_t pad13[11];
    uint8_t type;
    uint8_t pad25[3];
};

int wifi_event_post(int32_t event_id, void *event_data, size_t event_data_size);

struct offchan_ctx g_offchan_ctx;

bool offchan_roc_in_progress(void)
{
    return g_offchan_ctx.roc_in_progress;
}

bool offchan_tx_in_progress(void)
{
    return g_offchan_ctx.tx_in_progress;
}

bool offchan_in_progress(void)
{
    return g_offchan_ctx.tx_in_progress || g_offchan_ctx.roc_in_progress;
}

int offchan_recv_action(uint8_t *hdr, uint8_t *payload, size_t len, uint8_t channel)
{
    if (g_offchan_ctx.rx_cb)
        return g_offchan_ctx.rx_cb(hdr, payload, len, channel);

    return -1;
}

void offchan_send_action_tx_status(int ifx, uint32_t status)
{
    wifi_event_action_tx_status_t evt;

    if (!g_offchan_ctx.tx_in_progress)
        return;

    evt.ifx = ifx ? WIFI_IF_AP : WIFI_IF_STA;
    evt.context = (uint32_t)g_offchan_ctx.rx_cb;
    evt.status = status;
    evt.op_id = g_offchan_ctx.op_id;
    evt.channel = g_offchan_ctx.channel;
    wifi_event_post(WIFI_EVENT_ACTION_TX_STATUS, &evt, sizeof(evt));
}
