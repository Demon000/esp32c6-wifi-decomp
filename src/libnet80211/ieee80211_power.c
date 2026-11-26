#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "ieee80211.h"
#include "net80211_api.h"
#include "net80211_types.h"
#include "pp_types.h"
#include "wdev_types.h"
#include "wifi_log.h"

#define PSQ_LOGI(n, format, ...) \
    WIFI_LOGI(n, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(4), format, ##__VA_ARGS__)

#define IEEE80211_PS_MAX_QUEUE 10

bool chm_is_at_home_channel(void);
bool ieee80211_set_tim(struct ieee80211_node *ni, int set);
void pwrsave_flushq(struct ieee80211_node *ni, uint32_t age);

void ieee80211_psq_init(struct ieee80211_psq *psq, const char *name)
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

__attribute__((weak)) bool ieee80211_set_tim(struct ieee80211_node *ni, int set)
{
    struct ieee80211_node *bss = g_ic.ic_vap[NET80211_IF_AP]->iv_aid_node[0];
    uint8_t *bitmap = g_ic.ic_tim_bitmap;
    uint16_t aid = ni->ni_associd & 0x3fff;
    uint8_t *entry = bitmap + aid / 8;
    int value = *entry;
    unsigned bit = aid & 7;
    unsigned previous = (value >> bit) & 1;
    bool changed = set != previous;

    if (changed) {
        if (set) {
            *entry = value | (1 << bit);
            if (bss == ni)
                g_ic.ic_tim_bitctl |= 1;
        } else {
            *entry = value & ~(1 << bit);
            if (bss == ni)
                g_ic.ic_tim_bitctl &= ~1;
        }
    }
    return changed;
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

void pwrsave_flushq(struct ieee80211_node *ni, uint32_t age)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_AP];
    struct esf_buf *eb;

    if (!ni)
        return;
    if (ni->ni_psq.psq_head[0].head) {
        while ((eb = ni->ni_psq.psq_head[0].head)) {
            uint8_t *frame = (uint8_t *)eb->desc->buf;

            if (eb->bit13)
                frame += 8;
            struct esf_buf *next = eb->next;

            if (next)
                frame[1] |= 0x20;
            if (!age) {
                if (chm_is_at_home_channel()) {
                    ic_tx_pkt(eb);
                } else {
                    eb->next = NULL;
                    *g_ic.ic_pending_ebq.stqh_last = eb;
                    g_ic.ic_pending_ebq.stqh_last = &eb->next;
                }
                ni->ni_psq.psq_sent++;
                vap->iv_gpsq.sent++;
            } else {
                if (age != 1 && hal_now() - eb->txinfo->timestamp < age)
                    return;
                ni->ni_psq.psq_drops++;
                vap->iv_gpsq.drops++;
                ic_ebuf_recycle_tx(eb);
            }
            ni->ni_psq.psq_len--;
            vap->iv_gpsq.len--;
            ni->ni_psq.psq_head[0].len--;
            ni->ni_psq.psq_head[0].head = next;
        }
        ni->ni_psq.psq_head[0].tail = NULL;
        ni->ni_psq.psq_head[0].len = 0;
    }
    ni->ni_psq.psq_len = 0;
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

__attribute__((weak)) bool ieee80211_is_bufferable_mmpdu(struct esf_buf *eb)
{
    uint8_t *frame = (uint8_t *)eb->desc->buf;

    if (eb->bit13)
        frame += 8;
    if (!(frame[0] & 0x0c)) {
        uint8_t subtype = frame[0] & 0xf0;

        if (subtype == 0xa0 || subtype == 0xc0)
            return true;
        if (subtype == 0xd0) {
            uint8_t *action = frame + 24 + ((eb->txinfo->flags & 1) << 3);

            return action[0] != 8 || action[1] != 1;
        }
    }
    return false;
}

