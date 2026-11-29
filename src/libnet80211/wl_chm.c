#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "chm_types.h"
#include "net80211_api.h"
#include "net80211_types.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"
#include "wifi_osi.h"

#define CHM_LOGE(n, format, ...) \
    WIFI_LOGE(n, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), format, ##__VA_ARGS__)

#define CHM_ASSERT_LOGE(n, format, ...) \
    WIFI_LOGE(n, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(11), format, ##__VA_ARGS__)

#define CHM_LOGV(n, format, ...) \
    WIFI_LOG_AT(n, WIFI_LOG_VERBOSE, "verbose", WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(3), format, ##__VA_ARGS__)

/* Channel flags as in BSD net80211. */
#define IEEE80211_CHAN_2GHZ 0x00000080

#define CHM_CHAN_FLAGS_2GHZ (IEEE80211_CHAN_2GHZ | 0x3)

#define WIFI_EVENT_HOME_CHANNEL_CHANGE 43

#define CHM_TIMER_SIG 7
#define CHM_TIMER_DWELL 8

extern struct chm_context *g_chm;
extern void *g_wifi_global_lock;

struct chm_context gChmCxt;

int ieee80211_timer_process(uint32_t sig, uint8_t type, void *arg);
int wifi_event_post(int32_t event_id, void *event_data, size_t event_data_size);
uint8_t ieee80211_regdomain_min_chan(uint8_t band);
uint8_t ieee80211_regdomain_max_chan(uint8_t band);
void chm_set_current_channel(const struct chm_chan *chan);
void pm_wake_up(void);
void pm_wake_done(void);
int phy_change_channel(uint32_t frequency, uint32_t arg1, uint32_t arg2, uint32_t bandwidth);
void hal_mac_set_csi_cbw(uint8_t cbw);

static void chm_end_op_timeout(void *arg)
{
    ieee80211_timer_process(CHM_TIMER_SIG, CHM_TIMER_DWELL, arg);
}

int chm_mhz2num(uint32_t freq, uint32_t flags)
{
    if (flags & IEEE80211_CHAN_2GHZ) {
        if (freq == 2484)
            return 14;
        if (freq < 2484)
            return ((int)freq - 2407) / 5;
        return 15 + (freq - 2512) / 20;
    }

    if (freq == 2484)
        return 14;
    if (freq < 2484)
        return ((int)freq - 2407) / 5;

    return -1;
}

void chm_deinit(void)
{
    g_osi_funcs_p->_timer_done(&g_chm->min_timer);
    g_osi_funcs_p->_timer_done(&g_chm->max_timer);
}

void chm_release_lock(void)
{
    struct chm_context *chm = g_chm;

    chm->lock_arg = NULL;
    chm->lock_cb = NULL;
    chm->locked = false;
    chm->lock_prio = 0;
}

void chm_end_op(int status)
{
    struct chm_context *chm = g_chm;
    chm_op_cb_t end_cb = chm->op.end_cb;
    void *arg = chm->op.arg;

    memset(&chm->op, 0, sizeof(chm->op));
    chm->op.chan.chan = CHM_CHAN_NONE;
    if (end_cb)
        end_cb(arg, status);
}

void chm_end_op_timeout_process(void *arg)
{
    if (!arg)
        g_osi_funcs_p->_timer_disarm(&g_chm->max_timer);

    chm_end_op(0);
}

void chm_cancel_op(void)
{
    if (g_chm->op.chan.chan != CHM_CHAN_NONE) {
        g_osi_funcs_p->_timer_disarm(&g_chm->min_timer);
        g_osi_funcs_p->_timer_disarm(&g_chm->max_timer);
        chm_end_op(4);
    }

    if (g_chm->lock_cb)
        g_chm->lock_cb(g_chm->lock_arg, 4);
}

uint32_t chm_acquire_lock(uint8_t prio, chm_op_cb_t cb, void *arg)
{
    struct chm_context *chm;

    if (g_chm->locked) {
        if (prio > g_chm->lock_prio)
            return 3;

        chm_cancel_op();
    }

    chm = g_chm;
    chm->locked = true;
    chm->lock_prio = prio;
    chm->lock_cb = cb;
    chm->lock_arg = arg;

    return 0;
}

struct chm_chan *chm_get_current_channel(void)
{
    return &g_chm->cur;
}

bool chm_check_channel_is_valid(uint8_t chan)
{
    uint32_t band_mode = g_wifi_nvs->band_mode;
    bool valid = false;

    if ((band_mode & WIFI_BAND_MODE_2G_ONLY) && chan >= 1 && chan <= 14) {
        valid = true;
    } else if (band_mode & WIFI_BAND_MODE_5G_ONLY) {
        if (chan >= 36 && chan <= 64)
            valid = (chan - 36) % 4 == 0;
        else if (chan >= 100 && chan <= 144)
            valid = (chan - 100) % 4 == 0;
        else if (chan >= 149 && chan <= 177)
            valid = (chan - 149) % 4 == 0;
    }

    return valid;
}

uint8_t chm_get_snd_chan_mode(uint8_t chan)
{
    int min = ieee80211_regdomain_min_chan(WIFI_BAND_2G);
    int max = ieee80211_regdomain_max_chan(WIFI_BAND_2G);
    uint8_t mode = 0;

    if (chan == 14)
        return 0;

    if (chan < max - 3 && chan < 10)
        mode |= 1;
    if (chan > min + 3)
        mode |= 2;

    return mode;
}

void chm_set_snd_chan(struct chm_chan *chan)
{
    uint8_t mode = chm_get_snd_chan_mode(chan->chan);
    uint8_t second = mode & 1;

    if (mode & 2)
        second = 2;

    chan->second = second;
}

WIFI_IRAM_SECTION(12) bool chm_is_at_home_channel(void)
{
    return g_chm->home.chan == g_chm->cur.chan;
}

uint8_t chm_get_current_band(void)
{
    return WIFI_BAND_2G;
}

uint8_t chm_get_band_from_chan(uint8_t chan)
{
    return WIFI_BAND_2G;
}

struct chm_chan *chm_get_home_channel(void)
{
    return &g_chm->home;
}

void chm_set_home_channel(const struct chm_chan *chan)
{
    wifi_event_home_channel_change_t evt;
    uint8_t old_chan, old_second;
    uint8_t new_chan, new_second;

    if (!chan) {
        CHM_ASSERT_LOGE(13, "%s %d\n", "wl_chm.c", 662);
        while (1)
            ;
    }

    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    new_chan = chan->chan;
    new_second = chan->second;
    old_chan = g_chm->home.chan;
    old_second = g_chm->home.second;
    g_chm->home.chan = new_chan;
    g_chm->home.second = new_second;
    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);

    if (new_chan != old_chan || new_second != old_second) {
        evt.old_chan = old_chan;
        evt.old_snd = old_second;
        evt.new_chan = chan->chan;
        evt.new_snd = chan->second;
        wifi_event_post(WIFI_EVENT_HOME_CHANNEL_CHANGE, &evt, sizeof(evt));
        g_ic.byte540 = 1;
    }
}

uint8_t chm_get_channel_index(uint8_t chan)
{
    if (chan >= 1 && chan <= 14)
        return chan - 1;

    return 0xff;
}

struct chm_chan_info *chm_get_chan_info(uint8_t chan)
{
    if (chan >= 1 && chan <= 14)
        return &g_chm->chan_info[chan - 1];

    return NULL;
}

static void chm_phy_change_channel(uint16_t freq, uint8_t arg1, uint8_t arg2, uint8_t cbw)
{
    pm_wake_up();
    ic_mac_deinit();
    phy_change_channel(freq, arg1, arg2, cbw);
    hal_mac_set_csi_cbw(cbw);
    ic_mac_init();
    pm_wake_done();
}

void chm_set_current_channel(const struct chm_chan *chan)
{
    struct chm_chan_info *info;
    uint16_t freq;
    uint8_t num = chan->chan;

    if (num < 1 || num > 14) {
        CHM_LOGE(7, "invalid channel, ch_num:%d", num);
        return;
    }

    info = chm_get_chan_info(num);
    if (!info) {
        CHM_LOGE(8, "invalid channel info, ch_num:%d", num);
        return;
    }

    freq = info->freq;
    ic_set_current_channel(&chan->chan);
    if (chan->second == 2 && chan->chan >= 5 && chan->chan <= 13) {
        freq -= 10;
        CHM_LOGV(9, "ht40d freq=%d, chan=%d", freq, chan->chan);
        chm_phy_change_channel(freq, 1, 0, 3);
    } else if (chan->second == 1 && chan->chan >= 1 && chan->chan <= 9) {
        freq += 10;
        CHM_LOGV(10, "ht40u freq=%d, chan=%d", freq, chan->chan);
        chm_phy_change_channel(freq, 1, 0, 2);
    } else {
        CHM_LOGV(11, "ht20 freq=%d, chan=%d", freq, chan->chan);
        if (g_osi_funcs_p->_env_is_chip())
            chm_phy_change_channel(freq, 1, 0, 0);
        else
            chm_phy_change_channel(freq, 1, 0, 1);
    }

    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    g_chm->cur.chan = chan->chan;
    g_chm->cur.second = chan->second;
    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
}

void chm_init(uint32_t arg)
{
    struct wifi_nvs *nvs = g_wifi_nvs;
    uint32_t band_mode = nvs->band_mode;
    struct chm_context *chm = g_chm;
    struct chm_chan home = { 0 };
    wifi_band_t band;

    g_ic.ic_band_mode = band_mode;
    chm->chan_num = 14;
    for (int i = 0; i < 14; i++) {
        struct chm_chan_info *info = &chm->chan_info[i];

        info->flags = CHM_CHAN_FLAGS_2GHZ;
        info->freq = 2412 + 5 * i;
        if (i == 13)
            chm->chan_info[13].freq = 2484;
        if (!info->chan)
            info->chan = chm_mhz2num(info->freq, CHM_CHAN_FLAGS_2GHZ);
    }

    if (nvs->mode == WIFI_MODE_AP) {
        band = (band_mode == WIFI_BAND_MODE_5G_ONLY ||
                (band_mode != WIFI_BAND_MODE_2G_ONLY && !nvs->ap_chan_is_set && nvs->ap_chan_5g_is_set)) ?
                   WIFI_BAND_5G : WIFI_BAND_2G;
        home.chan = band == WIFI_BAND_2G ? nvs->ap_channel : nvs->ap_channel_5g;
        home.second = band == WIFI_BAND_2G ? nvs->ap_second_chan : nvs->ap_second_chan_5g;
    } else {
        home.chan = 1;
        if (band_mode == WIFI_BAND_MODE_2G_ONLY)
            home.chan = ieee80211_regdomain_min_chan(WIFI_BAND_2G);
    }

    g_chm->op.chan.chan = CHM_CHAN_NONE;
    g_chm->word0 = arg;
    chm_set_home_channel(&home);
    chm_set_current_channel(&home);
    g_osi_funcs_p->_timer_setfn(&g_chm->min_timer, chm_end_op_timeout, (void *)0);
    g_osi_funcs_p->_timer_setfn(&g_chm->max_timer, chm_end_op_timeout, (void *)1);
}

static __attribute__((noinline)) void chm_change_channel(void)
{
    struct chm_context *chm = g_chm;
    chm_op_cb_t start_cb = chm->op.start_cb;
    void *arg = chm->op.arg;
    struct chm_chan *op_chan = &chm->op.chan;

    CHM_LOGV(2, "change: chan<%d,%d>, dur<%d,%d>", chm->op.chan.chan, chm->op.chan.second, chm->op.min_dur,
             chm->op.max_dur);
    if (!g_osi_funcs_p->_env_is_chip()) {
        chm_set_current_channel(op_chan);
    } else if (chm->cur.chan != chm->op.chan.chan) {
        chm_set_current_channel(op_chan);
    }

    if (start_cb) {
        CHM_LOGV(3, "enter start op, arg=%p", arg);
        start_cb(arg, 0);
    }

    if (!chm->op.min_dur) {
        if (!chm->op.max_dur) {
            memset(op_chan, 0, sizeof(chm->op));
            chm->op.chan.chan = CHM_CHAN_NONE;
            return;
        }
    } else if (chm->op.min_dur < chm->op.max_dur) {
        CHM_LOGV(4, "start min timer");
        g_osi_funcs_p->_timer_disarm(&g_chm->min_timer);
        g_osi_funcs_p->_timer_arm(&g_chm->min_timer, chm->op.min_dur, false);
    }

    CHM_LOGV(5, "start max timer");
    g_osi_funcs_p->_timer_disarm(&g_chm->max_timer);
    g_osi_funcs_p->_timer_arm(&g_chm->max_timer, chm->op.max_dur, false);
}

int chm_start_op(const struct chm_chan *chan, uint32_t min_dur, uint32_t max_dur, chm_op_cb_t start_cb,
                 chm_op_cb_t end_cb, void *arg)
{
    struct chm_context *chm = g_chm;

    if (chm->op.chan.chan != CHM_CHAN_NONE)
        return 3;

    chm->op.chan.chan = chan->chan;
    chm->op.chan.second = chan->second;
    chm->op.min_dur = min_dur;
    chm->op.max_dur = max_dur;
    chm->op.start_cb = start_cb;
    chm->op.end_cb = end_cb;
    chm->op.arg = arg;
    chm_change_channel();

    return 0;
}

void chm_return_home_channel(void)
{
    struct chm_context *chm = g_chm;
    struct chm_chan *home = &chm->home;
    struct chm_chan *cur = &chm->cur;

    CHM_LOGV(6, "back home chan=<%u,%u>, current chan=<%u,%u>", home->chan, home->second, cur->chan, cur->second);
    if (home->chan == cur->chan && home->second == cur->second)
        return;

    chm_set_current_channel(home);
}
