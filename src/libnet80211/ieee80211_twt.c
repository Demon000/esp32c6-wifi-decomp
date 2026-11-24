#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "coex_internal.h"
#include "esp_wifi_api.h"
#include "esp_wifi_twt_types.h"
#include "ieee80211.h"
#include "net80211_api.h"
#include "net80211_types.h"
#include "wifi_log.h"
#include "wifi_osi.h"

#define TWT_FILE "ieee80211_twt.c"

/* The setup state of the individual TWT flows. Only the byte that
 * is_twt_fid_setup_full() reads is known. */
struct itwt_setup_timer_param {
    uint8_t pad0[136];
    uint8_t byte136[8];
    uint8_t pad144[224];
    uint8_t byte368;
    uint8_t pad369[3];
};

int ieee80211_timer_process(uint32_t sig, uint8_t type, void *arg);
int wifi_event_post(int32_t event_id, void *event_data, size_t event_data_size);
int pm_start_twt(int arg0, void *arg1, uint64_t arg2, uint64_t arg3, int arg4, uint8_t arg5, int arg6);
int ieee80211_itwt_teardown(struct ieee80211_node *ni, int flow_id);
int ieee80211_btwt_teardown(struct ieee80211_node *ni, int btwt_id);

ETSTimer itwt_information_timer[FLOW_ID_ALL];
static uint32_t s_itwt_dialog_tokens;
static uint8_t s_itwt_flow_id_bitmap;
static uint8_t s_itwt_resume_flow_id_bitmap;
static uint8_t s_itwt_suspend_flow_id_bitmap;
int s_itwt_id[4] = { -1, -1, -1, -1 };
int s_tmp_itwt_id[4] = { -1, -1, -1, -1 };
struct itwt_setup_timer_param setup_timer_param = {
    .byte136 = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff },
};
int itwt_information_timeout_fn(void *arg)
{
    return ieee80211_timer_process(7, 29, arg);
}

const char *twtsetupcmd_str(wifi_twt_setup_cmds_t cmd)
{
    switch (cmd) {
    case TWT_REQUEST:
        return "request";
    case TWT_SUGGEST:
        return "suggest";
    case TWT_DEMAND:
        return "demand";
    case TWT_GROUPING:
        return "grouping";
    case TWT_ACCEPT:
        return "accept";
    case TWT_ALTERNATE:
        return "alternate";
    case TWT_DICTATE:
        return "dictate";
    case TWT_REJECT:
        return "reject";
    default:
        return "unknown";
    }
}

esp_err_t ieee80211_itwt_get_flow_id_status(int *flow_id_bitmap)
{
    *flow_id_bitmap = s_itwt_flow_id_bitmap;

    return ESP_OK;
}

int he_recv_action_twt_teardown(struct ieee80211_node *ni, const struct ieee80211_frame *wh, const uint8_t *frm,
                                const uint8_t *efrm)
{
    return 0;
}

int get_max_conts_miss_beacon_sp_count(struct ieee80211_node *ni, const int *count, uint64_t *value)
{
    int max = 0;

    for (int i = 0; i < FLOW_ID_ALL; i++) {
        if (count[i] > max) {
            max = count[i];
            if (value)
                *value = ni->dword928[i];
        }
    }

    return max;
}

bool is_fid_setup(int flow_id)
{
    uint32_t bitmap = s_itwt_flow_id_bitmap;

    return (bitmap >> flow_id) & 1;
}

bool is_twt_fid_setup_full(void)
{
    if (s_itwt_flow_id_bitmap == 0xff)
        return true;

    return setup_timer_param.byte368 == 0xff;
}

bool is_fid_suspended(int flow_id)
{
    uint32_t bitmap = s_itwt_suspend_flow_id_bitmap;

    return (bitmap >> flow_id) & 1;
}

bool is_fid_resumed(int flow_id)
{
    uint32_t bitmap = s_itwt_resume_flow_id_bitmap;

    return (bitmap >> flow_id) & 1;
}

void ieee80211_twt_teardown_all(void)
{
    struct ieee80211_node *ni = g_ic.ic_vap[WIFI_IF_STA]->iv_bss;

    if (ni) {
        ieee80211_itwt_teardown(ni, FLOW_ID_ALL);
        ieee80211_btwt_teardown(ni, BTWT_ID_ALL);
    }
}
