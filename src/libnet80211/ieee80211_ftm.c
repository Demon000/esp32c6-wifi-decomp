#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "esp_wifi.h"
#include "rom/ets_sys.h"

#include "ieee80211.h"
#include "net80211_api.h"
#include "net80211_types.h"
#include "pp_types.h"
#include "wdev_types.h"
#include "wifi_log.h"
#include "wifi_osi.h"

void pm_wake_done(void);
void ieee80211_register_ftm_timer(void);
void ftm_record_t1t4_cb(const uint8_t *addr, uint8_t dialog_token, uint64_t t1, uint64_t t4, int8_t rssi, uint32_t arg7);
void ftm_set_t1t4_cb(void *arg);
int ieee80211_send_action_register(int category, int action, void *func);
int ieee80211_recv_action_register(int category, int action, void *func);

#define WIFI_BW_HT20 1
#define WIFI_BW_HT40 2

#define IEEE80211_FC0_TYPE_MASK 0x0c
#define IEEE80211_FC0_SUBTYPE_MASK 0xf0
#define IEEE80211_FC0_SUBTYPE_ACTION 0xd0
#define IEEE80211_ACTION_CAT_PUBLIC 4
#define IEEE80211_ELEMID_MEASREQ 38
#define IEEE80211_ELEMID_MEASREP 39
#define IEEE80211_ELEMID_FTM_PARAMS 206
#define IEEE80211_ELEMID_EXTN 255
#define IEEE80211_ELEMID_EXT_FTM_SYNC_INFO 9
#define IEEE80211_ACTION_PUBLIC_FTM_REQUEST 32
#define IEEE80211_ACTION_PUBLIC_FTM_RESPONSE 33

#define IEEE80211_NONQOS_TID 16

#define LE_READ_2(p) ((p)[0] | ((p)[1] << 8))
#define LE_READ_4(p) ((uint32_t)((p)[0] | ((p)[1] << 8) | ((p)[2] << 16) | ((p)[3] << 24)))

#define FTM_REQUEST_STOP 2

#define FTM_STATUS_IND_SUCCESSFUL 1
#define FTM_STATUS_IND_INCAPABLE 2
#define FTM_STATUS_IND_FAILED 3

#define FTM_RESP_SESSION_MAX 3

/* Burst slots of the responder sessions. */
#define FTM_BURST_SLOT_NUM 3

enum ftm_initiator_state {
    FTM_INITIATOR_IDLE = 0,
    FTM_INITIATOR_REQUEST = 1,
    FTM_INITIATOR_MEASURE = 2,
};

/* The Fine Timing Measurement Parameters element body, IEEE 802.11-2016 9.4.2.168. */
struct ieee80211_ftm_params {
    uint8_t status_indication : 2;
    uint8_t value : 5;
    uint8_t : 1;
    uint8_t num_bursts_exp : 4;
    uint8_t burst_duration : 4;
    uint8_t min_delta_ftm : 8;
    uint16_t partial_tsf;
    uint8_t partial_tsf_no_pref : 1;
    uint8_t asap_capable : 1;
    uint8_t asap : 1;
    uint8_t ftms_per_burst : 5;
    uint8_t : 2;
    uint8_t format_bw : 6;
    uint16_t burst_period;
} __attribute__((packed));

/* The session of the FTM initiator, s_ftm_initiator. */
struct ftm_initiator {
    bool asap;
    bool offchan;
    uint8_t channel;
    uint8_t peer[6];
    uint8_t pad9[3];
    struct ieee80211_node *ni;
    int state;
    uint32_t burst_period;
    uint32_t burst_duration;
    uint32_t burst_duration_us;
    uint32_t word32;
    uint8_t byte36;
    uint8_t byte37;
    uint8_t first_dialog_token;
    struct ieee80211_ftm_params resp_params;
    uint32_t report_capacity;
    uint32_t rtt_raw;
    uint32_t num_bursts_exp;
    uint32_t ftms_per_burst;
    uint32_t start_delay;
    uint32_t word68;
    uint8_t bw40;
    uint8_t pad73;
    uint16_t phy_comp;
    uint8_t report_num_entries;
    uint8_t second_chan;
    uint8_t pad78[2];
    wifi_ftm_report_entry_t *report_data;
};

/* A session of the FTM responder, kept by the peer address. */
struct ftm_resp_session {
    uint8_t peer[6];
    uint8_t pad6[2];
    uint32_t cookie;
    struct ieee80211_node *ni;
    uint32_t measurement_interval;
    int measurements_remaining;
    int bursts_remaining;
    uint8_t byte28;
    uint8_t pad29[3];
    int measurements_per_burst;
    uint16_t burst_period;
    uint8_t num_bursts_exp;
    uint8_t pad39;
    uint32_t burst_duration;
    uint8_t min_delta_ftm;
    uint8_t burst_slot;
    uint8_t pad46[2];
    uint64_t t1;
    uint64_t t4;
    int8_t rssi;
    uint8_t dialog_token;
    uint8_t follow_up_token;
    bool asap;
    uint32_t rx_time;
    uint8_t byte72;
    uint8_t format_bw;
    uint8_t pad74[2];
    ETSTimer timer76;
    ETSTimer timer96;
    uint8_t bw40;
    uint8_t pad117;
    uint16_t phy_comp;
};

_Static_assert(sizeof(struct ftm_resp_session) == 120, "ftm_create_responder_session() allocates 120 bytes");

struct ieee80211_ftm_frame {
    struct ieee80211_frame wh;
    uint8_t category;
    uint8_t action;
    uint8_t dialog_token;
    uint8_t follow_up_token;
    uint8_t tod[6];
    uint8_t toa[6];
    uint16_t tod_error;
    uint16_t toa_error;
    uint8_t ftm_params_id;
    uint8_t ftm_params_len;
    struct ieee80211_ftm_params ftm_params;
} __attribute__((packed));

/* The FTM frame body from the Category field to the TOA Error field. */
struct ieee80211_ftm_action {
    uint8_t category;
    uint8_t action;
    uint8_t dialog_token;
    uint8_t follow_up_token;
    uint8_t tod[6];
    uint8_t toa[6];
    uint16_t tod_error;
    uint16_t toa_error;
} __attribute__((packed));

/* The FTM Synchronization Information element. */
struct ieee80211_ftm_sync_info {
    uint8_t id;
    uint8_t len;
    uint8_t ext_id;
    uint32_t tsf_sync;
} __attribute__((packed));

struct ieee80211_ftm_params_ie {
    uint8_t id;
    uint8_t len;
    struct ieee80211_ftm_params params;
} __attribute__((packed));

struct ieee80211_ftm_request {
    uint8_t category;
    uint8_t action;
    uint8_t trigger;
    uint8_t ftm_params_id;
    uint8_t ftm_params_len;
    struct ieee80211_ftm_params ftm_params;
} __attribute__((packed));

struct ftm_resp_ctx {
    struct ftm_resp_session *sess[FTM_RESP_SESSION_MAX];
};

struct ftm_resp_action_arg {
    struct ftm_resp_session *session;
    uint8_t peer[6];
    uint8_t include_params;
    uint8_t include_tsf;
    uint8_t status;
    uint8_t retry_after;
    uint8_t pad14[2];
};

int ieee80211_timer_process(uint32_t sig, uint8_t type, void *arg);
int wifi_event_post(int32_t event_id, void *event_data, size_t event_data_size);
int ieee80211_send_action(struct ieee80211_node *ni, int category, int action, void *arg);
void ftm_free_resp_session(struct ftm_resp_session *sess);
struct ftm_resp_session *ftm_get_resp_session_by_cookie(uint32_t cookie);
struct ftm_initiator;
int ftm_initiator_negotiate_session(struct ftm_initiator *ini);
int ftm_initiator_start_session(struct ftm_initiator *ini);
void ftm_initiator_session_abort(int status);
void ftm_initiator_session_end(void);
void ftm_initiator_post_event(wifi_ftm_status_t status);
wifi_ftm_status_t ftm_parse_data(void);
int wifi_get_macaddr(wifi_interface_t ifx, uint8_t *mac);
struct esf_buf *ieee80211_getmgtframe(uint8_t **frm, int headroom, int pktlen);
int ieee80211_post_hmac_tx(struct esf_buf *eb);
extern const uint8_t ieee80211_ethbroadcast[6];

static ETSTimer ftm_req_expiry_timer;
struct ftm_resp_ctx ftm_resp_ctx;
static ETSTimer ftmr_timer;
static wifi_ftm_report_entry_t *g_ftm_report_data;
static uint8_t g_ftm_report_num_entries;
int g_t1_offset_psec;
static struct ftm_initiator *s_ftm_initiator;

uint64_t ftm_resp_get_burst_inst_delay(struct ftm_resp_session *sess, uint64_t tsf);
int ftm_resp_allocate_para(struct ftm_resp_session *sess, const struct ieee80211_ftm_params *req);
struct ftm_resp_session *ftm_create_responder_session(uint8_t *status, const uint8_t *peer,
                                                      const struct ieee80211_ftm_params *req);
bool cnx_is_any_node_connecting(void);
struct chm_chan *chm_get_home_channel(void);
struct chm_chan *chm_get_current_channel(void);
void chm_set_snd_chan(struct chm_chan *chan);
void chm_set_home_channel(const struct chm_chan *chan);
void chm_set_current_channel(const struct chm_chan *chan);
static int public_send_action_ftm_req(struct ieee80211_node *ni, int category, int action, int arg);
static int public_send_action_ftm_resp(struct ieee80211_node *ni, int category, int action,
                                       struct ftm_resp_action_arg *arg);
bool cnx_is_any_node_connected(void);

extern const uint16_t est_PHY_INIT_FTM_COMP_40_40U_MHZ;
extern const uint16_t est_PHY_INIT_FTM_COMP_40_40U_MHZ_DIS;
extern const uint16_t est_PHY_INIT_FTM_COMP_40_40D_MHZ;
extern const uint16_t est_PHY_INIT_FTM_COMP_40_40D_MHZ_DIS;
extern const uint16_t est_PHY_INIT_FTM_COMP_20_40U_MHZ;
extern const uint16_t est_PHY_INIT_FTM_COMP_20_40U_MHZ_DIS;
extern const uint16_t est_PHY_INIT_FTM_COMP_20_40D_MHZ;
extern const uint16_t est_PHY_INIT_FTM_COMP_20_40D_MHZ_DIS;
extern const uint16_t est_PHY_INIT_FTM_COMP_20_20U_MHZ;
extern const uint16_t est_PHY_INIT_FTM_COMP_20_20U_MHZ_DIS;
extern const uint16_t est_PHY_INIT_FTM_COMP_20_20D_MHZ;
extern const uint16_t est_PHY_INIT_FTM_COMP_20_20D_MHZ_DIS;
extern const uint16_t est_PHY_RESP_FTM_COMP_40_40U_MHZ;
extern const uint16_t est_PHY_RESP_FTM_COMP_40_40U_MHZ_DIS;
extern const uint16_t est_PHY_RESP_FTM_COMP_40_40D_MHZ;
extern const uint16_t est_PHY_RESP_FTM_COMP_40_40D_MHZ_DIS;
extern const uint16_t est_PHY_RESP_FTM_COMP_20_40U_MHZ;
extern const uint16_t est_PHY_RESP_FTM_COMP_20_40U_MHZ_DIS;
extern const uint16_t est_PHY_RESP_FTM_COMP_20_40D_MHZ;
extern const uint16_t est_PHY_RESP_FTM_COMP_20_40D_MHZ_DIS;
extern const uint16_t est_PHY_RESP_FTM_COMP_20_20U_MHZ;
extern const uint16_t est_PHY_RESP_FTM_COMP_20_20U_MHZ_DIS;
extern const uint16_t est_PHY_RESP_FTM_COMP_20_20D_MHZ;
extern const uint16_t est_PHY_RESP_FTM_COMP_20_20D_MHZ_DIS;

void ieee80211_ftm_measurement_txcb(struct esf_buf *eb)
{
}

int ftm_session_timeout(void *arg)
{
    return ieee80211_timer_process(7, 22, arg);
}

int ftm_send_msmt_pkt(void *arg)
{
    return ieee80211_timer_process(7, 20, arg);
}

int ftm_request_timeout(void *arg)
{
    return ieee80211_timer_process(7, 21, arg);
}

int ftm_send_request(void *arg)
{
    return ieee80211_timer_process(7, 19, arg);
}

static uint16_t ftm_get_phy_comp(uint8_t responder, struct chm_chan *chan, uint8_t bw40)
{
    if (!responder) {
        if (bw40) {
            if (ieee80211_sta_is_connected())
                return chan->chan <= 10 ? est_PHY_INIT_FTM_COMP_40_40U_MHZ : est_PHY_INIT_FTM_COMP_40_40D_MHZ;
            return chan->chan <= 10 ? est_PHY_INIT_FTM_COMP_40_40U_MHZ_DIS : est_PHY_INIT_FTM_COMP_40_40D_MHZ_DIS;
        }

        if ((chan->second == WIFI_SECOND_CHAN_ABOVE && chan->chan >= 1 && chan->chan <= 9) ||
            (chan->second == WIFI_SECOND_CHAN_BELOW && chan->chan >= 5 && chan->chan <= 13)) {
            if (ieee80211_sta_is_connected())
                return chan->chan <= 10 ? est_PHY_INIT_FTM_COMP_20_40U_MHZ : est_PHY_INIT_FTM_COMP_20_40D_MHZ;
            return chan->chan <= 10 ? est_PHY_INIT_FTM_COMP_20_40U_MHZ_DIS : est_PHY_INIT_FTM_COMP_20_40D_MHZ_DIS;
        }

        if (ieee80211_sta_is_connected())
            return chan->chan <= 10 ? est_PHY_INIT_FTM_COMP_20_20U_MHZ : est_PHY_INIT_FTM_COMP_20_20D_MHZ;
        return chan->chan <= 10 ? est_PHY_INIT_FTM_COMP_20_20U_MHZ_DIS : est_PHY_INIT_FTM_COMP_20_20D_MHZ_DIS;
    }

    if (bw40) {
        if (cnx_is_any_node_connected())
            return chan->chan <= 10 ? est_PHY_RESP_FTM_COMP_40_40U_MHZ : est_PHY_RESP_FTM_COMP_40_40D_MHZ;
        return chan->chan <= 10 ? est_PHY_RESP_FTM_COMP_40_40U_MHZ_DIS : est_PHY_RESP_FTM_COMP_40_40D_MHZ_DIS;
    }

    if ((chan->second == WIFI_SECOND_CHAN_ABOVE && chan->chan >= 1 && chan->chan <= 9) ||
        (chan->second == WIFI_SECOND_CHAN_BELOW && chan->chan >= 5 && chan->chan <= 13)) {
        if (cnx_is_any_node_connected())
            return chan->chan <= 10 ? est_PHY_RESP_FTM_COMP_20_40U_MHZ : est_PHY_RESP_FTM_COMP_20_40D_MHZ;
        return chan->chan <= 10 ? est_PHY_RESP_FTM_COMP_20_40U_MHZ_DIS : est_PHY_RESP_FTM_COMP_20_40D_MHZ_DIS;
    }

    if (cnx_is_any_node_connected())
        return chan->chan <= 10 ? est_PHY_RESP_FTM_COMP_20_20U_MHZ : est_PHY_RESP_FTM_COMP_20_20D_MHZ;
    return chan->chan <= 10 ? est_PHY_RESP_FTM_COMP_20_20U_MHZ_DIS : est_PHY_RESP_FTM_COMP_20_20D_MHZ_DIS;
}

void ftm_record_t2t3_cb(const uint8_t *addr, uint8_t dialog_token, uint64_t t2, uint64_t t3, int8_t rssi,
                       uint32_t arg7)
{
    struct ftm_initiator *ini = s_ftm_initiator;
    uint8_t index;

    if (!ini || !dialog_token || !ini->report_data || (!ini->asap && ini->state != FTM_INITIATOR_MEASURE))
        return;

    if (!ini->first_dialog_token) {
        ini->first_dialog_token = dialog_token;
        index = 0;
    } else {
        index = dialog_token - ini->first_dialog_token;
    }

    if (index >= ini->report_capacity) {
        WIFI_LOGW(26, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5),
                  "FTM measurement index %d exceeds total count %d", index, ini->report_capacity);
        return;
    }

    t3 += ini->phy_comp;
    wifi_ftm_report_entry_t *entry = &ini->report_data[index];

    entry->t2 = t2 * 1562 + (t2 >> 1);
    entry->t3 = t3 * 1562 + (t3 >> 1);
    if (rssi != 127)
        entry->rssi = rssi;
}

static int public_send_action_ftm_req(struct ieee80211_node *ni, int category, int action, int arg)
{
    uint8_t source[6];
    struct esf_buf *eb;

    wifi_get_macaddr(WIFI_IF_STA, source);
    struct ftm_initiator *ini = s_ftm_initiator;
    uint8_t type = arg;
    uint8_t *frm = NULL;

    eb = ieee80211_getmgtframe(&frm, sizeof(struct ieee80211_frame), type ? 27 : 38);
    if (!eb) {
        WIFI_LOGE(9, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6), "Failed to allocate memory for FTM Request frame!");
        return ESP_ERR_NO_MEM;
    }

    memset(eb->desc->buf, 0, sizeof(struct ieee80211_frame));
    struct ieee80211_ftm_request *req = (struct ieee80211_ftm_request *)frm;

    req->category = IEEE80211_ACTION_CAT_PUBLIC;
    req->action = IEEE80211_ACTION_PUBLIC_FTM_REQUEST;
    req->trigger = type != FTM_REQUEST_STOP;
    frm += 3;
    if (!type) {
        memset(frm, 0, 2 + sizeof(struct ieee80211_ftm_params));

        bool asap = ini->asap;
        uint8_t ftms_per_burst = ini->ftms_per_burst;
        uint8_t num_bursts_exp = ini->num_bursts_exp;

        req->ftm_params_id = IEEE80211_ELEMID_FTM_PARAMS;
        req->ftm_params_len = sizeof(struct ieee80211_ftm_params);
        req->ftm_params.num_bursts_exp = num_bursts_exp;
        req->ftm_params.asap = asap;
        req->ftm_params.ftms_per_burst = ftms_per_burst;
        req->ftm_params.burst_duration = ini->burst_duration ? ini->burst_duration : 9;
        req->ftm_params.format_bw = ini->bw40 ? 11 : 8;
        req->ftm_params.burst_period = ini->burst_period;
        req->ftm_params.partial_tsf_no_pref = 1;
        frm += 2 + sizeof(struct ieee80211_ftm_params);
    }

    struct esf_dma_desc *desc = eb->desc;

    eb->prefix_len = sizeof(struct ieee80211_frame);
    eb->payload_len = frm - ((uint8_t *)desc->buf + sizeof(struct ieee80211_frame));
    desc->owner = 1;
    desc->eof = 1;
    desc->sosf = 0;
    desc->length = eb->prefix_len + eb->payload_len;
    struct ieee80211_frame *wh = (void *)desc->buf;

    if (eb->bit13)
        wh = (struct ieee80211_frame *)((uint8_t *)wh + 8);
    wh->i_fc[0] = IEEE80211_FC0_SUBTYPE_ACTION;
    wh->i_fc[1] = 0;
    wh->i_dur = 0;
    memcpy(wh->i_addr1, s_ftm_initiator->peer, 6);
    memcpy(wh->i_addr2, source, 6);
    memcpy(wh->i_addr3, ieee80211_ethbroadcast, 6);
    eb->txinfo->flags |= 0x4010;
    eb->txinfo->tid = 7;
    eb->txinfo->lmac_ac = 0;
    eb->txinfo->timestamp = hal_now();
    eb->txinfo->ifidx = 0;
    eb->txinfo->tx_cb_bitmap = 0x8000;
    eb->txinfo->sched = ic_get_default_sched();
    eb->txinfo->rate = 11;
    wh->i_seq = ni->ni_txseqs[IEEE80211_NONQOS_TID]++ << 4;
    if (ieee80211_post_hmac_tx(eb)) {
        WIFI_LOGE(10, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1), "ActTx: Posting to HMAC failed!");
        return -1;
    }

    return 0;
}

static int public_send_action_ftm_resp(struct ieee80211_node *ni, int category, int action,
                                       struct ftm_resp_action_arg *arg)
{
    wifi_interface_t ifx = ni->ni_vap != g_ic.ic_vap[WIFI_IF_STA];
    uint8_t *frm;
    struct ftm_resp_session *sess;
    struct esf_buf *eb;
    struct ieee80211_frame *wh;
    int64_t tsf = 0;
    size_t len;

    {
        uint8_t source[6];
        struct esf_dma_desc *desc;

        wifi_get_macaddr(ifx, source);
        sess = arg->session;
        if (!sess) {
            len = sizeof(struct ieee80211_frame) + sizeof(struct ieee80211_ftm_action) +
                  sizeof(struct ieee80211_ftm_params_ie);
        } else {
            len = sizeof(struct ieee80211_frame) + sizeof(struct ieee80211_ftm_action);
            if (arg->include_params)
                len += sizeof(struct ieee80211_ftm_params_ie);
            if (arg->include_tsf)
                len += sizeof(struct ieee80211_ftm_sync_info);
        }

        eb = ieee80211_getmgtframe(&frm, sizeof(struct ieee80211_frame), len);
        if (!eb)
            return ESP_ERR_NO_MEM;

        memset(eb->desc->buf, 0, len);
        struct ieee80211_ftm_action *body = (struct ieee80211_ftm_action *)frm;

        frm += sizeof(*body);
        memset(body, 0, sizeof(*body));
        body->category = IEEE80211_ACTION_CAT_PUBLIC;
        body->action = IEEE80211_ACTION_PUBLIC_FTM_RESPONSE;
        if (sess) {
            if (sess->asap || !arg->include_params)
                eb->txinfo->flags |= PP_TXINFO_FLAG_BIT28 | PP_TXINFO_FLAG_BIT29;
        }

        if (!sess) {
            struct ieee80211_ftm_params_ie *ie = (struct ieee80211_ftm_params_ie *)frm;

            ie->id = IEEE80211_ELEMID_FTM_PARAMS;
            ie->len = sizeof(ie->params);
            ie->params.status_indication = arg->status;
            ie->params.value = arg->status == FTM_STATUS_IND_FAILED ? arg->retry_after : 0;
            frm += sizeof(*ie);
            goto header;
        }

        if (arg->include_params) {
            body->dialog_token = sess->byte72;
            struct ieee80211_ftm_params_ie *ie = (struct ieee80211_ftm_params_ie *)frm;

            ie->id = IEEE80211_ELEMID_FTM_PARAMS;
            ie->len = sizeof(ie->params);
            ie->params.status_indication = FTM_STATUS_IND_SUCCESSFUL;
            ie->params.value = 0;
            ie->params.num_bursts_exp = sess->num_bursts_exp;
            ie->params.burst_duration = sess->burst_duration;
            ie->params.min_delta_ftm = sess->min_delta_ftm;
            if (sess->asap) {
                ie->params.partial_tsf = 0;
                ie->params.partial_tsf_no_pref = 1;
            } else {
                tsf = hal_get_tsf_time(1);
                int64_t target = ftm_resp_get_burst_inst_delay(sess, tsf);
                uint64_t delay = target - tsf;

                g_osi_funcs_p->_timer_arm(&sess->timer96, delay / 1000 + 500, false);
                ie->params.partial_tsf_no_pref = 0;
                ie->params.partial_tsf = target >> 10;
            }
            ie->params.asap_capable = 1;
            ie->params.asap = sess->asap;
            ie->params.ftms_per_burst = sess->measurements_per_burst;
            ie->params.format_bw = sess->format_bw;
            ie->params.burst_period = sess->burst_period;
            frm += sizeof(*ie);
        }

        if (arg->include_tsf) {
            struct ieee80211_ftm_sync_info *sync = (struct ieee80211_ftm_sync_info *)frm;

            if (!tsf)
                tsf = hal_get_tsf_time(1);
            sync->id = IEEE80211_ELEMID_EXTN;
            sync->len = sizeof(*sync) - 2;
            sync->ext_id = IEEE80211_ELEMID_EXT_FTM_SYNC_INFO;
            sync->tsf_sync = tsf;
            frm += sizeof(*sync);
        }

header:
        desc = eb->desc;
        eb->prefix_len = sizeof(struct ieee80211_frame);
        eb->payload_len = frm - ((uint8_t *)desc->buf + sizeof(struct ieee80211_frame));
        desc->owner = 1;
        desc->eof = 1;
        desc->sosf = 0;
        desc->length = eb->prefix_len + eb->payload_len;
        wh = (void *)desc->buf;

        if (eb->bit13)
            wh = (struct ieee80211_frame *)((uint8_t *)wh + 8);
        wh->i_fc[0] = IEEE80211_FC0_SUBTYPE_ACTION;
        wh->i_fc[1] = 0;
        wh->i_dur = 0;
        if (arg->session)
            memcpy(wh->i_addr1, arg->session->peer, 6);
        else
            memcpy(wh->i_addr1, arg->peer, 6);
        memcpy(wh->i_addr2, source, 6);
        memcpy(wh->i_addr3, ieee80211_ethbroadcast, 6);
    }

    struct esf_tx_info *txinfo = eb->txinfo;
    uint8_t bw40 = 0;

    txinfo->flags |= 0x4010;
    if ((txinfo->flags & PP_TXINFO_FLAG_BIT29) && arg->session)
        bw40 = arg->session->bw40;
    txinfo->rate = bw40 ? 16 : 11;
    txinfo->tid = 7;
    txinfo->lmac_ac = 0;
    txinfo->bit18 = bw40;
    txinfo->timestamp = hal_now();
    eb->txinfo->ifidx = ifx;
    if (eb->txinfo->flags & PP_TXINFO_FLAG_BIT29)
        eb->txinfo->tx_cb_bitmap = 0x4000;
    eb->txinfo->sched = ic_get_default_sched();

    uint16_t seq = ni->ni_txseqs[IEEE80211_NONQOS_TID]++;

    eb->seqno = seq;
    wh->i_seq = seq << 4;
    if (ieee80211_post_hmac_tx(eb)) {
        WIFI_LOGE(4, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1), "ActTx: Posting to HMAC failed!");
        return -1;
    }

    return 0;
}

bool ftm_is_supported(void)
{
    return (g_wifi_menuconfig.feature_caps & (CONFIG_FEATURE_FTM_INITIATOR_BIT | CONFIG_FEATURE_FTM_RESPONDER_BIT)) != 0;
}

uint8_t ftm_map_bw_param_to_phybw(uint8_t bw)
{
    if (bw == 11 || bw == 12)
        return WIFI_BW_HT40;

    return WIFI_BW_HT20;
}

bool ftm_is_responder_supported(void)
{
    if (!(g_wifi_menuconfig.feature_caps & CONFIG_FEATURE_FTM_RESPONDER_BIT))
        return false;

    return g_wifi_nvs->ap_ftm_responder != 0;
}

struct ftm_resp_session *ftm_get_resp_session_for_peer(const uint8_t *peer)
{
    for (int i = 0; i < FTM_RESP_SESSION_MAX; i++) {
        struct ftm_resp_session *sess = ftm_resp_ctx.sess[i];

        if (sess && !memcmp(peer, sess->peer, 6))
            return sess;
    }

    return NULL;
}

struct ftm_resp_session *ftm_get_resp_session_by_cookie(uint32_t cookie)
{
    for (int i = 0; i < FTM_RESP_SESSION_MAX; i++) {
        struct ftm_resp_session *sess = ftm_resp_ctx.sess[i];

        if (sess && sess->cookie == cookie)
            return sess;
    }

    return NULL;
}

int ftm_add_resp_session(struct ftm_resp_session *sess)
{
    uint32_t cookie;
    uint8_t i;

    for (i = 0; i < FTM_RESP_SESSION_MAX; i++) {
        if (ftm_resp_ctx.sess[i] && sess->asap)
            return -1;
    }

    for (i = 0; i < FTM_RESP_SESSION_MAX; i++) {
        if (!ftm_resp_ctx.sess[i])
            break;
    }
    if (i == FTM_RESP_SESSION_MAX)
        return -1;

    cookie = ic_get_random();
    if (ftm_get_resp_session_by_cookie(cookie)) {
        cookie = ic_get_random();
        if (ftm_get_resp_session_by_cookie(cookie))
            return -1;
    }

    ftm_resp_ctx.sess[i] = sess;
    sess->cookie = cookie;

    return 0;
}

void ftm_free_resp_session(struct ftm_resp_session *sess)
{
    int i;

    g_osi_funcs_p->_timer_disarm(&sess->timer76);
    g_osi_funcs_p->_timer_done(&sess->timer76);
    g_osi_funcs_p->_timer_disarm(&sess->timer96);
    g_osi_funcs_p->_timer_done(&sess->timer96);
    sess->cookie = 0;

    for (i = 0; i < FTM_RESP_SESSION_MAX; i++) {
        if (ftm_resp_ctx.sess[i] == sess)
            break;
    }
    if (i == FTM_RESP_SESSION_MAX)
        return;

    ftm_resp_ctx.sess[i] = NULL;
    g_osi_funcs_p->_free(sess);
}

void ftm_record_t1t4_cb(const uint8_t *addr, uint8_t dialog_token, uint64_t t1, uint64_t t4, int8_t rssi,
                        uint32_t arg7)
{
    struct ftm_resp_session *sess = ftm_get_resp_session_for_peer(addr);

    if (!sess)
        return;

    if (!dialog_token) {
        ftm_free_resp_session(sess);
        return;
    }

    if (!t1) {
        sess->dialog_token = dialog_token;
        return;
    }

    t1 += sess->phy_comp;
    sess->t1 = t1 * 1562 + (t1 >> 1);
    sess->t4 = t4 * 1562 + (t4 >> 1);
    sess->rssi = rssi;
    if (g_t1_offset_psec) {
        uint64_t t1_adjusted = sess->t1 + g_t1_offset_psec;

        if (sess->t4 != t1_adjusted)
            sess->t1 = t1_adjusted;
    }
    sess->dialog_token = dialog_token;
    sess->follow_up_token = dialog_token;
}

void ftm_set_t1t4_cb(void *arg)
{
    struct esf_buf *eb = arg;
    struct ieee80211_ftm_frame *frm = (struct ieee80211_ftm_frame *)eb->desc->buf;
    struct ftm_resp_session *sess;
    int len;
    uint8_t last_token;

    if (eb->bit13)
        frm = (struct ieee80211_ftm_frame *)((uint8_t *)frm + 8);

    len = eb->payload_len;
    sess = ftm_get_resp_session_for_peer(frm->wh.i_addr1);
    if (!sess)
        return;

    if (frm->dialog_token == 5 && hal_now() - sess->rx_time > 10000) {
        if (len >= 24 && len <= 34)
            return;

        if (frm->ftm_params.status_indication == 1) {
            frm->ftm_params.status_indication = 3;
            frm->ftm_params.value = 1;
            ftm_free_resp_session(sess);
            eb->txinfo->flags |= PP_TXINFO_FLAG_BIT28;
        }
    }

    if (frm->dialog_token)
        return;

    last_token = sess->byte28;
    frm->follow_up_token = sess->follow_up_token;
    if (!sess->asap)
        last_token += 5;
    else
        last_token += 4;
    if (sess->dialog_token != last_token - 1)
        frm->dialog_token = ++sess->dialog_token;
    else
        frm->dialog_token = 0;

    if (sess->t1 && sess->t4) {
        *(uint32_t *)frm->tod = sess->t1;
        *(uint16_t *)&frm->tod[4] = sess->t1 >> 32;
        *(uint32_t *)frm->toa = sess->t4;
        *(uint16_t *)&frm->toa[4] = sess->t4 >> 32;
    }
}

void ftm_responder_cleanup(void)
{
    for (int i = 0; i < FTM_RESP_SESSION_MAX; i++) {
        if (!ftm_resp_ctx.sess[i])
            continue;

        g_osi_funcs_p->_timer_disarm(&ftm_resp_ctx.sess[i]->timer76);
        g_osi_funcs_p->_timer_done(&ftm_resp_ctx.sess[i]->timer76);
        g_osi_funcs_p->_timer_disarm(&ftm_resp_ctx.sess[i]->timer96);
        g_osi_funcs_p->_timer_done(&ftm_resp_ctx.sess[i]->timer96);
        ftm_resp_ctx.sess[i]->cookie = 0;
        g_osi_funcs_p->_free(ftm_resp_ctx.sess[i]);
        ftm_resp_ctx.sess[i] = NULL;
    }
}

void ftm_resp_get_burst_slot(uint8_t *slot)
{
    uint8_t used = 0;

    for (int i = 0; i < FTM_RESP_SESSION_MAX; i++) {
        if (ftm_resp_ctx.sess[i])
            used |= ftm_resp_ctx.sess[i]->burst_slot;
    }

    for (int i = 0; i < FTM_BURST_SLOT_NUM; i++) {
        if (!((used >> i) & 1)) {
            *slot = 1 << i;
            return;
        }
    }
}

void ieee80211_ftm_sess_timeout_process(void *arg)
{
    struct ftm_resp_session *sess = ftm_get_resp_session_by_cookie((uint32_t)arg);

    if (sess)
        ftm_free_resp_session(sess);
}

void ieee80211_tx_ftm_msmt_process(void *arg)
{
    struct ftm_resp_session *sess = ftm_get_resp_session_by_cookie((uint32_t)arg);
    struct ftm_resp_action_arg action;

    memset(action.peer, 0, sizeof(action) - offsetof(struct ftm_resp_action_arg, peer));

    if (sess && sess->ni) {
        if (sess->measurements_remaining == sess->measurements_per_burst)
            action.include_tsf = 1;
        action.session = sess;
        ieee80211_send_action(sess->ni, IEEE80211_ACTION_CAT_PUBLIC, IEEE80211_ACTION_PUBLIC_FTM_RESPONSE, &action);
        sess->measurements_remaining--;
        if (sess->measurements_remaining > 0) {
            g_osi_funcs_p->_timer_disarm(&sess->timer76);
            g_osi_funcs_p->_timer_done(&sess->timer76);
            g_osi_funcs_p->_timer_setfn(&sess->timer76, (void (*)(void *))ftm_send_msmt_pkt, arg);
            g_osi_funcs_p->_timer_arm_us(&sess->timer76, sess->measurement_interval, false);
        } else if (sess->bursts_remaining) {
            sess->bursts_remaining--;
        }
    }
}

struct ftm_resp_session *ftm_create_responder_session(uint8_t *status, const uint8_t *peer,
                                                      const struct ieee80211_ftm_params *req)
{
    struct ftm_resp_session *sess = g_osi_funcs_p->_wifi_zalloc(sizeof(*sess));

    if (!sess) {
        *status = 0;
        return NULL;
    }

    memcpy(sess->peer, peer, sizeof(sess->peer));
    if (ftm_resp_allocate_para(sess, req)) {
        *status = FTM_STATUS_IND_INCAPABLE;
        g_osi_funcs_p->_free(sess);
        return NULL;
    }

    if (ftm_add_resp_session(sess)) {
        *status = FTM_STATUS_IND_FAILED;
        g_osi_funcs_p->_free(sess);
        return NULL;
    }

    sess->phy_comp = ftm_get_phy_comp(1, chm_get_home_channel(), sess->bw40);
    sess->dialog_token = 5;
    sess->byte72 = 5;
    sess->byte28 = sess->measurements_per_burst * sess->bursts_remaining;
    *status = FTM_STATUS_IND_SUCCESSFUL;

    return sess;
}

void ftm_send_initial_resp(struct ieee80211_node *ni, const uint8_t *peer, const struct ieee80211_ftm_params *req)
{
    struct ftm_resp_action_arg action = {0};
    struct ftm_resp_session *sess;

    action.include_params = 1;
    memcpy(action.peer, peer, sizeof(action.peer));

    if (cnx_is_any_node_connecting()) {
        action.status = FTM_STATUS_IND_FAILED;
        action.retry_after = 2;
        ieee80211_send_action(ni, IEEE80211_ACTION_CAT_PUBLIC, IEEE80211_ACTION_PUBLIC_FTM_RESPONSE, &action);
        return;
    }

    sess = ftm_create_responder_session(&action.status, peer, req);
    if (action.status == FTM_STATUS_IND_SUCCESSFUL) {
        sess->ni = ni;
        g_osi_funcs_p->_timer_disarm(&sess->timer96);
        g_osi_funcs_p->_timer_done(&sess->timer96);
        g_osi_funcs_p->_timer_setfn(&sess->timer96, (void (*)(void *))ftm_session_timeout, (void *)sess->cookie);
        action.session = sess;
        action.include_tsf = 1;
        if (req->asap) {
            ieee80211_send_action(ni, IEEE80211_ACTION_CAT_PUBLIC, IEEE80211_ACTION_PUBLIC_FTM_RESPONSE, &action);
            sess->measurements_remaining--;
            g_osi_funcs_p->_timer_disarm(&sess->timer76);
            g_osi_funcs_p->_timer_done(&sess->timer76);
            g_osi_funcs_p->_timer_setfn(&sess->timer76, (void (*)(void *))ftm_send_msmt_pkt, (void *)sess->cookie);
            g_osi_funcs_p->_timer_arm_us(&sess->timer76, sess->measurement_interval, false);
        } else {
            ieee80211_send_action(ni, IEEE80211_ACTION_CAT_PUBLIC, IEEE80211_ACTION_PUBLIC_FTM_RESPONSE, &action);
        }
        sess->rx_time = ni->ni_last_rx_time;
        return;
    }

    if (action.status == 0)
        return;

    if (action.status == FTM_STATUS_IND_FAILED)
        action.retry_after = 2;
    ieee80211_send_action(ni, IEEE80211_ACTION_CAT_PUBLIC, IEEE80211_ACTION_PUBLIC_FTM_RESPONSE, &action);
}

static int public_recv_action_ftm_req(struct ieee80211_node *ni, const struct ieee80211_frame *wh, const uint8_t *frm,
                                      const uint8_t *efrm)
{
    const struct ieee80211_ftm_params *params = NULL;
    struct ftm_resp_session *sess;
    const uint8_t *ie;

    if (!ftm_is_responder_supported())
        return 0;

    for (ie = frm + 3;; ie += ie[1] + 2) {
        size_t left = efrm - ie;

        if (left < 2)
            break;

        if (left < ie[1] + 2u) {
            WIFI_LOGE(2, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5), "Invalid IE length - %d for IE Tagged 0x%x",
                      ie[1], ie[0]);
            break;
        }

        switch (ie[0]) {
        case IEEE80211_ELEMID_FTM_PARAMS:
            params = (const struct ieee80211_ftm_params *)(ie + 2);
            break;
        case IEEE80211_ELEMID_MEASREQ:
        case IEEE80211_ELEMID_VENDOR:
        case IEEE80211_ELEMID_EXTN:
            break;
        default:
            WIFI_LOGE(3, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5), "Unknown Element Id - 0x%x!", ie[0]);
            break;
        }
    }

    sess = ftm_get_resp_session_for_peer(wh->i_addr2);
    if (params) {
        if (!sess)
            ftm_send_initial_resp(ni, wh->i_addr2, params);
        return 0;
    }

    if (!sess)
        return 0;

    g_osi_funcs_p->_timer_disarm(&sess->timer96);
    g_osi_funcs_p->_timer_done(&sess->timer96);
    g_osi_funcs_p->_timer_setfn(&sess->timer96, (void (*)(void *))ftm_session_timeout, (void *)sess->cookie);
    if (frm[2]) {
        sess->measurements_remaining = sess->measurements_per_burst;
        if (sess->bursts_remaining)
            g_osi_funcs_p->_timer_arm(&sess->timer96, sess->burst_period * 100 + 500, false);
        g_osi_funcs_p->_timer_disarm(&sess->timer76);
        g_osi_funcs_p->_timer_done(&sess->timer76);
        g_osi_funcs_p->_timer_setfn(&sess->timer76, (void (*)(void *))ftm_send_msmt_pkt, (void *)sess->cookie);
        g_osi_funcs_p->_timer_arm_us(&sess->timer76, sess->measurement_interval, false);
    } else {
        ftm_free_resp_session(sess);
    }

    return 0;
}

esp_err_t ftm_responder_set_offset(int offset_cm)
{
    g_t1_offset_psec = offset_cm * 1000 / 15;

    return ESP_OK;
}

bool ftm_is_initiator_supported(void)
{
    return (g_wifi_menuconfig.feature_caps & CONFIG_FEATURE_FTM_INITIATOR_BIT) != 0;
}

int ftm_get_estimated_dist(int rtt)
{
    return rtt * 15;
}

void ftm_initiator_post_event(wifi_ftm_status_t status)
{
    struct ftm_initiator *ini;
    wifi_event_ftm_report_t event;

    memset(&event, 0, sizeof(event));
    ini = s_ftm_initiator;
    memcpy(event.peer_mac, ini->peer, sizeof(event.peer_mac));
    event.status = status;
    if (status == FTM_STATUS_SUCCESS) {
        if (ini->report_num_entries) {
            event.rtt_raw = ini->rtt_raw;
            event.dist_est = ftm_get_estimated_dist(event.rtt_raw);
            event.rtt_est = event.dist_est / 15;
            event.ftm_report_num_entries = ini->report_num_entries;
            ini->report_num_entries = 0;
        }
    }
    wifi_event_post(WIFI_EVENT_FTM_REPORT, &event, sizeof(event));
}

wifi_ftm_status_t ftm_parse_data(void)
{
    struct ftm_initiator *ini = s_ftm_initiator;
    wifi_ftm_report_entry_t *report = ini->report_data;
    wifi_ftm_report_entry_t *entry = report;
    int64_t rtt_sum = 0;
    int64_t rtt_avg;
    int rssi_sum = 0;
    uint32_t i;
    int valid = 0;

    if (!report) {
        WIFI_LOGE(5, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1), "FTM report data is NULL!");
        return FTM_STATUS_NO_VALID_MSMT;
    }

    for (i = 0; i < ini->report_capacity - 1; i++, entry++) {
        int64_t rtt;

        if (!entry->t1 || !entry->t2 || !entry->t3 || !entry->t4 || entry->t4 < entry->t1 || entry->t3 < entry->t2) {
            entry->rtt = UINT32_MAX;
            continue;
        }

        rtt = (entry->t4 - entry->t1) - (entry->t3 - entry->t2);
        if (rtt < -24992) {
            entry->rtt = UINT32_MAX;
            continue;
        }

        if (rtt > 10000000) {
            entry->rtt = UINT32_MAX;
            continue;
        }

        entry->rtt = rtt;
        if (rtt > 0) {
            rtt_sum += rtt;
            valid++;
            rssi_sum += entry->rssi;
        }
    }

    if (!ini->report_num_entries) {
        WIFI_LOGE(6, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1), "No FTM Measurements received from responder!");
        return FTM_STATUS_NO_VALID_MSMT;
    }

    if (g_ftm_report_data)
        g_osi_funcs_p->_free(g_ftm_report_data);
    g_ftm_report_data = report;
    ini->report_data = NULL;
    g_ftm_report_num_entries = ini->report_num_entries;

    if (!valid) {
        WIFI_LOGE(7, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1),
                  "No valid FTM Measurements found out of %d received measurements!", ini->report_num_entries);
        g_osi_funcs_p->_free(g_ftm_report_data);
        g_ftm_report_data = NULL;
        return FTM_STATUS_NO_VALID_MSMT;
    }

    rtt_avg = rtt_sum / valid;
    WIFI_LOGW(8, WIFI_LOG_MODULE_5, WIFI_LOG_SUBMODULE(13),
              "FTM session ends with %d valid readings out of %d readings received, Avg raw RTT: %lld.%lld nSec, "
              "Avg RSSI: %d",
              valid, ini->report_num_entries, rtt_avg / 1000, rtt_avg % 1000, rssi_sum / valid);
    ini->rtt_raw = rtt_avg / 1000;

    return FTM_STATUS_SUCCESS;
}

void ftm_initiator_session_end(void)
{
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_STA];
    wifi_roc_req_t req;

    if (!s_ftm_initiator)
        return;

    if (s_ftm_initiator->offchan) {
        memset(&req, 0, sizeof(req));
        offchan_roc_req(&req, 2);
    } else {
        pm_wake_done();
        if (vap && vap->iv_bss) {
            cnx_sta_pm(1, vap->iv_bss);
            ic_rx_enable_bssid_check(0);
        }
    }

    g_osi_funcs_p->_timer_disarm(&ftmr_timer);
    g_osi_funcs_p->_timer_done(&ftmr_timer);
    g_osi_funcs_p->_timer_disarm(&ftm_req_expiry_timer);
    g_osi_funcs_p->_timer_done(&ftm_req_expiry_timer);
    ftm_initiator_post_event(ftm_parse_data());
    g_osi_funcs_p->_free(s_ftm_initiator);
    s_ftm_initiator = NULL;
}

void ftm_initiator_session_abort(int status)
{
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_STA];
    wifi_roc_req_t req;

    if (s_ftm_initiator->offchan) {
        memset(&req, 0, sizeof(req));
        offchan_roc_req(&req, 2);
    } else {
        pm_wake_done();
        if (vap && vap->iv_bss) {
            cnx_sta_pm(1, vap->iv_bss);
            ic_rx_enable_bssid_check(0);
        }
    }

    g_osi_funcs_p->_timer_disarm(&ftmr_timer);
    g_osi_funcs_p->_timer_done(&ftmr_timer);
    g_osi_funcs_p->_timer_disarm(&ftm_req_expiry_timer);
    g_osi_funcs_p->_timer_done(&ftm_req_expiry_timer);
    ftm_initiator_post_event(status);
    g_osi_funcs_p->_free(s_ftm_initiator);
    s_ftm_initiator = NULL;
}

void ieee80211_ftm_request_txcb(struct esf_buf *eb)
{
    struct ieee80211_frame *wh = (struct ieee80211_frame *)eb->desc->buf;

    if (eb->bit13)
        wh = (struct ieee80211_frame *)((uint8_t *)wh + 8);

    if (wh->i_fc[0] & IEEE80211_FC0_TYPE_MASK)
        return;

    if ((wh->i_fc[0] & IEEE80211_FC0_SUBTYPE_MASK) != IEEE80211_FC0_SUBTYPE_ACTION)
        return;

    if (s_ftm_initiator && s_ftm_initiator->state && !((uint8_t *)wh)[26])
        ftm_initiator_session_abort(FTM_STATUS_USER_TERM);
}

void ieee80211_send_ftmr_process(void *arg)
{
    struct ftm_initiator *ini = s_ftm_initiator;

    ieee80211_send_action(ini->ni, IEEE80211_ACTION_CAT_PUBLIC, IEEE80211_ACTION_PUBLIC_FTM_REQUEST, (void *)1);
    ini->word32--;
    if (ini->word32) {
        g_osi_funcs_p->_timer_disarm(&ftmr_timer);
        g_osi_funcs_p->_timer_done(&ftmr_timer);
        g_osi_funcs_p->_timer_setfn(&ftmr_timer, (void (*)(void *))ftm_send_request, arg);
        g_osi_funcs_p->_timer_arm(&ftmr_timer, ini->burst_period * 100 + 1, false);
    } else {
        g_osi_funcs_p->_timer_disarm(&ftm_req_expiry_timer);
        g_osi_funcs_p->_timer_done(&ftm_req_expiry_timer);
        g_osi_funcs_p->_timer_setfn(&ftm_req_expiry_timer, (void (*)(void *))ftm_request_timeout, ini);
        g_osi_funcs_p->_timer_arm_us(&ftm_req_expiry_timer, ini->burst_duration_us, false);
    }
}

int ftm_initiator_process_resp(const struct ieee80211_ftm_params *params, uint32_t tsf)
{
    struct ftm_initiator *ini = s_ftm_initiator;
    uint32_t delay;

    memcpy(&ini->resp_params, params, sizeof(*params));
    if (ini->bw40 && ftm_map_bw_param_to_phybw(params->format_bw) != WIFI_BW_HT40) {
        ini->bw40 = 0;
        ini->phy_comp = ftm_get_phy_comp(0, chm_get_current_channel(), 0);
    }

    if (params->partial_tsf) {
        uint16_t offset = params->partial_tsf - (tsf >> 10);

        if (!params->asap) {
            if (offset < 0xf800)
                ini->start_delay = offset << 10;
        } else if (offset >= 0xf800) {
            ini->word68 = (0x10000 - offset) << 10;
        }
    } else {
        ini->start_delay = 200000;
    }

    g_osi_funcs_p->_timer_disarm(&ftm_req_expiry_timer);
    g_osi_funcs_p->_timer_done(&ftm_req_expiry_timer);
    ini->word32 = 1 << ini->num_bursts_exp;
    ini->report_capacity = params->ftms_per_burst << ini->num_bursts_exp;
    if (ini->report_data) {
        g_osi_funcs_p->_free(ini->report_data);
        ini->report_data = NULL;
    }

    ini->report_data = g_osi_funcs_p->_wifi_zalloc(ini->report_capacity * sizeof(wifi_ftm_report_entry_t));
    if (!ini->report_data) {
        WIFI_LOGE(11, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1), "Failed to allocate for FTM report!");
        return ESP_ERR_NO_MEM;
    }

    if (ini->num_bursts_exp) {
        if (params->burst_period * 100000 < (125u << (params->burst_duration - 1))) {
            WIFI_LOGE(12, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5),
                      "Invalid Burst Period(%d), Burst Duration(%d) configuration!",
                      params->burst_period, params->burst_duration);
            ini->burst_period = 2;
        } else {
            ini->burst_period = params->burst_period;
        }
    }

    ini->burst_duration_us = 125 << (params->burst_duration - 1);
    if (ini->asap) {
        if (!ini->num_bursts_exp) {
            g_osi_funcs_p->_timer_setfn(&ftm_req_expiry_timer, (void (*)(void *))ftm_request_timeout, ini);
            g_osi_funcs_p->_timer_arm_us(&ftm_req_expiry_timer, ini->burst_duration_us, false);
            ini->word32--;
            WIFI_LOGW(13, WIFI_LOG_MODULE_5, WIFI_LOG_SUBMODULE(13),
                      "Starting FTM session with %02x:%02x:%02x:%02x:%02x:%02x",
                      ini->peer[0], ini->peer[1], ini->peer[2], ini->peer[3], ini->peer[4], ini->peer[5]);
            goto out;
        }
        uint32_t offset = ini->word68;

        delay = params->burst_period * 100000;
        if (offset < delay)
            delay -= offset;
    } else {
        delay = ini->start_delay;
    }

    g_osi_funcs_p->_timer_disarm(&ftmr_timer);
    g_osi_funcs_p->_timer_done(&ftmr_timer);
    if (delay > 30000000) {
        WIFI_LOGW(14, WIFI_LOG_MODULE_5, WIFI_LOG_SUBMODULE(13), "Start time delay for FTM too high! (%u uSec)", delay);
        s_ftm_initiator->state = FTM_INITIATOR_IDLE;
        return -1;
    }

    WIFI_LOGW(15, WIFI_LOG_MODULE_5, WIFI_LOG_SUBMODULE(13),
              "Starting FTM session with %02x:%02x:%02x:%02x:%02x:%02x in %u mSec",
              ini->peer[0], ini->peer[1], ini->peer[2], ini->peer[3], ini->peer[4], ini->peer[5], delay / 1000);
    g_osi_funcs_p->_timer_setfn(&ftmr_timer, (void (*)(void *))ftm_send_request, ini);
    g_osi_funcs_p->_timer_arm_us(&ftmr_timer, delay, false);

out:
    WIFI_LOGW(16, WIFI_LOG_MODULE_5, WIFI_LOG_SUBMODULE(13),
              "Mode: %s, Bursts: %d, FTM's per burst: %d, Burst Period: %dmSec, Burst Duration: %duSec",
              ini->asap ? "ASAP" : "non-ASAP", 1 << ini->num_bursts_exp, ini->ftms_per_burst,
              ini->burst_period * 100, ini->burst_duration_us);
    s_ftm_initiator->state = FTM_INITIATOR_MEASURE;

    return 0;
}

static int public_recv_action_ftm_resp(struct ieee80211_node *ni, const struct ieee80211_frame *wh, const uint8_t *frm,
                                       const uint8_t *efrm)
{
    struct ftm_initiator *ini = s_ftm_initiator;
    const struct ieee80211_ftm_action *action = (const struct ieee80211_ftm_action *)frm;
    const struct ieee80211_ftm_params *params = NULL;
    uint32_t tsf_sync = 0;
    const uint8_t *ie;

    if (!ini || !ini->state)
        return 0;

    for (ie = frm + sizeof(*action);; ie += ie[1] + 2) {
        size_t left = efrm - ie;

        if (left < 2)
            break;

        if (left < ie[1] + 2u) {
            WIFI_LOGE(17, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5), "Invalid IE length - %d for IE Tagged 0x%x",
                      ie[1], ie[0]);
            break;
        }

        switch (ie[0]) {
        case IEEE80211_ELEMID_FTM_PARAMS:
            params = (const struct ieee80211_ftm_params *)(ie + 2);
            ini->asap = params->asap;
            if (ini->num_bursts_exp)
                ini->num_bursts_exp = params->num_bursts_exp;
            break;
        case IEEE80211_ELEMID_EXTN:
            if (ie[2] == IEEE80211_ELEMID_EXT_FTM_SYNC_INFO)
                tsf_sync = ((const struct ieee80211_ftm_sync_info *)ie)->tsf_sync;
            break;
        case IEEE80211_ELEMID_MEASREP:
        case IEEE80211_ELEMID_VENDOR:
            break;
        default:
            WIFI_LOGE(18, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5), "Unknown Element Id - 0x%x!", ie[0]);
            break;
        }
    }

    if (ini->asap || s_ftm_initiator->state == FTM_INITIATOR_MEASURE) {
        if (!action->dialog_token) {
            ftm_initiator_session_end();
            return 0;
        }

        if (action->follow_up_token) {
            uint8_t index = action->follow_up_token - ini->first_dialog_token;

            if (index >= 64 || !ini->report_data)
                return 0;

            wifi_ftm_report_entry_t *entry = &ini->report_data[index];

            if (!entry->dlog_token) {
                entry->dlog_token = action->follow_up_token;
                entry->t1 = LE_READ_4(action->tod) | (uint64_t)LE_READ_2(action->tod + 4) << 32;
                entry->t4 = LE_READ_4(action->toa) | (uint64_t)LE_READ_2(action->toa + 4) << 32;
                ini->report_num_entries++;
            }
            ini->byte37++;
        }
    }

    if (ini->state != FTM_INITIATOR_MEASURE) {
        if (!params)
            return 0;

        if (params->status_indication == FTM_STATUS_IND_SUCCESSFUL) {
            if (ftm_initiator_process_resp(params, tsf_sync))
                ftm_initiator_session_abort(FTM_STATUS_FAIL);
            return 0;
        }

        if (params->status_indication == FTM_STATUS_IND_FAILED && params->value && params->value <= 3) {
            uint8_t retry_after = params->value * 1000;

            g_osi_funcs_p->_timer_disarm(&ftm_req_expiry_timer);
            g_osi_funcs_p->_timer_done(&ftm_req_expiry_timer);
            g_osi_funcs_p->_timer_setfn(&ftm_req_expiry_timer, (void (*)(void *))ftm_request_timeout, ini);
            g_osi_funcs_p->_timer_arm(&ftm_req_expiry_timer, retry_after, false);
            return 0;
        }

        ftm_initiator_session_abort(FTM_STATUS_CONF_REJECTED);
        return 0;
    }

    if (ini->report_num_entries == ini->report_capacity - 1)
        ftm_initiator_session_end();

    return 0;
}

int ftm_initiator_offchan_negotiate_sess(void)
{
    int ret = -1;

    if (s_ftm_initiator) {
        ret = ftm_initiator_negotiate_session(s_ftm_initiator);
        if (ret)
            ftm_initiator_session_abort(FTM_STATUS_FAIL);
    }

    return ret;
}

int ftm_initiator_start_session(struct ftm_initiator *ini)
{
    struct chm_chan chan;
    wifi_roc_req_t req;
    uint8_t burst_duration;
    uint32_t burst_ms;

    ini->first_dialog_token = 0;
    if (!ini->offchan) {
        ini->phy_comp = ftm_get_phy_comp(0, chm_get_current_channel(), ini->bw40);
        return ftm_initiator_negotiate_session(ini);
    }

    chan.chan = ini->channel;
    chan.second = 0;
    if ((chm_get_band_from_chan(chan.chan) == WIFI_BAND_2G ? g_ic.sta_bandwidth : g_ic.sta_bandwidth_5g) == WIFI_BW40) {
        chm_set_snd_chan(&chan);
        ini->bw40 = (chan.second == WIFI_SECOND_CHAN_ABOVE && chan.chan >= 1 && chan.chan <= 9) ||
                    (chan.second == WIFI_SECOND_CHAN_BELOW && chan.chan >= 5 && chan.chan <= 13);
    }

    ini->phy_comp = ftm_get_phy_comp(0, &chan, ini->bw40);
    burst_duration = ini->burst_duration;
    burst_ms = (125u << (burst_duration - 1)) / 1000;
    memset(&req, 0, sizeof(req));
    req.type = WIFI_ROC_REQ;
    req.channel = chan.chan;
    req.sec_channel = chan.second;
    req.wait_time_ms = burst_ms + 30;

    return offchan_roc_req(&req, 2);
}

void ieee80211_ftm_req_timeout_process(void *arg)
{
    struct ftm_initiator *ini = s_ftm_initiator;

    if (!ini)
        return;

    if (ini->state == FTM_INITIATOR_MEASURE) {
        if (!ini->word32)
            ftm_initiator_session_end();
    } else if (ini->state == FTM_INITIATOR_REQUEST) {
        if (!ini->offchan && ini->byte36 <= 2) {
            ini->state = FTM_INITIATOR_IDLE;
            if (ftm_initiator_start_session(ini))
                ftm_initiator_session_abort(FTM_STATUS_FAIL);
        } else {
            ftm_initiator_session_abort(FTM_STATUS_NO_RESPONSE);
        }
    }
}

esp_err_t ftm_start_initiator_local(const wifi_ftm_initiator_cfg_t *config)
{
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_STA];
    struct ftm_initiator *ini;
    esp_err_t ret;

    if (!vap) {
        WIFI_LOGE(19, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1), "STA is not created!");
        ret = -1;
        goto fail;
    }

    uint8_t zero_mac[6] = {0};
    struct chm_chan chan = {0};
    struct ieee80211_node *ni = vap->node232;

    if (g_ftm_report_data) {
        g_osi_funcs_p->_free(g_ftm_report_data);
        g_ftm_report_data = NULL;
    }

    if (s_ftm_initiator)
        ftm_initiator_session_abort(FTM_STATUS_USER_TERM);

    s_ftm_initiator = g_osi_funcs_p->_wifi_zalloc(sizeof(*s_ftm_initiator));
    ini = s_ftm_initiator;
    if (!ini) {
        WIFI_LOGE(20, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1), "Failed to allocate for FTM Initiator session");
        ret = ESP_ERR_NO_MEM;
        goto fail;
    }

    switch (config->frm_count) {
    case 0:
        ini->num_bursts_exp = 15;
        ini->ftms_per_burst = 0;
        break;
    case 8:
        ini->num_bursts_exp = 0;
        ini->ftms_per_burst = 8;
        ini->asap = true;
        break;
    case 16:
        ini->num_bursts_exp = 1;
        ini->ftms_per_burst = 8;
        break;
    case 24:
        ini->num_bursts_exp = 2;
        ini->ftms_per_burst = 6;
        break;
    case 32:
        ini->num_bursts_exp = 3;
        ini->ftms_per_burst = 4;
        break;
    case 64:
        ini->num_bursts_exp = 3;
        ini->ftms_per_burst = 8;
        break;
    default:
        WIFI_LOGW(21, WIFI_LOG_MODULE_5, WIFI_LOG_SUBMODULE(13),
                  "Invalid value(%d) for Frm Count, Valid options - 0/8/16/24/32/64", config->frm_count);
        ret = ESP_ERR_INVALID_ARG;
        goto fail;
    }

    ini->burst_period = config->burst_period;
    ini->second_chan = 0;
    if (ieee80211_sta_is_connected()) {
        struct ieee80211_node *bss = vap->iv_bss;

        ic_rx_disable_bssid_check(vap != g_ic.ic_vap[WIFI_IF_STA]);
        ini->channel = bss->ni_channel.chan;
        if (!memcmp(config->resp_mac, zero_mac, sizeof(zero_mac)) ||
            !memcmp(config->resp_mac, vap->iv_bssid, sizeof(vap->iv_bssid))) {
            memcpy(ini->peer, vap->iv_bssid, sizeof(ini->peer));
            if ((bss->ni_channel.second == WIFI_SECOND_CHAN_ABOVE && bss->ni_channel.chan >= 1 &&
                 bss->ni_channel.chan <= 9) ||
                (bss->ni_channel.second == WIFI_SECOND_CHAN_BELOW && bss->ni_channel.chan >= 5 &&
                 bss->ni_channel.chan <= 13)) {
                ini->bw40 = 1;
                ini->second_chan = bss->ni_channel.second;
            }
            goto start;
        }

        if (ini->channel != config->channel) {
            ini->asap = true;
            ini->offchan = 1;
            ini->ftms_per_burst = 8;
            ini->num_bursts_exp = 0;
            ini->burst_period = 0;
            ini->burst_duration = 10;
            ini->channel = config->channel;
        } else {
            uint8_t second = bss->ni_channel.second;

            if ((second == WIFI_SECOND_CHAN_ABOVE && ini->channel >= 1 && ini->channel <= 9) ||
                (second == WIFI_SECOND_CHAN_BELOW && ini->channel >= 5 && ini->channel <= 13)) {
                ini->bw40 = 1;
                ini->second_chan = second;
            }
        }
    } else {
        struct chm_chan *home = chm_get_home_channel();

        ini->channel = home->chan;
        if (g_wifi_nvs->mode == WIFI_MODE_APSTA) {
            if (home->chan != config->channel) {
                ini->asap = true;
                ini->offchan = 1;
                ini->ftms_per_burst = 8;
                ini->num_bursts_exp = 0;
                ini->burst_period = 0;
                ini->burst_duration = 10;
                ini->channel = config->channel;
            } else {
                if ((home->second == WIFI_SECOND_CHAN_ABOVE && home->chan >= 1 && home->chan <= 9) ||
                    (home->second == WIFI_SECOND_CHAN_BELOW && home->chan >= 5 && home->chan <= 13)) {
                    ini->bw40 = 1;
                    ini->second_chan = home->second;
                }
            }
        } else {
            chan.chan = config->channel;
            chan.second = 0;
            if ((chm_get_band_from_chan(config->channel) == WIFI_BAND_2G ? g_ic.sta_bandwidth
                                                                          : g_ic.sta_bandwidth_5g) == WIFI_BW_HT40) {
                chm_set_snd_chan(&chan);
                ini->bw40 = (chan.second == WIFI_SECOND_CHAN_ABOVE && chan.chan >= 1 && chan.chan <= 9) ||
                            (chan.second == WIFI_SECOND_CHAN_BELOW && chan.chan >= 5 && chan.chan <= 13);
                ini->second_chan = chan.second;
            }
            chm_set_home_channel(&chan);
            chm_set_current_channel(&chan);
        }
    }
    memcpy(ini->peer, config->resp_mac, sizeof(ini->peer));

start:
    ini->ni = ni;
    ret = ftm_initiator_start_session(ini);
    if (!ret)
        return ret;

fail:
    if (s_ftm_initiator) {
        g_osi_funcs_p->_free(s_ftm_initiator);
        s_ftm_initiator = NULL;
    }

    return ret;
}

int ftm_initiator_end_session_local(void)
{
    if (!s_ftm_initiator || !s_ftm_initiator->state)
        return 0;

    if (s_ftm_initiator->state == FTM_INITIATOR_MEASURE)
        ieee80211_send_action(s_ftm_initiator->ni, IEEE80211_ACTION_CAT_PUBLIC,
                              IEEE80211_ACTION_PUBLIC_FTM_REQUEST, (void *)FTM_REQUEST_STOP);
    else
        ftm_initiator_session_abort(FTM_STATUS_USER_TERM);

    return 0;
}

__attribute__((weak)) void ftm_initiator_cleanup(void)
{
    if (s_ftm_initiator) {
        g_osi_funcs_p->_timer_disarm(&ftmr_timer);
        g_osi_funcs_p->_timer_done(&ftmr_timer);
        g_osi_funcs_p->_timer_disarm(&ftm_req_expiry_timer);
        g_osi_funcs_p->_timer_done(&ftm_req_expiry_timer);
        ftm_initiator_post_event(FTM_STATUS_USER_TERM);
        g_osi_funcs_p->_free(s_ftm_initiator);
        s_ftm_initiator = NULL;
    }

    if (g_ftm_report_data) {
        g_osi_funcs_p->_free(g_ftm_report_data);
        g_ftm_report_data = NULL;
    }
}

esp_err_t ftm_initiator_get_report_local(wifi_ftm_report_entry_t *report, uint8_t num_entries)
{
    if (report) {
        if (!num_entries || !g_ftm_report_data)
            return ESP_FAIL;

        if (num_entries > g_ftm_report_num_entries)
            num_entries = g_ftm_report_num_entries;
        memcpy(report, g_ftm_report_data, num_entries * sizeof(*report));
        g_osi_funcs_p->_free(g_ftm_report_data);
        g_ftm_report_data = NULL;
    } else if (g_ftm_report_data) {
        g_osi_funcs_p->_free(g_ftm_report_data);
        g_ftm_report_data = NULL;
    }

    return ESP_OK;
}

esp_err_t ftm_validate_initiator_config(const wifi_ftm_initiator_cfg_t *config)
{
    uint8_t zero_mac[6] = {0};

    if (config->frm_count) {
        switch (config->frm_count) {
        case 8:
        case 16:
        case 24:
        case 32:
        case 64:
            break;
        default:
            WIFI_LOGE(22, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1),
                      "Invalid value(%d) for Frm Count, Valid options - 0/8/16/24/32/64", config->frm_count);
            return ESP_ERR_INVALID_ARG;
        }
    }

    if (config->burst_period == 1 || config->burst_period > 255) {
        WIFI_LOGE(23, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1),
                  "Invalid Burst Period - %d! Valid range is 2-255 (0 - NP)", config->burst_period);
        return ESP_ERR_INVALID_ARG;
    }

    if (!ieee80211_sta_is_connected() && !memcmp(config->resp_mac, zero_mac, sizeof(zero_mac))) {
        WIFI_LOGE(24, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1),
                  "Responder MAC address cannot be NULL in connectionless mode!");
        return ESP_ERR_NOT_SUPPORTED;
    }

    if (!ieee80211_regdomain_chan_in_range(config->channel)) {
        WIFI_LOGE(25, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(1), "channel=%d is invalid\n", config->channel);
        return ESP_ERR_INVALID_ARG;
    }

    return ESP_OK;
}

__attribute__((weak)) int ieee80211_ftm_attach(void)
{
    ieee80211_register_ftm_timer();
    ieee80211_send_action_register(IEEE80211_ACTION_CAT_PUBLIC, IEEE80211_ACTION_PUBLIC_FTM_REQUEST,
                                   public_send_action_ftm_req);
    ieee80211_send_action_register(IEEE80211_ACTION_CAT_PUBLIC, IEEE80211_ACTION_PUBLIC_FTM_RESPONSE,
                                   public_send_action_ftm_resp);
    ieee80211_recv_action_register(IEEE80211_ACTION_CAT_PUBLIC, IEEE80211_ACTION_PUBLIC_FTM_REQUEST,
                                   public_recv_action_ftm_req);
    ieee80211_recv_action_register(IEEE80211_ACTION_CAT_PUBLIC, IEEE80211_ACTION_PUBLIC_FTM_RESPONSE,
                                   public_recv_action_ftm_resp);
    ic_register_tx_cb(ieee80211_ftm_request_txcb, 15, true);
    ic_register_tx_cb(ieee80211_ftm_measurement_txcb, 14, true);
    ic_register_ftm_callbacks(ftm_record_t1t4_cb, ftm_record_t2t3_cb, ftm_set_t1t4_cb);

    return 0;
}

int ieee80211_ftm_detach(void)
{
    return 0;
}

void pm_wake_up(void);

int ftm_initiator_negotiate_session(struct ftm_initiator *ini)
{
    pm_wake_up();
    ieee80211_send_action(ini->ni, IEEE80211_ACTION_CAT_PUBLIC, IEEE80211_ACTION_PUBLIC_FTM_REQUEST, NULL);
    ini->byte36++;
    g_osi_funcs_p->_timer_disarm(&ftm_req_expiry_timer);
    g_osi_funcs_p->_timer_done(&ftm_req_expiry_timer);
    g_osi_funcs_p->_timer_setfn(&ftm_req_expiry_timer, (void (*)(void *))ftm_request_timeout, ini);
    g_osi_funcs_p->_timer_arm(&ftm_req_expiry_timer, 500, false);
    s_ftm_initiator->state = FTM_INITIATOR_REQUEST;
    return 0;
}

uint64_t ftm_resp_get_burst_inst_delay(struct ftm_resp_session *sess, uint64_t tsf)
{
    uint32_t beacon_interval = (uint32_t)g_wifi_nvs->beacon_interval << 10;
    uint32_t slot_duration = (beacon_interval - 6000) / 3000 * 1000;
    uint64_t target = tsf + 6000 + beacon_interval - tsf % beacon_interval;

    for (unsigned i = 0; i < FTM_BURST_SLOT_NUM; i++) {
        if ((sess->burst_slot >> i) & 1)
            break;
        target += slot_duration;
    }
    return target;
}

static int ftm_resp_default_para(struct ftm_resp_session *sess, uint32_t duration_us)
{
    sess->min_delta_ftm = duration_us / 800;
    if (!sess->min_delta_ftm)
        return -1;
    sess->measurement_interval = sess->min_delta_ftm * 100;
    sess->measurements_per_burst = 8;
    sess->measurements_remaining = 8;
    return 0;
}

static int ftm_resp_fixed_para(struct ftm_resp_session *sess, uint32_t duration_us,
                               int requested_count, int requested_delta)
{
    int min_delta = requested_delta;
    register int ftms_per_burst __asm__("a4") = requested_count;
    __asm__ volatile ("" : : "r" (ftms_per_burst));

    if (min_delta) {
        if (duration_us < ftms_per_burst * min_delta * 100)
            return -1;
        sess->measurement_interval = min_delta * 100;
        sess->measurements_per_burst = ftms_per_burst;
        sess->measurements_remaining = ftms_per_burst;
        sess->min_delta_ftm = min_delta;
    } else {
        uint32_t quotient = duration_us / (ftms_per_burst * 200);
        sess->min_delta_ftm = quotient;
        if (!sess->min_delta_ftm)
            return -1;
        uint32_t delta = (uint8_t)quotient;
        __asm__ volatile ("" : : "r" (delta));
        uint32_t interval = delta * 100;
        __asm__ volatile ("" : : "r" (interval));
        sess->measurements_per_burst = ftms_per_burst;
        sess->measurements_remaining = ftms_per_burst;
        sess->measurement_interval = interval;
    }
    return 0;
}

int ftm_resp_allocate_para(struct ftm_resp_session *sess, const struct ieee80211_ftm_params *req)
{
    uint32_t duration_us;
    uint8_t num_bursts_exp;
    uint8_t format_bw;
    uint8_t min_delta;

    ftm_resp_get_burst_slot(&sess->burst_slot);
    sess->asap = req->asap != 0;
    num_bursts_exp = req->num_bursts_exp == 15 ? 2 : req->num_bursts_exp;
    sess->num_bursts_exp = num_bursts_exp;
    sess->bursts_remaining = 1 << num_bursts_exp;
    sess->burst_period = req->burst_period ? req->burst_period : 1;
    sess->burst_duration = req->burst_duration == 15 ? 9 : req->burst_duration;
    min_delta = req->min_delta_ftm;
    duration_us = 125 << (sess->burst_duration - 1);

    if (req->ftms_per_burst) {
        if (ftm_resp_fixed_para(sess, duration_us, req->ftms_per_burst, min_delta))
            return -1;
    }
    if (!req->ftms_per_burst && !min_delta) {
        if (ftm_resp_default_para(sess, duration_us))
            return -1;
    }
    if (!req->ftms_per_burst && min_delta) {
        uint32_t interval = min_delta * 100;
        uint32_t count = duration_us / interval / 2;
        count = count > 31 ? 31 : count;
        sess->measurements_per_burst = count;
        sess->measurements_remaining = count;
        sess->measurement_interval = interval;
    }

    format_bw = req->format_bw;
    if (format_bw == 11 || format_bw == 12) {
        if ((chm_get_home_channel()->second == 1 && chm_get_home_channel()->chan && chm_get_home_channel()->chan < 10) ||
            (chm_get_home_channel()->second == 2 && chm_get_home_channel()->chan > 4 &&
             chm_get_home_channel()->chan < 14)) {
            sess->bw40 = 1;
            format_bw = req->format_bw;
        } else {
            format_bw = 9;
        }
    }
    sess->format_bw = format_bw;
    return 0;
}
