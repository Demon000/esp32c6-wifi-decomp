#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "esp_now.h"

#include "ieee80211.h"
#include "net80211_api.h"
#include "net80211_types.h"
#include "pp_types.h"

#define IEEE80211_ACTION_CAT_VENDOR 127
#define IEEE80211_FC1_PROTECTED 0x40
#define IEEE80211_WEP_EXTIV 0x20

#define ESPNOW_IE_MAX_LEN 250
#define ESPNOW_IE_HDR_LEN 7
#define ESP_ACTION_VENDOR_SPEC_LEN 8
#define ESP_VENDOR_TYPE_ESP_NOW 4

typedef struct ieee80211_key *(*action_vendor_get_key_cb_t)(const uint8_t *addr);
typedef int (*action_vendor_spec_cb_t)(void *arg0, const uint8_t *frm, uint32_t len, void *arg3);

struct esf_buf *ieee80211_alloc_tx_buf(void *arg0, uint32_t len, uint32_t arg2);
uint8_t *ieee80211_add_ie_vendor_esp_now(uint8_t *frm, const uint8_t *data, uint16_t len);
int ieee80211_recv_action_vendor_esp_now(void *arg0, struct ieee80211_frame *wh, const uint8_t *frm, uint32_t len);
int ieee80211_recv_action_vendor_spec(void *arg0, struct ieee80211_frame *wh, const uint8_t *frm, uint32_t len);
int ieee80211_recv_action_register(uint8_t category, uint8_t action, void *recv);
int ieee80211_post_hmac_tx(struct esf_buf *eb);
int ieee80211_construct_action_vendor_spec(wifi_interface_t ifx, const uint8_t *da, const uint8_t *data, uint16_t len,
                                           int send_cb, const esp_now_rate_config_t *rate_config,
                                           struct esf_buf **result);

static action_vendor_get_key_cb_t get_key_cb;
static uint32_t avs_tx_content;
static uint8_t s_random_seq_num_set;
static uint16_t s_global_vendor_seq = 1;
static uint32_t avs_rx_content;
static action_vendor_spec_cb_t avs_cb;

struct ieee80211_key *get_iav_key(const uint8_t *addr)
{
    if (addr && get_key_cb)
        return get_key_cb(addr);

    return NULL;
}

int register_ieee80211_action_vendor_get_key_cb(action_vendor_get_key_cb_t cb)
{
    if (!cb)
        return ESP_FAIL;

    get_key_cb = cb;

    return ESP_OK;
}

void unregister_ieee80211_action_vendor_get_key_cb(void)
{
    get_key_cb = NULL;
}

uint8_t *ieee80211_add_action_vendor_spec_esp(uint8_t *frm, uint8_t protected)
{
    uint32_t content;

    frm[0] = IEEE80211_ACTION_CAT_VENDOR - protected;
    memcpy(&frm[1], "\x18\xfe\x34", 3);

    do {
        content = ic_get_random();
    } while (avs_tx_content == content);

    avs_tx_content = content;
    memcpy(&frm[4], &avs_tx_content, sizeof(avs_tx_content));

    return frm + ESP_ACTION_VENDOR_SPEC_LEN;
}

struct esf_buf *ieee80211_alloc_action_vendor_spec(struct ieee80211vap *vap, const uint8_t *da, const uint8_t *data,
                                                   uint16_t len, struct ieee80211_key *k)
{
    uint8_t ies = 1;
    int hdrlen = ESP_ACTION_VENDOR_SPEC_LEN;
    int pktlen;
    struct esf_buf *eb;
    uint8_t *frm;

    if (len > ESPNOW_IE_MAX_LEN)
        ies = (len + ESPNOW_IE_MAX_LEN - 1) / ESPNOW_IE_MAX_LEN;

    if (k && k->wk_cipher)
        hdrlen = k->wk_cipher->ic_header + ESP_ACTION_VENDOR_SPEC_LEN;

    pktlen = ies * ESPNOW_IE_HDR_LEN + len + hdrlen;
    eb = ieee80211_alloc_tx_buf(NULL, roundup2(pktlen + sizeof(struct ieee80211_frame), 4), 0);
    if (!eb)
        return NULL;

    uint8_t *ivp = (uint8_t *)eb->desc->buf + sizeof(struct ieee80211_frame);

    eb->payload_len = pktlen;
    frm = ivp;
    if (k && k->wk_cipher) {
        k->wk_keytsc++;
        ivp[0] = k->wk_keytsc;
        ivp[1] = k->wk_keytsc >> 8;
        ivp[2] = 0;
        ivp[3] = k->wk_keyid << 6 | IEEE80211_WEP_EXTIV;
        ivp[4] = k->wk_keytsc >> 16;
        ivp[5] = k->wk_keytsc >> 24;
        ivp[6] = k->wk_keytsc >> 32;
        ivp[7] = k->wk_keytsc >> 40;
        frm += k->wk_cipher->ic_header;
    }

    frm = ieee80211_add_action_vendor_spec_esp(frm, 0);
    frm = ieee80211_add_ie_vendor_esp_now(frm, data, len);
    eb->prefix_len = sizeof(struct ieee80211_frame);
    eb->payload_len = frm - ((uint8_t *)eb->desc->buf + sizeof(struct ieee80211_frame));

    return eb;
}

int ieee80211_send_action_vendor_spec(wifi_interface_t ifx, const uint8_t *da, const uint8_t *data, uint16_t len,
                                      int send_cb, const esp_now_rate_config_t *rate_config)
{
    struct esf_buf *frame;

    {
        struct esf_buf *eb = NULL;
        int ret = ieee80211_construct_action_vendor_spec(ifx, da, data, len, send_cb, rate_config, &eb);

        if (ret != ESP_OK)
            return ret;

        frame = eb;
    }

    return ieee80211_post_hmac_tx(frame);
}

int ieee80211_recv_action_vendor_spec(void *arg0, struct ieee80211_frame *wh, const uint8_t *frm, uint32_t len)
{
    uint8_t addr[IEEE80211_ADDR_LEN];
    struct ieee80211_key *k;
    uint8_t *ivp;

    if (!avs_cb)
        return ESP_OK;

    memcpy(addr, wh->i_addr2, IEEE80211_ADDR_LEN);
    if (wh->i_fc[1] & IEEE80211_FC1_PROTECTED) {
        k = get_iav_key(addr);
        if (k && k->wk_cipher) {
            ivp = (uint8_t *)(wh + 1);
            if (!(ivp[3] & IEEE80211_WEP_EXTIV))
                return ESP_ERR_ESPNOW_INTERNAL;

            k->wk_keyrsc[0] = (uint64_t)(ivp[0] | ivp[1] << 8 | ivp[4] << 16 | (uint32_t)ivp[5] << 24) |
                              (uint64_t)(ivp[6] | ivp[7] << 8) << 32;
        }
    }

    if (frm[13] == ESP_VENDOR_TYPE_ESP_NOW)
        return ieee80211_recv_action_vendor_esp_now(arg0, wh, frm, len);

    return ESP_OK;
}

void ieee80211_action_vendor_spec_attach(void)
{
    ieee80211_recv_action_register(IEEE80211_ACTION_CAT_VENDOR, 0, ieee80211_recv_action_vendor_spec);
    g_ic.ic_mt_key_mask[0] = 0;
    g_ic.ic_mt_key_mask[1] = 0;
    g_ic.espnow_init_flag = 0;
}

int register_ieee80211_action_vendor_spec_cb(action_vendor_spec_cb_t cb)
{
    if (!cb)
        return ESP_FAIL;

    avs_cb = cb;

    return ESP_OK;
}

void unregister_ieee80211_action_vendor_spec_cb(void)
{
    avs_cb = NULL;
}

void ieee80211_action_vendor_reset_seq_state(void)
{
    s_random_seq_num_set = 0;
    s_global_vendor_seq = 1;
}
