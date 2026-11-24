#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "coex_internal.h"
#include "esp_wifi_api.h"
#include "ieee80211.h"
#include "net80211_types.h"
#include "pp_types.h"
#include "wdev_types.h"
#include "wifi_log.h"
#include "wifi_osi.h"

/* Feature bits of wifi_init_config_t.feature_caps, ESP-IDF esp_wifi.h. */
#define CONFIG_FEATURE_FTM_INITIATOR_BIT (1 << 2)
#define CONFIG_FEATURE_FTM_RESPONDER_BIT (1 << 3)

#define WIFI_BW_HT20 1
#define WIFI_BW_HT40 2

#define IEEE80211_FC0_TYPE_MASK 0x0c
#define IEEE80211_FC0_SUBTYPE_MASK 0xf0
#define IEEE80211_FC0_SUBTYPE_ACTION 0xd0

#define FTM_RESP_SESSION_MAX 3

/* Burst slots of the responder sessions. */
#define FTM_BURST_SLOT_NUM 3

enum ftm_initiator_state {
    FTM_INITIATOR_IDLE = 0,
    FTM_INITIATOR_REQUEST = 1,
    FTM_INITIATOR_MEASURE = 2,
};

/* Copied from ESP-IDF v6.1 components/esp_wifi/include/esp_wifi_types_generic.h. */
typedef enum {
    FTM_STATUS_SUCCESS = 0,
    FTM_STATUS_UNSUPPORTED,
    FTM_STATUS_CONF_REJECTED,
    FTM_STATUS_NO_RESPONSE,
    FTM_STATUS_FAIL,
    FTM_STATUS_NO_VALID_MSMT,
    FTM_STATUS_USER_TERM,
} wifi_ftm_status_t;

typedef struct {
    uint8_t dlog_token;
    int8_t rssi;
    uint32_t rtt;
    uint64_t t1;
    uint64_t t2;
    uint64_t t3;
    uint64_t t4;
    int16_t ppm;
} wifi_ftm_report_entry_t;

typedef struct {
    uint8_t peer_mac[6];
    wifi_ftm_status_t status;
    uint32_t rtt_raw;
    uint32_t rtt_est;
    uint32_t dist_est;
    uint8_t ftm_report_num_entries;
} wifi_event_ftm_report_t;

#define WIFI_EVENT_FTM_REPORT 17

/* The session of the FTM initiator, s_ftm_initiator. */
struct ftm_initiator {
    uint8_t byte0;
    uint8_t byte1;
    uint8_t pad2;
    uint8_t peer[6];
    uint8_t pad9[3];
    struct ieee80211_node *ni;
    int state;
    uint8_t pad20[12];
    uint32_t word32;
    uint8_t byte36;
    uint8_t pad37[15];
    uint32_t rtt_raw;
    uint8_t pad56[20];
    uint8_t report_num_entries;
};

/* A session of the FTM responder, kept by the peer address. */
struct ftm_resp_session {
    uint8_t peer[6];
    uint8_t pad6[2];
    uint32_t cookie;
    uint8_t pad12[33];
    uint8_t burst_slot;
    uint8_t pad46[21];
    uint8_t byte67;
    uint8_t pad68[8];
    ETSTimer timer76;
    ETSTimer timer96;
};

struct ftm_resp_ctx {
    struct ftm_resp_session *sess[FTM_RESP_SESSION_MAX];
};

int ieee80211_timer_process(uint32_t sig, uint8_t type, void *arg);
int wifi_event_post(int32_t event_id, void *event_data, size_t event_data_size);
uint32_t ic_get_random(void);
int ieee80211_send_action(struct ieee80211_node *ni, int category, int action, void *arg);
void ftm_free_resp_session(struct ftm_resp_session *sess);
struct ftm_resp_session *ftm_get_resp_session_by_cookie(uint32_t cookie);
struct ftm_initiator;
int ftm_initiator_negotiate_session(struct ftm_initiator *ini);
int ftm_initiator_start_session(struct ftm_initiator *ini);
void ftm_initiator_session_abort(int status);
void ftm_initiator_session_end(struct ftm_initiator *ini);

static ETSTimer ftm_req_expiry_timer;
struct ftm_resp_ctx ftm_resp_ctx;
static ETSTimer ftmr_timer;
static wifi_ftm_report_entry_t *g_ftm_report_data;
static uint8_t g_ftm_report_num_entries;
int g_t1_offset_psec;
static struct ftm_initiator *s_ftm_initiator;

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

void ieee80211_ftm_req_timeout_process(void *arg)
{
    struct ftm_initiator *ini = s_ftm_initiator;

    if (!ini)
        return;

    if (ini->state == FTM_INITIATOR_MEASURE) {
        if (!ini->word32)
            ftm_initiator_session_end(ini);
    } else if (ini->state == FTM_INITIATOR_REQUEST) {
        if (!ini->byte1 && ini->byte36 <= 2) {
            ini->state = FTM_INITIATOR_IDLE;
            if (ftm_initiator_start_session(ini))
                ftm_initiator_session_abort(FTM_STATUS_FAIL);
        } else {
            ftm_initiator_session_abort(FTM_STATUS_NO_RESPONSE);
        }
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

int ieee80211_ftm_detach(void)
{
    return 0;
}
