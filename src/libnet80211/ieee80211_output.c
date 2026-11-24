#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "esp_wifi_api.h"
#include "esp_wifi_driver.h"
#include "ieee80211.h"
#include "net80211_types.h"
#include "pp_types.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"
#include "wifi_osi.h"

#define IEEE80211_ELEMID_RATES 1
#define IEEE80211_ELEMID_DSPARMS 3
#define IEEE80211_ELEMID_SUPPCHAN 36
#define IEEE80211_ELEMID_CSA 37
#define IEEE80211_ELEMID_RRM_ENACAP 70
#define IEEE80211_ELEMID_TIMEOUT_INTERVAL 56

/* The Association Comeback time type of the Timeout Interval element. */
#define IEEE80211_TIE_ASSOC_COMEBACK 3
#define IEEE80211_ASSOC_COMEBACK_TIME 1500

/* The parts of the Management MIC element besides the MIC itself. */
#define IEEE80211_MMIE_HDR_LEN 10
#define IEEE80211_CCMP_HDR_LEN 8

#define IEEE80211_S_RUN 5

#define IEEE80211_RATE_SIZE 8

/* The IANA group of the OWE Diffie-Hellman Parameter element, NIST P-256. */
#define OWE_DH_GROUP 19

/* BSD's IEEE80211_CHAN_2GHZ. */
#define IEEE80211_CHAN_2GHZ 0x00000080

/* RM Enabled Capabilities: beacon passive, active and table measurement. */
#define IEEE80211_RRM_CAPS_BEACON_REPORT 0x70

#define IEEE80211_MAX_AMSDU_LEN 1547

/* The esf_buf type ieee80211_wapi_alloc_tx_buf() takes. */
#define WIFI_EB_TYPE_TX 1

/* The signal pp_post() takes to send the cached frames. */
#define PP_SIG_NET80211_TX 5

/* The wifi_appie of esp_wifi_driver.h. */
struct wifi_appie {
    uint16_t ie_len;
    uint8_t ie_data[];
};

struct ieee80211_rateset {
    uint8_t rs_nrates;
    uint8_t rs_rates[];
};

/* A channel as BSD's ieee80211_channel; only the number and the flags are
 * known. */
struct ieee80211_channel {
    uint8_t ic_ieee;
    uint8_t pad1[7];
    uint32_t ic_flags;
};

uint32_t roundup2(uint32_t x, uint32_t y);
void ic_ebuf_recycle_tx(struct esf_buf *eb);
struct esf_buf *ieee80211_getmgtframe(uint8_t **frm, int headroom, int pktlen);
int chm_get_current_band(void);
bool chm_is_at_home_channel(void);
int ppTxPkt(void *pkt, int arg);
int ieee80211_get_cipher_mic_len(uint8_t cipher);
uint32_t hal_now(void);
int ieee80211_output_do(uint8_t ifx, void *buffer, uint16_t len, int type, void *netstack_buf);
void wifi_gpio_debug(int gpio, int level);
int pp_post(uint32_t sig, uint32_t par);
void ic_register_net80211_tx_cb(void *cb);
int ieee80211_output_process(void);
int ieee80211_encap_amsdu(void);

extern void *g_wifi_global_lock;
extern void (*s_netstack_free)(void *netstack_buf);
extern void *s_encap_amsdu_func;

uint8_t he_dcm_max_constellation_tx;
uint8_t len_dh_ie;
void *s_netstack_ref;
struct {
    struct esf_buf *stqh_first;
    struct esf_buf **stqh_last;
} s_tx_cacheq;

bool esp_wifi_internal_tx_is_stop(void)
{
    return false;
}

void ieee80211_reg_encap_amsdu_cb(void *cb)
{
    s_encap_amsdu_func = cb;
}

void ieee80211_reg_netstack_buf_cb(void *ref, void (*free)(void *netstack_buf))
{
    s_netstack_ref = ref;
    s_netstack_free = free;
}

void ieee80211_set_hmac_stop(uint8_t stop)
{
    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    g_ic.byte588 = stop;
    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
}

void ieee80211_recycle_cache_eb(struct esf_buf *eb)
{
    if (eb->word0) {
        eb->desc->buf = (union esf_buf_head *)((uint8_t *)eb->buf + 40);
        if (s_netstack_free)
            s_netstack_free((void *)eb->word0);
    }

    ic_ebuf_recycle_tx(eb);
}

int get_wifi_internal_state(int ifidx)
{
    struct ieee80211vap *vap;
    int state = 86;

    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    if (ifidx == WIFI_IF_STA)
        vap = g_ic.ic_vap[WIFI_IF_STA];
    else if (ifidx == WIFI_IF_AP)
        vap = g_ic.ic_vap[WIFI_IF_AP];
    else
        vap = NULL;

    if (vap && vap->iv_state != IEEE80211_S_RUN)
        state = vap->iv_state + 90;
    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);

    return state;
}

uint16_t ieee80211_amsdu_adjust_last_length(struct esf_buf *eb, uint32_t len, uint16_t total)
{
    uint8_t pad = roundup2(len, 4) - len;

    eb->payload_len -= pad;

    return total - pad;
}

bool ieee80211_amsdu_length_check(struct esf_buf *eb, uint16_t len)
{
    return (uint16_t)(roundup2(eb->payload_len + 8, 4) + len) < IEEE80211_MAX_AMSDU_LEN;
}

int ieee80211_output_init(void)
{
    s_tx_cacheq.stqh_first = NULL;
    s_tx_cacheq.stqh_last = &s_tx_cacheq.stqh_first;
    ic_register_net80211_tx_cb(ieee80211_output_process);
    s_encap_amsdu_func = ieee80211_encap_amsdu;

    return 0;
}

WIFI_EXTRA_IRAM_SECTION(19) void ieee80211_set_tx_pti(struct esf_buf *eb, uint32_t event)
{
    uint8_t pti = 0;

    g_osi_funcs_p->_coex_pti_get(event, &pti);
    eb->txinfo->pti = pti;
    eb->txinfo->half34 = 1;
}

uint8_t *ieee80211_add_rates(uint8_t *frm, const struct ieee80211_rateset *rs)
{
    uint8_t nrates = rs->rs_nrates;

    if (nrates > IEEE80211_RATE_SIZE)
        nrates = IEEE80211_RATE_SIZE;

    if (nrates) {
        *frm++ = IEEE80211_ELEMID_RATES;
        *frm++ = nrates;
        memcpy(frm, rs->rs_rates, nrates);
        frm += nrates;
    }

    return frm;
}

uint8_t *ieee80211_add_dsparams(uint8_t *frm, const struct ieee80211_channel *chan)
{
    if (chan && (chan->ic_flags & IEEE80211_CHAN_2GHZ)) {
        *frm++ = IEEE80211_ELEMID_DSPARMS;
        *frm++ = 1;
        *frm++ = chan->ic_ieee;
    }

    return frm;
}

uint8_t *ieee80211_add_probe_resp_app_ies(uint8_t *frm, struct ieee80211com *ic)
{
    if (ic->ic_appie_probe_resp) {
        memcpy(frm, ic->ic_appie_probe_resp->ie_data, ic->ic_appie_probe_resp->ie_len);
        frm += ic->ic_appie_probe_resp->ie_len;
    }

    return frm;
}

uint8_t *ieee80211_add_beacon_app_ies(uint8_t *frm, struct ieee80211com *ic)
{
    if (ic->ic_appie_beacon) {
        memcpy(frm, ic->ic_appie_beacon->ie_data, ic->ic_appie_beacon->ie_len);
        frm += ic->ic_appie_beacon->ie_len;
    }

    return frm;
}

uint8_t *ieee80211_add_beacon_probe_head_app_ies(uint8_t *frm, struct ieee80211com *ic)
{
    if (ic->ic_appie_beacon_probe_head) {
        memcpy(frm, ic->ic_appie_beacon_probe_head->ie_data, ic->ic_appie_beacon_probe_head->ie_len);
        frm += ic->ic_appie_beacon_probe_head->ie_len;
    }

    return frm;
}

uint8_t *ieee80211_add_beacon_probe_tail_app_ies(uint8_t *frm, struct ieee80211com *ic)
{
    if (ic->ic_appie_beacon_probe_tail) {
        memcpy(frm, ic->ic_appie_beacon_probe_tail->ie_data, ic->ic_appie_beacon_probe_tail->ie_len);
        frm += ic->ic_appie_beacon_probe_tail->ie_len;
    }

    return frm;
}

uint8_t *ieee80211_add_assoc_resp_ies(uint8_t *frm, struct ieee80211com *ic)
{
    if (ic->ic_appie[2]) {
        memcpy(frm, ic->ic_appie[2]->ie_data, ic->ic_appie[2]->ie_len);
        frm += ic->ic_appie[2]->ie_len;
    }

    return frm;
}

uint8_t *ieee80211_add_assoc_req_ies(uint8_t *frm, struct ieee80211com *ic)
{
    if (ic->ic_appie[1]) {
        memcpy(frm, ic->ic_appie[1]->ie_data, ic->ic_appie[1]->ie_len);
        frm += ic->ic_appie[1]->ie_len;
    }

    return frm;
}

uint8_t *ieee80211_add_probe_req_ies(uint8_t *frm, struct ieee80211com *ic)
{
    if (ic->ic_appie[0]) {
        memcpy(frm, ic->ic_appie[0]->ie_data, ic->ic_appie[0]->ie_len);
        frm += ic->ic_appie[0]->ie_len;
    }

    return frm;
}

uint8_t *ieee80211_add_dh_param(uint8_t *frm)
{
    uint8_t *dh_ie = g_ic.wpa_cb->owe_build_dhie(OWE_DH_GROUP);

    if (dh_ie) {
        memcpy(frm, dh_ie, len_dh_ie);
        frm += len_dh_ie;
    }

    return frm;
}

uint8_t *ieee80211_add_csa(uint8_t *frm)
{
    *frm++ = IEEE80211_ELEMID_CSA;
    *frm++ = 3;
    *frm++ = 1;
    *frm++ = g_ic.ic_csa_channel;
    *frm++ = g_ic.ic_csa_count;

    return frm;
}

uint8_t *ieee80211_add_rm_enable_cap(uint8_t *frm)
{
    uint8_t caps[5] = { 0 };

    frm[0] = IEEE80211_ELEMID_RRM_ENACAP;
    frm[1] = sizeof(caps);
    caps[0] = IEEE80211_RRM_CAPS_BEACON_REPORT;
    memcpy(frm + 2, caps, sizeof(caps));

    return frm + 2 + sizeof(caps);
}

uint8_t *ieee80211_add_supportedchannels(uint8_t *frm)
{
    struct wifi_nvs *nvs = g_wifi_nvs;

    frm[0] = IEEE80211_ELEMID_SUPPCHAN;
    frm[1] = 0;
    if (chm_get_current_band() == WIFI_BAND_2G) {
        frm[2] = nvs->country.schan;
        frm[3] = nvs->country.nchan;
        frm[1] += 2;
    }

    return frm + frm[1] + 2;
}

WIFI_IRAM_SECTION(44) bool ieee80211_is_tx_allowed(struct ieee80211_node *ni, bool eapol)
{
    if (!ni->byte36)
        return true;

    if (ni->byte36 == 1 || ni->byte36 == 2)
        return eapol;

    return false;
}

esp_err_t esp_wifi_internal_tx_by_ref(wifi_interface_t ifx, void *buffer, size_t len, void *netstack_buf)
{
    wifi_gpio_debug(8, 2);

    return ieee80211_output_do(ifx, buffer, len, 0, netstack_buf);
}

int ieee80211_output(uint8_t ifx, void *buffer, uint16_t len)
{
    return ieee80211_output_do(ifx, buffer, len, 2, NULL);
}

WIFI_EXTRA_IRAM_SECTION(7) int esp_wifi_internal_tx(wifi_interface_t ifx, void *buffer, uint16_t len)
{
    wifi_gpio_debug(8, 2);

    return ieee80211_output_do(ifx, buffer, len, 0, NULL);
}

struct esf_buf *ieee80211_alloc_deauth(struct ieee80211_node *ni, void *arg1, uint16_t reason)
{
    uint8_t *frm;
    struct esf_buf *eb = ieee80211_getmgtframe(&frm, sizeof(struct ieee80211_frame), sizeof(uint16_t));

    if (!eb) {
        WIFI_LOGW(48, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(6), "m f deauth reason:%d\n", reason);
    } else {
        *(uint16_t *)frm = reason;
        frm += sizeof(uint16_t);
        eb->prefix_len = sizeof(struct ieee80211_frame);
        eb->payload_len = frm - ((uint8_t *)eb->desc->buf + sizeof(struct ieee80211_frame));
    }

    return eb;
}

uint8_t ieee80211_get_nvs_he_dcm_max_constellation_tx(void)
{
    return g_wifi_nvs->byte1098;
}
