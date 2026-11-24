#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "esp_wifi_api.h"
#include "coex_internal.h"
#include "esp_wifi_twt_types.h"
#include "net80211_api.h"
#include "net80211_types.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"
#include "wifi_osi.h"

#define BTWT_FILE "ieee80211_btwt.c"

#define IEEE80211_ACTION_CAT_S1G 22
#define IEEE80211_ACTION_S1G_TWT_TEARDOWN 7

/* The TWT Flow field of a TWT Teardown frame for a broadcast TWT, IEEE
 * 802.11ax 9.6.24.9. */
#define TWT_TEARDOWN_NEGOTIATION_BROADCAST 0x60
#define TWT_TEARDOWN_ALL 0x80

/* The broadcast TWT element of a setup response, as the station keeps it
 * for each broadcast TWT ID. */
struct btwt_element {
    uint8_t eid;
    uint8_t len;
    uint8_t control;
    uint8_t req_type[2];
    uint8_t target_wake_time[2];
    uint8_t min_wake_dura;
    uint8_t wake_invl_mant[2];
    uint8_t : 3;
    uint8_t btwt_id : 5;
    uint8_t persistence;
    uint8_t pad12[5];
};

/* The setup timers of the broadcast TWT IDs, with their timeouts and the
 * elements of the pending setup. */
struct btwt_setup_timer {
    ETSTimer timer[BTWT_ID_ALL];
    uint16_t timeout_ms[BTWT_ID_ALL];
    struct btwt_element setup[BTWT_ID_ALL];
};

int ieee80211_timer_process(uint32_t sig, uint8_t type, void *arg);
int wifi_event_post(int32_t event_id, void *event_data, size_t event_data_size);
void pm_twt_wake_up(void);
int ieee80211_send_action(struct ieee80211_node *ni, int category, int action, void *arg);

struct btwt_setup_timer btwt_setup_timer;
int g_btwt_num;
static uint32_t s_btwt_dialog_tokens;
static uint32_t s_btwt_id_bitmap;

int btwt_setup_timeout_fn(void *arg)
{
    return ieee80211_timer_process(7, 30, arg);
}

int btwt_setup_dwell_timeout_fn(void *arg)
{
    return ieee80211_timer_process(7, 31, arg);
}

void he_btwt_teardown_post_event(uint8_t btwt_id, wifi_btwt_teardown_status_t status)
{
    wifi_event_sta_btwt_teardown_t evt = { 0 };

    evt.btwt_id = btwt_id;
    evt.status = status;
    wifi_event_post(WIFI_EVENT_BTWT_TEARDOWN, &evt, sizeof(evt));
}

void btwt_setup_timeout_fn_process(void *arg)
{
    const struct btwt_element *elem = arg;
    wifi_event_sta_btwt_setup_t evt = { .status = BTWT_SETUP_TIMEOUT };
    uint8_t id = elem->btwt_id;

    s_btwt_id_bitmap &= ~(1 << id);
    evt.btwt_id = id;
    g_osi_funcs_p->_timer_done(&btwt_setup_timer.timer[id]);
    wifi_event_post(WIFI_EVENT_BTWT_SETUP, &evt, sizeof(evt));
}

uint8_t wifi_sta_get_btwt_num(void)
{
    return g_btwt_num;
}
