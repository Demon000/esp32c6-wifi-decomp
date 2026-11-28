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
#include "wifi_osi.h"

#define TWT_FILE "ieee80211_twt.c"

#define IEEE80211_ELEMID_TWT 216

#define IEEE80211_ACTION_CAT_S1G 22
#define IEEE80211_ACTION_S1G_TWT_SETUP 6
#define IEEE80211_ACTION_S1G_TWT_TEARDOWN 7
#define IEEE80211_ACTION_S1G_TWT_INFORMATION 11

struct itwt_element {
    uint8_t eid;
    uint8_t len;
    uint8_t ndp_paging : 1;
    uint8_t responder_pm_mode : 1;
    uint8_t negotiation_type : 2;
    uint8_t info_frame_disabled : 1;
    uint8_t wake_duration_unit : 1;
    uint8_t : 2;
    uint16_t request : 1;
    uint16_t setup_cmd : 3;
    uint16_t trigger : 1;
    uint16_t implicit : 1;
    uint16_t flow_type : 1;
    uint16_t flow_id : 3;
    uint16_t wake_invl_expn : 5;
    uint16_t protection : 1;
    union {
        uint64_t target_wake_time;
        uint16_t btwt_target_wake_time;
    };
    uint8_t min_wake_dura : 8;
    uint16_t wake_invl_mant;
    uint8_t channel;
} __attribute__((packed));

struct twt_setup_frame {
    uint8_t category;
    uint8_t action;
    uint8_t dialog_token;
    struct itwt_element elem;
} __attribute__((packed));

struct itwt_information {
    union {
        uint8_t info;
        struct {
            uint8_t flow_id : 3;
            uint8_t response_requested : 1;
            uint8_t next_twt_request : 1;
            uint8_t next_twt_size : 2;
            uint8_t all : 1;
        };
    };
    uint64_t next_twt;
} __attribute__((packed));

struct twt_information_frame {
    uint8_t category;
    uint8_t action;
    struct itwt_information info;
} __attribute__((packed));

struct twt_teardown_frame {
    uint8_t category;
    uint8_t action;
    uint8_t flow_id : 3;
    uint8_t : 2;
    uint8_t negotiation_type : 2;
    uint8_t teardown_all : 1;
};

struct itwt_setup_timer_param {
    struct itwt_element setup[8];
    uint8_t dialog_token[8];
    ETSTimer timer[8];
    uint16_t timeout_ms[8];
    int16_t twt_id[8];
    uint32_t state[8];
    uint8_t timer_index_bitmap;
    uint8_t pad369[3];
};

int ieee80211_timer_process(uint32_t sig, uint8_t type, void *arg);
int wifi_event_post(int32_t event_id, void *event_data, size_t event_data_size);
int ieee80211_itwt_teardown(struct ieee80211_node *ni, int flow_id);
int ieee80211_btwt_teardown(struct ieee80211_node *ni, int btwt_id);
int ieee80211_process_btwt_setup_action(struct ieee80211_node *ni, const uint8_t *frm);
void he_twt_information_resume(struct ieee80211_node *ni, uint8_t flow_id, int all, uint64_t next_twt);
void he_twt_information_suspend(struct ieee80211_node *ni, uint8_t flow_id, uint16_t all);
void pm_wake_done(void);
void pm_twt_wake_done(void);
void ieee80211_btwt_teardown_txcb(struct ieee80211_node *ni, struct esf_buf *eb);
void he_twt_teardown_post_event(uint8_t flow_id, wifi_itwt_teardown_status_t status);

extern uint32_t s_btwt_id_bitmap;
extern uint8_t g_itwt_fid;
void ieee80211_btwt_setup_txcb(struct esf_buf *eb);
void sta_reset_beacon_timeout(void);
int pm_get_sleep_type(void);
void pm_set_sleep_type(uint8_t type);
int get_suspend_sp_number(struct ieee80211_node *ni, uint8_t flow_id, uint64_t now);
void _he_twt_information_resume(struct ieee80211_node *ni, uint8_t flow_id, uint64_t target_wake_time, bool was_enabled);
void he_twt_setup_event_post(esp_err_t status, const struct itwt_element *elem, uint16_t twt_id, uint8_t reason);
void pm_twt_wake_up(void);
int ieee80211_send_action(struct ieee80211_node *ni, int category, int action, void *arg);
const char *twtsetupcmd_str(wifi_twt_setup_cmds_t cmd) __attribute__((pure));

struct esf_buf *ieee80211_getmgtframe(uint8_t **frame, int headroom, int length);

ETSTimer itwt_information_timer[FLOW_ID_ALL];
int s_itwt_dialog_tokens;
uint8_t s_itwt_flow_id_bitmap;
uint8_t s_itwt_resume_flow_id_bitmap;
uint8_t s_itwt_suspend_flow_id_bitmap;
int16_t s_itwt_id[8] = { -1, -1, -1, -1, -1, -1, -1, -1 };
int16_t s_tmp_itwt_id[8] = { -1, -1, -1, -1, -1, -1, -1, -1 };
struct itwt_setup_timer_param setup_timer_param = {
    .dialog_token = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff },
};
int itwt_setup_timeout_fn(void *arg)
{
    return ieee80211_timer_process(7, 26, arg);
}

int itwt_setup_dwell_timeout_fn(void *arg)
{
    return ieee80211_timer_process(7, 27, arg);
}

int itwt_information_timeout_fn(void *arg)
{
    return ieee80211_timer_process(7, 29, arg);
}

int itwt_probe_timeout_fn(void *arg)
{
    return ieee80211_timer_process(7, 28, arg);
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

void twt_dump_setup(const uint8_t *frame)
{
    const struct itwt_element *elem = (const void *)(frame + 3);

    printf("(TWT)Control, Negotiation Type                 :%d (%s)\n"
           "              NDP Paging Indicator             :%d\n"
           "              Responder PM Mode                :%d\n"
           "              Disabled RX TWT Information Frame:%d\n"
           "              Wake Duration Unit               :%d (%s)\n",
           elem->negotiation_type, (elem->negotiation_type & 2) ? "bTWT" : "iTWT", elem->ndp_paging,
           elem->responder_pm_mode, elem->info_frame_disabled, elem->wake_duration_unit,
           elem->wake_duration_unit ? "TU" : "256 us");

    if (!(elem->negotiation_type & 2)) {
        printf("(iTWT)Requester                                :%d (%s)\n"
               "      Setup Command                            :%d (%s)\n"
               "      Trigger                                  :%d\n"
               "      Implicit                                 :%d\n"
               "      Flow Type                                :%d (%s)\n"
               "      Flow ID                                  :%d\n"
               "      Wake Interval Exponent                   :%d\n"
               "      Protection                               :%d\n",
               elem->request, elem->request ? "TWT Requesting STA" : "TWT Responding STA or TWT scheduling AP",
               elem->setup_cmd, twtsetupcmd_str(elem->setup_cmd), elem->trigger, elem->implicit, elem->flow_type,
               elem->flow_type ? "unannounced TWT" : "announced TWT", elem->flow_id, elem->wake_invl_expn,
               elem->protection);
        printf("(iTWT)Target Wake Time                         :%llu (current TSF:%llu, delta:%lld)\n",
               elem->target_wake_time, hal_get_tsf_time(0), elem->target_wake_time - hal_get_tsf_time(0));
        printf("(iTWT)Nominal Min TWT Wake Duration            :%d\n", elem->min_wake_dura);
        printf("(iTWT)TWT Wake Interval Mantissa               :%d\n", elem->wake_invl_mant);
        printf("(iTWT)TWT Channel                              :%d\n", elem->channel);
    } else {
        WIFI_LOGW(2, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "(bTWT), %s, Request:%d, Target Wake Time:0x%x",
                  twtsetupcmd_str(elem->setup_cmd), elem->request, elem->btwt_target_wake_time);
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

int he_send_action_twt_teardown(struct ieee80211_node *ni, int category, int action, uint8_t *request)
{
    NET80211_ASSERT(13, ni, TWT_FILE, 394);
    uint8_t *frame = NULL;
    struct esf_buf *eb;

    if (ni->ni_protected_twt && ni->ni_vap == g_ic.ic_vap[WIFI_IF_STA] && g_ic.sta_pmf_enabled) {
        eb = ieee80211_get_robustmgtframe(&frame, sizeof(struct ieee80211_frame), 3, ni);
        if (!eb) {
            WIFI_LOGW(14, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "malloc size:%d fail", 3);
            return ESP_ERR_NO_MEM;
        }
        eb->txinfo->flags |= 1;
        request[0] = 23;
        request[1] = 5;
    } else {
        eb = ieee80211_getmgtframe(&frame, sizeof(struct ieee80211_frame), 3);
        if (!eb) {
            WIFI_LOGW(15, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "malloc size:%d fail", 3);
            return ESP_ERR_NO_MEM;
        }
    }
    memcpy(frame, request, 3);

    struct twt_teardown_frame *teardown = (struct twt_teardown_frame *)request;

    if (!(teardown->negotiation_type & 2)) {
        eb->txinfo->byte57 = teardown->teardown_all ? FLOW_ID_ALL : teardown->flow_id;
        eb->byte40 = 1;
    } else if (teardown->negotiation_type == 3) {
        eb->byte58 = 1;
    }
    eb->prefix_len = sizeof(struct ieee80211_frame);
    eb->payload_len = 3;
    eb->txinfo->tx_cb_bitmap |= 0x40000;
    return ht_action_output(ni, eb);
}

int ieee80211_itwt_setup(struct ieee80211_node *ni, wifi_twt_setup_config_t *config)
{
    NET80211_ASSERT(16, ni, TWT_FILE, 456);

    uint8_t flow_id = config->flow_id;
    uint32_t bitmap = s_itwt_flow_id_bitmap;

    if ((bitmap >> flow_id) & 1) {
        flow_id = __builtin_ffs(~bitmap) - 1;
        config->flow_id = flow_id;
    }
    s_tmp_itwt_id[flow_id] = config->twt_id;
    setup_timer_param.timeout_ms[flow_id] = config->timeout_time_ms;

    struct twt_setup_frame frame;

    memset(&frame, 0, sizeof(frame));
    frame.category = IEEE80211_ACTION_CAT_S1G;
    frame.action = IEEE80211_ACTION_S1G_TWT_SETUP;
    uint8_t wake_invl_expn = config->wake_invl_expn;
    int token = (s_itwt_dialog_tokens + 1) % 63;

    if (!token)
        token = 1;
    frame.dialog_token = token;
    s_itwt_dialog_tokens = frame.dialog_token;

    frame.elem.eid = IEEE80211_ELEMID_TWT;
    frame.elem.len = sizeof(frame.elem) - 2;
    frame.elem.wake_duration_unit = config->wake_duration_unit;
    frame.elem.request = 1;
    frame.elem.setup_cmd = config->setup_cmd;
    frame.elem.trigger = config->trigger;
    frame.elem.implicit = 1;
    frame.elem.flow_type = config->flow_type;
    frame.elem.flow_id = flow_id;
    frame.elem.wake_invl_expn = wake_invl_expn;

    uint64_t tsf = hal_get_tsf_time(0);

    frame.elem.target_wake_time = tsf + ni->ni_itwt_target_wake_time_offset + 2048000 - tsf % 102400;
    frame.elem.min_wake_dura = config->min_wake_dura;
    frame.elem.wake_invl_mant = config->wake_invl_mant;
    frame.elem.channel = 0;

    hal_get_tsf_time(0);

    uint8_t index = __builtin_ffs(~setup_timer_param.timer_index_bitmap) - 1;

    setup_timer_param.timer_index_bitmap |= BIT(index);
    setup_timer_param.twt_id[index] = s_tmp_itwt_id[frame.elem.flow_id];
    memcpy(&setup_timer_param.setup[index], &frame.elem, sizeof(frame.elem));
    setup_timer_param.dialog_token[index] = frame.dialog_token;
    setup_timer_param.state[index] = 0;
    g_osi_funcs_p->_timer_setfn(&setup_timer_param.timer[index], itwt_setup_timeout_fn,
                                &setup_timer_param.dialog_token[index]);

    return ieee80211_send_action(ni, IEEE80211_ACTION_CAT_S1G, IEEE80211_ACTION_S1G_TWT_SETUP, &frame);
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

int he_send_action_twt_setup(struct ieee80211_node *ni, int category, int action, uint8_t *request)
{
    NET80211_ASSERT(20, ni, TWT_FILE, 677);
    uint8_t *frame = NULL;
    struct esf_buf *eb;

    if (ni->ni_protected_twt && ni->ni_vap == g_ic.ic_vap[WIFI_IF_STA] && g_ic.sta_pmf_enabled) {
        eb = ieee80211_get_robustmgtframe(&frame, sizeof(struct ieee80211_frame), 20, ni);
        if (!eb) {
            WIFI_LOGE(21, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "malloc size:%d fail", 20);
            return ESP_ERR_NO_MEM;
        }
        eb->txinfo->flags |= 1;
        request[0] = 23;
        request[1] = 4;
    } else {
        eb = ieee80211_getmgtframe(&frame, sizeof(struct ieee80211_frame), 20);
        if (!eb) {
            WIFI_LOGE(22, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "malloc size:%d fail", 20);
            return ESP_ERR_NO_MEM;
        }
    }
    memcpy(frame, request, 20);

    const struct itwt_element *elem = (const void *)(request + 3);

    if (!(elem->negotiation_type & 2)) {
        frame += 20;
        eb->byte39 = 1;
    } else if (elem->negotiation_type == 3) {
        frame += 15;
        eb->byte57 = 1;
    }
    eb->prefix_len = sizeof(struct ieee80211_frame);
    if (eb->txinfo->flags & 1)
        eb->payload_len = frame - ((uint8_t *)eb->desc->buf + sizeof(struct ieee80211_frame) + 8);
    else
        eb->payload_len = frame - ((uint8_t *)eb->desc->buf + sizeof(struct ieee80211_frame));
    eb->txinfo->tx_cb_bitmap |= 0x80000;
    return ht_action_output(ni, eb);
}

bool is_fid_setup(uint8_t flow_id)
{
    uint32_t bitmap = s_itwt_flow_id_bitmap;

    if ((bitmap >> flow_id) & 1)
        return true;

    return false;
}

bool is_twt_fid_setup_full(void)
{
    if (s_itwt_flow_id_bitmap == 0xff)
        return true;

    return setup_timer_param.timer_index_bitmap == 0xff;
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

void he_twt_information_event_post(esp_err_t status, uint32_t flow_id_bitmap, const uint32_t *suspend_time_ms)
{
    wifi_event_sta_itwt_suspend_t evt = { 0 };

    evt.status = status;
    evt.flow_id_bitmap = flow_id_bitmap;
    if (suspend_time_ms) {
        for (int i = 0; i < FLOW_ID_ALL; i++) {
            if ((flow_id_bitmap >> i) & 1)
                evt.actual_suspend_time_ms[i] = suspend_time_ms[i];
        }
    } else {
        memset(evt.actual_suspend_time_ms, 0, sizeof(evt.actual_suspend_time_ms));
    }
    wifi_event_post(WIFI_EVENT_ITWT_SUSPEND, &evt, sizeof(evt));
}

void he_twt_information_txcb(struct esf_buf *eb)
{
    static int64_t s_suspend_ever_start_timestamp[FLOW_ID_ALL];
    struct ieee80211vap *vap;
    struct ieee80211_node *ni;
    uint8_t flow_id;
    uint16_t all;

    pm_twt_wake_done();

    if (!eb || eb->txinfo->byte19 != 1) {
        he_twt_information_event_post(eb->txinfo->byte19, 0, NULL);
        return;
    }

    vap = g_ic.ic_vap[WIFI_IF_STA];
    if (!vap || !(ni = vap->iv_bss)) {
        he_twt_information_event_post(ESP_ERR_WIFI_NOT_CONNECT, 0, NULL);
        return;
    }

    {
        uint8_t *frm = (uint8_t *)eb->desc->buf;

        if (eb->bit13)
            frm += 8;
        frm += (frm[1] & IEEE80211_FC1_PROTECTED) ? sizeof(struct ieee80211_frame) + 8 : sizeof(struct ieee80211_frame);

        const struct itwt_information *info = (const void *)(frm + 2);

        bool all_flows = info->all;

        flow_id = info->flow_id;
        all = all_flows;

        int64_t tsf = hal_get_tsf_time(0);
        uint32_t suspend_time_ms[FLOW_ID_ALL] = { 0 };
        ETSTimer *timer = &itwt_information_timer[flow_id];

        g_osi_funcs_p->_timer_disarm(timer);
        g_osi_funcs_p->_timer_done(timer);

        if (info->next_twt_size == 3) {
            struct itwt_information *arg = g_osi_funcs_p->_wifi_malloc(sizeof(*arg));

            if (!arg) {
                WIFI_LOGW(36, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "no mem\n");
                he_twt_information_event_post(ESP_ERR_NO_MEM, 0, NULL);
                return;
            }
            memcpy(arg, info, sizeof(*arg));

            int64_t next_twt = info->next_twt;
            int64_t delay_us = next_twt - tsf;
            int delay_ms = (delay_us - 15360) >> 10;

            g_osi_funcs_p->_timer_setfn(timer, itwt_information_timeout_fn, arg);
            if (delay_ms < 0)
                delay_ms = 0;
            g_osi_funcs_p->_timer_arm(timer, delay_ms, false);

            if (all_flows) {
                for (uint8_t i = 0; i < FLOW_ID_ALL; i++) {
                    if (!is_fid_setup(i))
                        continue;

                    suspend_time_ms[i] = delay_ms;
                    if (s_suspend_ever_start_timestamp[i])
                        suspend_time_ms[i] = delay_ms + ((tsf - s_suspend_ever_start_timestamp[i]) >> 10);
                }
                s_itwt_resume_flow_id_bitmap = s_itwt_flow_id_bitmap;
                s_itwt_suspend_flow_id_bitmap = 0;
                memset(s_suspend_ever_start_timestamp, 0, sizeof(s_suspend_ever_start_timestamp));
            } else {
                s_itwt_resume_flow_id_bitmap |= 1U << flow_id;
                s_itwt_suspend_flow_id_bitmap &= ~(1U << flow_id);
                suspend_time_ms[flow_id] = delay_ms;
                if (s_suspend_ever_start_timestamp[flow_id]) {
                    suspend_time_ms[flow_id] = delay_ms + ((tsf - s_suspend_ever_start_timestamp[flow_id]) >> 10);
                    s_suspend_ever_start_timestamp[flow_id] = 0;
                }
            }
            he_twt_information_event_post(ESP_OK, s_itwt_resume_flow_id_bitmap, suspend_time_ms);
        } else {
            if (!all_flows && is_fid_suspended(flow_id)) {
                WIFI_LOGE(37, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "(itwt)flow_id:%d already suspended", flow_id);
                he_twt_information_event_post(ESP_ERR_INVALID_ARG, 0, NULL);
                return;
            }

            if (all_flows) {
                s_itwt_suspend_flow_id_bitmap = s_itwt_flow_id_bitmap;
                s_itwt_resume_flow_id_bitmap = 0;
                for (uint8_t i = 0; i < FLOW_ID_ALL; i++) {
                    if (is_fid_setup(i) && !s_suspend_ever_start_timestamp[i])
                        s_suspend_ever_start_timestamp[i] = hal_get_tsf_time(0);
                }
            } else {
                s_itwt_suspend_flow_id_bitmap |= 1U << flow_id;
                s_itwt_resume_flow_id_bitmap &= ~(1U << flow_id);
                if (!s_suspend_ever_start_timestamp[flow_id])
                    s_suspend_ever_start_timestamp[flow_id] = hal_get_tsf_time(0);
            }
            he_twt_information_event_post(ESP_OK, s_itwt_suspend_flow_id_bitmap, NULL);
        }
    }
    he_twt_information_suspend(ni, flow_id, all);

}

int ieee80211_itwt_information(struct ieee80211_node *ni, uint8_t flow_id, uint8_t next_twt_size, bool all,
                               uint32_t suspend_time_ms)
{
    NET80211_ASSERT(38, ni, TWT_FILE, 1078);

    if (!s_itwt_flow_id_bitmap) {
        WIFI_LOGE(39, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19),
                  "(itwt)s_itwt_flow_id_bitmap:0x%x, no existing iTWT agreement", s_itwt_flow_id_bitmap);
        he_twt_information_event_post(ESP_ERR_INVALID_ARG, 0, NULL);
        return ESP_ERR_INVALID_ARG;
    }

    struct twt_information_frame frame = {
        .category = IEEE80211_ACTION_CAT_S1G,
        .action = IEEE80211_ACTION_S1G_TWT_INFORMATION,
        .info = {
            .flow_id = flow_id,
            .next_twt_size = next_twt_size,
            .all = all,
        },
    };
    uint64_t tsf = hal_get_tsf_time(0);

    if (next_twt_size == 3) {
        uint64_t next_twt = tsf + suspend_time_ms * 1000;

        if (!(ni->ni_hecap_word4 & BIT(22)) && !all) {
            int n = get_suspend_sp_number(ni, flow_id, next_twt);

            next_twt = ni->dword1000[flow_id] + ni->dword928[flow_id] * n;
        }

        frame.info.next_twt = next_twt;
    }

    pm_twt_wake_up();

    return ieee80211_send_action(ni, IEEE80211_ACTION_CAT_S1G, IEEE80211_ACTION_S1G_TWT_INFORMATION, &frame);
}

int he_recv_action_twt_information(struct ieee80211_node *ni, const struct ieee80211_frame *wh, const uint8_t *frm,
                                   const uint8_t *efrm)
{
    const struct itwt_information *info = (const void *)(frm + 2);
    uint8_t flow_id = info->flow_id;
    int all = info->all;
    uint64_t tsf = hal_get_tsf_time(0);
    uint32_t suspend_time_ms[FLOW_ID_ALL] = { 0 };

    if (info->next_twt_size) {
        uint64_t next_twt = 0;

        if (info->next_twt_size == 1)
            next_twt = (tsf & 0xffffffff00000000ULL) | info->next_twt;
        else if (info->next_twt_size == 2)
            next_twt = (tsf & 0xffff000000000000ULL) | info->next_twt;
        else if (info->next_twt_size == 3)
            next_twt = info->next_twt;

        if (next_twt <= tsf) {
            WIFI_LOGE(40, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(19),
                      "(itwt)flow_id:%d, unexpected next target wake time, delta:%d ms", info->info & 7,
                      (int)(info->next_twt - tsf) >> 10);
            he_twt_information_event_post(ESP_ERR_INVALID_ARG, 0, suspend_time_ms);
            return -1;
        }

        struct itwt_information *arg = g_osi_funcs_p->_wifi_malloc(sizeof(*arg));

        if (!arg) {
            WIFI_LOGE(41, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "no mem\n");
            he_twt_information_event_post(ESP_ERR_NO_MEM, 0, suspend_time_ms);
            return ESP_ERR_NO_MEM;
        }

        memcpy(arg, info, sizeof(*arg));
        arg->next_twt = next_twt;

        ETSTimer *timer = &itwt_information_timer[flow_id];

        g_osi_funcs_p->_timer_disarm(timer);
        g_osi_funcs_p->_timer_done(timer);
        g_osi_funcs_p->_timer_setfn(timer, itwt_information_timeout_fn, arg);
        g_osi_funcs_p->_timer_arm(timer, (info->next_twt - 15360 - tsf) >> 10, false);

        if (all) {
            uint32_t bitmap = s_itwt_flow_id_bitmap;
            uint32_t delta_ms = (next_twt - tsf) >> 10;

            for (uint8_t i = 0; i < FLOW_ID_ALL; i++) {
                if (!((bitmap >> i) & 1))
                    continue;

                s_itwt_resume_flow_id_bitmap |= BIT(i);
                if (ni->ni_hecap_word4 & BIT(22))
                    suspend_time_ms[i] = delta_ms;
                else
                    suspend_time_ms[i] = get_suspend_sp_number(ni, i, next_twt) * ni->dword928[i];
            }
        } else {
            s_itwt_resume_flow_id_bitmap = 1U << flow_id;
            s_itwt_suspend_flow_id_bitmap &= ~(1U << flow_id);
        }

        he_twt_information_event_post(ESP_OK, s_itwt_resume_flow_id_bitmap, suspend_time_ms);
    } else {
        if (!all && is_fid_suspended(flow_id)) {
            WIFI_LOGE(42, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "(itwt)flow_id:%d already suspended", flow_id);
            return -1;
        }

        if (all)
            s_itwt_suspend_flow_id_bitmap = s_itwt_flow_id_bitmap;
        else
            s_itwt_suspend_flow_id_bitmap |= BIT(flow_id);

        he_twt_information_event_post(ESP_OK, s_itwt_suspend_flow_id_bitmap, suspend_time_ms);
    }

    he_twt_information_suspend(ni, flow_id, all);

    return 0;
}

void itwt_setup_timeout_fn_process(void *arg)
{
    const uint8_t *token = arg;
    uint8_t bitmap = setup_timer_param.timer_index_bitmap;
    uint32_t pending = bitmap;

    while (pending) {
        int i = __builtin_ctz(pending);

        if (*token == setup_timer_param.dialog_token[i]) {
            setup_timer_param.state[i] = 0;
            setup_timer_param.timer_index_bitmap = bitmap & ~(1 << i);
            g_osi_funcs_p->_timer_done(&setup_timer_param.timer[i]);
            he_twt_setup_event_post(ESP_ERR_WIFI_TWT_SETUP_TIMEOUT, &setup_timer_param.setup[i],
                                    setup_timer_param.twt_id[i], 0);
            return;
        }

        pending &= ~(1U << i);
    }

    WIFI_LOGE(43, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19),
              "(twt) internal error, can not find twt setup timer index, should nerver reach here");
}

void itwt_stop_process(void)
{
    WIFI_LOGD(48, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "(itwt)itwt_stop_process!");
    if (itwt_probe_timer.timer_arg) {
        WIFI_LOGD(49, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "(itwt)itwt_stop_process! stop probe_timer");
        g_osi_funcs_p->_timer_disarm(&itwt_probe_timer);
        g_osi_funcs_p->_timer_done(&itwt_probe_timer);
        pm_wake_done();
    }

    for (int i = 0; i < FLOW_ID_ALL; i++) {
        if (itwt_information_timer[i].timer_arg) {
            WIFI_LOGD(50, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19),
                      "(itwt)itwt_stop_process! stop information_timer");
            g_osi_funcs_p->_timer_disarm(&itwt_information_timer[i]);
            g_osi_funcs_p->_timer_done(&itwt_information_timer[i]);
        }
        if (setup_timer_param.timer[i].timer_arg) {
            WIFI_LOGD(51, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "(itwt)itwt_stop_process! stop setup_timer");
            g_osi_funcs_p->_timer_disarm(&setup_timer_param.timer[i]);
            g_osi_funcs_p->_timer_done(&setup_timer_param.timer[i]);
        }
    }
    setup_timer_param.timer_index_bitmap = 0;
}

void itwt_information_timeout_fn_process(struct itwt_information *arg)
{
    struct ieee80211_node *ni = g_ic.ic_vap[WIFI_IF_STA]->iv_bss;

    if (!ni) {
        WIFI_LOGW(52, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "(itwt)failed to find bss, disconnect");
    } else {
        uint8_t flow_id = arg->flow_id;
        uint32_t bitmap = s_itwt_resume_flow_id_bitmap;

        if (arg->all) {
            if (bitmap)
                he_twt_information_resume(ni, flow_id, 1, arg->next_twt);
        } else if ((bitmap >> flow_id) & 1) {
            he_twt_information_resume(ni, flow_id, 0, arg->next_twt);
        }
    }

    g_osi_funcs_p->_timer_disarm(&itwt_information_timer[arg->info & 7]);
    g_osi_funcs_p->_timer_done(&itwt_information_timer[arg->info & 7]);
    g_osi_funcs_p->_free(arg);
}

void itwt_probe_timeout_fn_process(void *arg)
{
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_STA];
    struct ieee80211_node *ni = vap ? vap->iv_bss : NULL;

    if (ni && !ni->ni_itwt_probe_pending)
        return;

    uint8_t probe_arg = *(uint8_t *)arg;
    wifi_event_sta_itwt_probe_t evt = { 0 };

    NET80211_ASSERT(53, probe_arg == ni->byte993, TWT_FILE, 1467);

    ni->ni_itwt_probe_pending = 0;
    evt.reason = 18 - ni->byte993;
    evt.status = ITWT_PROBE_TIMEOUT;
    wifi_event_post(WIFI_EVENT_ITWT_PROBE, &evt, sizeof(evt));
    g_osi_funcs_p->_timer_disarm(&itwt_probe_timer);
    g_osi_funcs_p->_timer_done(&itwt_probe_timer);
    pm_wake_done();
}

int itwt_probe_rc_tx_cb(uint8_t tx_status)
{
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_STA];
    struct ieee80211_node *ni;
    int timeout_us;

    if (!vap)
        return -1;

    ni = vap->iv_bss;
    if (!ni || !ni->ni_itwt_probe_pending)
        return -1;

    g_osi_funcs_p->_timer_disarm(&itwt_probe_timer);
    g_osi_funcs_p->_timer_done(&itwt_probe_timer);

    wifi_event_sta_itwt_probe_t evt = { 0 };

    if (tx_status == 1) {
        vap = g_ic.ic_vap[WIFI_IF_STA];
        timeout_us = vap->iv_itwt_probe_timeout * 1024 - (hal_now() - vap->iv_itwt_probe_time);
        WIFI_LOGW(54, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19),
                  "(itwt)send probe request successfully, set timeout for receiving probe response to %d us",
                  timeout_us);
        if (timeout_us > 0) {
            ni->byte993 = 0;
            g_osi_funcs_p->_timer_setfn(&itwt_probe_timer, itwt_probe_timeout_fn, &ni->byte993);
            g_osi_funcs_p->_timer_arm_us(&itwt_probe_timer, timeout_us, false);

            return 0;
        }

        evt.status = ITWT_PROBE_TIMEOUT;
    } else {
        evt.reason = tx_status;
    }

    wifi_event_post(WIFI_EVENT_ITWT_PROBE, &evt, sizeof(evt));
    ni->ni_itwt_probe_pending = 0;
    pm_wake_done();

    return -1;
}

int itwt_cal_conts_miss_beacon_sp_count(uint64_t target_wake_time, uint32_t wake_duration, uint64_t wake_interval,
                                        int *ratio)
{
    uint64_t sp_end = target_wake_time + wake_duration;
    uint32_t offset = sp_end % 102400;
    int i;
    int last_hit = 0;
    int conts = 0;
    int max_conts = 0;
    int repeats = 1;

    for (i = 0; i < 0xffff; i++) {
        if (offset > wake_duration) {
            conts++;
            if (conts == max_conts)
                repeats++;
            if (conts > max_conts)
                max_conts = conts;
        } else {
            last_hit = i;
            conts = 0;
        }

        if (repeats == 10)
            break;

        sp_end += wake_interval;
        offset = sp_end % 102400;
    }

    if (!last_hit) {
        WIFI_LOGW(55, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "not hit beacon in %d sp(s)", max_conts);
    } else if (ratio) {
        if (max_conts)
            *ratio = (i + 1) / max_conts;
        else
            *ratio = 1;
    }

    return max_conts;
}

int twt_update_inactive_time_secs(struct ieee80211_node *ni, int enable, int flow_id, uint64_t target_wake_time,
                                  uint32_t wake_duration, uint64_t wake_interval)
{
    static int s_conts_miss_beacon_sp_count[FLOW_ID_ALL];
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_STA];
    uint16_t inactive_time = vap->half576;
    uint16_t sp_time;
    int ratio = 0;
    uint64_t sp_interval = wake_interval;
    int count;

    if (!inactive_time)
        inactive_time = vap->iv_inactive_time;

    if (enable) {
        count = itwt_cal_conts_miss_beacon_sp_count(target_wake_time, wake_duration, sp_interval, &ratio);
        s_conts_miss_beacon_sp_count[flow_id] = count;
    } else if (flow_id == FLOW_ID_ALL || !ni) {
        memset(s_conts_miss_beacon_sp_count, 0, sizeof(s_conts_miss_beacon_sp_count));
        count = 0;
    } else {
        s_conts_miss_beacon_sp_count[flow_id] = 0;
        count = get_max_conts_miss_beacon_sp_count(ni, s_conts_miss_beacon_sp_count, &sp_interval);
    }

    if (count > 0) {
        sp_time = (sp_interval * (count * 60)) >> 20;
        if (enable)
            inactive_time = inactive_time > sp_time ? inactive_time : sp_time;
        else
            inactive_time = g_wifi_nvs->sta_inactive_time > sp_time ? g_wifi_nvs->sta_inactive_time : sp_time;
    } else if (enable) {
        inactive_time = (sp_interval * 60) >> 20;
    } else {
        inactive_time = g_wifi_nvs->sta_inactive_time;
    }

    vap->half576 = inactive_time;
    sta_reset_beacon_timeout();
    WIFI_LOGI(17, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "%s, set twt_inactive_time_secs:%d, sp_count:%d",
              enable ? "setup" : "teardown", inactive_time, count);

    return 0;
}

void he_twt_teardown_txcb(struct esf_buf *eb)
{
    struct ieee80211_node *ni = g_ic.ic_vap[WIFI_IF_STA]->iv_bss;

    pm_twt_wake_done();

    if (!s_itwt_flow_id_bitmap && !s_btwt_id_bitmap)
        return;

    if (eb->txinfo->byte19 != 1) {
        if (eb->byte40)
            he_twt_teardown_post_event(eb->txinfo->byte57, ITWT_TEARDOWN_FAIL);
        if (eb->byte58)
            ieee80211_btwt_teardown_txcb(ni, eb);
    } else if (eb->byte40) {
        uint8_t flow_id = eb->txinfo->byte57;

        g_itwt_fid = 0;
        if (flow_id == FLOW_ID_ALL) {
            for (int i = 0; i < FLOW_ID_ALL; i++) {
                ni->dword928[i] = 0;
                ni->byte920[i] = 0;
                if (itwt_information_timer[i].timer_arg) {
                    g_osi_funcs_p->_timer_disarm(&itwt_information_timer[i]);
                    g_osi_funcs_p->_timer_done(&itwt_information_timer[i]);
                }
            }

            ni->byte908 = 0;
            ni->dword912 = 0;
            s_itwt_flow_id_bitmap = 0;
            s_itwt_suspend_flow_id_bitmap = 0;
            s_itwt_resume_flow_id_bitmap = 0;
            memset(s_itwt_id, -1, sizeof(s_itwt_id));
            memset(s_tmp_itwt_id, -1, sizeof(s_tmp_itwt_id));
        } else {
            ni->dword928[flow_id] = 0;
            ni->byte920[flow_id] = 0;
            s_itwt_flow_id_bitmap &= ~BIT(flow_id);
            s_itwt_suspend_flow_id_bitmap &= ~BIT(flow_id);
            s_itwt_resume_flow_id_bitmap &= ~BIT(flow_id);
            s_itwt_id[flow_id] = -1;
            s_tmp_itwt_id[flow_id] = -1;
            if (itwt_information_timer[flow_id].timer_arg) {
                g_osi_funcs_p->_timer_disarm(&itwt_information_timer[flow_id]);
                g_osi_funcs_p->_timer_done(&itwt_information_timer[eb->txinfo->byte57]);
            }

            flow_id = eb->txinfo->byte57;
            if (s_itwt_flow_id_bitmap) {
                if (ni->dword912 == ni->dword928[flow_id]) {
                    for (uint8_t i = 0; i < FLOW_ID_ALL; i++) {
                        if (i == flow_id)
                            continue;

                        ni->dword912 = ni->dword912 > ni->dword928[i] ? ni->dword912 : ni->dword928[i];
                    }
                }
            } else {
                ni->byte908 = 0;
                ni->dword912 = 0;
            }
        }

        he_twt_teardown_post_event(eb->txinfo->byte57, ITWT_TEARDOWN_SUCCESS);
        twt_update_inactive_time_secs(ni, 0, eb->txinfo->byte57, 0, 0, 0);
    } else if (eb->byte58) {
        ieee80211_btwt_teardown_txcb(ni, eb);
    }
}

void ieee80211_twt_teardown_all(void)
{
    struct ieee80211_node *ni = g_ic.ic_vap[WIFI_IF_STA]->iv_bss;

    if (ni) {
        ieee80211_itwt_teardown(ni, FLOW_ID_ALL);
        ieee80211_btwt_teardown(ni, BTWT_ID_ALL);
    }
}

void he_twt_teardown_post_event(uint8_t flow_id, wifi_itwt_teardown_status_t status)
{
    if (status == ITWT_TEARDOWN_SUCCESS) {
        struct pm_twt_start_flow flow = { .type = TWT_TYPE_INDIVIDUAL, .flow_id = flow_id };

        pm_start_twt(0, &flow, 0, UINT32_MAX, -1, 0, status);
    }

    wifi_event_sta_itwt_teardown_t evt = { 0 };

    evt.flow_id = flow_id;
    evt.status = status;
    wifi_event_post(WIFI_EVENT_ITWT_TEARDOWN, &evt, sizeof(evt));
}

void ieee80211_close_all_twt_sessions(void)
{
    struct ieee80211_node *ni = g_ic.ic_vap[WIFI_IF_STA]->iv_bss;

    s_itwt_flow_id_bitmap = 0;
    s_itwt_suspend_flow_id_bitmap = 0;
    s_itwt_resume_flow_id_bitmap = 0;
    s_btwt_id_bitmap = 0;
    memset(s_itwt_id, -1, sizeof(s_itwt_id));
    memset(s_tmp_itwt_id, -1, sizeof(s_tmp_itwt_id));

    struct pm_twt_start_flow flow = { .type = TWT_TYPE_INDIVIDUAL, .flow_id = FLOW_ID_ALL };

    pm_start_twt(0, &flow, 0, UINT32_MAX, -1, 0, 1);
    flow.flow_id = BTWT_ID_ALL;
    flow.type = TWT_TYPE_BROADCAST;
    pm_start_twt(0, &flow, 0, UINT32_MAX, -1, 0, 1);
    twt_update_inactive_time_secs(ni, 0, FLOW_ID_ALL, 0, 0, 0);
}

void itwt_setup_dwell_timeout_fn_process(const uint8_t *dialog_token)
{
    struct ieee80211_node *ni = g_ic.ic_vap[WIFI_IF_STA]->iv_bss;

    if (!dialog_token || !ni)
        return;

    uint32_t pending = setup_timer_param.timer_index_bitmap;
    const struct itwt_element *elem;
    int i;

    while (pending) {
        i = __builtin_ctz(pending);

        if (*dialog_token == setup_timer_param.dialog_token[i])
            goto found;

        pending &= ~(1U << i);
    }

    WIFI_LOGE(44, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19),
              "(twt) internal error, can not find twt setup timer index, should nerver reach here");
    return;

found:
    elem = &setup_timer_param.setup[i];

    setup_timer_param.state[i] = 0;
    ni->byte1112 = elem->info_frame_disabled;

    uint8_t flow_id = elem->flow_id;
    uint8_t min_wake_dura = elem->min_wake_dura;

    g_itwt_fid = flow_id;
    uint8_t wake_duration_unit = elem->wake_duration_unit;
    uint8_t wake_invl_expn = elem->wake_invl_expn;
    uint8_t trigger = elem->trigger;
    uint8_t flow_type = elem->flow_type;
    uint16_t wake_invl_mant = elem->wake_invl_mant;

    s_itwt_id[flow_id] = setup_timer_param.twt_id[i];
    s_itwt_flow_id_bitmap |= 1U << flow_id;

    int was_enabled = pm_get_sleep_type() != 0;

    he_twt_setup_event_post(1, elem, s_itwt_id[flow_id], 0);
    if (!was_enabled)
        pm_set_sleep_type(1);

    uint32_t wake_duration = min_wake_dura << (wake_duration_unit ? 10 : 8);
    int64_t wake_interval = wake_invl_mant << wake_invl_expn;
    struct pm_twt_start_flow flow = {
        .type = TWT_TYPE_INDIVIDUAL,
        .flow_id = flow_id,
        .trigger = trigger,
        .flow_type = flow_type,
    };

    pm_start_twt(1, &flow, elem->target_wake_time, wake_duration, wake_interval, was_enabled, 0);
    twt_update_inactive_time_secs(ni, 1, flow_id, elem->target_wake_time, wake_duration, wake_interval);

    ni->byte920[flow_id] = 1;
    ni->dword928[flow_id] = wake_interval;
    ni->dword1000[flow_id] = elem->target_wake_time;
    ni->ni_itwt_wake_duration[flow_id] = wake_duration;
    ni->ni_itwt_flow_type[flow_id] = flow_type;
    ni->ni_itwt_trigger[flow_id] = trigger;
    ni->byte908 = 1;
    ni->dword912 = (int64_t)ni->dword912 > wake_interval ? ni->dword912 : wake_interval;

    g_osi_funcs_p->_timer_done(&setup_timer_param.timer[i]);
    setup_timer_param.timer_index_bitmap &= ~(1 << i);
}

int he_send_action_twt_information(struct ieee80211_node *ni, int category, int action, uint8_t *request)
{
    NET80211_ASSERT(45, ni, TWT_FILE, 1354);
    uint8_t *frame = NULL;
    int length = request[2] & 0x60 ? 11 : 3;
    struct esf_buf *eb;

    if (ni->ni_protected_twt && ni->ni_vap == g_ic.ic_vap[WIFI_IF_STA] && g_ic.sta_pmf_enabled) {
        eb = ieee80211_get_robustmgtframe(&frame, sizeof(struct ieee80211_frame), length, ni);
        if (!eb) {
            WIFI_LOGE(46, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "malloc size:%d fail", length);
            goto allocation_failed;
        }
        eb->txinfo->flags |= 1;
        request[0] = 23;
        request[1] = 6;
    } else {
        eb = ieee80211_getmgtframe(&frame, sizeof(struct ieee80211_frame), length);
        if (!eb) {
            WIFI_LOGE(47, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "malloc size:%d fail", length);
            goto allocation_failed;
        }
    }
    memcpy(frame, request, length);
    eb->prefix_len = sizeof(struct ieee80211_frame);
    *(uint8_t *)&eb->half56 = 1;
    eb->payload_len = length;
    eb->txinfo->tx_cb_bitmap |= 0x100000;
    return ht_action_output(ni, eb);

allocation_failed:
    he_twt_information_event_post(ESP_ERR_NO_MEM, 0, NULL);
    return ESP_ERR_NO_MEM;
}

void twt_dump_teardown(const uint8_t *frame, const char *label)
{
    WIFI_LOGW(3, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "(TWT)%s", label);
    WIFI_LOGW(4, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "(TWT)Category         :%d", frame[0]);
    WIFI_LOGW(5, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "(TWT)Action           :%d", frame[1]);
    unsigned negotiation_type = (frame[2] >> 5) & 3;

    if (!(negotiation_type & 2)) {
        WIFI_LOGW(6, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "(TWT)Negotiation Type :%d", negotiation_type);
        WIFI_LOGW(7, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "(TWT)Teardown All TWT :%d", frame[2] >> 7);
        WIFI_LOGW(8, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "(TWT)Flow ID          :%d", frame[2] & 7);
    } else {
        WIFI_LOGW(9, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "(TWT)Negotiation Type :%d", negotiation_type);
        WIFI_LOGW(10, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "(TWT)Teardown All TWT :%d", frame[2] >> 7);
        WIFI_LOGW(11, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "(TWT)Flow ID          :%d", frame[2] & 31);
    }
}

int ieee80211_itwt_teardown(struct ieee80211_node *ni, int flow_id)
{
    uint32_t bitmap;

    NET80211_ASSERT(12, ni, TWT_FILE, 215);

    bitmap = s_itwt_flow_id_bitmap;
    if (flow_id == FLOW_ID_ALL) {
        if (!bitmap)
            return ESP_OK;
    } else if (!((bitmap >> flow_id) & 1)) {
        return ESP_ERR_INVALID_ARG;
    }

    struct twt_teardown_frame frame = {
        .category = IEEE80211_ACTION_CAT_S1G,
        .action = IEEE80211_ACTION_S1G_TWT_TEARDOWN,
    };

    if (flow_id == FLOW_ID_ALL)
        frame.teardown_all = 1;
    else
        frame.flow_id = flow_id;

    pm_twt_wake_up();

    return ieee80211_send_action(ni, IEEE80211_ACTION_CAT_S1G, IEEE80211_ACTION_S1G_TWT_TEARDOWN, &frame);
}

void twt_dump_information(const uint8_t *frame, const char *label)
{
    const struct itwt_information *information = (const void *)(frame + 2);

    WIFI_LOGW(25, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "(TWT)%s", label);
    WIFI_LOGW(26, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "(TWT)Category               :%d", frame[0]);
    WIFI_LOGW(27, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "(TWT)Action                 :%d", frame[1]);
    WIFI_LOGW(28, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "(TWT)Flow ID                :%d", frame[2] & 7);
    WIFI_LOGW(29, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "(TWT)Response Requested     :%d", (frame[2] >> 3) & 1);
    WIFI_LOGW(30, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "(TWT)Next TWT Request       :%d", (frame[2] >> 4) & 1);
    WIFI_LOGW(31, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "(TWT)Next TWT Subfield Size :%d", (frame[2] >> 5) & 3);
    WIFI_LOGW(32, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "(TWT)All TWT :               %d", frame[2] >> 7);
    WIFI_LOGW(33, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "(TWT)Next TWT               :%llu", information->next_twt);
}

int get_suspend_sp_number(struct ieee80211_node *ni, uint8_t flow_id, uint64_t now)
{
    uint64_t elapsed = now - ni->dword1000[flow_id];
    uint64_t n = elapsed / ni->dword928[flow_id];

    if (elapsed % ni->dword928[flow_id] == 0)
        return n;

    return n + 1;
}

void he_twt_information_suspend(struct ieee80211_node *ni, uint8_t flow_id, uint16_t all)
{
    if (all) {
        ni->byte908 = 0;
        ni->dword912 = 0;
        flow_id = FLOW_ID_ALL;
    } else if (s_itwt_flow_id_bitmap) {
        if (ni->dword912 == ni->dword928[flow_id]) {
            for (uint8_t i = 0; i < FLOW_ID_ALL; i++) {
                if (i == flow_id)
                    continue;

                ni->dword912 = ni->dword912 > ni->dword928[i] ? ni->dword912 : ni->dword928[i];
            }
        }
    } else {
        NET80211_ASSERT(34, 0, TWT_FILE, 871);
    }

    struct pm_twt_start_flow flow = { .type = TWT_TYPE_INDIVIDUAL, .flow_id = flow_id };

    pm_start_twt(0, &flow, 0, UINT32_MAX, -1, 0, 2);
}

void _he_twt_information_resume(struct ieee80211_node *ni, uint8_t flow_id, uint64_t target_wake_time, bool was_enabled)
{
    struct pm_twt_start_flow flow = {
        .type = TWT_TYPE_INDIVIDUAL,
        .flow_id = flow_id,
        .trigger = ni->ni_itwt_trigger[flow_id],
        .flow_type = ni->ni_itwt_flow_type[flow_id],
    };

    pm_start_twt(1, &flow, target_wake_time, ni->ni_itwt_wake_duration[flow_id], ni->dword928[flow_id], was_enabled, 3);
    ni->byte908 = 1;
    ni->dword912 = ni->dword912 > ni->dword928[flow_id] ? ni->dword912 : ni->dword928[flow_id];
}

void he_twt_information_resume(struct ieee80211_node *ni, uint8_t flow_id, int all, uint64_t next_twt)
{
    bool was_enabled = pm_get_sleep_type() != 0;

    if (!was_enabled)
        pm_set_sleep_type(1);

    WIFI_LOGW(35, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "(itwt)suspend_fid_bitmap:0x%x, resume_fid_bitmap:0x%x",
              s_itwt_suspend_flow_id_bitmap, s_itwt_resume_flow_id_bitmap);

    if (all) {
        for (uint8_t i = 0; i < FLOW_ID_ALL; i++) {
            if (is_fid_resumed(i)) {
                int n = get_suspend_sp_number(ni, i, next_twt);

                _he_twt_information_resume(ni, i, ni->dword1000[i] + ni->dword928[i] * n, was_enabled);
            }
        }

        s_itwt_suspend_flow_id_bitmap = 0;
        s_itwt_resume_flow_id_bitmap = 0;
    } else {
        s_itwt_suspend_flow_id_bitmap &= ~BIT(flow_id);
        s_itwt_resume_flow_id_bitmap &= ~BIT(flow_id);
        _he_twt_information_resume(ni, flow_id, next_twt, was_enabled);
    }
}

void he_twt_setup_event_post(esp_err_t status, const struct itwt_element *elem, uint16_t twt_id, uint8_t reason)
{
    wifi_event_sta_itwt_setup_t evt = { 0 };

    evt.config.twt_id = twt_id;
    evt.config.flow_id = elem->flow_id;
    evt.config.trigger = elem->trigger;
    evt.config.flow_type = elem->flow_type;
    evt.config.setup_cmd = elem->setup_cmd;
    evt.config.min_wake_dura = elem->min_wake_dura;
    evt.config.wake_invl_expn = elem->wake_invl_expn;
    evt.config.wake_duration_unit = elem->wake_duration_unit;
    evt.config.wake_invl_mant = elem->wake_invl_mant;
    evt.status = status;
    evt.reason = reason;
    evt.target_wake_time = elem->target_wake_time;

    wifi_event_post(WIFI_EVENT_ITWT_SETUP, &evt, sizeof(evt));
}

int he_recv_action_twt_setup(struct ieee80211_node *ni, const struct ieee80211_frame *wh, const uint8_t *frm,
                             const uint8_t *efrm)
{
    const struct twt_setup_frame *frame = (const void *)frm;

    if (frame->elem.negotiation_type == 3)
        return ieee80211_process_btwt_setup_action(ni, frm);

    uint32_t bitmap = setup_timer_param.timer_index_bitmap;
    ETSTimer *timer;
    uint32_t mask;
    int i;

    for (i = 0; i < 8; i++) {
        if (((bitmap >> i) & 1) && frame->dialog_token == setup_timer_param.dialog_token[i])
            goto found;
    }

    return -1;

found:
    timer = &setup_timer_param.timer[i];
    mask = BIT(i);

    g_osi_funcs_p->_timer_disarm(timer);
    g_osi_funcs_p->_timer_done(timer);
    setup_timer_param.timer_index_bitmap &= ~mask;

    if (frame->elem.setup_cmd != TWT_ACCEPT) {
        he_twt_setup_event_post(ESP_ERR_WIFI_TWT_SETUP_REJECT, &frame->elem, setup_timer_param.twt_id[i], 0);
        WIFI_LOGW(18, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), "(itwt)rx response, unexpected setup command:%d(%s)",
                  frame->elem.setup_cmd, twtsetupcmd_str(frame->elem.setup_cmd));
        return -1;
    }

    int wake_duration = frame->elem.min_wake_dura << (frame->elem.wake_duration_unit ? 10 : 8);
    uint64_t wake_interval = (uint64_t)frame->elem.wake_invl_mant * (1 << frame->elem.wake_invl_expn);

    if (wake_interval < wake_duration) {
        WIFI_LOGE(19, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1),
                  "(itwt)recv invalid iTWT parameters SP: %lld < WD: %d", wake_interval, wake_duration);
        s_itwt_flow_id_bitmap |= BIT(frame->elem.flow_id);
        he_twt_setup_event_post(ESP_ERR_INVALID_ARG, &frame->elem, setup_timer_param.twt_id[i], 0);
        return -1;
    }

    uint64_t tsf = hal_get_tsf_time(0);

    setup_timer_param.timer_index_bitmap |= mask;
    setup_timer_param.state[i] = 2;
    memcpy(&setup_timer_param.setup[i], &frame->elem, sizeof(frame->elem));
    g_osi_funcs_p->_timer_setfn(timer, itwt_setup_dwell_timeout_fn, &setup_timer_param.dialog_token[i]);

    uint64_t delay = (frame->elem.target_wake_time - tsf) / 2;

    g_osi_funcs_p->_timer_arm_us(timer, delay > 20000 ? 20000 : delay, false);
    return 0;
}

void he_twt_setup_txcb(struct esf_buf *eb)
{
    uint8_t *frm;
    uint8_t bitmap;
    int8_t index = -1;

    if (!eb->byte57) {
        frm = (uint8_t *)eb->desc->buf;
        if (eb->bit13)
            frm += 8;
        frm += (frm[1] & IEEE80211_FC1_PROTECTED) ? sizeof(struct ieee80211_frame) + 8 : sizeof(struct ieee80211_frame);

        const struct itwt_element *elem = (const void *)(frm + 3);

        bitmap = setup_timer_param.timer_index_bitmap;
        while (bitmap) {
            int i = __builtin_ctz(bitmap);

            if (frm[2] == setup_timer_param.dialog_token[i])
                index = i;
            bitmap &= ~BIT(i);
        }

        if (index == -1 || setup_timer_param.state[index]) {
            if (index != -1)
                WIFI_LOGW(23, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19),
                          "(twt) already received twt response, setup timer state: %d, no need to enable setup "
                          "timer, just return.",
                          setup_timer_param.state[index]);
            s_tmp_itwt_id[elem->flow_id] = -1;
            return;
        }

        uint8_t flow_id = elem->flow_id;

        if (eb->txinfo->byte19 != 1) {
            g_osi_funcs_p->_timer_done(&setup_timer_param.timer[index]);
            setup_timer_param.timer_index_bitmap &= ~BIT(index);
            he_twt_setup_event_post(ESP_ERR_WIFI_TWT_SETUP_TXFAIL, elem, s_tmp_itwt_id[flow_id], eb->txinfo->byte19);
        } else {
            setup_timer_param.state[index] = 1;
            g_osi_funcs_p->_timer_arm(&setup_timer_param.timer[index], setup_timer_param.timeout_ms[flow_id], false);
        }

        s_tmp_itwt_id[elem->flow_id] = -1;
    } else {
        ieee80211_btwt_setup_txcb(eb);
    }
}

bool is_twt_id_exist(uint16_t twt_id)
{
    uint32_t bitmap = setup_timer_param.timer_index_bitmap;

    for (uint32_t i = 0; i < FLOW_ID_ALL; i++) {
        if ((((bitmap >> i) & 1) && setup_timer_param.twt_id[i] == twt_id) ||
            s_tmp_itwt_id[i] == twt_id || s_itwt_id[i] == twt_id) {
            WIFI_LOGW(24, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19),
                      "is_twt_id_exist id %d, setup_timer_param.timer_index_bitmap: %d, "
                      "setup_timer_param.twt_id[i]:%d, s_tmp_itwt_id:%d, s_itwt_id:%d",
                      i, setup_timer_param.timer_index_bitmap, setup_timer_param.twt_id[i], s_tmp_itwt_id[i], s_itwt_id[i]);
            return true;
        }
    }

    return false;
}
