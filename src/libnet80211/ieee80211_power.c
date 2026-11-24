#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "ieee80211.h"
#include "net80211_types.h"
#include "pp_types.h"
#include "wdev_types.h"
#include "wifi_log.h"

#define PSQ_LOGI(n, format, ...) \
    WIFI_LOGI(n, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(4), format, ##__VA_ARGS__)

#define IEEE80211_PS_MAX_QUEUE 10

void ic_ebuf_recycle_tx(struct esf_buf *eb);
void ic_tx_pkt(struct esf_buf *eb);
bool chm_is_at_home_channel(void);
uint32_t hal_now(void);
bool ieee80211_set_tim(struct ieee80211_node *ni, int set);
void pwrsave_flushq(struct ieee80211_node *ni, uint32_t age);

void ieee80211_psq_init(struct ieee80211_psq *psq)
{
    memset(psq, 0, sizeof(*psq));
    psq->psq_maxlen = IEEE80211_PS_MAX_QUEUE;
}

void ieee80211_gpsq_init(struct ieee80211_gpsq *gpsq)
{
    memset(gpsq, 0, sizeof(*gpsq));
    if (!g_wifi_menuconfig.tx_buf_type)
        gpsq->maxlen = g_wifi_menuconfig.static_tx_buf_num >> 1;
    else
        gpsq->maxlen = g_wifi_menuconfig.dynamic_tx_buf_num >> 1;

    PSQ_LOGI(2, "Total power save buffer number: %u", gpsq->maxlen);
}

void ieee80211_psq_cleanup(struct ieee80211_psq *psq)
{
}

struct ieee80211_node *ieee80211_psq_find_max_bss(void)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_AP];
    struct ieee80211_node *max = NULL;
    struct ieee80211_node *ni;
    int max_len = 0;

    for (int aid = 1; aid <= g_wifi_nvs->ap_max_connection; aid++) {
        if (aid <= IEEE80211_AID_NODE_MAX)
            ni = vap->iv_aid_node[aid];
        else
            ni = vap->iv_aid_node_ext[aid - IEEE80211_AID_NODE_MAX - 1];

        if (ni && ni->ni_psq.psq_len > max_len) {
            max_len = ni->ni_psq.psq_len;
            max = ni;
        }
    }

    return max;
}

struct esf_buf *ieee80211_psq_take_head(struct ieee80211_psq *psq)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_AP];
    struct ieee80211_psq_head *qhead = &psq->psq_head[0];
    struct esf_buf *eb = qhead->head;

    if (qhead->tail == eb) {
        qhead->tail = NULL;
        qhead->head = NULL;
    } else {
        qhead->head = eb->next;
        eb->next = NULL;
    }

    if (eb) {
        qhead->len--;
        psq->psq_len--;
        vap->iv_gpsq.len--;
    }

    return eb;
}

struct esf_buf *ieee80211_psq_take_tail(struct ieee80211_psq *psq)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_AP];
    struct ieee80211_psq_head *qhead = &psq->psq_head[0];
    struct esf_buf *eb = qhead->tail;
    struct esf_buf *prev;

    if (qhead->head == eb) {
        qhead->tail = NULL;
        qhead->head = NULL;
    } else {
        for (prev = qhead->head; prev->next != eb; prev = prev->next)
            ;
        qhead->tail = prev;
        prev->next = NULL;
    }

    if (eb) {
        qhead->len--;
        psq->psq_len--;
        vap->iv_gpsq.len--;
    }

    return eb;
}

void ieee80211_psq_drop_one_pkt(struct ieee80211_node *ni)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_AP];
    struct esf_buf *eb = ieee80211_psq_take_head(&ni->ni_psq);

    if (!eb)
        return;

    ic_ebuf_recycle_tx(eb);
    ni->ni_psq.psq_drops++;
    vap->iv_gpsq.drops++;
    if (ni->ni_psq.psq_len + ni->ni_psq.psq_sent == 0)
        ieee80211_set_tim(ni, 0);

    g_hmac_cnt.psq_uc++;
}

void ieee80211_psq_send_one_pkt(struct ieee80211_node *ni)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_AP];
    struct esf_buf *eb = ieee80211_psq_take_head(&ni->ni_psq);

    if (!eb)
        return;

    if (chm_is_at_home_channel()) {
        ic_tx_pkt(eb);
        g_hmac_cnt.psq_mc++;
    } else {
        eb->next = NULL;
        *g_ic.ic_pending_ebq.stqh_last = eb;
        g_ic.ic_pending_ebq.stqh_last = &eb->next;
    }

    ni->ni_psq.psq_sent++;
    vap->iv_gpsq.sent++;
}

int ieee80211_psq_is_buff_pkt(struct ieee80211_psq *psq)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_AP];
    struct ieee80211_node *bss;
    struct ieee80211_node *max;

    if (vap->iv_gpsq.len < vap->iv_gpsq.maxlen)
        return 1;

    bss = vap->iv_aid_node[0];
    max = ieee80211_psq_find_max_bss();
    if (max && max->ni_psq.psq_len > bss->ni_psq.psq_len)
        ieee80211_psq_drop_one_pkt(max);
    else
        ieee80211_psq_send_one_pkt(bss);

    return 1;
}

__attribute__((weak)) int ieee80211_pwrsave(struct ieee80211_node *ni, struct esf_buf *eb)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_AP];
    struct ieee80211_psq_head *qhead;

    if (!ieee80211_psq_is_buff_pkt(&ni->ni_psq)) {
        ni->ni_psq.psq_drops++;
        vap->iv_gpsq.drops++;
        ic_ebuf_recycle_tx(eb);
        return 1;
    }

    qhead = &ni->ni_psq.psq_head[0];
    if (!qhead->tail)
        qhead->head = eb;
    else
        qhead->tail->next = eb;
    eb->next = NULL;
    qhead->tail = eb;
    qhead->len++;
    ni->ni_psq.psq_len++;
    vap->iv_gpsq.len++;
    if (ni->ni_psq.psq_len == 1)
        ieee80211_set_tim(ni, 1);

    return 0;
}

void ieee80211_node_pwrsave(struct ieee80211_node *ni, int enable)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_AP];
    struct ieee80211_node *bss = vap->iv_aid_node[0];

    if (enable) {
        ni->ni_flags |= IEEE80211_NODE_PWR_MGT;
        vap->iv_gpsq.ps_sta++;
        if (vap->iv_gpsq.ps_sta > 0)
            bss->ni_flags |= IEEE80211_NODE_PWR_MGT;
    } else {
        ni->ni_flags &= ~IEEE80211_NODE_PWR_MGT;
        vap->iv_gpsq.ps_sta--;
        if (vap->iv_gpsq.ps_sta == 0) {
            bss->ni_flags &= ~IEEE80211_NODE_PWR_MGT;
            pwrsave_flushq(bss, 0);
        }

        ieee80211_set_tim(ni, 0);
        if (ni->ni_psq.psq_len)
            pwrsave_flushq(ni, 0);
    }
}

void ieee80211_pwrsave_node_cleanup(struct ieee80211_node *ni)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_AP];
    struct ieee80211_node *bss = vap->iv_aid_node[0];

    pwrsave_flushq(ni, 1);
    if ((ni->ni_flags & IEEE80211_NODE_PWR_MGT) && --vap->iv_gpsq.ps_sta == 0) {
        bss->ni_flags &= ~IEEE80211_NODE_PWR_MGT;
        pwrsave_flushq(bss, 0);
    }
}

void ieee80211_pwrsave_txcb(struct ieee80211_node *ni, struct esf_buf *eb)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_AP];

    if (ni->ni_psq.psq_sent > 0) {
        ni->ni_psq.psq_sent--;
        vap->iv_gpsq.sent--;
        if (vap->iv_aid_node[0] != ni && eb->txinfo->byte19 == 1)
            ni->word336 = hal_now();
    }

    if (ni->ni_psq.psq_len + ni->ni_psq.psq_sent == 0)
        ieee80211_set_tim(ni, 0);
}
