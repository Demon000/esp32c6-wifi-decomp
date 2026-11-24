#include <stdint.h>
#include <string.h>

#include "ieee80211.h"
#include "net80211_types.h"
#include "wifi_log.h"

#define IEEE80211_FC0_TYPE_MASK 0x0c
#define IEEE80211_FC0_QOSDATA 0x88
#define IEEE80211_FC0_QOS_MASK 0x8c
#define IEEE80211_FC1_DIR_MASK 0x03
#define IEEE80211_FC1_DIR_DSTODS 0x03
#define IEEE80211_QOS_TID 0x0f
#define IEEE80211_NONQOS_TID 16
#define IEEE80211_MGMT_TID 17

#define IEEE80211_RATE_VAL 0x7f

#define IEEE80211_S_AUTH 2
#define IEEE80211_S_ASSOC 3
#define IEEE80211_FC0_SUBTYPE_AUTH 0xb0
#define IEEE80211_FC0_SUBTYPE_REASSOC_REQ 0x20

/* Internal AC numbers of ic_set_ac_param(). */
#define WME_AC_VO 0
#define WME_AC_VI 1
#define WME_AC_BE 2
#define WME_AC_BK 3
#define WME_NUM_AC 4

struct ieee80211_rateset {
    uint8_t rs_nrates;
    uint8_t rs_rates[];
};

struct wme_ac_param {
    uint8_t aifsn;
    uint8_t logcwmin;
    uint8_t logcwmax;
    uint8_t txop;
    uint8_t pad4[3];
};

struct wme_params {
    uint8_t pad0[3];
    struct wme_ac_param ac[WME_NUM_AC];
};

/* One AC record of the MU EDCA Parameter Set element. */
struct he_muedca_ac_param {
    uint8_t aifsn : 4;
    uint8_t acm : 1;
    uint8_t aci : 2;
    uint8_t : 1;
    uint8_t ecw_min : 4;
    uint8_t ecw_max : 4;
    uint8_t timer;
};

struct he_muedca_param_ie {
    uint8_t id;
    uint8_t len;
    uint8_t ext_id;
    uint8_t qos_info;
    struct he_muedca_ac_param be;
    struct he_muedca_ac_param bk;
    struct he_muedca_ac_param vi;
    struct he_muedca_ac_param vo;
};

void ieee80211_tx_mgt_cb(void *arg);
void ic_register_tx_cb(void *cb, uint32_t id, uint32_t arg2);
void ic_set_ac_param(uint8_t ac, uint8_t aifsn, uint8_t logcwmin, uint8_t logcwmax, uint32_t txop);
void ic_set_ac_muedca_param(uint8_t ac, uint8_t aifsn, uint8_t ecw_min, uint8_t ecw_max, uint8_t timer);
void ieee80211_sta_new_state(struct ieee80211com *ic, int nstate, int arg);

uint8_t g_wifi_improve_contention_ability;

void ieee80211_proto_attach(struct ieee80211com *ic)
{
    ic->ic_protmode = IEEE80211_PROT_CTSONLY;
    ic->ic_flags |= IEEE80211_F_SHPREAMBLE;
    ic_register_tx_cb(ieee80211_tx_mgt_cb, 2, 0);
}

int ieee80211_gettid(const struct ieee80211_frame *wh)
{
    uint8_t tid;

    if (!(wh->i_fc[0] & IEEE80211_FC0_TYPE_MASK))
        return IEEE80211_MGMT_TID;

    if ((wh->i_fc[0] & IEEE80211_FC0_QOS_MASK) != IEEE80211_FC0_QOSDATA)
        return IEEE80211_NONQOS_TID;

    if ((wh->i_fc[1] & IEEE80211_FC1_DIR_MASK) == IEEE80211_FC1_DIR_DSTODS)
        tid = ((const uint8_t *)wh)[30];
    else
        tid = ((const uint8_t *)wh)[24];

    return tid & IEEE80211_QOS_TID;
}

void ieee80211_set_shortslottime(struct ieee80211com *ic, int onoff)
{
    if (onoff)
        ic->ic_flags |= IEEE80211_F_SHSLOT;
    else
        ic->ic_flags &= ~IEEE80211_F_SHSLOT;
}

int ieee80211_iserp_rateset(const struct ieee80211_rateset *rs)
{
    static const int rates[] = { 2, 4, 11, 22, 12, 24, 48 };
    int i, j;

    if (rs->rs_nrates < sizeof(rates) / sizeof(rates[0]))
        return 0;

    for (i = 0; i < sizeof(rates) / sizeof(rates[0]); i++) {
        for (j = 0; j < rs->rs_nrates; j++) {
            int r = rs->rs_rates[j] & IEEE80211_RATE_VAL;

            if (rates[i] == r)
                goto next;

            if (r > rates[i])
                return 0;
        }

        return 0;
next:;
    }

    return 1;
}

void ieee80211_wme_initparams(struct ieee80211com *ic)
{
}

void ieee80211_wme_updateparams(struct ieee80211com *ic, const struct wme_params *wme)
{
    int ac;

    for (ac = 0; ac < WME_NUM_AC; ac++) {
        const struct wme_ac_param *p = &wme->ac[ac];

        if (p->aifsn && p->logcwmin <= p->logcwmax)
            ic_set_ac_param(ac, p->aifsn, p->logcwmin, p->logcwmax, p->txop);
    }

    if (g_wifi_improve_contention_ability)
        ic_set_ac_param(WME_AC_BE, 2, 2, 3, 1504);
}

void ieee80211_muedca_updateparams(struct ieee80211com *ic, const struct he_muedca_param_ie *ie)
{
    ic_set_ac_muedca_param(WME_AC_BE, ie->be.aifsn, ie->be.ecw_min, ie->be.ecw_max, ie->be.timer);
    ic_set_ac_muedca_param(WME_AC_BK, ie->bk.aifsn, ie->bk.ecw_min, ie->bk.ecw_max, ie->bk.timer);
    ic_set_ac_muedca_param(WME_AC_VI, ie->vi.aifsn, ie->vi.ecw_min, ie->vi.ecw_max, ie->vi.timer);
    ic_set_ac_muedca_param(WME_AC_VO, ie->vo.aifsn, ie->vo.ecw_min, ie->vo.ecw_max, ie->vo.timer);
}

void ieee80211_mlme_connect_bss(struct ieee80211_node *ni, int reconnect, int auth)
{
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_STA];

    vap->iv_bss = ni;
    memcpy(vap->iv_bssid, ni->ni_macaddr, IEEE80211_ADDR_LEN);
    WIFI_LOGD(2, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "connect_bss: auth=%d, reconnect=%d", auth, reconnect);

    if (auth)
        ieee80211_sta_new_state(&g_ic, IEEE80211_S_AUTH, IEEE80211_FC0_SUBTYPE_AUTH);
    else
        ieee80211_sta_new_state(&g_ic, IEEE80211_S_ASSOC, reconnect << 5);
}
