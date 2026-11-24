#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "esp_wifi_api.h"
#include "ieee80211.h"
#include "net80211_api.h"
#include "net80211_types.h"
#include "pp_types.h"
#include "wifi_log.h"
#include "wifi_osi.h"

#define IEEE80211_ELEMID_VENDOR 221

#define IEEE80211_FC0_SUBTYPE_ACTION 0xd0

#define IEEE80211_ACTION_CAT_BA 3
#define IEEE80211_ACTION_BA_DELBA 2

/* txa_flags bits, as in BSD net80211. */
#define IEEE80211_AGGR_XCHGPEND 0x0002
#define IEEE80211_AGGR_BARPEND 0x0020

/* The initiator bit of the DELBA Parameter Set, BSD IEEE80211_DELBAPS_INIT. */
#define IEEE80211_DELBAPS_INIT 0x0800

/* Broadcom's OUI and the type of its pre-standard HT capabilities element. */
#define BCM_OUI 0x4c9000
#define BCM_OUI_HTCAP 51

#define WME_NUM_TID 8

/* hostapd's HT_PROT_NON_HT_MIXED operation mode. */
#define HT_PROT_NON_HT_MIXED 3

/* The receive reordering state of one TID, as BSD's ieee80211_rx_ampdu. */
struct ieee80211_rx_ampdu {
    uint8_t pad0[8];
    int16_t rxa_qframes;
    uint8_t pad10[2];
    uint16_t rxa_start;
    uint16_t rxa_wnd;
    uint8_t pad16[8];
    struct esf_buf **rxa_m;
};

int ieee80211_timer_process(uint32_t sig, uint8_t type, void *arg);
void ieee80211_set_tx_desc(struct ieee80211_node *ni, struct esf_buf *eb, int arg2, int arg3, int arg4);
int ieee80211_mgmt_output(struct ieee80211_node *ni, struct esf_buf *eb, int subtype);
uint8_t *ieee80211_add_htcap_body(uint8_t *frm, struct ieee80211_node *ni);
int ieee80211_send_action(struct ieee80211_node *ni, int category, int action, void *arg);
void ampdu_tx_stop(struct ieee80211_node *ni, uint8_t tid);
uint32_t hal_now(void);

uint8_t esp_test_baparas_support_amsdu;
uint8_t g_phy_cap_rx_stbc = 1;
void addba_stop_timeout(struct ieee80211_tx_ampdu *tap)
{
    g_osi_funcs_p->_timer_disarm(tap->txa_timer);
    g_osi_funcs_p->_timer_done(tap->txa_timer);
}

int ieee80211_ampdu_timeout(void *arg)
{
    return ieee80211_timer_process(7, 18, arg);
}

int addba_timeout(void *arg)
{
    return ieee80211_timer_process(7, 10, arg);
}

void ampdu_free_rx_ba_index(uint32_t index)
{
    if (index >= sizeof(g_ic.ic_rx_ba_index)) {
        WIFI_LOGW(3, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10), "invalid free ba index=%d", index);
        return;
    }

    g_ic.ic_rx_ba_index[index] = 0;
}

int ieee80211_cal_tx_pps(struct ieee80211vap *vap, int ac)
{
    uint32_t now = hal_now();
    struct ieee80211_tx_pps *pps = &vap->iv_tx_pps[ac];

    pps->count++;
    if (!pps->start) {
        pps->start = now;
    } else if (now - pps->start > 100000) {
        pps->pps = pps->count;
        pps->count = 0;
        pps->start = now;
    }

    return 0;
}

int ieee80211_ampdu_enable(struct ieee80211_node *ni, struct ieee80211_tx_ampdu *tap)
{
    return 1;
}

void addba_timeout_process(struct ieee80211_tx_ampdu *tap)
{
    if (tap) {
        tap->txa_attempts++;
        tap->txa_flags &= ~IEEE80211_AGGR_XCHGPEND;
    }
}

void ieee80211_ampdu_stop(struct ieee80211_node *ni, struct ieee80211_tx_ampdu *tap, int reason)
{
    uint16_t args[3];

    tap->txa_flags &= ~IEEE80211_AGGR_BARPEND;
    if (tap->txa_flags & IEEE80211_AGGR_RUNNING) {
        uint8_t tid = tap->txa_tid;

        ampdu_tx_stop(ni, tid);
        args[0] = tid;
        args[1] = IEEE80211_DELBAPS_INIT;
        args[2] = reason;
        ieee80211_send_action(ni, IEEE80211_ACTION_CAT_BA, IEEE80211_ACTION_BA_DELBA, args);
    }
}

void ampdu_dispatch_movement(struct ieee80211_rx_ampdu *rap, int start)
{
    int n = rap->rxa_qframes;

    if (!n)
        return;

    for (int i = start + 1; i < rap->rxa_wnd; i++) {
        if (rap->rxa_m[i]) {
            rap->rxa_m[i - start] = rap->rxa_m[i];
            rap->rxa_m[i] = NULL;
            if (--n == 0)
                return;
        }
    }
}

uint8_t *ieee80211_add_htcap_vendor(uint8_t *frm, struct ieee80211_node *ni)
{
    frm[0] = IEEE80211_ELEMID_VENDOR;
    frm[1] = 30;
    frm[2] = (BCM_OUI >> 0) & 0xff;
    frm[3] = (BCM_OUI >> 8) & 0xff;
    frm[4] = (BCM_OUI >> 16) & 0xff;
    frm[5] = BCM_OUI_HTCAP;

    return ieee80211_add_htcap_body(frm + 6, ni);
}

int ht_action_output(struct ieee80211_node *ni, struct esf_buf *eb)
{
    ieee80211_set_tx_desc(ni, eb, 7, 0, 0);

    return ieee80211_mgmt_output(ni, eb, IEEE80211_FC0_SUBTYPE_ACTION);
}
