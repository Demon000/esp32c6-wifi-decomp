#include <stdbool.h>
#include <stdint.h>

#include "esp_wifi_he_types.h"

#include "pm_types.h"
#include "pp_api.h"
#include "pp_types.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"
#include "wifi_osi.h"
#include "wifi_pwr_reg.h"

#define PM_LOG_SUBMODULE WIFI_LOG_SUBMODULE(12)

#define PM_TWT_NUM 2
#define PM_TWT_FLOW_NUM 32
#define PM_ITWT_AC_NUM 4

/* The TSF timer events of the two TWT instances, and the events that end a
 * service period. */
#define PM_TWT_TIMER_EVENTS 0x000000f0
#define PM_TWT_SLEEP_EVENTS 0x18000000
#define PM_TWT_SLEEP_EVENT_INDEX_S 28

#define PM_TIMER_TWT_KEEP_ALIVE 12

enum twt_action {
    TWT_ACTION_SETUP,
    TWT_ACTION_TEARDOWN,
    TWT_ACTION_SUSPEND,
    TWT_ACTION_RESUME,
};

/* The next target wake time and the TSF timer of each TWT instance. */
struct pm_twt_timers {
    uint64_t target[PM_TWT_NUM];
    uint8_t byte16[PM_TWT_NUM];
    uint8_t timer[PM_TWT_NUM];
    bool waking;
    bool keep_alive_timer_enabled;
};

void pm_wake_up(void);
void pm_wake_done(void);
bool pm_is_sleeping(void);
bool pm_is_twt_sleeping(void);
void pm_clear_wakeup_signal(void);
void pm_send_nullfunc(bool sleep);
void pp_timer_process(uint32_t event, void *arg);
bool pp_check_pending_data(void);
uint32_t hal_he_get_rx_trigger_cnt(void);
void hal_tsf_timer_set_target(uint32_t timer, uint32_t lo, uint32_t hi);
void hal_enable_tsf_timer(uint32_t timer);
int pm_twt_set_target_tsf(int index);
int pm_twt_set_target_wdev_time(int index);
void hal_disable_tsf_timer_wakeup(uint32_t timer);
void hal_disable_tsf_timer(uint32_t timer);
void hal_clr_itwt_pti(uint32_t timer);
void hal_enable_sta_btwt_tsf(bool enable);
void hal_mac_tsf_set_time(uint32_t n, uint64_t tsf);
void hal_disable_sta_tbtt(void);
void hal_enable_tsf_timer_wakeup(uint32_t timer);
void hal_set_itwt_pti(uint8_t enable, uint32_t pti);
void pm_mac_try_enable_modem_state(struct pm *pm);
bool pm_is_dream(void);
void pm_update_at_next_beacon(void);
bool pm_is_waked(void);
void pm_dream(void);
void pm_twt_set_state(uint8_t state);
void ppProcessWaitingQueue(void);
int tsf_hal_set_tbtt_soc_wakeup_enable(uint32_t tsf);
void pm_update_next_tbtt(uint32_t arg, uint64_t *tsf, const uint8_t *tim);
void pm_set_sleep_type(int type);
void pm_tbtt_process(int *twt_index);

bool g_is_pm_show;
static bool s_legacy_ps_started;
static bool s_pm_twt_already_stopped;
static uint32_t s_twt_id_bitmap[PM_TWT_NUM];
static uint32_t s_twt_suspend_id_bitmap[PM_TWT_NUM];
uint32_t g_pm_on_tbtt_us = 300;
struct pm_twt_timers g_pm_twt = {
    .byte16 = { 0, 1 },
    .timer = { 0, 3 },
};

static IRAM_SECTION(2) uint8_t pm_twt_choose_target_time(int index, bool wake)
{
    uint32_t time_index = !wake;
    uint8_t limit = !index ? 8 : PM_TWT_FLOW_NUM;
    struct pm_twt *twt = &g_pm.twt[index];
    uint32_t bitmap;
    uint8_t selected;
    uint64_t target;
    uint8_t i;

    if (wake) {
        bitmap = twt->word12;
        twt->flow_bitmap = 0;
    } else {
        bitmap = twt->awake_bitmap;
        twt->word0 = 0;
    }

    hal_get_tsf_time(0);
    target = UINT64_MAX;
    selected = 0;
    i = 0;
    do {
        if ((bitmap >> i) & 1) {
            uint64_t time = twt->flows[i]->time[time_index];

            if (time < target) {
                target = time;
                selected = i;
            }
        }
    } while (++i < limit);

    target += 500;
    i = 0;
    do {
        if (((bitmap >> i) & 1) && twt->flows[i]->time[time_index] < target) {
            if (wake)
                twt->flow_bitmap |= 1u << i;
            else
                twt->word0 |= 1u << i;
        }
    } while (++i < limit);

    return selected;
}

void pm_twt_set_config(const wifi_twt_config_t *config)
{
    g_pm_cfg.twt_post_wakeup_event = config->post_wakeup_event;
    g_pm_cfg.twt_enable_keep_alive = config->twt_enable_keep_alive;
}

void pm_tx_done_itwt_process(struct esf_buf *eb, int status)
{
    uint32_t ac = eb->txinfo->lmac_ac;
    int seqno = eb->seqno;

    if (status)
        return;
    if (g_pm.itwt_seqno[ac] == -1 || seqno < g_pm.itwt_seqno[ac])
        return;
    if (!g_pm.itwt_count[ac])
        return;

    if (--g_pm.itwt_count[ac] == 0)
        g_pm.itwt_pending[ac] = false;
}

bool pm_tx_done_itwt_is_idle(void)
{
    for (int ac = 0; ac < PM_ITWT_AC_NUM; ac++) {
        if (g_pm.itwt_pending[ac])
            return false;
    }

    return true;
}

bool pm_is_twt_awake(void)
{
    if (g_pm.byte450 && g_pm.twt[0].awake_bitmap)
        return true;
    if (!g_pm.byte740)
        return false;

    return g_pm.twt[1].awake_bitmap != 0;
}

WIFI_SLP_IRAM_SECTION(3) bool pm_is_twt_start(void)
{
    if (g_pm.byte450)
        return true;

    return g_pm.byte740;
}

const char *twt_action_str(uint32_t action)
{
    switch (action) {
    case TWT_ACTION_SETUP:
        return "setup";
    case TWT_ACTION_TEARDOWN:
        return "teardown";
    case TWT_ACTION_SUSPEND:
        return "suspend";
    case TWT_ACTION_RESUME:
        return "resume";
    default:
        return "unknown";
    }
}

void pm_show(void)
{
    if (g_is_pm_show)
        pm_is_sleeping();
}

bool pm_is_twt_send_null(void)
{
    bool send;

    if (!g_pm.byte450 && !g_pm.byte740)
        return true;

    send = g_pm.byte692;
    if (!send)
        send = g_pm.byte694;
    if (!send)
        send = g_pm.byte693;

    return send;
}

WIFI_IRAM_SECTION(4) int pm_twt_set_target_tsf(int index)
{
    int64_t tsf = hal_get_tsf_time(0);
    struct pm_twt *twt = &g_pm.twt[index];
    uint32_t bitmap = twt->word12;

    while (bitmap) {
        int flow_id = __builtin_ctz(bitmap);
        struct pm_twt_flow *flow = twt->flows[flow_id];
        uint32_t bit = 1u << flow_id;

        if (flow->target_wake_time < tsf + 500) {
            twt->awake_bitmap |= bit;
            flow->wake_end = flow->target_wake_time + flow->wake_duration;
            flow->target_wake_time += flow->wake_interval;
        }
        bitmap &= ~bit;
    }

    uint8_t selected = pm_twt_choose_target_time(index, true);

    twt->byte144 = selected;

    uint64_t target = twt->flows[selected]->target_wake_time - g_pm.word732;
    uint64_t now;

    now = hal_get_tsf_time(0);
    if ((target & 0x7ffffffffULL) < (now & 0x7ffffffffULL)) {
        hal_tsf_timer_set_target(g_pm_twt.timer[index], UINT32_MAX, 7);
        g_pm_twt.target[index] = target;
    } else {
        hal_tsf_timer_set_target(g_pm_twt.timer[index], target, target >> 32);
        g_pm_twt.target[index] = 0;
    }
    hal_enable_tsf_timer(g_pm_twt.timer[index]);

    return 0;
}

void pm_stop_twt(int index)
{
    uint64_t tsf;

    hal_disable_tsf_timer_wakeup(g_pm_twt.timer[index]);
    hal_disable_tsf_timer(g_pm_twt.timer[index]);
    hal_clr_itwt_pti(g_pm_twt.timer[index]);
    hal_wdev_timer_target_enable(g_pm_twt.byte16[index], false);
    g_pm.twt[index].awake_bitmap = 0;
    if (!index) {
        g_pm.byte451 = 0;
    } else {
        g_pm.byte741 = false;
        hal_enable_sta_btwt_tsf(false);
    }

    if (pm_is_twt_start())
        return;

    if (g_pm.byte1040) {
        g_pm.byte1040 = 0;
        return;
    }

    if (s_pm_twt_already_stopped)
        return;

    s_pm_twt_already_stopped = true;
    g_pm.byte695 = 0;
    g_pm.byte696 = 0;
    if (s_legacy_ps_started) {
        s_legacy_ps_started = false;
        g_pm.sending_wake_null = false;
        g_pm.sending_sleep_null = false;
        pm_update_at_next_beacon();
        tsf = hal_get_tsf_time(0);
        if (!pm_is_waked()) {
            pm_dream();
            pm_twt_set_state(0);
            ppProcessWaitingQueue();
        }
        g_pm.modem_state = 0;
        tsf_hal_set_tbtt_soc_wakeup_enable(g_pm.tsf);
        pm_update_next_tbtt(0, &tsf, NULL);
    } else {
        pm_set_sleep_type(WIFI_PS_NONE);
    }
}

int pm_start_twt(int enable, const struct pm_twt_start_flow *flow, uint64_t target_wake_time,
                 uint32_t wake_duration, int64_t wake_interval, bool was_enabled, int action)
{
    uint32_t btwt_bitmap;
    struct pm_twt_flow *twt_flow;
    uint32_t flow_id;
    uint32_t bitmap;
    int id;
    uint64_t start;
    int64_t tsf;
    uint8_t trigger;
    uint8_t flow_type;
    int index;
    bool wake_null;
    bool sleep_null;

    if (!g_pm.byte14)
        return -1;

    index = flow->type;
    trigger = flow->trigger;
    flow_type = flow->flow_type;
    flow_id = flow->flow_id;
    btwt_bitmap = g_pm.twt[1].word12;

    if (enable) {
        tsf = hal_get_tsf_time(0);
        while (target_wake_time < tsf + 15360)
            target_wake_time += wake_interval;

        if (action == TWT_ACTION_SETUP) {
            s_twt_id_bitmap[index] |= BIT(flow_id);
        } else if (action == TWT_ACTION_RESUME) {
            if (!((s_twt_suspend_id_bitmap[index] >> flow_id) & 1)) {
                WIFI_LOGW(5, WIFI_LOG_MODULE_6, PM_LOG_SUBMODULE,
                          "(twt)twt_id_bitmap:%d, id:%d, bitmap:0x%x, not suspended, no need to resume",
                          s_twt_id_bitmap, flow_id, g_pm.twt[index].word12);
                return ESP_ERR_INVALID_ARG;
            }
            s_twt_suspend_id_bitmap[index] &= ~BIT(flow_id);
        }

        g_pm.twt[index].flows[flow_id] = g_osi_funcs_p->_wifi_malloc(sizeof(struct pm_twt_flow));
        if (!g_pm.twt[index].flows[flow_id]) {
            WIFI_LOGE(6, WIFI_LOG_MODULE_WIFI, PM_LOG_SUBMODULE, "no mem\n");
            return ESP_ERR_INVALID_ARG;
        }

        if (!index) {
            g_pm.byte450 = true;
        } else {
            g_pm.byte740 = true;
            if (!btwt_bitmap) {
                tsf = hal_get_tsf_time(0);
                hal_enable_sta_btwt_tsf(true);
                hal_mac_tsf_set_time(2, tsf);
            }
        }
        s_pm_twt_already_stopped = false;
        if (!g_pm.twt[0].word12 && !g_pm.twt[1].word12) {
            s_legacy_ps_started = was_enabled;
            pm_enable_keep_alive_timer();
        }
        g_pm.twt[index].word12 |= BIT(flow_id);
        g_pm.word732 = g_pm_cfg.word80 + 100 + (g_pm_cfg.modem_state_enable ? 0 : 140);
        g_pm.word736 = tsf;
    } else {
        if (!g_pm.byte450 && !g_pm.byte740 && !s_twt_suspend_id_bitmap[index])
            return 0;

        if ((index == 0 && flow_id == 8) || (index == 1 && flow_id == 32)) {
            if (action == TWT_ACTION_TEARDOWN) {
                s_twt_id_bitmap[index] = 0;
                s_twt_suspend_id_bitmap[index] = 0;
            } else if (action == TWT_ACTION_SUSPEND) {
                s_twt_suspend_id_bitmap[index] = s_twt_id_bitmap[index];
            }
            for (bitmap = g_pm.twt[index].word12; bitmap; bitmap &= ~BIT(id)) {
                id = __builtin_ctz(bitmap);
                if (g_pm.twt[index].flows[id]) {
                    g_osi_funcs_p->_free(g_pm.twt[index].flows[id]);
                    g_pm.twt[index].flows[id] = NULL;
                }
            }
            g_pm.twt[index].word12 = 0;
            g_pm.twt[index].awake_bitmap = 0;
            g_pm.twt[index].flow_bitmap = 0;
            g_pm.twt[index].word0 = 0;
            if (!index)
                g_pm.byte450 = false;
            else
                g_pm.byte740 = false;
        } else {
            if (action == TWT_ACTION_TEARDOWN) {
                s_twt_id_bitmap[index] &= ~BIT(flow_id);
                s_twt_suspend_id_bitmap[index] &= ~BIT(flow_id);
            } else if (action == TWT_ACTION_SUSPEND) {
                if ((s_twt_suspend_id_bitmap[index] >> flow_id) & 1)
                    return 0;
                s_twt_suspend_id_bitmap[index] |= BIT(flow_id);
            }
            g_pm.twt[index].word12 &= ~BIT(flow_id);
            g_pm.twt[index].awake_bitmap &= ~BIT(flow_id);
            g_pm.twt[index].flow_bitmap &= ~BIT(flow_id);
            g_pm.twt[index].word0 &= ~BIT(flow_id);
            if (s_twt_id_bitmap[index] && (s_twt_id_bitmap[index] & ~s_twt_suspend_id_bitmap[index])) {
                if (!index)
                    g_pm.byte450 = true;
                else
                    g_pm.byte740 = true;
            } else {
                if (!index)
                    g_pm.byte450 = false;
                else
                    g_pm.byte740 = false;
            }
            if (g_pm.twt[index].flows[flow_id]) {
                g_osi_funcs_p->_free(g_pm.twt[index].flows[flow_id]);
                g_pm.twt[index].flows[flow_id] = NULL;
            }
        }
    }

    if (!index)
        g_pm.byte451 = !g_pm.byte450;
    else
        g_pm.byte741 = !g_pm.byte740;

    if (!enable) {
        if ((!index && g_pm.byte451) || (index == 1 && g_pm.byte741))
            pm_stop_twt(index);
        return 0;
    }

    hal_disable_sta_tbtt();
    tsf = hal_get_tsf_time(0);
    start = target_wake_time - g_pm.word732;
    twt_flow = g_pm.twt[index].flows[flow_id];
    twt_flow->byte0 = trigger;
    twt_flow->wake_duration = wake_duration;
    twt_flow->wake_interval = wake_interval;
    twt_flow->target_wake_time = target_wake_time;
    twt_flow->byte1 = flow_type;
    if (start < tsf) {
        WIFI_LOGE(7, WIFI_LOG_MODULE_6, PM_LOG_SUBMODULE,
                  "(itwt)itwt:%s, unexpected target_wake_time, flow_id:%d, delta:%lld us", "start", flow_id,
                  start - tsf);
        WIFI_LOGW(8, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(13), "ipencil\n");
    }

    pm_twt_set_target_tsf(index);
    hal_set_sta_light_sleep_wake_ahead_time(g_pm.word48);
    hal_enable_tsf_timer_wakeup(g_pm_twt.timer[index]);
    hal_set_itwt_pti(wake_duration, 14);
    pm_mac_try_enable_modem_state(&g_pm);
    pm_clear_wakeup_signal();
    if (pm_is_twt_awake())
        return 0;

    if (!pm_is_sleeping()) {
        g_pm.on_channel = true;
        g_pm.sending_probe = false;
        g_pm.byte17 = 1;
        g_pm.byte19 = false;
        g_pm.byte20 = false;
        g_pm.sending_wake_null = false;
        g_pm.sending_sleep_null = false;
        g_pm.byte692 = false;
        g_pm.byte693 = false;
        g_pm.byte694 = false;
        pm_sleep();
        if (!pm_is_sleeping()) {
            WIFI_LOGW(9, WIFI_LOG_MODULE_6, PM_LOG_SUBMODULE, "awake:%d, dream:%d, sleep:%d", pm_is_waked(),
                      pm_is_dream(), pm_is_sleeping());
        }
    }
    wake_null = g_pm.sending_wake_null;
    sleep_null = g_pm.sending_sleep_null;
    if (wake_null || sleep_null) {
        WIFI_LOGW(10, WIFI_LOG_MODULE_6, PM_LOG_SUBMODULE,
                  "sending_wake_null:%d, sending_sleep_null:%d, awake:%d, dream:%d, sleep:%d", wake_null,
                  sleep_null, pm_is_waked(), pm_is_dream(), pm_is_sleeping());
        WIFI_LOGW(11, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(13), "ipencil\n");
    }
    g_pm.time88 = g_osi_funcs_p->_esp_timer_get_time();
    g_pm.rx_trigger_cnt = hal_he_get_rx_trigger_cnt();

    return 0;
}

void pm_twt_wake_up(void)
{
    pm_wake_up();
    g_pm_twt.waking = true;
}

void pm_twt_wake_done(void)
{
    pm_wake_done();
    g_pm_twt.waking = false;
}

bool pm_twt_disallow_tx(void)
{
    if (!g_pm.on_channel)
        return false;
    if (g_pm_twt.waking || g_pm.sending_wake_null)
        return false;
    if (g_pm.sending_sleep_null)
        return false;

    bool sleeping = pm_is_sleeping();
    if (sleeping)
        return sleeping;

    return pm_is_twt_sleeping();
}

IRAM_SECTION(12) int pm_twt_set_target_wdev_time(int index)
{
    int64_t tsf = hal_get_tsf_time(0);
    struct pm_twt *twt = &g_pm.twt[index];

    for (int i = 0; i < PM_TWT_FLOW_NUM; i++) {
        if (((twt->awake_bitmap >> i) & 1) && twt->flows[i]->wake_end < tsf + 500)
            twt->awake_bitmap &= ~(1u << i);
    }

    if (twt->awake_bitmap) {
        uint8_t selected = pm_twt_choose_target_time(index, false);
        uint32_t now = hal_get_tsf_time(0);
        uint32_t delta;

        hal_wdev_timer_target_enable(g_pm_twt.byte16[index], true);
        delta = WIFI_PWR_NOW_REG - now;
        hal_wdev_timer_set_target(g_pm_twt.byte16[index], twt->flows[selected]->wake_end + delta);

        return -1;
    }

    return 0;
}

WIFI_IRAM_SECTION(13) int pm_on_isr_set_twt_target(int index)
{
    if (pm_is_twt_start()) {
        struct pm_twt *twt = &g_pm.twt[index];
        uint32_t flow_bitmap = twt->flow_bitmap;

        for (int i = 0; i < PM_TWT_FLOW_NUM; i++) {
            struct pm_twt_flow *flow;

            if (!((flow_bitmap >> i) & 1))
                continue;

            flow = twt->flows[i];
            flow->wake_end = flow->target_wake_time + flow->wake_duration;
            flow->target_wake_time += flow->wake_interval;
        }

        pm_twt_set_target_tsf(index);
        pm_twt_set_target_wdev_time(index);
    }

    return 0;
}

IRAM_SECTION(14) int pm_on_isr_twt_wake(int index)
{
    uint64_t target = g_pm_twt.target[index];

    if (target) {
        hal_tsf_timer_set_target(g_pm_twt.timer[index], target, target >> 32);
        hal_enable_tsf_timer(g_pm_twt.timer[index]);
        g_pm_twt.target[index] = 0;
        return -1;
    }

    g_pm.twt[index].awake_bitmap |= g_pm.twt[index].flow_bitmap;

    return 0;
}

IRAM_SECTION(15) int pm_on_isr(uint32_t events)
{
    uint32_t timer_events = events & PM_TWT_TIMER_EVENTS;

    if ((g_pm.byte450 || g_pm.byte740) && !timer_events)
        return -1;

    pm_clear_wakeup_signal();
    if (g_pm.byte450 && (events & WIFI_PWR_TIMER_INT_M(0)))
        return pm_on_isr_twt_wake(0);
    if (g_pm.byte740 && (events & WIFI_PWR_TIMER_INT_M(3)))
        return pm_on_isr_twt_wake(1);

    return -1;
}

IRAM_SECTION(16) int pm_on_isr_sleep(uint32_t events)
{
    struct pm_twt *twt;
    int index;

    if (!(events & PM_TWT_SLEEP_EVENTS) || (!g_pm.byte450 && !g_pm.byte740))
        return -1;

    index = (events >> PM_TWT_SLEEP_EVENT_INDEX_S) & 1;
    twt = &g_pm.twt[index];
    twt->awake_bitmap &= ~twt->word0;
    if (!twt->awake_bitmap)
        return 0;

    return pm_twt_set_target_wdev_time(index);
}

void pm_tx_null_data_done_twt_process(uint8_t sleep, uint8_t status)
{
    if (status != 1) {
        if (g_pm.byte695 + g_pm.byte696 > 15) {
            sta_twt_null_data_max_retry_times_reached();
            return;
        }
    } else {
        g_pm.byte695 = 0;
        g_pm.byte696 = 0;
        if (g_pm_cfg.bss_max_idle_enable && g_pm.sending_keep_alive) {
            g_pm.sending_keep_alive = false;
            pm_enable_keep_alive_timer();
        }
    }

    if (g_pm.sending_wake_null) {
        if (status != 1) {
            g_pm.byte695++;
            pm_send_nullfunc(false);
            return;
        }
        g_pm.byte692 = false;
        g_pm.byte693 = false;
        g_pm.byte694 = false;
        g_pm.sending_wake_null = false;
        if (!pm_is_sleeping() && !pm_is_twt_awake())
            pm_sleep();
    } else if (g_pm.sending_sleep_null) {
        if (status != 1) {
            g_pm.byte696++;
            pm_send_nullfunc(true);
            return;
        }
        g_pm.byte692 = false;
        g_pm.byte694 = false;
        g_pm.sending_sleep_null = false;
        if (!pm_is_sleeping() && !pm_is_twt_awake())
            pm_sleep();
    }
}

bool pm_on_twt_force_tx(struct esf_buf *eb)
{
    bool force = pm_is_twt_start();

    if (force) {
        force = eb->byte40;
        if (!force) {
            force = eb->byte56;
            if (!force)
                force = eb->byte58;
        }
    }

    return force;
}

void pm_twt_keep_alive_timeout_process(void)
{
    uint32_t cnt;

    g_pm_twt.keep_alive_timer_enabled = false;
    if (!pm_is_twt_start())
        return;

    cnt = hal_he_get_rx_trigger_cnt();
    if (g_pm.rx_trigger_cnt != cnt)
        return;

    g_pm.byte693 = 1;
    pm_send_nullfunc(false);
}

void pm_enable_twt_keep_alive_timer(uint32_t time, int flow_id)
{
    if (!pm_is_twt_start())
        return;

    if (g_pm_twt.keep_alive_timer_enabled) {
        WIFI_LOGW(18, WIFI_LOG_MODULE_6, PM_LOG_SUBMODULE, "(itwt) pm itwt keep alive timer is already enabled");
        return;
    }

    g_pm_twt.keep_alive_timer_enabled = true;
    g_osi_funcs_p->_timer_disarm(&g_pm.twt_keep_alive_timer);
    g_osi_funcs_p->_timer_arm_us(&g_pm.twt_keep_alive_timer, time, false);
}

void pm_twt_keep_alive_timeout(void *arg)
{
    pp_timer_process(PM_TIMER_TWT_KEEP_ALIVE, NULL);
}

int pm_enable_twt_keep_alive(int index, uint8_t flow_id)
{
    if (!pm_is_twt_start() || pp_check_pending_data())
        return 0;
    if (g_pm.twt[index].flows[flow_id]->byte1)
        return 0;

    if (g_pm.twt[index].flows[flow_id]->byte0) {
        g_pm.rx_trigger_cnt = hal_he_get_rx_trigger_cnt();
        pm_enable_twt_keep_alive_timer(g_pm.twt[index].flows[flow_id]->wake_duration >> 1, flow_id);
    } else {
        g_pm.byte693 = 1;
        pm_send_nullfunc(false);
    }

    return 0;
}

WIFI_SLP_RX_IRAM_SECTION(17) void pm_twt_on_tsf_timer(uint32_t events)
{
    if (events & PM_TWT_TIMER_EVENTS) {
        int index = !((events >> 7) & 1);

        pm_tbtt_process(&index);
        pm_on_isr_set_twt_target(index);
        for (uint8_t i = 0; i < PM_TWT_FLOW_NUM; i++) {
            if ((g_pm.twt[index].flow_bitmap >> i) & 1)
                pm_enable_twt_keep_alive(index, i);
        }
    } else if (events & PM_TWT_SLEEP_EVENTS) {
        int index = !((events >> 27) & 1);
        int64_t tsf = hal_get_tsf_time(0);
        struct pm_twt *twt = &g_pm.twt[index];
        uint8_t flow_id = twt->byte144;

        if ((twt->word12 >> flow_id) & 1) {
            if (twt->flows[flow_id]->target_wake_time + 500 < tsf)
                return;

            pm_twt_process(index, false);
        }
    }

    pm_show();
}

void pm_incr_twt_active_cnt(void)
{
    g_pm.twt_active_cnt++;
}

void pm_reset_twt_active_cnt(void)
{
    g_pm.twt_active_cnt = 0;
}

bool pm_is_twt_active_cnt_zero(void)
{
    return g_pm.twt_active_cnt == 0;
}
