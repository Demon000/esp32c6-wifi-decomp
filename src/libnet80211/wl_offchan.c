#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <sys/time.h>

#include "esp_now.h"
#include "ieee80211.h"
#include "net80211_api.h"
#include "net80211_types.h"
#include "pp_types.h"
#include "wifi_log.h"
#include "wifi_osi.h"

#define WIFI_EVENT_ACTION_TX_STATUS 19
#define WIFI_EVENT_ROC_DONE 20

#define OFFCHAN_LOGE(n, format, ...) \
    WIFI_LOGE(n, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1), format, ##__VA_ARGS__)

#define OFFCHAN_LOGD(n, format, ...) \
    WIFI_LOGD(n, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1), format, ##__VA_ARGS__)

struct roc_session {
    uint8_t channel;
    uint32_t wait_time_ms;
    wifi_action_rx_cb_t rx_cb;
    wifi_second_chan_t second;
};

/* An action frame transmission waiting for the channel. */
struct offchan_tx_session {
    wifi_action_tx_req_t *req;
    uint8_t channel;
    uint32_t wait_time_ms;
    wifi_second_chan_t second;
};

/* An ESP-NOW peer of mt_get_peer_info(). */
struct mt_peer_info {
    uint8_t pad0[9];
    uint8_t ifidx;
    uint8_t peer_addr[6];
    uint8_t pad16[8];
    const esp_now_rate_config_t *rate_config;
};

/* The ESP-NOW context of libespnow. */
struct mt_context {
    uint8_t pad0[52];
    void *send_cb;
};

int wifi_event_post(int32_t event_id, void *event_data, size_t event_data_size);
uint32_t chm_acquire_lock(uint32_t priority, chm_op_cb_t cb, void *arg);
void chm_cancel_op(void);
struct chm_chan *chm_get_current_channel(void);
struct chm_chan *chm_get_home_channel(void);
void chm_release_lock(void);
void chm_return_home_channel(void);
int chm_start_op(const struct chm_chan *chan, uint32_t min_dur, uint32_t max_dur,
                 chm_op_cb_t start_cb, chm_op_cb_t end_cb, void *arg);
int ftm_initiator_offchan_negotiate_sess(void);
bool pm_offchan_is_waiting(void);
void pm_offchan_execute_ready_cb(int status);
void pm_on_channel(void);
void pm_wake_done(void);
void pm_wake_up(void);
bool wifi_check_chan_param(uint8_t chan, wifi_second_chan_t second);
bool wifi_set_rx_policy(uint8_t policy);
struct mt_peer_info *mt_get_peer_info(const uint8_t *addr);
int ieee80211_construct_action_vendor_spec(wifi_interface_t ifx, const uint8_t *da, const uint8_t *data, uint16_t len,
                                           int send_cb, const esp_now_rate_config_t *rate_config,
                                           struct esf_buf **result);
int wifi_get_macaddr(uint8_t ifx, uint8_t *mac);
struct esf_buf *ieee80211_getmgtframe(uint8_t **frm, int headroom, int pktlen);
int ieee80211_post_hmac_tx(struct esf_buf *eb);

extern const uint8_t ieee80211_ethbroadcast[IEEE80211_ADDR_LEN];
extern void *g_wifi_global_lock;
extern struct mt_context g_mt;

struct offchan_ctx g_offchan_ctx;
static uint8_t g_offchan_current_op_id;
uint32_t g_offchan_packet_lifetime;
bool offchan_tx_progress_in;
static uint16_t s_global_offchan_seq = 1;

extern struct chm_context *g_chm;

static void roc_op_end(void *arg, int status)
{
    struct timeval now;

    if (pm_offchan_is_waiting())
        pm_offchan_execute_ready_cb(4);
    chm_get_home_channel();
    g_osi_funcs_p->_get_time(&now);
    chm_return_home_channel();
    chm_release_lock();
    if (!g_offchan_ctx.on_home_channel)
        pm_on_channel();
    pm_wake_done();

    if (g_ic.byte696 == 13) {
        WIFI_LOGD(4, WIFI_LOG_MODULE_WIFI, 12, "filter: set rx policy=%d", g_offchan_ctx.rx_policy);
        wifi_set_rx_policy(g_offchan_ctx.rx_policy);
    }

    if (g_offchan_ctx.type != 2) {
        if (g_offchan_ctx.done_cb) {
            OFFCHAN_LOGD(5, "ROC: Running registered roc done cb for ROC operation with ID %d", g_offchan_ctx.op_id);
            g_offchan_ctx.done_cb((uint32_t)g_offchan_ctx.rx_cb, g_offchan_ctx.op_id, status != 0);
        } else {
            wifi_event_roc_done_t evt = { 0 };

            evt.context = (uint32_t)g_offchan_ctx.rx_cb;
            evt.op_id = g_offchan_ctx.op_id;
            evt.channel = g_offchan_ctx.channel;
            if (status)
                evt.status = WIFI_ROC_FAIL;
            OFFCHAN_LOGD(6, "ROC: Posting ROC done event for ROC operation with ID %d", evt.op_id);
            wifi_event_post(WIFI_EVENT_ROC_DONE, &evt, sizeof(evt));
        }
    }

    memset(&g_offchan_ctx, 0, sizeof(g_offchan_ctx));
}

static void roc_op_start(void *arg, int status);
static void offchan_txop_start(void *arg, int status);
static void offchan_txop_end(void *arg, int status);

static void roc_sess_handler(void *arg, uint8_t status)
{
    struct roc_session *session = arg;

    if (status == 0 || status == 1) {
        struct chm_chan chan = { session->channel, session->second };

        g_offchan_ctx.roc_in_progress = true;
        if (chm_start_op(&chan, 0, session->wait_time_ms, roc_op_start, roc_op_end, session->rx_cb)) {
            wifi_event_roc_done_t evt = { 0 };

            chm_release_lock();
            evt.status = WIFI_ROC_FAIL;
            evt.context = (uint32_t)g_offchan_ctx.rx_cb;
            evt.op_id = g_offchan_ctx.op_id;
            evt.channel = g_offchan_ctx.channel;
            if (g_offchan_ctx.done_cb) {
                OFFCHAN_LOGD(13, "ROC: Running registered roc done cb for ROC operation with ID %d", evt.op_id);
                g_offchan_ctx.done_cb(evt.context, evt.op_id, evt.status);
                g_offchan_ctx.done_cb = NULL;
            } else {
                OFFCHAN_LOGD(14, "ROC: Posting ROC done event for ROC operation with ID %d", evt.op_id);
                wifi_event_post(WIFI_EVENT_ROC_DONE, &evt, sizeof(evt));
            }
            if (!g_offchan_ctx.on_home_channel)
                pm_on_channel();
            pm_wake_done();
            memset(&g_offchan_ctx, 0, sizeof(g_offchan_ctx));
            OFFCHAN_LOGE(15, "ROC operation start failed");
        } else {
            OFFCHAN_LOGD(16, "ROC operation started!");
        }
    } else {
        OFFCHAN_LOGD(17, "ROC operation was cancelled");
        if (!session)
            return;
    }

    g_osi_funcs_p->_free(session);
}

static void roc_op_start(void *arg, int status)
{
    struct timeval now;

    WIFI_LOGD(2, WIFI_LOG_MODULE_WIFI, 12, "filter: set rx policy=%d", 13);
    wifi_set_rx_policy(13);
    chm_get_current_channel();
    g_osi_funcs_p->_get_time(&now);
    if (g_offchan_ctx.type == 2) {
        int ret = ftm_initiator_offchan_negotiate_sess();

        if (ret == 0)
            return;

        OFFCHAN_LOGE(3, "ROC: FTM negotiation failed with error 0x%x, canceling operation", ret);
        chm_cancel_op();
    }
}

static void offchan_txop_start(void *arg, int status)
{
    wifi_action_tx_req_t *req = arg;
    struct esf_buf *eb = NULL;
    int ret = ESP_FAIL;

    if (g_offchan_ctx.type == 1) {
        struct mt_peer_info *peer = mt_get_peer_info(req->dest_mac);

        if (peer) {
            ret = ieee80211_construct_action_vendor_spec(peer->ifidx, peer->peer_addr, req->data, req->data_len,
                                                         g_mt.send_cb != NULL, peer->rate_config, &eb);
            if (eb)
                eb->txinfo->flags |= PP_TXINFO_FLAG_BIT16;
        } else {
            OFFCHAN_LOGE(9, "ActTx: Could not find the espnow peer!");
        }
    } else {
        uint8_t ifx = req->ifx;
        struct esf_buf *frame;
        uint8_t mac[6];
        uint8_t zero_mac[6] = { 0 };
        struct ieee80211_node *ni;
        struct ieee80211_frame *wh;
        struct esf_dma_desc *desc;
        uint8_t *frm;
        uint16_t length;
        uint32_t type;
        uint16_t seq;

        wifi_get_macaddr(ifx, mac);
        g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
        if (ifx == WIFI_IF_STA) {
            struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_STA];

            if (vap) {
                ni = vap->iv_bss;
                if (!ni || !memcmp(ni->ni_macaddr, req->dest_mac, IEEE80211_ADDR_LEN))
                    ni = vap->node232;
            } else {
                g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
                chm_cancel_op();
                return;
            }
        } else if (ifx == WIFI_IF_AP && g_ic.ic_vap[NET80211_IF_AP]) {
            ni = cnx_node_search(req->dest_mac);
            if (!ni)
                ni = g_ic.ic_vap[NET80211_IF_AP]->iv_aid_node[0];
        } else {
            g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
            chm_cancel_op();
            return;
        }
        g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);

        frame = ieee80211_getmgtframe(&frm, sizeof(struct ieee80211_frame), req->data_len);
        if (!frame) {
            OFFCHAN_LOGE(8, "ActTx: Could not allocate tx frame to tx buffer!");
            chm_cancel_op();
            return;
        }

        frame->prefix_len = sizeof(struct ieee80211_frame);
        if (req->data_len)
            memcpy(frm, req->data, req->data_len);
        frame->payload_len = req->data_len;

        desc = frame->desc;
        length = frame->payload_len + frame->prefix_len;
        desc->owner = 1;
        desc->eof = 1;
        desc->sosf = 0;
        desc->length = length;

        wh = (struct ieee80211_frame *)desc->buf;
        if (frame->bit13)
            wh = (struct ieee80211_frame *)((uint8_t *)wh + 8);
        wh->i_fc[0] = IEEE80211_FC0_SUBTYPE_ACTION;
        wh->i_fc[1] = 0;
        wh->i_dur = 0;
        memcpy(wh->i_addr1, req->dest_mac, IEEE80211_ADDR_LEN);
        memcpy(wh->i_addr2, mac, IEEE80211_ADDR_LEN);
        if (memcmp(req->bssid, zero_mac, sizeof(zero_mac)))
            memcpy(wh->i_addr3, req->bssid, IEEE80211_ADDR_LEN);
        else
            memcpy(wh->i_addr3, ieee80211_ethbroadcast, IEEE80211_ADDR_LEN);

        type = 0;
        if (IEEE80211_IS_MULTICAST(req->dest_mac))
            type = 2;
        if (req->no_ack)
            type |= 0x400;
        ieee80211_set_tx_desc(ni, frame, 7, type | 0x14010, 0);
        frame->txinfo->tx_cb_bitmap = 4;

        if (ni)
            seq = ni->ni_txseqs[16]++;
        else
            seq = s_global_offchan_seq++;
        wh->i_seq = seq << 4;
        eb = frame;
        ret = ESP_OK;
    }

    if (ret != ESP_OK) {
        chm_cancel_op();
        return;
    }

    offchan_tx_progress_in = true;
    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    ieee80211_post_hmac_tx(eb);
    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
}

bool offchan_in_progress(void)
{
    return g_offchan_ctx.tx_in_progress || g_offchan_ctx.roc_in_progress;
}

bool offchan_tx_in_progress(void)
{
    return g_offchan_ctx.tx_in_progress;
}

bool offchan_roc_in_progress(void)
{
    return g_offchan_ctx.roc_in_progress;
}

int offchan_recv_action(uint8_t *hdr, uint8_t *payload, size_t len, uint8_t channel)
{
    if (g_offchan_ctx.rx_cb)
        return g_offchan_ctx.rx_cb(hdr, payload, len, channel);

    return -1;
}

void offchan_send_action_tx_status(uint8_t ifx, uint32_t status)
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

static void offchan_txop_end(void *arg, int status)
{
    struct chm_chan *home;
    struct timeval now;
    struct esf_buf *eb;

    if (pm_offchan_is_waiting())
        pm_offchan_execute_ready_cb(4);
    home = chm_get_home_channel();
    g_osi_funcs_p->_get_time(&now);
    OFFCHAN_LOGD(7, "OFFCHAN-Tx: Ending op at %llu.%llu, returning to Channel %u", now.tv_sec, (int64_t)now.tv_usec,
                 home->chan);

    for (eb = g_ic.ic_pending_ebq.stqh_first; eb; eb = eb->next) {
        if (!(eb->txinfo->flags & PP_TXINFO_FLAG_BIT16))
            continue;

        struct esf_buf *first = g_ic.ic_pending_ebq.stqh_first;

        if (first == eb) {
            if (!(g_ic.ic_pending_ebq.stqh_first = first->next))
                g_ic.ic_pending_ebq.stqh_last = &g_ic.ic_pending_ebq.stqh_first;
        } else {
            struct esf_buf *prev = first;
            struct esf_buf *next;

            while ((next = prev->next) != eb)
                prev = next;
            if (!(prev->next = prev->next->next))
                g_ic.ic_pending_ebq.stqh_last = &prev->next;
        }
        ic_ebuf_recycle_tx(eb);
    }

    offchan_tx_progress_in = false;
    chm_return_home_channel();
    if (!g_offchan_ctx.on_home_channel)
        pm_on_channel();
    pm_wake_done();
    if (status == 4)
        offchan_send_action_tx_status(g_offchan_ctx.ifx, WIFI_ACTION_TX_OP_CANCELLED);
    else if (status == 0)
        offchan_send_action_tx_status(g_offchan_ctx.ifx, WIFI_ACTION_TX_DURATION_COMPLETED);
    chm_release_lock();
    if (arg)
        g_osi_funcs_p->_free(arg);
    memset(&g_offchan_ctx, 0, sizeof(g_offchan_ctx));
    g_offchan_packet_lifetime = 0;
}

static void offchan_action_tx_sess_handler(void *arg, uint8_t status)
{
    struct offchan_tx_session *sess = arg;

    if (status == 0 || status == 1) {
        struct chm_chan chan = { sess->channel, sess->second };

        g_offchan_ctx.tx_in_progress = true;
        if (chm_start_op(&chan, 0, sess->wait_time_ms, offchan_txop_start, offchan_txop_end, sess->req)) {
            offchan_txop_end(sess->req, 4);
            OFFCHAN_LOGE(10, "Offchan action tx operation start failed");
        } else {
            OFFCHAN_LOGD(11, "Offchan action tx operation started");
        }
    } else {
        OFFCHAN_LOGD(12, "Offchan action tx operation was cancelled");
        if (!sess)
            return;
    }

    g_osi_funcs_p->_free(sess);
}

int offchan_roc_req(wifi_roc_req_t *req, uint8_t type)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_STA];
    struct roc_session *session;
    struct chm_chan *cur;
    uint32_t ret;

    if (req->type == WIFI_ROC_REQ || req->type == WIFI_ROC_CONNECTING_REQ) {
        if (!wifi_check_chan_param(req->channel, req->sec_channel)) {
            OFFCHAN_LOGE(18, "ROC channel validation failed: primary=%d second=%d", req->channel, req->sec_channel);
            return ESP_ERR_INVALID_ARG;
        }

        if (req->allow_broadcast && g_wifi_nvs->mode == WIFI_MODE_APSTA) {
            OFFCHAN_LOGE(19, "allow_broadcast flag is not supported with AP+STA mode");
            return ESP_ERR_INVALID_ARG;
        }

        if (req->type != WIFI_ROC_CONNECTING_REQ && req->ifx == WIFI_IF_STA && vap && vap->byte320 == 1) {
            WIFI_LOGE(20, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                      "Do not go offchannel when sta is connecting, return error");
            return -1;
        }

        if (chm_acquire_lock(3, roc_op_end, NULL)) {
            OFFCHAN_LOGE(21, "fail to get chan lock");
            return -1;
        }

        session = g_osi_funcs_p->_wifi_zalloc(sizeof(*session));
        if (!session) {
            OFFCHAN_LOGE(22, "failed to allocate memory during roc");
            chm_release_lock();
            return ESP_ERR_NO_MEM;
        }

        req->op_id = ++g_offchan_current_op_id;
        OFFCHAN_LOGD(23, "Listen on channel %d for %d mSec with id %d and done_cb as %d",
                     req->channel, req->wait_time_ms, req->op_id, req->done_cb);
        memset(&g_offchan_ctx, 0, sizeof(g_offchan_ctx));
        g_offchan_ctx.ifx = req->ifx;
        g_offchan_ctx.rx_cb = req->rx_cb;
        g_offchan_ctx.op_id = req->op_id;
        g_offchan_ctx.done_cb = req->done_cb;
        g_offchan_ctx.channel = req->channel;
        g_offchan_ctx.second = req->sec_channel;
        g_offchan_ctx.type = type;
        g_offchan_ctx.allow_broadcast = req->allow_broadcast;
        session->channel = req->channel;
        session->wait_time_ms = req->wait_time_ms;
        session->rx_cb = req->rx_cb;
        session->second = req->sec_channel;

        cur = chm_get_current_channel();
        g_offchan_ctx.on_home_channel = cur->chan == req->channel;
        pm_wake_up();
        if (cur->chan != req->channel) {
            ret = pm_offchan_ready_or_defer(roc_sess_handler, session);
            if (ret == 0) {
                roc_sess_handler(session, 0);
            } else if (ret == 2) {
                g_osi_funcs_p->_free(session);
                chm_release_lock();
                pm_wake_done();
                memset(&g_offchan_ctx, 0, sizeof(g_offchan_ctx));
                OFFCHAN_LOGE(24, "fail to go offchannel");
                return -1;
            }
        } else {
            roc_sess_handler(session, 0);
        }
    } else if (req->type == WIFI_ROC_CANCEL) {
        if (g_chm->lock_cb == roc_op_end)
            chm_cancel_op();
    } else {
        OFFCHAN_LOGE(25, "Unknown ROC action");
        return -1;
    }

    return 0;
}

int offchan_action_tx_req(wifi_action_tx_req_t *req, uint8_t type)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_STA];
    wifi_action_tx_t action = req->type;
    uint8_t channel = req->channel;
    wifi_second_chan_t second = req->sec_channel;
    uint32_t wait_time_ms = req->wait_time_ms;
    struct offchan_tx_session *sess;
    wifi_action_tx_req_t *copy;
    struct chm_chan *cur;
    uint8_t op_id;
    uint32_t ret;

    if (action == WIFI_OFFCHAN_TX_REQ || action == WIFI_OFFCHAN_TX_CONNECTING_REQ) {
        if (!wifi_check_chan_param(channel, second)) {
            OFFCHAN_LOGE(26, "Offchan TX channel validation failed: primary=%d second=%d", channel, second);
            return ESP_ERR_INVALID_ARG;
        }

        if (action != WIFI_OFFCHAN_TX_CONNECTING_REQ && req->ifx == WIFI_IF_STA && vap && vap->byte320 == 1) {
            WIFI_LOGE(27, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2),
                      "Do not req offchan action tx when sta is connecting, return error");
            return -1;
        }

        sess = g_osi_funcs_p->_wifi_zalloc(sizeof(*sess));
        if (!sess) {
            OFFCHAN_LOGE(28, "failed to allocate memory during offchan action tx");
            return ESP_ERR_NO_MEM;
        }

        copy = g_osi_funcs_p->_wifi_zalloc(req->data_len + sizeof(*req));
        if (!copy) {
            OFFCHAN_LOGE(29, "failed to allocate memory for offchan action tx req");
            g_osi_funcs_p->_free(sess);
            return ESP_ERR_NO_MEM;
        }

        if (chm_acquire_lock(3, offchan_txop_end, copy)) {
            OFFCHAN_LOGE(30, "fail to get chan lock");
            g_osi_funcs_p->_free(sess);
            g_osi_funcs_p->_free(copy);
            return -1;
        }

        OFFCHAN_LOGD(31, "Send frame on channel %d(%d) to %02x:%02x:%02x:%02x:%02x:%02x\n", channel, second,
                     req->dest_mac[0], req->dest_mac[1], req->dest_mac[2], req->dest_mac[3], req->dest_mac[4],
                     req->dest_mac[5]);
        memcpy(copy, req, req->data_len + sizeof(*req));
        op_id = ++g_offchan_current_op_id;
        copy->op_id = op_id;
        memset(&g_offchan_ctx, 0, sizeof(g_offchan_ctx));
        g_offchan_ctx.rx_cb = copy->rx_cb;
        g_offchan_ctx.ifx = copy->ifx;
        g_offchan_ctx.type = type;
        g_offchan_ctx.op_id = op_id;
        g_offchan_ctx.second = second;
        g_offchan_ctx.channel = channel;
        g_offchan_packet_lifetime = wait_time_ms;
        req->op_id = op_id;
        sess->req = copy;
        sess->channel = channel;
        sess->second = second;
        sess->wait_time_ms = wait_time_ms;

        cur = chm_get_current_channel();
        g_offchan_ctx.on_home_channel = cur->chan == channel;
        pm_wake_up();
        if (cur->chan != channel) {
            ret = pm_offchan_ready_or_defer(offchan_action_tx_sess_handler, sess);
            if (ret == 1)
                return 0;

            if (ret == 0) {
                offchan_action_tx_sess_handler(sess, 0);
            } else if (ret == 2) {
                OFFCHAN_LOGE(32, "fail to go offchannel");
                g_osi_funcs_p->_free(sess);
                g_osi_funcs_p->_free(copy);
                chm_release_lock();
                pm_wake_done();
                memset(&g_offchan_ctx, 0, sizeof(g_offchan_ctx));
                g_offchan_packet_lifetime = 0;
                return -1;
            }
        } else {
            offchan_action_tx_sess_handler(sess, 0);
        }
    } else if (action == WIFI_OFFCHAN_TX_CANCEL) {
        if (g_chm->lock_cb == offchan_txop_end)
            chm_cancel_op();
    } else {
        OFFCHAN_LOGE(33, "Unknown type of action");
        return -1;
    }

    return 0;
}
