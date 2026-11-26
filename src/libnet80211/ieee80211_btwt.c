#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "esp_wifi.h"
#include "esp_wifi_he_types.h"
#include "rom/ets_sys.h"

#include "ieee80211.h"
#include "net80211_api.h"
#include "net80211_types.h"
#include "pp_api.h"
#include "pp_types.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"
#include "wifi_osi.h"

#define BTWT_FILE "ieee80211_btwt.c"

#define IEEE80211_ACTION_CAT_S1G 22
#define IEEE80211_ACTION_S1G_TWT_SETUP 6
#define IEEE80211_ACTION_S1G_TWT_TEARDOWN 7

#define TWT_CONTROL_BROADCAST 0x08
#define TWT_NEGOTIATION_BROADCAST_SCHEDULE 3

/* A TWT Teardown frame for a broadcast TWT, IEEE 802.11ax 9.6.24.9. */
struct btwt_teardown_frame {
    uint8_t category;
    uint8_t action;
    uint8_t btwt_id : 5;
    uint8_t negotiation_type : 2;
    uint8_t teardown_all : 1;
};

/* A broadcast TWT parameter set, IEEE 802.11ax 9.4.2.199. */
struct btwt_param {
    uint16_t request : 1;
    uint16_t setup_cmd : 3;
    uint16_t trigger : 1;
    uint16_t last : 1;
    uint16_t flow_type : 1;
    uint16_t recommendation : 3;
    uint16_t wake_invl_exp : 5;
    uint16_t : 1;
    uint16_t target_wake_time;
    uint8_t min_wake_dura;
    uint16_t wake_invl_mant;
    uint16_t : 3;
    uint16_t btwt_id : 5;
    uint16_t persistence : 8;
} __attribute__((packed));

/* The TWT element with broadcast TWT parameter sets. */
struct twt_ie {
    uint8_t eid;
    uint8_t len;
    uint8_t control;
    struct btwt_param btwt[];
} __attribute__((packed));

/* The broadcast TWT element of a setup response, as the station keeps it
 * for each broadcast TWT ID. */
struct btwt_element {
    uint8_t eid;
    uint8_t len;
    uint8_t ndp_paging : 1;
    uint8_t responder_pm_mode : 1;
    uint8_t negotiation_type : 2;
    uint8_t info_frame_disabled : 1;
    uint8_t wake_duration_unit : 1;
    uint8_t : 2;
    struct btwt_param param;
    uint8_t pad12[5];
};

/* The TWT Setup frame of a broadcast TWT request. */
struct btwt_setup_frame {
    uint8_t category;
    uint8_t action;
    uint8_t dialog_token;
    struct btwt_element elem;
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
int pm_get_sleep_type(void);
void pm_set_sleep_type(int type);
int ieee80211_send_action(struct ieee80211_node *ni, int category, int action, void *arg);

struct btwt_setup_timer btwt_setup_timer;
int g_btwt_num;
static int s_btwt_dialog_tokens;
uint32_t s_btwt_id_bitmap;

int btwt_setup_timeout_fn(void *arg)
{
    return ieee80211_timer_process(7, 30, arg);
}

int btwt_setup_dwell_timeout_fn(void *arg)
{
    return ieee80211_timer_process(7, 31, arg);
}

int ieee80211_process_btwt_setup_action(struct ieee80211_node *ni, const uint8_t *frm)
{
    wifi_event_sta_btwt_setup_t evt = { 0 };
    const struct btwt_element *elem = (const struct btwt_element *)(frm + 3);
    uint8_t id = elem->param.btwt_id;
    ETSTimer *timer = &btwt_setup_timer.timer[id];

    g_osi_funcs_p->_timer_disarm(timer);
    g_osi_funcs_p->_timer_done(timer);
    if (elem->param.setup_cmd != TWT_ACCEPT) {
        evt.setup_cmd = elem->param.setup_cmd;
        evt.status = BTWT_SETUP_INTERNAL_ERR;
        evt.btwt_id = id;
        wifi_event_post(WIFI_EVENT_BTWT_SETUP, &evt, sizeof(evt));
        uint8_t cmd = elem->param.setup_cmd;

        WIFI_LOGW(2, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10),
                  "(btwt)rx response, unexpected setup command:%d(%s)", cmd, twtsetupcmd_str(cmd));
        return -1;
    }

    uint32_t now = hal_get_tsf_time(0);
    uint16_t target = elem->param.target_wake_time;
    uint32_t target_time = ((uint32_t)target << 10) | (now & 0xfc000000);
    uint32_t delay = ((uint64_t)target_time - now) >> 1;
    struct btwt_element *setup = &btwt_setup_timer.setup[id];

    memcpy(setup, frm + 3, sizeof(*setup));
    g_osi_funcs_p->_timer_setfn(timer, btwt_setup_dwell_timeout_fn, setup);
    if (delay > 20000)
        delay = 20000;
    g_osi_funcs_p->_timer_arm_us(timer, delay, false);

    return 0;
}

void ieee80211_btwt_setup_txcb(struct esf_buf *eb)
{
    wifi_event_sta_btwt_setup_t evt = { 0 };
    uint8_t *frm = (uint8_t *)eb->desc->buf;
    uint8_t reason;
    uint8_t id;

    if (eb->bit13)
        frm += 8;

    reason = eb->txinfo->byte19;
    id = frm[37] >> 3;
    if (reason != 1) {
        evt.reason = reason;
        evt.btwt_id = id;
        s_btwt_id_bitmap &= ~(1 << id);
        wifi_event_post(WIFI_EVENT_BTWT_SETUP, &evt, sizeof(evt));
    } else {
        memcpy(&btwt_setup_timer.setup[id], frm + 27, sizeof(struct btwt_element));
        g_osi_funcs_p->_timer_setfn(&btwt_setup_timer.timer[id], btwt_setup_timeout_fn, &btwt_setup_timer.setup[id]);
        g_osi_funcs_p->_timer_arm(&btwt_setup_timer.timer[id], btwt_setup_timer.timeout_ms[id], false);
    }
}

void he_btwt_teardown_post_event(uint8_t btwt_id, wifi_btwt_teardown_status_t status)
{
    wifi_event_sta_btwt_teardown_t evt = { 0 };

    evt.btwt_id = btwt_id;
    evt.status = status;
    wifi_event_post(WIFI_EVENT_BTWT_TEARDOWN, &evt, sizeof(evt));
}

void btwt_setup_dwell_timeout_fn_process(void *arg)
{
    const struct btwt_element *elem = arg;
    wifi_event_sta_btwt_setup_t evt;
    struct pm_twt_start_flow flow;
    struct ieee80211_node *ni;
    uint64_t target_wake_time;
    uint32_t wake_duration;
    int wake_interval;
    uint8_t flow_type;
    uint8_t trigger;
    uint16_t mant;
    uint8_t dura;
    uint8_t expn;
    uint8_t cmd;
    uint8_t id;
    int ps;

    if (!elem)
        return;

    ni = g_ic.ic_vap[WIFI_IF_STA]->iv_bss;
    if (!ni)
        return;

    memset(&evt, 0, sizeof(evt));
    id = elem->param.btwt_id;
    ni->byte1112 = elem->info_frame_disabled;
    mant = elem->param.wake_invl_mant;
    dura = elem->param.min_wake_dura;
    expn = elem->param.wake_invl_exp;
    trigger = elem->param.trigger;
    flow_type = elem->param.flow_type;
    s_btwt_id_bitmap |= 1 << id;

    ps = pm_get_sleep_type();
    cmd = elem->param.setup_cmd;
    WIFI_LOGW(3, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10),
              "(btwt)ps:%d, rx response, setup:%d(%s), btwt_id:%d/0x%x, trigger:%d, flow_type:%d, d:%d, e:%d, m:%d, "
              "target_wake_time:%d, info_disable:%d",
              ps != 0, cmd, twtsetupcmd_str(cmd), id, s_btwt_id_bitmap, trigger, flow_type, dura, expn, mant,
              elem->param.target_wake_time, ni->byte1112);

    evt.setup_cmd = elem->param.setup_cmd;
    evt.btwt_id = id;
    evt.min_wake_dura = dura;
    evt.wake_invl_expn = expn;
    evt.wake_invl_mant = mant;
    evt.trigger = elem->param.trigger;
    evt.flow_type = elem->param.flow_type;
    evt.status = BTWT_SETUP_SUCCESS;
    if (!ps)
        pm_set_sleep_type(WIFI_PS_MIN_MODEM);

    wake_duration = dura << 8;
    wake_interval = mant << expn;
    target_wake_time = (hal_get_tsf_time(0) & ~0x3ffffffULL) | ((uint32_t)elem->param.target_wake_time << 10);
    evt.target_wake_time = target_wake_time;
    wifi_event_post(WIFI_EVENT_BTWT_SETUP, &evt, sizeof(evt));

    flow = (struct pm_twt_start_flow){
        .type = TWT_TYPE_BROADCAST,
        .flow_id = id,
        .trigger = trigger,
        .flow_type = flow_type,
    };
    pm_start_twt(1, &flow, target_wake_time, wake_duration, wake_interval, ps != 0, 0);
    twt_update_inactive_time_secs(ni, 1, id, target_wake_time, wake_duration, wake_interval);
    ni->ni_btwt_wake_interval[id] = wake_interval;
    ni->byte1114 = 1;
}

void btwt_setup_timeout_fn_process(void *arg)
{
    const struct btwt_element *elem = arg;
    wifi_event_sta_btwt_setup_t evt = { .status = BTWT_SETUP_TIMEOUT };
    uint8_t id = elem->param.btwt_id;

    s_btwt_id_bitmap &= ~(1 << id);
    evt.btwt_id = id;
    g_osi_funcs_p->_timer_done(&btwt_setup_timer.timer[id]);
    wifi_event_post(WIFI_EVENT_BTWT_SETUP, &evt, sizeof(evt));
}

static void btwt_update_max_wake_interval(struct ieee80211_node *ni, uint8_t id)
{
    uint64_t *wake_interval = ni->ni_btwt_wake_interval;

    for (uint8_t i = 0; i < BTWT_ID_ALL; i++) {
        if (id != i)
            ni->dword1128 = MAX(ni->dword1128, wake_interval[i]);
    }
}

void ieee80211_btwt_teardown_txcb(struct ieee80211_node *ni, struct esf_buf *eb)
{
    uint8_t *frm = (uint8_t *)eb->desc->buf;
    uint8_t flow;
    bool all;
    uint64_t *wake_interval;
    uint8_t id;

    if (eb->bit13)
        frm += 8;
    flow = frm[26];
    all = flow >> 7;

    if (eb->txinfo->byte19 != 1) {
        he_btwt_teardown_post_event(all ? BTWT_ID_ALL : flow & 0x1f, BTWT_TEARDOWN_FAIL);
        return;
    }

    wake_interval = ni->ni_btwt_wake_interval;
    if (all) {
        memset(wake_interval, 0, BTWT_ID_ALL * sizeof(uint64_t));
        ni->byte1114 = 0;
        ni->dword1128 = 0;
        s_btwt_id_bitmap = 0;
        id = BTWT_ID_ALL;
    } else {
        id = flow & 0x1f;
        wake_interval[id] = 0;
        s_btwt_id_bitmap &= ~(1 << id);
        if (s_btwt_id_bitmap) {
            if (!ni->dword1128)
                btwt_update_max_wake_interval(ni, id);
        } else {
            ni->byte1114 = 0;
            ni->dword1128 = 0;
        }
    }

    struct pm_twt_start_flow pm_flow = { .type = TWT_TYPE_BROADCAST, .flow_id = id };

    pm_start_twt(0, &pm_flow, 0, UINT32_MAX, -1, 0, 1);
    twt_update_inactive_time_secs(ni, 0, id, 0, 0, 0);
    he_btwt_teardown_post_event(id, BTWT_TEARDOWN_SUCCESS);
}

int ieee80211_btwt_setup(struct ieee80211_node *ni, wifi_btwt_setup_config_t *config)
{
    NET80211_ASSERT(4, ni, BTWT_FILE, 258);

    uint8_t id = config->btwt_id;

    if (!ni->ni_btwt_wake_interval || !ni->ni_btwt_id_present || !ni->ni_btwt_params) {
        WIFI_LOGW(5, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "(btwt) AP did not support broadcast twt");
        return -1;
    }

    if (!ni->ni_btwt_id_present[id]) {
        WIFI_LOGW(6, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "(btwt) AP did not provide this broadcast twt id");
        return -1;
    }

    if ((s_btwt_id_bitmap >> id) & 1) {
        WIFI_LOGW(7, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "btwt_id: %d, bitmap: %d", id, s_btwt_id_bitmap);
        return ESP_ERR_INVALID_ARG;
    }

    struct btwt_setup_frame frm = {
        .category = IEEE80211_ACTION_CAT_S1G,
        .action = IEEE80211_ACTION_S1G_TWT_SETUP,
    };
    int token = (s_btwt_dialog_tokens + 1) % 63;

    if (!token)
        token = 1;
    frm.dialog_token = token;
    s_btwt_dialog_tokens = frm.dialog_token;

    frm.elem.eid = IEEE80211_ELEMID_TWT;
    frm.elem.len = 10;
    frm.elem.negotiation_type = TWT_NEGOTIATION_BROADCAST_SCHEDULE;
    frm.elem.param.request = 1;
    frm.elem.param.setup_cmd = config->setup_cmd;

    const struct btwt_param *bp = &ni->ni_btwt_params[id];
    const uint8_t *param = (const uint8_t *)bp;

    frm.elem.param.trigger = (param[0] >> 4) & 1;
    frm.elem.param.last = 1;
    frm.elem.param.flow_type = (param[0] >> 6) & 1;
    frm.elem.param.recommendation = (param[0] >> 7) | (param[1] & 3) * 2;
    frm.elem.param.wake_invl_exp = (param[1] >> 2) & 0x1f;
    frm.elem.param.min_wake_dura = bp->min_wake_dura;
    frm.elem.param.wake_invl_mant = bp->wake_invl_mant;
    frm.elem.param.btwt_id = id;
    btwt_setup_timer.timeout_ms[id] = config->timeout_time_ms;

    WIFI_LOGW(8, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10),
              "(btwt)tx request, setup:%d(%s), btwt_id:%d, trigger:%d, flow_type:%d, d:%d", config->setup_cmd,
              twtsetupcmd_str(config->setup_cmd), id, frm.elem.param.trigger, frm.elem.param.flow_type,
              frm.elem.param.min_wake_dura << 8);

    return ieee80211_send_action(ni, IEEE80211_ACTION_CAT_S1G, IEEE80211_ACTION_S1G_TWT_SETUP, &frm);
}

int ieee80211_btwt_teardown(struct ieee80211_node *ni, int btwt_id)
{
    int ret;

    NET80211_ASSERT(9, ni, BTWT_FILE, 320);

    if (btwt_id == BTWT_ID_ALL) {
        ret = 0;
        if (!s_btwt_id_bitmap)
            return ret;
    } else {
        ret = ESP_ERR_INVALID_ARG;
        if (!((s_btwt_id_bitmap >> btwt_id) & 1))
            return ret;
    }

    struct btwt_teardown_frame frame = {
        .category = IEEE80211_ACTION_CAT_S1G,
        .action = IEEE80211_ACTION_S1G_TWT_TEARDOWN,
        .negotiation_type = TWT_NEGOTIATION_BROADCAST_SCHEDULE,
    };

    if (btwt_id == BTWT_ID_ALL)
        frame.teardown_all = 1;
    else
        frame.btwt_id = btwt_id;

    pm_twt_wake_up();

    return ieee80211_send_action(ni, IEEE80211_ACTION_CAT_S1G, IEEE80211_ACTION_S1G_TWT_TEARDOWN, &frame);
}

int ieee80211_update_twt(struct ieee80211_node *ni, const struct twt_ie *ie)
{
    int i;

    g_btwt_num = 0;
    if (!ni)
        return -1;

    if (!ie || !(ie->control & TWT_CONTROL_BROADCAST))
        return -1;

    if (!ni->ni_btwt_wake_interval)
        ni->ni_btwt_wake_interval = g_osi_funcs_p->_wifi_malloc(BTWT_ID_ALL * sizeof(uint64_t));
    memset(ni->ni_btwt_wake_interval, 0, BTWT_ID_ALL * sizeof(uint64_t));

    if (!ni->ni_btwt_id_present)
        ni->ni_btwt_id_present = g_osi_funcs_p->_wifi_malloc(BTWT_ID_ALL);
    memset(ni->ni_btwt_id_present, 0, BTWT_ID_ALL);

    if (!ni->ni_btwt_params)
        ni->ni_btwt_params = g_osi_funcs_p->_wifi_malloc(BTWT_ID_ALL * sizeof(struct btwt_param));
    memset(ni->ni_btwt_params, 0, BTWT_ID_ALL * sizeof(struct btwt_param));

    g_btwt_num = (ie->len - 1) / sizeof(struct btwt_param);
    for (i = 0; i < BTWT_ID_ALL; i++) {
        uint8_t id = ie->btwt[i].btwt_id;

        memcpy(&ni->ni_btwt_params[id], &ie->btwt[i], sizeof(struct btwt_param));
        ni->ni_btwt_id_present[id] = 1;
        if (ie->btwt[i].last || ie->len < (i + 2) * sizeof(struct btwt_param) + 1)
            break;
    }

    return 0;
}

uint8_t wifi_sta_get_btwt_num(void)
{
    return g_btwt_num;
}

int ieee80211_get_btwt_info(uint8_t num, esp_wifi_btwt_info_t *info)
{
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_STA];
    struct ieee80211_node *ni;
    uint8_t n = 0;
    int i;

    if (!vap)
        return -1;

    ni = vap->iv_bss;
    if (!ni)
        return -1;

    if (!ni->ni_btwt_wake_interval || !ni->ni_btwt_id_present || !ni->ni_btwt_params) {
        WIFI_LOGW(10, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), "(btwt) AP did not support broadcast twt");
        return -1;
    }

    for (i = 0; i < BTWT_ID_ALL; i++) {
        const struct btwt_param *param = &ni->ni_btwt_params[i];

        if (ni->ni_btwt_id_present[i] && n < num) {
            esp_wifi_btwt_info_t *p = &info[n];

            p->btwt_id_in_use = true;
            p->btwt_trigger = param->trigger;
            p->btwt_flow_type = param->flow_type;
            p->btwt_recommendation = param->recommendation;
            p->btwt_wake_interval_exponent = param->wake_invl_exp;
            p->btwt_wake_duration = param->min_wake_dura;
            p->btwt_wake_interval_mantissa = param->wake_invl_mant;
            p->btwt_info_id = param->btwt_id;
            p->btwt_info_persistence = param->persistence;
            n++;
        }
    }

    return 0;
}
