#include <stdbool.h>
#include <stdint.h>

#include "pm_beacon_offset.h"
#include "pp_api.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"
#include "wifi_osi.h"

#define PP_TIMER_NUM 15

/* The message that pp_timer_process() posts to the pp task for a timer. */
struct pp_timer_msg {
    uint8_t id;
    void *data;
};

/* An entry of g_pp_timer_info: the timer and the pm function it runs. */
struct pp_timer_info {
    uint8_t id;
    int (*handler)(struct pp_timer_msg *msg);
};
void pm_coex_restart_timeout_process(void *data);
void pm_twt_keep_alive_timeout_process(void *data);
void pm_keep_alive_timeout_process(void *data);
void pm_beacon_monitor_tbtt_timeout_process(void *data);
void pm_beacon_monitor_timeout_process(void *data);
void pm_connectionless_wake_window_timeout_process(void *data);
void pm_connectionless_wake_interval_timeout_process(void *data);
void pm_disconnected_sleep_delay_timeout_process(void *data);
void pm_sleep_delay_timeout_process(void *data);
void pm_coex_slice_timeout_process(void *data);
void pm_active_timeout_process(void *data);
void pm_dream_timeout_process(void *data);
void pm_tbtt_process(void *data);
void pm_noise_check_process(void *data);

static int (*s_timer_post)(uint32_t sig, uint32_t par0, uint32_t par1);

static int pp_timer_resample(struct pp_timer_msg *msg)
{
    if (ptr_beacon_offset_funcs->resample_timeout_process)
        ptr_beacon_offset_funcs->resample_timeout_process(msg->data);

    return 1;
}

static int pp_timer_coex_restart(struct pp_timer_msg *msg)
{
    pm_coex_restart_timeout_process(msg->data);

    return 1;
}

static int pp_timer_twt_keep_alive(struct pp_timer_msg *msg)
{
    pm_twt_keep_alive_timeout_process(msg->data);

    return 1;
}

static int pp_timer_keep_alive(struct pp_timer_msg *msg)
{
    pm_keep_alive_timeout_process(msg->data);

    return 1;
}

static int pp_timer_beacon_monitor_tbtt(struct pp_timer_msg *msg)
{
    pm_beacon_monitor_tbtt_timeout_process(msg->data);

    return 1;
}

static int pp_timer_beacon_monitor(struct pp_timer_msg *msg)
{
    pm_beacon_monitor_timeout_process(msg->data);

    return 1;
}

static int pp_timer_connectionless_wake_window(struct pp_timer_msg *msg)
{
    pm_connectionless_wake_window_timeout_process(msg->data);

    return 1;
}

static int pp_timer_connectionless_wake_interval(struct pp_timer_msg *msg)
{
    pm_connectionless_wake_interval_timeout_process(msg->data);

    return 1;
}

static int pp_timer_disconnected_sleep_delay(struct pp_timer_msg *msg)
{
    pm_disconnected_sleep_delay_timeout_process(msg->data);

    return 1;
}

static int pp_timer_sleep_delay(struct pp_timer_msg *msg)
{
    pm_sleep_delay_timeout_process(msg->data);

    return 1;
}

static int pp_timer_coex_slice(struct pp_timer_msg *msg)
{
    pm_coex_slice_timeout_process(msg->data);

    return 1;
}

static int pp_timer_active(struct pp_timer_msg *msg)
{
    pm_active_timeout_process(msg->data);

    return 1;
}

static int pp_timer_dream(struct pp_timer_msg *msg)
{
    pm_dream_timeout_process(msg->data);

    return 1;
}

WIFI_SLP_IRAM_SECTION(2) static int pp_timer_tbtt(struct pp_timer_msg *msg)
{
    pm_tbtt_process(msg->data);

    return 1;
}

static int pp_timer_noise_check(struct pp_timer_msg *msg)
{
    pm_noise_check_process(msg->data);

    return 1;
}

struct pp_timer_info g_pp_timer_info[PP_TIMER_NUM + 1] = {
    { 0, pp_timer_noise_check },
    { 1, pp_timer_tbtt },
    { 2, pp_timer_dream },
    { 3, pp_timer_active },
    { 4, pp_timer_coex_slice },
    { 5, pp_timer_sleep_delay },
    { 6, pp_timer_disconnected_sleep_delay },
    { 7, pp_timer_connectionless_wake_interval },
    { 8, pp_timer_connectionless_wake_window },
    { 9, pp_timer_beacon_monitor },
    { 10, pp_timer_beacon_monitor_tbtt },
    { 11, pp_timer_keep_alive },
    { 12, pp_timer_twt_keep_alive },
    { 13, pp_timer_resample },
    { 14, pp_timer_coex_restart },
};

WIFI_SLP_IRAM_SECTION(3) int pp_timer_do_process(struct pp_timer_msg *msg)
{
    uint8_t id;
    uint8_t i;

    if (!msg) {
        WIFI_LOGW(4, WIFI_LOG_MODULE_PP, WIFI_LOG_SUBMODULE(11), "timer e\n");
        return 0;
    }

    id = msg->id;
    i = id;
    if (g_pp_timer_info[i].id != id) {
        for (i = 0; i < PP_TIMER_NUM; i++) {
            if (g_pp_timer_info[i].id == id)
                break;
        }
    }

    if (i >= PP_TIMER_NUM) {
        WIFI_LOGW(5, WIFI_LOG_MODULE_PP, WIFI_LOG_SUBMODULE(11), "no timer handle\n");
        g_osi_funcs_p->_free(msg);
        return 0;
    }

    if (g_pp_timer_info[i].handler)
        g_pp_timer_info[i].handler(msg);
    g_osi_funcs_p->_free(msg);

    return 1;
}

int pp_timer_register_post_cb(void *cb)
{
    s_timer_post = cb;

    return 0;
}

int pp_timer_process(uint32_t par0, uint32_t par1)
{
    if (!s_timer_post)
        return -1;

    return s_timer_post(8, par0, par1);
}
