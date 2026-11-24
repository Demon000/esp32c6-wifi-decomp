#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "esp_wifi_api.h"
#include "ieee80211.h"
#include "net80211_api.h"
#include "net80211_types.h"
#include "wifi_log.h"

#define HE_FILE "ieee80211_he.c"

/* ieee80211_node.ni_flags bit that ieee80211_he_node_init() sets. */
#define IEEE80211_NODE_HE 0x00200000

/* Element IDs, IEEE 802.11-2020 table 9-92 and IEEE 802.11ax. */
#define IEEE80211_ELEMID_PWRCAP 33
#define IEEE80211_ELEMID_OPMODE_NOTIF 199
#define IEEE80211_ELEMID_EXTN 255
#define IEEE80211_ELEMID_EXT_HE_OPERATION 36
#define IEEE80211_ELEMID_EXT_MU_EDCA 38
#define IEEE80211_ELEMID_EXT_BSS_COLOR_CHANGE 42

#define IEEE80211_ACTION_CAT_WNM 10
#define IEEE80211_ACTION_WNM_EVENT_REPORT 1
#define IEEE80211_ELEMID_EVENT_REPORT 79

/* Event types of the Event Report element, IEEE 802.11ax. */
#define IEEE80211_EVENT_BSS_COLOR_COLLISION 4
#define IEEE80211_EVENT_BSS_COLOR_IN_USE 5

/* A WNM Event Report frame body with one BSS color event. */
struct wnm_event_report_bsscolor {
    uint32_t category : 8;
    uint32_t action : 8;
    uint32_t dialog_token : 8;
    uint32_t eid : 8;
    uint32_t len : 8;
    uint32_t event_token : 8;
    uint32_t event_type : 8;
    uint32_t event_status : 8;
    uint64_t tsf;
    uint64_t bitmap;
} __attribute__((packed));

/* The BSS color of the softAP, with the countdown of a pending color change. */
struct bss_color_opr {
    bool enabled;
    uint8_t color;
    uint8_t countdown;
};

int ieee80211_timer_process(uint32_t sig, uint8_t type, void *arg);
void hal_he_reset_muedca_timer(uint8_t aci_bitmap);
void hal_he_set_bss_color(uint8_t idx, bool enable, uint8_t color, bool bit28);
void hal_he_set_uora_parameter(const uint8_t *ocw_range);
int8_t hal_get_tx_min_pwr(void);
int8_t hal_get_tx_pwr(uint32_t rate, uint32_t arg1);
uint64_t hal_get_tsf_time(uint32_t tsf);
bool ieee80211_sta_is_connected(void);
struct ieee80211_node *ieee80211_search_node(int ifidx, const uint8_t *data, int *err);
int ieee80211_send_action(struct ieee80211_node *ni, int category, int action, void *arg);
void ieee80211_parse_hecap(struct ieee80211_node *ni, const uint8_t *ie);
void ieee80211_parse_heopr(struct ieee80211_node *ni, const uint8_t *ie);
void ieee80211_muedca_updateparams(struct ieee80211_node *ni, const uint8_t *ie);
void ieee80211_sta_parse_he_color_change_announcent(struct ieee80211_node *ni, const uint8_t *heopr,
                                                    const uint8_t *ie);
void ieee80211_parse_spatial_reuse(struct ieee80211_node *ni, const uint8_t *ie);
int ieee80211_parse_he_mu_edca(struct ieee80211_node *ni, const uint8_t *ie);
int ieee80211_event_report_bsscolor_collision(struct ieee80211_node *ni);
void bsscolor_event_dump(const struct wnm_event_report_bsscolor *ev, const char *path);
int he_send_action_bsscolor_collision(struct ieee80211_node *ni, int category, int action, void *arg);
int he_recv_action_bsscolor_inuse(struct ieee80211_node *ni, const struct ieee80211_frame *wh, const uint8_t *frm,
                                  const uint8_t *efrm);
int he_send_action_bsscolor_inuse(struct ieee80211_node *ni, int category, int action, void *arg);
void wifi_softap_process_bsscolor_collision(uint64_t bitmap);

extern uint8_t g_phy_cap_rx_stbc;

struct bss_color_opr esp_wifi_opr_bss_color;
static uint8_t s_mac_cap_padding_duration = 2;
static uint8_t s_phy_cap_bmfmee_sts = 3;

int cnx_sta_color_change_fn(void *arg)
{
    ieee80211_timer_process(7, 25, arg);

    return 1;
}

int he_recv_action_muedca_reset(struct ieee80211_node *ni, const struct ieee80211_frame *wh, const uint8_t *frm,
                                const uint8_t *efrm)
{
    WIFI_LOGW(53, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10),
              "recv IEEE80211_ACTION_PROTECTED_HE_MUEDCA_RESET, mu edca reset");
    hal_he_reset_muedca_timer(frm[2] & 0xf);

    return 0;
}

const char *bandmode2str(int mode)
{
    switch (mode) {
    case WIFI_BAND_MODE_2G_ONLY:
        return "2G_only";
    case WIFI_BAND_MODE_5G_ONLY:
        return "5G_only";
    case WIFI_BAND_MODE_AUTO:
        return "Auto";
    default:
        WIFI_LOGW(2, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "unknown bandmode:%d", mode);
        return "unknown";
    }
}

struct bss_color_opr *wifi_get_bss_color(void)
{
    return &esp_wifi_opr_bss_color;
}

void wifi_init_bss_color(bool enabled, uint8_t color)
{
    esp_wifi_opr_bss_color.enabled = enabled;
    esp_wifi_opr_bss_color.color = color;
    esp_wifi_opr_bss_color.countdown = 0;
}

uint8_t *ieee80211_add_he_mu_edca_parameter_set(uint8_t *frm)
{
    frm[0] = IEEE80211_ELEMID_EXTN;
    frm[1] = 14;
    frm[2] = IEEE80211_ELEMID_EXT_MU_EDCA;
    frm[3] = 0;
    frm[4] = 0x00;
    frm[5] = 0xa4;
    frm[6] = 0xff;
    frm[7] = 0x20;
    frm[8] = 0xa4;
    frm[9] = 0xff;
    frm[10] = 0x40;
    frm[11] = 0x43;
    frm[12] = 0xff;
    frm[13] = 0x60;
    frm[14] = 0x32;
    frm[15] = 0xff;

    return frm + 16;
}

void ieee80211_softap_add_uora_parameter(void)
{
}

uint8_t *ieee80211_add_operating_mode_notification(uint8_t *frm)
{
    frm[0] = IEEE80211_ELEMID_OPMODE_NOTIF;
    frm[1] = 1;
    frm[2] = 8;

    return frm + 3;
}

uint8_t *ieee80211_softap_add_bss_color_change_announcement(uint8_t *frm)
{
    uint8_t countdown = esp_wifi_opr_bss_color.countdown;

    if (countdown) {
        uint8_t color = esp_wifi_opr_bss_color.color;

        frm[0] = IEEE80211_ELEMID_EXTN;
        frm[1] = 3;
        frm[2] = IEEE80211_ELEMID_EXT_BSS_COLOR_CHANGE;
        frm[3] = countdown;
        frm[4] = color;
        frm += 5;
    }

    return frm;
}

void esp_wifi_enable_su_bmfmee(bool enable)
{
    g_wifi_nvs->su_bmfmee_disabled = !enable;
}

void esp_wifi_enable_rx_stbc(bool enable)
{
    struct ieee80211vap *vap;

    g_phy_cap_rx_stbc = enable;
    vap = g_ic.ic_vap[WIFI_IF_STA];
    if (vap) {
        if (enable) {
            vap->word324 |= 0x80000000u;
            vap->iv_htcaps |= 0x100;
        } else {
            vap->word324 &= ~0x80000000u;
            vap->iv_htcaps &= ~0x100;
        }
    }
}

esp_err_t esp_wifi_set_tf_padding_duration(int tf_padding_duration)
{
    if ((unsigned int)tf_padding_duration > 2) {
        WIFI_LOGW(3, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(9), "(mac)invalid tf_padding_duration:%d, expect:[0, 2]",
                  tf_padding_duration);
        return ESP_ERR_INVALID_ARG;
    }

    s_mac_cap_padding_duration = tf_padding_duration;

    return ESP_OK;
}

esp_err_t esp_wifi_set_he_mcs(int mcs)
{
    g_wifi_nvs->he_mcs9 = mcs == 1;

    return ESP_OK;
}

void esp_wifi_set_bmfmee_nsts(bool he, uint8_t bmfmee_sts)
{
    if (he)
        s_phy_cap_bmfmee_sts = bmfmee_sts;
}

uint8_t *ieee80211_add_power_cap(uint8_t *frm, struct ieee80211_node *ni)
{
    NET80211_ASSERT(8, ni, HE_FILE, 607);

    int8_t min_pwr = hal_get_tx_min_pwr();
    int8_t max_pwr = hal_get_tx_pwr(16, 1);

    frm[0] = IEEE80211_ELEMID_PWRCAP;
    frm[1] = 2;
    frm[2] = min_pwr;
    frm[3] = max_pwr;

    return frm + 4;
}

int cnx_sta_color_change_fn_process(void *arg)
{
    hal_he_set_bss_color(0, true, (uint8_t)(uintptr_t)arg, false);

    return 0;
}

void ieee80211_parse_uora(struct ieee80211_node *ni, const uint8_t *ie)
{
    if (ni->ni_uora_ocw_range == ie[3])
        return;

    ni->ni_uora_ocw_range = ie[3];
    hal_he_set_uora_parameter(ie + 3);
    WIFI_LOGI(33, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0), "(uora)len:%d, EOCWMin:%d, EOCWMax:%d", ie[1],
              ie[3] & 7, (ie[3] >> 3) & 7);
}

void ieee80211_he_updateparams(struct ieee80211_node *ni, const uint8_t *hecap, const uint8_t *heopr,
                               const uint8_t *muedca, const uint8_t *sr, const uint8_t *uora, const uint8_t *bcca)
{
    ieee80211_parse_hecap(ni, hecap);
    ieee80211_parse_heopr(ni, heopr);
    if (muedca && !ieee80211_parse_he_mu_edca(ni, muedca))
        ieee80211_muedca_updateparams(ni, muedca);
    if (bcca)
        ieee80211_sta_parse_he_color_change_announcent(ni, heopr, bcca);
    if (sr)
        ieee80211_parse_spatial_reuse(ni, sr);
    if (uora)
        ieee80211_parse_uora(ni, uora);
}

void ieee80211_he_updatecaps(struct ieee80211_node *ni, const uint8_t *ie)
{
    ieee80211_parse_hecap(ni, ie);
}

void ieee80211_setup_he_rates(void)
{
}

int ieee80211_event_report_bsscolor_inuse(struct ieee80211_node *ni)
{
    struct wnm_event_report_bsscolor ev;

    if (!ni)
        return 1;

    memset(&ev, 0, sizeof(ev));
    ev.category = IEEE80211_ACTION_CAT_WNM;
    ev.action = IEEE80211_ACTION_WNM_EVENT_REPORT;
    ev.dialog_token = 0;
    ev.eid = IEEE80211_ELEMID_EVENT_REPORT;
    ev.len = 19;
    ev.event_token = 0;
    ev.event_type = IEEE80211_EVENT_BSS_COLOR_IN_USE;
    ev.event_status = 0;
    ev.tsf = hal_get_tsf_time(0);
    ev.bitmap = 0;

    return ieee80211_send_action(ni, IEEE80211_ACTION_CAT_WNM, IEEE80211_ACTION_WNM_EVENT_REPORT, &ev);
}

int he_send_action_event_bsscolor(struct ieee80211_node *ni, int category, int action, void *arg)
{
    struct wnm_event_report_bsscolor *ev = arg;

    if (!ni)
        return 1;

    if (ev->event_type == IEEE80211_EVENT_BSS_COLOR_COLLISION)
        return he_send_action_bsscolor_collision(ni, category, action, arg);
    if (ev->event_type == IEEE80211_EVENT_BSS_COLOR_IN_USE)
        return he_send_action_bsscolor_inuse(ni, category, action, arg);

    return 0;
}

bool is_bss_color_collision(uint8_t color, uint64_t bitmap)
{
    if (!color)
        return false;

    return (bitmap >> color) & 1;
}

int he_recv_action_bsscolor_collision(struct ieee80211_node *ni, const struct ieee80211_frame *wh,
                                      const uint8_t *frm, const uint8_t *efrm)
{
    const struct wnm_event_report_bsscolor *ev = (const struct wnm_event_report_bsscolor *)frm;

    bsscolor_event_dump(ev, "RX Path");
    wifi_softap_process_bsscolor_collision(ev->bitmap);

    return 0;
}

int he_recv_action_event_bsscolor(struct ieee80211_node *ni, const struct ieee80211_frame *wh, const uint8_t *frm,
                                  const uint8_t *efrm)
{
    const struct wnm_event_report_bsscolor *ev = (const struct wnm_event_report_bsscolor *)frm;

    if (ev->event_type == IEEE80211_EVENT_BSS_COLOR_COLLISION)
        he_recv_action_bsscolor_collision(ni, wh, frm, efrm);
    else if (ev->event_type == IEEE80211_EVENT_BSS_COLOR_IN_USE)
        he_recv_action_bsscolor_inuse(ni, wh, frm, efrm);

    return 0;
}

int he_recv_action_bsscolor_inuse(struct ieee80211_node *ni, const struct ieee80211_frame *wh, const uint8_t *frm,
                                  const uint8_t *efrm)
{
    bsscolor_event_dump((const struct wnm_event_report_bsscolor *)frm, "RX Path");

    return 0;
}

esp_err_t esp_wifi_sta_report_bsscolor_collision(void)
{
    if (!g_ic.ic_vap[WIFI_IF_STA] || !ieee80211_sta_is_connected())
        return ESP_FAIL;

    ieee80211_event_report_bsscolor_collision(g_ic.ic_vap[WIFI_IF_STA]->iv_bss);

    return ESP_OK;
}

esp_err_t esp_wifi_sta_report_bsscolor_inuse(void)
{
    if (!g_ic.ic_vap[WIFI_IF_STA] || !ieee80211_sta_is_connected())
        return ESP_FAIL;

    ieee80211_event_report_bsscolor_inuse(g_ic.ic_vap[WIFI_IF_STA]->iv_bss);

    return ESP_OK;
}

esp_err_t esp_wifi_enable_htc_uph(bool enable)
{
    int err = 0;
    struct ieee80211_node *ni = ieee80211_search_node(WIFI_IF_STA, NULL, &err);

    if (!ni)
        return err;

    ni->ni_htc_uph = enable;

    return ESP_OK;
}
