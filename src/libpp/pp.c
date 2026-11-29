#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "esp_private/wifi.h"

#include "ieee80211.h"
#include "lmac_types.h"
#include "net80211_types.h"
#include "pp_api.h"
#include "pp_types.h"
#include "wdev_types.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"
#include "wifi_osi.h"
#include "wifi_pwr_reg.h"

#define PP_SIG_NUM 50

/* The vendor's assertion: it logs the file and line, then hangs. */
#define PP_ASSERT_FAIL(n, line)                                                                          \
    do {                                                                                                 \
        WIFI_LOGE(n, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(11), "%s %u\n", "pp.c", line);               \
        while (1)                                                                                        \
            ;                                                                                            \
    } while (0)

/* The 802.11 header of a frame to transmit or receive, eight bytes further
 * when the esf_buf has bit13 set. */
#define PP_EB_FRAME(eb)                                                                           \
    ((eb)->bit13 ? (struct ieee80211_frame *)((uint8_t *)(eb)->desc->buf + 8)                     \
                 : (struct ieee80211_frame *)(eb)->desc->buf)

/* The Block Ack Request that ppPrepareBarFrame() sets up for each AC:
 * the descriptor, the transmit head it points to and the frame. */
struct pp_bar_buffer {
    struct esf_dma_desc desc;
    struct esf_tx_head head;
    struct ieee80211_frame_bar frame;
};

/* The access category queue of a TID; 4 is the queue of frames without one. */
#define PP_TID_TO_AC(tid) \
    ((tid) > 7 ? 4 : ((tid) == 0 || (tid) == 3) ? 2 : (tid) <= 2 ? 3 : (tid) <= 5 ? 1 : 0)

#define PP_COEX_REQUEST(event, duration)                                      \
    do {                                                                      \
        g_osi_funcs_p->_coex_event_duration_get(event, duration);             \
        g_osi_funcs_p->_coex_wifi_request(event, 0, *(duration));             \
    } while (0)

/* An entry of SigInMacISR, which pp_post() fills for the pp task. */
struct pp_sig {
    uint32_t sig;
    uint32_t par;
};

/* The fragment that ppRxFragmentProc() is reassembling. */
struct pp_fragment {
    struct esf_buf *eb;
    uint16_t len;
    uint64_t pn;
};

/* What a promiscuous receive hands to ppProcessRxPktHdr(). */
struct pp_promis_pkt {
    uint32_t type;
    void *buf;
};

extern uint32_t g_offchan_packet_lifetime;
extern void *g_intr_lock_mux;
extern struct tx_rx_cxt *pTxRx;
extern void *pp_task_hdl;
extern void *s_wifi_queue;
extern void *xphyQueue;
extern void (*g_net80211_tx_func)(void);
extern void (*g_config_func)(uint32_t par);
extern void (*g_timer_func)(uint32_t par);
extern void (*s_michael_mic_failure_cb)(uint16_t unicast);
extern wifi_tx_done_cb_t g_tx_done_cb_func;
extern void *s_pp_task_del_sem;
extern void *g_wifi_global_lock;

void ppProcessWaitingQueue(void);
void ppHEAMPDU2Normal(struct esf_buf *eb);
void ppDirectRecycleAmpdu(struct esf_buf *eb);
struct esf_buf *ppDequeueTxQ(uint8_t q);
struct esf_buf *ppGetTxQFirstAvail_Locked(uint8_t q);
int is_lmac_idle(void);
struct esf_buf *lmacGetTxFrame(uint8_t ac);
bool pm_coex_reconnect_policy(void);
int chm_get_current_band(void);
struct lmac_txq *GetAccess(uint8_t ac);
void lmacAdjustTimestamp(struct esf_buf *eb);
void lmacDiscardAgedMSDU(struct lmac_txq *txq, struct esf_buf *eb, uint32_t arg);
void lmacTxFrame(struct esf_buf *eb, uint8_t ac);
void rcSetBarRate(struct esf_tx_info *txinfo, uint8_t rate);
void rcGetRate(struct trc *trc, struct esf_tx_info *txinfo);
bool pm_allow_tx(uint8_t ifidx);
bool ppMapWaitTxq(uint8_t ifidx);
void wDevCheckBlockError(struct esf_buf *eb);
extern void *s_pp_task_create_sem;
struct pp_timer_msg;
int pp_timer_do_process(struct pp_timer_msg *msg);
void ppProcTxDone(uint32_t arg);
int ppResortTxAMPDU(uint8_t q);
void lmacProcessTxTimeout(void);
void lmacProcessTxComplete(void);
void lmacProcessCollisions_task(void);
void wifi_gpio_debug(int event, int level);
void wdevProcessRxSucDataAll(void);
void pm_on_tbtt(uint32_t events);
void pm_on_tsf_timer(uint32_t events);
void pm_on_beacon_rx(uint32_t arg, uint8_t *frm, uint8_t *efrm, bool probe);
void wifi_process_bsscolor_collision(void);
void bss_color_clear_collision_detection(void);
void pm_on_mac_modem_beacon_miss(uint32_t payload);
void wdevProcessModemStateRxBeacon(uint32_t payload);
bool lmacIsIdle(uint8_t ac);
bool pm_twt_disallow_tx(void);
bool pm_is_waked(void);
bool trc_tid_isTxAmpduOperational(struct trc *trc, uint8_t tid);
void ppAssembleAMPDU(struct esf_buf *eb, struct esf_buf *last, uint16_t len);
uint8_t ic_get_ptk_alg(uint32_t ifidx);
void ppCalTkipMic(const uint8_t *key, struct esf_buf *eb, uint16_t hdrlen, uint8_t *mic);
int ic_get_key(uint8_t *ifidx, int *alg, int *keyidx, uint8_t *addr, uint8_t keyslot, uint8_t *key, uint8_t keylen);
int ic_obtain_key(uint8_t ifidx, uint8_t alg, uint8_t keyidx, const uint8_t *addr, uint8_t *key, uint32_t keylen);
uint16_t ppCheckTxAMPDUlength(struct trc *trc, uint32_t length, uint8_t seqno, struct esf_buf *eb, int ht40);
void lmacRecycleMPDU(struct lmac_txq *txq, struct esf_buf *eb, bool next);
bool lmacMSDUAged(struct esf_buf *eb);
void esp_test_tx_count_retry(uint32_t aci, bool tb, uint32_t count);
struct esf_buf *ppFillAMPDUBar(uint8_t tid, const uint8_t *addr1, const uint8_t *addr2, uint16_t seqno);
void rcUpdateTxDoneAmpdu2(struct trc *trc, struct esf_tx_info *txinfo, uint16_t len);
uint16_t ppTxFragmentProc(struct esf_buf *eb);
void ppProcTxCallback(struct esf_buf *eb, bool cb2);
void trc_onPPTxDone(struct trc *trc, struct esf_buf *eb);
void dbg_lmac_init(void);
uint32_t ppProcTxSecFrame(struct esf_buf *eb);
uint32_t ppMapTxQueue(struct esf_buf *eb);
bool pm_on_twt_force_tx(struct esf_buf *eb);
uint8_t ppSearchTxQueue(uint8_t ifidx, uint8_t byte13, uint8_t tid, uint8_t bitmap);
bool ic_interface_enabled(uint32_t ifidx);
bool lmacRequestTxopQueue(uint8_t ac);
void lmacReleaseTxopQueue(uint8_t ac);
bool trc_isTxAmpduOperational(struct trc *trc);
struct esf_buf *ppSearchTxframe(uint8_t ac);
void pp_coex_tx_request(struct esf_buf *eb);
extern uint8_t g_mesh_is_started;
extern volatile bool g_mesh_is_root;
int ppRxProtoProc(struct esf_buf *eb, struct wdev_rx_ctrl *rx_ctrl);
void pm_on_data_rx(const uint8_t *addr, uint8_t ifidx, const uint8_t *da, uint8_t fc1);
bool pm_sleep_for(const uint8_t *addr);
void pm_set_beacon_duration(uint32_t duration);
void rcUpdateRxDone(struct trc *trc, struct wdev_rx_ctrl *rxctrl);
struct esf_buf *ppRxFragmentProc(struct esf_buf *eb);
uint16_t RC_GetCtsTime(uint8_t rate, uint16_t len, uint16_t extra);
void esf_buf_setdown(void);
int roundup2(int x, int n);

uint16_t CurFreeSigIdx;
uint16_t CurSigIdxToBeUse;
uint8_t DefFreqCalTimer[20];
int16_t HighestFreqOffsetInOneChk;
int16_t LowestFreqOffsetInOneChk;
struct pp_sig SigInMacISR[PP_SIG_NUM];
uint8_t pend_flag_periodic_cal;
bool pp_allow_cut_sevt;
bool pp_need_cut_rx;
struct pp_fragment s_fragment;
uint8_t CanDoFreqCal = 1;
uint16_t NoiseTimerInterval = 100;
struct tx_rx_cxt TxRxCxt = {
    .word1024 = 0x6a4,
};
const char *libpp_reversion_git = "0c344e0";
DRAM_SECTION(2) volatile uint8_t pp_sig_cnt[36];

static bool is_easy_fragment;
static struct pp_bar_buffer *s_bars[4];

static int pp_delete_task_manually(void)
{
    if (pp_task_hdl) {
        g_osi_funcs_p->_task_delete(pp_task_hdl);
        pp_task_hdl = NULL;
    }

    if (s_wifi_queue) {
        g_osi_funcs_p->_wifi_delete_queue(s_wifi_queue);
        s_wifi_queue = NULL;
    }

    return 0;
}

WIFI_SLP_IRAM_SECTION(3) int pp_hdrsize(const struct ieee80211_frame *wh)
{
    int size = sizeof(struct ieee80211_frame);

    if ((wh->i_fc[1] & IEEE80211_FC1_DIR_MASK) == IEEE80211_FC1_DIR_DSTODS)
        size += IEEE80211_ADDR_LEN;

    if ((wh->i_fc[0] & (IEEE80211_FC0_TYPE_MASK | IEEE80211_FC0_SUBTYPE_QOS)) ==
        (IEEE80211_FC0_TYPE_DATA | IEEE80211_FC0_SUBTYPE_QOS))
        size += 2;

    return size;
}

uint32_t getle32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
           (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

void putle32(uint8_t *p, uint32_t v)
{
    p[0] = v;
    p[1] = v >> 8;
    p[2] = v >> 16;
    p[3] = v >> 24;
}

uint32_t rotl(uint32_t val, int bits)
{
    return (val << bits) | (val >> (32 - bits));
}

uint32_t rotr(uint32_t val, int bits)
{
    return (val >> bits) | (val << (32 - bits));
}

uint32_t xswap(uint32_t val)
{
    return ((val & 0x00ff00ff) << 8) | ((val & 0xff00ff00) >> 8);
}

void pp_set_cut_rx(bool cut)
{
    pp_need_cut_rx = cut;
}

void pp_set_cut_evt(bool cut)
{
    pp_allow_cut_sevt = cut;
}

bool pp_can_cut_sevt(void)
{
    return pp_allow_cut_sevt;
}

bool pp_can_cut_evt(void)
{
    return pp_need_cut_rx && pp_allow_cut_sevt;
}

uint8_t RxNodeNum(void)
{
    uint8_t num = 0;

    for (struct esf_dma_desc *desc = wDevCtrl.rx_base; desc; desc = desc->next) {
        if (desc->eof == 1)
            num = 0;
        else
            num++;
    }

    return num;
}

int TxNodeNum(void)
{
    return 0;
}

struct pp_sig *SigSpaceMalloc(void)
{
    struct pp_sig *sig;

    pTxRx->sig_count++;
    if (pTxRx->sig_count > PP_SIG_NUM) {
        pTxRx->sig_count--;
        return NULL;
    }

    sig = &SigInMacISR[CurFreeSigIdx];
    CurFreeSigIdx++;
    if (CurFreeSigIdx >= PP_SIG_NUM)
        CurFreeSigIdx = 0;

    return sig;
}

void SigSpaceFree(void)
{
    pTxRx->sig_count--;
}

void DefFreqCalTimerCB(void)
{
    CanDoFreqCal = 1;
}

WIFI_RX_IRAM_SECTION(4) void ppProcessRxPktHdr(struct pp_promis_pkt *pkt)
{
    if (pTxRx->promis_rx_cb)
        pTxRx->promis_rx_cb(pkt->buf, pkt->type);

    g_osi_funcs_p->_free(pkt->buf);
    g_osi_funcs_p->_free(pkt);
}

int pp_register_net80211_tx_cb(void *cb)
{
    g_net80211_tx_func = cb;

    return 1;
}

int pp_register_config_cb(void *cb)
{
    g_config_func = cb;

    return 1;
}

int pp_register_timer_cb(void *cb)
{
    g_timer_func = cb;

    return 1;
}

int pp_register_michael_mic_failure_cb(void *cb)
{
    s_michael_mic_failure_cb = cb;

    return 0;
}

WIFI_IRAM_SECTION(5) void pp_process_hmac_waiting_txq(void)
{
    if (config_is_cache_tx_buf_enabled())
        g_net80211_tx_func();
}

__attribute__((noreturn)) void pp_default_event_handler(uint32_t event, uint32_t payload)
{
    PP_ASSERT_FAIL(6, 376);
}

WIFI_IRAM_SECTION(9) void ppTxProtoProc(struct esf_buf *eb)
{
    struct ieee80211_frame *wh = (struct ieee80211_frame *)eb->desc->buf;
    uint8_t type;

    if (eb->bit13)
        wh = (struct ieee80211_frame *)((uint8_t *)wh + 8);

    if (wh->i_addr1[0] & 1)
        eb->txinfo->flags |= PP_TXINFO_FLAG_BIT1;

    type = wh->i_fc[0] & IEEE80211_FC0_TYPE_MASK;
    if (type == IEEE80211_FC0_TYPE_DATA) {
        eb->txinfo->flags |= BIT(3);
        if (!eb->txinfo->is_qosnull &&
            (wh->i_fc[0] & (IEEE80211_FC0_SUBTYPE_MASK & ~IEEE80211_FC0_SUBTYPE_QOS)) == IEEE80211_FC0_SUBTYPE_NODATA)
            eb->txinfo->flags &= ~BIT(3);
    } else if (type == IEEE80211_FC0_TYPE_MGT) {
        if ((wh->i_fc[0] & IEEE80211_FC0_SUBTYPE_MASK) == IEEE80211_FC0_SUBTYPE_PROBE_RESP) {
            if (!(eb->txinfo->flags & PP_TXINFO_FLAG_BIT1))
                eb->txinfo->flags |= BIT(27);
        } else if ((wh->i_fc[0] & IEEE80211_FC0_SUBTYPE_MASK) == IEEE80211_FC0_SUBTYPE_PROBE_REQ) {
            if (!(eb->txinfo->flags & PP_TXINFO_FLAG_BIT1))
                eb->txinfo->flags |= BIT(11);
        }
    }
}

void ppAddTimCount(struct esf_buf *eb)
{
    uint16_t count = eb->desc_count;
    struct esf_dma_desc *desc;
    struct ieee80211_frame *wh;
    int hdrlen;
    uint16_t body_len;
    uint8_t *frm;
    uint8_t *base;
    uint8_t *end;
    uint8_t *p;
    uint8_t *tim = NULL;
    uint8_t *dtim_count;
    uint8_t *dtim_period;
    uint8_t *bitmap_ctrl;
    uint8_t value;
    bool first = true;

    if (count > 2)
        return;

    desc = eb->desc;
    wh = PP_EB_FRAME(eb);
    hdrlen = pp_hdrsize(wh);
    frm = (uint8_t *)wh;
    body_len = eb->payload_len - 4 - hdrlen;
    end = frm + sizeof(*wh) + body_len;
    base = eb->buf;
    if ((end < base || end >= base + desc->size) && count == 1)
        return;

    p = frm + sizeof(*wh) + 12;
    while (end - p > 1) {
        uint8_t len;

        if (count == 2 && first && (p < base || p >= base + desc->size)) {
            uint8_t *next = (uint8_t *)eb->last_desc->buf;

            first = false;
            p = next + (p - (base + desc->size));
            end = next + (end - (base + desc->size));
        }

        tim = NULL;
        if (*p == IEEE80211_ELEMID_TIM)
            tim = p;
        if (!first || (p + 1 >= base && p + 1 < base + desc->size))
            len = p[1];
        else
            len = *eb->last_desc->data;
        if (tim)
            break;

        p += len + 2;
    }

    if (!tim)
        return;

    dtim_count = tim + 2;
    dtim_period = tim + 3;
    bitmap_ctrl = tim + 4;
    if (first && count == 2) {
        if (dtim_count < base || dtim_count >= base + desc->size)
            dtim_count = (uint8_t *)eb->last_desc->buf + (dtim_count - (base + desc->size));
        if (dtim_period < base || dtim_period >= base + desc->size)
            dtim_period = (uint8_t *)eb->last_desc->buf + (dtim_period - (base + desc->size));
        if (bitmap_ctrl < base || bitmap_ctrl >= base + desc->size)
            bitmap_ctrl = (uint8_t *)eb->last_desc->buf + (bitmap_ctrl - (base + desc->size));
    }

    value = (*dtim_count ? *dtim_count : *dtim_period) - 1;
    *dtim_count = value;
    if (!value)
        *bitmap_ctrl |= 1;
}

int ppRegisterPromisRxCallback(void *cb)
{
    pTxRx->promis_rx_cb = cb;

    return 0;
}

int ppRegisterTxDoneUserActionCallback(void *cb)
{
    g_tx_done_cb_func = cb;

    return 0;
}

int ppRegisterRxCallback(void *cb, uint32_t ifidx)
{
    if (ifidx > 1)
        return 1;

    pTxRx->rx_cb[ifidx] = cb;

    return 0;
}

uint32_t ppRegisterTxCallback(void *cb, uint32_t id, bool cb2)
{
    struct tx_rx_cxt *cxt = pTxRx;
    uint32_t ret = cxt->tx_cb_bitmap & BIT(id);

    if (ret)
        return 1;

    ret = cxt->tx_cb_bitmap2 & BIT(id);
    if (ret)
        return 1;

    if (cb2)
        cxt->tx_cb_bitmap2 |= BIT(id);
    else
        cxt->tx_cb_bitmap |= BIT(id);
    cxt->tx_cb[id] = cb;

    return ret;
}

int ppUnregisterTxCallback(uint32_t id)
{
    struct tx_rx_cxt *cxt = pTxRx;
    uint32_t bit = 1 << id;

    if (!(cxt->tx_cb_bitmap & bit) && !(cxt->tx_cb_bitmap2 & bit))
        return 1;

    cxt->tx_cb_bitmap &= ~bit;
    cxt->tx_cb_bitmap2 &= ~bit;
    cxt->tx_cb[id] = NULL;

    return 0;
}

int pp_register_tx_cb(void *cb, uint32_t id, bool cb2)
{
    return ppRegisterTxCallback(cb, id, cb2);
}

int pp_unregister_tx_cb(uint32_t id)
{
    return ppUnregisterTxCallback(id);
}

WIFI_EXTRA_IRAM_SECTION(14) void ppRecycleRxPkt(void *pkt)
{
    struct esf_buf *eb = pkt;

    eb->desc->buf = eb->buf;
    esf_buf_recycle(eb);
}

int ppRecycleTxBuf(void)
{
    return 1;
}

int ppCheckTxQIdle(int arg)
{
    return 0;
}

bool ppCheckIsConnTraffic(struct esf_buf *eb)
{
    struct esf_tx_info *txinfo = eb->txinfo;
    uint8_t ifidx = txinfo->ifidx;

    if (ifidx)
        return false;

    if (txinfo->flags & BIT(21))
        return true;

    if (!eb->trc || (eb->trc->half12 & TRC_FLAG_BIT7))
        return false;

    if (txinfo->flags & BIT(13))
        return true;

    return (PP_EB_FRAME(eb)->i_fc[0] & IEEE80211_FC0_TYPE_MASK) == IEEE80211_FC0_TYPE_MGT;
}

uint32_t ppCheckTxConnTrafficIdle(int arg)
{
    struct tx_rx_cxt *cxt;
    struct esf_buf *eb;
    uint32_t queues;

    for (uint8_t i = 0; i < 5; i++) {
        eb = lmacGetTxFrame(i);
        if (eb && ppCheckIsConnTraffic(eb))
            return true;
    }

    cxt = pTxRx;
    queues = cxt->enabled_queues;
    while (queues) {
        int q = __builtin_ctz(queues);

        for (eb = cxt->ac[q].pending_head; eb; eb = eb->next) {
            if (ppCheckIsConnTraffic(eb))
                return true;
        }

        if (cxt->ac[q].ampdu && ppCheckIsConnTraffic(cxt->ac[q].ampdu))
            return true;

        queues &= ~(1 << q);
    }

    for (int i = 0; i < 2; i++) {
        for (eb = cxt->wait_txq[i].head; eb; eb = eb->next) {
            if (ppCheckIsConnTraffic(eb))
                return true;
        }
    }

    for (int q = 0; q < 3; q++) {
        for (eb = cxt->ac[q].pending_head; eb; eb = eb->next) {
            if (ppCheckIsConnTraffic(eb))
                return true;
        }
    }

    return false;
}

WIFI_EXTRA_IRAM_SECTION(15) void pp_coex_tx_release(struct esf_buf *eb)
{
    struct ieee80211_frame *wh = PP_EB_FRAME(eb);
    uint8_t type = wh->i_fc[0] & IEEE80211_FC0_TYPE_MASK;
    uint8_t subtype = wh->i_fc[0] & IEEE80211_FC0_SUBTYPE_MASK;

    if (type == IEEE80211_FC0_TYPE_MGT) {
        if (subtype == IEEE80211_FC0_SUBTYPE_BEACON)
            g_osi_funcs_p->_coex_wifi_release(4);
        else if (subtype == IEEE80211_FC0_SUBTYPE_DISASSOC || subtype == IEEE80211_FC0_SUBTYPE_DEAUTH)
            g_osi_funcs_p->_coex_wifi_release(7);
    } else if (type == IEEE80211_FC0_TYPE_DATA) {
        if ((wh->i_fc[0] & (IEEE80211_FC0_SUBTYPE_MASK & ~IEEE80211_FC0_SUBTYPE_QOS)) == IEEE80211_FC0_SUBTYPE_NODATA)
            g_osi_funcs_p->_coex_wifi_release(9);
    }
}

WIFI_IRAM_SECTION(16) void ppProcTxCallback(struct esf_buf *eb, bool cb2)
{
    uint32_t cbs = eb->txinfo->tx_cb_bitmap;

    while (cbs) {
        int id = __builtin_ctz(cbs);
        bool enabled;

        if (cb2)
            enabled = pTxRx->tx_cb_bitmap2 & (1 << id);
        else
            enabled = pTxRx->tx_cb_bitmap & (1 << id);

        if (enabled && pTxRx->tx_cb[id])
            pTxRx->tx_cb[id](eb);

        cbs &= ~(1 << id);
    }
}

void ppSetInterface(uint8_t ifidx, void *vap)
{
}

WIFI_IRAM_SECTION(19) void pp_coex_tx_request(struct esf_buf *eb)
{
    uint32_t duration = 0;
    struct ieee80211_frame *wh = PP_EB_FRAME(eb);
    uint8_t type = wh->i_fc[0] & IEEE80211_FC0_TYPE_MASK;
    uint8_t subtype = wh->i_fc[0] & IEEE80211_FC0_SUBTYPE_MASK;

    if (type == IEEE80211_FC0_TYPE_MGT && subtype == IEEE80211_FC0_SUBTYPE_BEACON) {
        PP_COEX_REQUEST(4, &duration);
    } else if (type == IEEE80211_FC0_TYPE_MGT &&
               (subtype == IEEE80211_FC0_SUBTYPE_DISASSOC || subtype == IEEE80211_FC0_SUBTYPE_DEAUTH)) {
        PP_COEX_REQUEST(7, &duration);
    } else if (type == IEEE80211_FC0_TYPE_DATA &&
               (wh->i_fc[0] & (IEEE80211_FC0_SUBTYPE_MASK & ~IEEE80211_FC0_SUBTYPE_QOS)) ==
                   IEEE80211_FC0_SUBTYPE_NODATA) {
        PP_COEX_REQUEST(9, &duration);
    } else if (type == IEEE80211_FC0_TYPE_MGT && subtype == IEEE80211_FC0_SUBTYPE_PROBE_REQ) {
        if (pm_coex_reconnect_policy() || chm_get_current_band() == 2)
            PP_COEX_REQUEST(45, &duration);
    } else if ((eb->txinfo->flags & BIT(2)) ||
               (type == IEEE80211_FC0_TYPE_MGT &&
                (subtype == IEEE80211_FC0_SUBTYPE_ASSOC_REQ || subtype == IEEE80211_FC0_SUBTYPE_REASSOC_REQ ||
                 subtype == IEEE80211_FC0_SUBTYPE_AUTH))) {
        if (pm_coex_reconnect_policy()) {
            PP_COEX_REQUEST(46, &duration);
            g_osi_funcs_p->_coex_pti_get(46, &eb->txinfo->pti);
            eb->txinfo->half34 = 4000;
        }
    }
}

void esp_wifi_enable_easy_fragment(bool enable)
{
    is_easy_fragment = enable;
}

WIFI_SLP_RX_IRAM_SECTION(21) int ppRxProtoProc(struct esf_buf *eb, struct wdev_rx_ctrl *rx_ctrl)
{
    struct ieee80211_frame *wh = PP_EB_FRAME(eb);
    uint8_t type = wh->i_fc[0] & IEEE80211_FC0_TYPE_MASK;
    uint8_t subtype = wh->i_fc[0] & IEEE80211_FC0_SUBTYPE_MASK;
    uint8_t ifidx = 2;

    if (rx_ctrl->rxmatch0) {
        ifidx = 0;
        if (rx_ctrl->rxmatch1)
            ifidx = 2;
    } else if (rx_ctrl->rxmatch1) {
        ifidx = 1;
    }

    if (type == IEEE80211_FC0_TYPE_DATA) {
        pm_on_data_rx(wh->i_addr2, ifidx, wh->i_addr1, wh->i_fc[1]);
    } else if (type == IEEE80211_FC0_TYPE_MGT && subtype == IEEE80211_FC0_SUBTYPE_BEACON) {
        uint8_t *body = (uint8_t *)wh + sizeof(*wh);
        uint16_t hdrlen;
        uint16_t payload_len = 0;

        if (eb->rxinfo->flags & ESF_RX_INFO_AMPDU)
            return 0;

        hdrlen = pp_hdrsize(wh);
        if (hdrlen + 3 < rx_ctrl->sig_len)
            payload_len = rx_ctrl->sig_len - 4 - hdrlen;
        if (pm_sleep_for(wh->i_addr2) && eb->desc_count == 1) {
            uint32_t rate = 1;

            if (rx_ctrl->rate == 11)
                rate = 6;
            pm_set_beacon_duration((rx_ctrl->dump_len << 3) / rate);
            pm_on_beacon_rx(eb->rxinfo->timestamp, body, body + payload_len, false);
        }
    }

    if (ifidx != 2) {
        eb->trc = rc_get_trc(ifidx, wh->i_addr2);
        if (eb->trc)
            rcUpdateRxDone(eb->trc, rx_ctrl);
    }

    return 0;
}

uint8_t pp_gettid(const struct ieee80211_frame *wh)
{
    if ((wh->i_fc[0] & (IEEE80211_FC0_TYPE_MASK | IEEE80211_FC0_SUBTYPE_QOS)) !=
        (IEEE80211_FC0_TYPE_DATA | IEEE80211_FC0_SUBTYPE_QOS))
        return 16;

    if ((wh->i_fc[1] & IEEE80211_FC1_DIR_MASK) == IEEE80211_FC1_DIR_DSTODS)
        return ((const struct ieee80211_qosframe_addr4 *)wh)->i_qos[0] & IEEE80211_QOS_TID;

    return ((const struct ieee80211_qosframe *)wh)->i_qos[0] & IEEE80211_QOS_TID;
}

void ppAssembleMicHdr(struct ieee80211_frame *wh, uint8_t *hdr)
{
    uint8_t tid;

    switch (wh->i_fc[1] & IEEE80211_FC1_DIR_MASK) {
    case IEEE80211_FC1_DIR_NODS:
        memcpy(hdr, wh->i_addr1, IEEE80211_ADDR_LEN);
        memcpy(hdr + 6, wh->i_addr2, IEEE80211_ADDR_LEN);
        break;
    case IEEE80211_FC1_DIR_TODS:
        memcpy(hdr, wh->i_addr3, IEEE80211_ADDR_LEN);
        memcpy(hdr + 6, wh->i_addr2, IEEE80211_ADDR_LEN);
        break;
    case IEEE80211_FC1_DIR_FROMDS:
        memcpy(hdr, wh->i_addr1, IEEE80211_ADDR_LEN);
        memcpy(hdr + 6, wh->i_addr3, IEEE80211_ADDR_LEN);
        break;
    case IEEE80211_FC1_DIR_DSTODS:
        memcpy(hdr, wh->i_addr3, IEEE80211_ADDR_LEN);
        memcpy(hdr + 6, ((struct ieee80211_frame_addr4 *)wh)->i_addr4, IEEE80211_ADDR_LEN);
        break;
    }

    tid = pp_gettid(wh);
    if (tid == 16)
        tid = 0;
    hdr[12] = tid;
    hdr[13] = 0;
    hdr[14] = 0;
    hdr[15] = 0;
}

void ppCalTkipMic(const uint8_t *key, struct esf_buf *eb, uint16_t hdrlen, uint8_t *mic)
{
    int len = s_fragment.len - hdrlen;
    uint32_t copy = len - 8;
    uint32_t size = roundup2(len + 13, 4);
    uint32_t end = len + 8;
    uint32_t pad = size - end - 1;
    uint8_t buf[size];
    struct ieee80211_frame *wh = PP_EB_FRAME(eb);
    uint32_t l;
    uint32_t r;

    ppAssembleMicHdr(wh, buf);
    memcpy(buf + 16, (uint8_t *)wh + hdrlen, copy);
    buf[end] = 0x5a;
    for (uint8_t i = 0; i < pad; i++)
        buf[end + 1 + i] = 0;

    l = getle32(key + 16);
    r = getle32(key + 20);
    for (uint32_t i = 0; i < size; i += 4) {
        l ^= getle32(buf + i);
        r ^= rotl(l, 17);
        l += r;
        r ^= xswap(l);
        l += r;
        r ^= rotl(l, 3);
        l += r;
        r ^= rotr(l, 2);
        l += r;
    }

    putle32(mic, l);
    putle32(mic + 4, r);
}

void ppClearRxFragment(void)
{
    if (s_fragment.eb) {
        WIFI_LOGI(22, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(5), "clear rx fragment");
        ppRecycleRxPkt(s_fragment.eb);
        s_fragment.eb = NULL;
    }
}

WIFI_RX_IRAM_SECTION(23) struct esf_buf *ppRxFragmentProc(struct esf_buf *eb)
{
    struct ieee80211_frame *wh;
    struct ieee80211_frame *fwh;
    struct wdev_rx_ctrl *rx_ctrl;
    struct esf_buf *first;
    uint8_t *ivp;
    uint8_t mic[8];
    uint8_t key[32];
    uint64_t pn;
    uint32_t iv32;
    uint16_t iv16;
    uint16_t hdrlen;
    uint16_t len;
    uint16_t seq;
    uint8_t ifidx;
    uint8_t alg;
    uint8_t fc1;
    bool more;
    bool protected;

    if (s_fragment.eb && WIFI_PWR_NOW_REG - s_fragment.eb->rxinfo->timestamp > lmacConfMib.word16 << 10) {
        ppRecycleRxPkt(s_fragment.eb);
        s_fragment.eb = NULL;
        s_fragment.len = 0;
        s_fragment.pn = 0;
    }

    if (!eb)
        return NULL;

    wh = PP_EB_FRAME(eb);
    ifidx = 0;
    if (eb->trc)
        ifidx = eb->trc->ifidx;
    alg = ic_get_ptk_alg(ifidx);
    if (wh->i_fc[0] & IEEE80211_FC0_TYPE_CTL)
        return eb;

    fc1 = wh->i_fc[1];
    seq = wh->i_seq;
    more = fc1 & IEEE80211_FC1_MORE_FRAG;
    if (!(seq & IEEE80211_SEQ_FRAG_MASK) && !more)
        return eb;

    if (IEEE80211_IS_MULTICAST(wh->i_addr1)) {
        WIFI_LOGW(24, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(5), "reject multicast/broadcast fragment\n");
        ppRecycleRxPkt(eb);

        return NULL;
    }

    g_lmac_cnt.rx_frag++;
    rx_ctrl = eb->buf;
    hdrlen = pp_hdrsize(wh);
    ivp = (uint8_t *)PP_EB_FRAME(eb) + hdrlen;
    if (fc1 & IEEE80211_FC1_PROTECTED) {
        len = rx_ctrl->sig_len;
        if (((uint8_t *)wh)[hdrlen + 3] & IEEE80211_WEP_EXTIV) {
            if (alg == 2) {
                hdrlen += 8;
                len = len - 8 - hdrlen;
                iv32 = ivp[4] << 16 | ivp[5] << 24 | ivp[2] | ivp[0] << 8;
                iv16 = ivp[6] | ivp[7] << 8;
                pn = (uint64_t)iv16 << 32 | iv32;
            } else if (alg == 9) {
                hdrlen += 8;
                len = len - 20 - hdrlen;
                iv32 = ivp[4] << 16 | ivp[5] << 24 | ivp[0] | ivp[1] << 8;
                iv16 = ivp[6] | ivp[7] << 8;
                pn = (uint64_t)iv16 << 32 | iv32;
            } else if (alg == 4) {
                hdrlen += 18;
                len = len - 20 - hdrlen;
                iv32 = ivp[2] | ivp[3] << 8 | ivp[4] << 16 | ivp[5] << 24;
                iv16 = ivp[6] | ivp[7] << 8;
                pn = (uint64_t)iv16 << 32 | iv32;
            } else {
                hdrlen += 8;
                len = len - 12 - hdrlen;
                iv32 = ivp[0] | ivp[1] << 8 | ivp[4] << 16 | ivp[5] << 24;
                iv16 = ivp[6] | ivp[7] << 8;
                pn = (uint64_t)iv16 << 32 | iv32;
            }
            protected = true;
        } else {
            hdrlen += 4;
            len = len - 8 - hdrlen;
            protected = false;
            pn = 0;
        }
    } else if (!alg) {
        len = rx_ctrl->sig_len - 4 - hdrlen;
        protected = false;
        pn = 0;
    } else {
        WIFI_LOGW(25, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(5), "reject plaintext fragment\n");
        ppRecycleRxPkt(eb);

        return NULL;
    }

    first = s_fragment.eb;
    if (!first) {
        if (seq & IEEE80211_SEQ_FRAG_MASK)
            goto drop;
        goto start;
    }

    fwh = PP_EB_FRAME(first);
    if (pp_gettid(wh) != pp_gettid(fwh) || memcmp(wh->i_addr1, fwh->i_addr1, 2 * IEEE80211_ADDR_LEN))
        goto drop;

    if (!((fwh->i_seq ^ seq) & IEEE80211_SEQ_SEQ_MASK)) {
        if (seq == fwh->i_seq + 1) {
            if (!protected || s_fragment.pn + 1 == pn) {
                if (s_fragment.len + len < pTxRx->word1024 - WDEV_RX_CTRL_LEN) {
                    rx_ctrl = first->buf;
                    memcpy((uint8_t *)fwh + s_fragment.len, (uint8_t *)wh + hdrlen, len);
                    s_fragment.len += len;
                    rx_ctrl->sig_len += len;
                    rx_ctrl->legacy_length += len;
                    fwh->i_seq = seq;
                    s_fragment.pn = pn;
                }
                ppRecycleRxPkt(eb);
                if (more)
                    return NULL;

                eb = s_fragment.eb;
                fwh->i_fc[1] &= ~IEEE80211_FC1_MORE_FRAG;
                fwh->i_seq = seq & IEEE80211_SEQ_SEQ_MASK;
                if (alg == 2) {
                    uint8_t calc_mic[8] = { 0 };

                    wh = PP_EB_FRAME(eb);
                    memcpy(mic, (uint8_t *)wh + (uint16_t)(s_fragment.len - 8), sizeof(mic));
                    if (!ic_obtain_key(ifidx, 2, 0, wh->i_addr2, key, sizeof(key)))
                        goto clear;

                    ppCalTkipMic(key, eb, hdrlen, calc_mic);
                    if (memcmp(calc_mic, mic, sizeof(mic))) {
                        if (s_michael_mic_failure_cb && !ifidx)
                            s_michael_mic_failure_cb(1);
                        goto clear;
                    }
                }
                s_fragment.eb = NULL;
                s_fragment.len = 0;
                s_fragment.pn = 0;

                return eb;
            }
        } else if (seq <= fwh->i_seq + 1) {
            ppRecycleRxPkt(eb);

            return NULL;
        }
    } else if (!(seq & IEEE80211_SEQ_FRAG_MASK)) {
        ppRecycleRxPkt(first);
        goto start;
    }
    ppRecycleRxPkt(eb);
clear:
    if (s_fragment.eb)
        ppRecycleRxPkt(s_fragment.eb);
    s_fragment.eb = NULL;
    s_fragment.len = 0;
    s_fragment.pn = 0;

    return NULL;

start:
    s_fragment.eb = eb;
    s_fragment.len = hdrlen + len;
    s_fragment.pn = pn;

    return NULL;

drop:
    ppRecycleRxPkt(eb);

    return NULL;
}

WIFI_RX_IRAM_SECTION(26) bool is_fragmented_pkt(struct esf_buf *eb)
{
    struct ieee80211_frame *wh = PP_EB_FRAME(eb);

    if (wh->i_fc[0] & IEEE80211_FC0_TYPE_CTL)
        return false;

    if (wh->i_fc[1] & IEEE80211_FC1_MORE_FRAG)
        return true;

    return (wh->i_seq & IEEE80211_SEQ_FRAG_MASK) != 0;
}

struct esf_buf *ppGetTxQFirstAvail_Locked(uint8_t q)
{
    struct tx_rx_ac *ac;
    struct esf_buf *eb;

    if (q >= PP_TXQ_NUM)
        return NULL;

    ac = &pTxRx->ac[q];
    if (ac->blocked)
        return NULL;

    eb = ac->pending_head;
    if (!eb)
        return NULL;

    if (eb->txinfo->flags & PP_TXINFO_FLAG_HE)
        return NULL;

    if (eb->txinfo->flags & (PP_TXINFO_FLAG_BIT24 | PP_TXINFO_FLAG_BIT18))
        return NULL;

    return eb;
}

struct esf_buf *ppFetchTxQFirstAvail(uint8_t q)
{
    struct tx_rx_ac *ac;
    struct esf_buf *eb;
    uint32_t flags;

    if (q >= PP_TXQ_NUM)
        return NULL;

    ac = &pTxRx->ac[q];
    if (ac->blocked)
        return NULL;

    eb = ac->pending_head;
    if (!eb)
        return NULL;

    flags = eb->txinfo->flags;
    if (flags & PP_TXINFO_FLAG_HE)
        return NULL;

    if (!(flags & (PP_TXINFO_FLAG_BIT24 | PP_TXINFO_FLAG_BIT18))) {
        ac->pending_head = eb->next;
        if (!ac->pending_head)
            ac->pending_tail = &ac->pending_head;
        eb->next = NULL;
    }

    if (__builtin_expect(flags & (PP_TXINFO_FLAG_BIT24 | PP_TXINFO_FLAG_BIT18), 0) == 0)
        return eb;

    return NULL;
}

struct esf_buf *ppDequeueTxQ(uint8_t q)
{
    struct tx_rx_ac *ac;
    struct esf_buf *eb;

    if (q >= PP_TXQ_NUM)
        return NULL;

    ac = &pTxRx->ac[q];
    eb = ac->pending_head;
    if (eb) {
        ac->pending_head = eb->next;
        if (!ac->pending_head)
            ac->pending_tail = &ac->pending_head;
        eb->next = NULL;
    }

    return eb;
}

void ppRollBackTxQ(struct esf_buf *eb)
{
    struct tx_rx_ac *ac = &pTxRx->ac[eb->txinfo->ac];

    eb->next = ac->pending_head;
    if (!eb->next)
        ac->pending_tail = &eb->next;
    ac->pending_head = eb;
}

struct esf_buf *ppPrepareBarFrame(uint8_t ac)
{
    struct esf_buf *eb = esf_buf_alloc(NULL, 5, 0);
    struct pp_bar_buffer *bar = s_bars[ac];

    if (!eb) {
        WIFI_LOGW(29, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "bar eb fail\n");
    } else {
        struct esf_tx_head *head;
        struct ieee80211_frame_bar *wh;

        eb->prefix_len = 16;
        eb->payload_len = 8;
        eb->desc = &bar->desc;
        bar->desc.size = 32;
        eb->last_desc = &bar->desc;
        eb->desc_count = 1;
        eb->txinfo->lmac_ac = ac;
        eb->trc = rc_get_trc_by_index(0, 0);
        rcGetSched(eb->trc, eb->txinfo);
        head = &s_bars[ac]->head;
        memset(head, 0, sizeof(*head));
        head->head.len = eb->prefix_len + eb->payload_len;
        head->head.bits29 = 0;
        wh = &bar->frame;
        wh->i_fc[0] = IEEE80211_FC0_TYPE_CTL | IEEE80211_FC0_SUBTYPE_BAR;
        wh->i_fc[1] = 0;
    }

    return eb;
}

void ppSetBarRate(uint8_t rate)
{
    for (int i = 0; i < 4; i++)
        rcSetBarRate(pTxRx->bar_eb[i]->txinfo, rate);
}

struct esf_buf *ppFillAMPDUBar(uint8_t tid, const uint8_t *addr1, const uint8_t *addr2, uint16_t seqno)
{
    uint32_t ac = PP_TID_TO_AC(tid);
    struct esf_buf *eb = pTxRx->bar_eb[ac];
    struct esf_tx_info *txinfo = eb->txinfo;
    struct pp_bar_buffer *bar;
    struct ieee80211_frame_bar *wh;
    struct esf_dma_desc *desc;
    uint32_t size;

    txinfo->tid = tid;
    txinfo->flags |= PP_TXINFO_FLAG_BIT19;
    eb->bit13 = 1;
    bar = s_bars[ac];
    desc = eb->desc;
    size = desc->size;
    desc->buf = &bar->head.head;
    desc->owner = 1;
    desc->eof = 1;
    desc->sosf = 0;
    desc->length = size;
    wh = &bar->frame;
    wh->i_fc[1] &= ~IEEE80211_FC1_RETRY;
    memcpy(wh->i_ra, addr1, sizeof(wh->i_ra));
    memcpy(wh->i_ta, addr2, sizeof(wh->i_ta));
    wh->i_ctl = (tid << IEEE80211_BAR_TID_S) | IEEE80211_BAR_COMP;
    wh->i_seq = seqno << IEEE80211_BAR_SEQ_START_S;

    return eb;
}

WIFI_EXTRA_IRAM_SECTION(30) void ppPauseTxAMPDU(uint8_t q)
{
    pTxRx->ac[q].ampdu_paused = true;
}

WIFI_IRAM_SECTION(31) void ppResumeTxAMPDU(uint8_t q)
{
    pTxRx->ac[q].bar_rrc = 0;
    pTxRx->ac[q].ampdu_paused = false;
}

WIFI_EXTRA_IRAM_SECTION(32) void ppAdd2AMPDUTail(struct esf_buf *head, struct esf_buf *eb)
{
    head->next = eb;
    head->last_desc->next = eb->desc;
    eb->next = NULL;
}

WIFI_IRAM_SECTION(33) void ppSubFromAMPDU(struct esf_buf *prev, struct esf_buf *eb)
{
    prev->last_desc->next = eb->last_desc->next;
    eb->last_desc->next = NULL;
    prev->next = eb->next;
    eb->next = NULL;
}

WIFI_EXTRA_IRAM_SECTION(34) void ppAssembleAMPDU(struct esf_buf *eb, struct esf_buf *last, uint16_t len)
{
    struct esf_tx_info *txinfo = eb->txinfo;
    union esf_buf_head *head = eb->desc->buf;
    uint32_t flags = txinfo->flags;

    head->single = 0;
    txinfo->flags &= ~PP_TXINFO_FLAG_BIT30;
    txinfo->flags |= PP_TXINFO_FLAG_AMPDU | PP_TXINFO_FLAG_BIT19;
    if (((txinfo->flags & PP_TXINFO_FLAG_HE) || (flags & PP_TXINFO_FLAG_BIT24)) && txinfo->he_smpdu) {
        txinfo->flags &= ~PP_TXINFO_FLAG_BIT19;
        txinfo->flags |= PP_TXINFO_FLAG_BIT30;
        head->single = 1;
        if (eb->next) {
            struct esf_buf *more = eb->next;
            struct esf_buf *tail;
            struct esf_buf *e = more;
            struct tx_rx_ac *pending;

            eb->next = NULL;
            eb->last_desc->next = NULL;
            do {
                e->last_desc->next = NULL;
                tail = e;
                e = e->next;
            } while (e);

            pending = &pTxRx->ac[txinfo->ac];
            tail->next = pending->pending_head;
            if (!tail->next)
                pending->pending_tail = &tail->next;
            pTxRx->ac[txinfo->ac].pending_head = more;
        }
    }

    eb->payload_len = len - eb->prefix_len;
    txinfo->tries = 0;
    txinfo->byte6 = 0;
    txinfo->byte7 = 0;
    if (txinfo->rate < 16 || txinfo->rate >= 36)
        PP_ASSERT_FAIL(35, 2935);

    last->last_desc->eof = 1;
    txinfo->timestamp = last->txinfo->timestamp;
}

WIFI_EXTRA_IRAM_SECTION(36) void ppAMPDU2Normal(struct esf_buf *eb)
{
    ppHEAMPDU2Normal(eb);
}

WIFI_IRAM_SECTION(37) struct esf_buf *ppCalTxAMPDULength(struct esf_buf *eb)
{
    struct esf_buf head;
    struct esf_buf *prev;
    struct esf_buf *cur;
    struct esf_buf *last;
    struct trc *trc;
    uint32_t q;
    uint32_t len;
    uint16_t sub;
    uint8_t seqno;
    int ht40;
    int first;

    if (eb->txinfo->flags & PP_TXINFO_FLAG_HE)
        return ppCalTxHEAMPDULength(eb);

    if (!(eb->txinfo->flags & PP_TXINFO_FLAG_BIT14))
        rcGetAmpduSched(eb->trc, eb->txinfo);

    trc = eb->trc;
    q = eb->txinfo->ac;
    ht40 = 0;
    if (trc)
        ht40 = trc->byte134 == 4 || trc->byte134 == 5;

    first = 1;
    len = 0;
    pTxRx->ac[q].ampdu_limit_reached = false;
    pTxRx->ac[q].ht20_eof_num = 1;
    pTxRx->ac[q].ht40_eof_num = 1;
    pTxRx->ac[q].ht20_len = 0;
    pTxRx->ac[q].winsize = eb->winsize;
    head.next = eb;
    seqno = eb->desc->buf->seqno;
    eb->ampdu_count = 0;
    eb->txinfo->byte42 = 0;
    eb->txinfo->byte46 = 0;

    for (prev = &head; (cur = prev->next); prev = cur) {
        cur->last_desc->eof = 0;
        sub = ppCheckTxAMPDUlength(trc, len, seqno, cur, ht40);
        if (sub) {
            eb->ampdu_count++;
            eb->txinfo->byte42 += !pTxRx->ac[q].ampdu_limit_reached;
            eb->txinfo->byte46 = eb->ampdu_count;
        }
        if (pTxRx->ac[q].ampdu_limit_reached && first == 1 && ht40 == 1 && prev != &head) {
            first = 0;
            prev->last_desc->eof = 1;
            pTxRx->ac[q].ht40_eof_num = 2;
            pTxRx->ac[q].ht20_len = len;
            pTxRx->ac[q].ht20_len -= ppEmptyDelimiterLength(prev);
        }
        if (!sub) {
            prev->last_desc->next = NULL;
            for (last = prev; last->next; last = last->next)
                last->next->last_desc->next = NULL;
            prev->next = NULL;
            last->next = pTxRx->ac[q].pending_head;
            if (!last->next)
                pTxRx->ac[q].pending_tail = &last->next;
            pTxRx->ac[q].pending_head = cur;
            break;
        }
        len += sub;
    }

    if (!(eb->txinfo->flags & PP_TXINFO_FLAG_AMPDU)) {
        ppCalSubFrameLength(eb);
        if (ppCalSubFrameLength(eb) != len)
            PP_ASSERT_FAIL(38, 3123);
    }

    while ((cur = pTxRx->ac[q].pending_head)) {
        if (!(cur->txinfo->flags & PP_TXINFO_FLAG_HE) && !(cur->txinfo->flags & (PP_TXINFO_FLAG_BIT24 | PP_TXINFO_FLAG_BIT18)))
            break;

        lmacAdjustTimestamp(cur);
        cur->last_desc->eof = 0;
        sub = ppCheckTxAMPDUlength(trc, len, seqno, cur, ht40);
        if (sub) {
            eb->ampdu_count++;
            eb->txinfo->byte42 += !pTxRx->ac[q].ampdu_limit_reached;
            eb->txinfo->byte46 = eb->ampdu_count;
        }
        if (pTxRx->ac[q].ampdu_limit_reached && first == 1 && ht40 == 1) {
            first = 0;
            prev->last_desc->eof = 1;
            pTxRx->ac[q].ht40_eof_num = 2;
            pTxRx->ac[q].ht20_len = len;
            pTxRx->ac[q].ht20_len -= ppEmptyDelimiterLength(prev);
        }
        if (!sub)
            break;

        pTxRx->ac[q].pending_head = pTxRx->ac[q].pending_head->next;
        if (!pTxRx->ac[q].pending_head)
            pTxRx->ac[q].pending_tail = &pTxRx->ac[q].pending_head;
        prev->next = cur;
        len += sub;
        prev->last_desc->next = cur->desc;
        cur->next = NULL;
        prev = cur;
    }

    len -= ppEmptyDelimiterLength(prev);
    if (first)
        pTxRx->ac[q].ht20_len = len;
    ppAssembleAMPDU(eb, prev, len);
    if (pTxRx->ac[q].ht20_len == len)
        pTxRx->ac[q].ht40_eof_num = 1;
    pTxRx->ac[q].ampdu = eb;
    ppPauseTxAMPDU(q);

    return eb;
}

void ppReSendBar(uint8_t tid, uint8_t q)
{
    uint8_t ac = PP_TID_TO_AC(tid);
    struct esf_buf *eb = pTxRx->bar_eb[ac];
    struct esf_tx_info *txinfo = eb->txinfo;

    txinfo->tries = 0;
    txinfo->byte6 = 0;
    txinfo->byte7 = 0;
    txinfo->ac = q;
    txinfo->timestamp = WIFI_PWR_NOW_REG;
    rcGetRate(eb->trc, txinfo);
    lmacTxFrame(eb, eb->txinfo->lmac_ac);
}

void ppRecordBarRRC(uint8_t q, uint8_t rrc)
{
    pTxRx->ac[q].bar_rrc = rrc;
}

WIFI_EXTRA_IRAM_SECTION(39) void ppTxqUpdateBitmap(uint8_t q, uint16_t ssn, uint32_t word28, uint32_t word24,
                                                    uint8_t count)
{
    struct tx_rx_ac *ac = &pTxRx->ac[q];

    ac->word24 = word24;
    ac->half10 = ssn;
    ac->word28 = word28;
    ac->bar_rrc += count;
}

WIFI_EXTRA_IRAM_SECTION(43) void ppEnqueueTxDone(struct esf_buf *eb)
{
    struct tx_rx_cxt *cxt;

    if (!eb)
        PP_ASSERT_FAIL(44, 3600);

    cxt = pTxRx;
    if (eb->txinfo->flags & BIT(26)) {
        cxt->byte31--;
        return;
    }

    eb->next = NULL;
    *cxt->txdone_tail = eb;
    cxt->txdone_tail = &eb->next;
}

WIFI_EXTRA_IRAM_SECTION(45) struct esf_buf *ppDequeueTxDone_Locked(void)
{
    struct tx_rx_cxt *cxt = pTxRx;
    struct esf_buf *eb = cxt->txdone_head;

    if (eb) {
        cxt->txdone_head = eb->next;
        if (!cxt->txdone_head)
            cxt->txdone_tail = &cxt->txdone_head;
        eb->next = NULL;
    }

    return eb;
}

WIFI_EXTRA_IRAM_SECTION(17) void ppProcTxDone(uint32_t arg)
{
    struct esf_buf *eb;
    uint8_t ifidx = 255;
    int acked = 0;
    int multicast = 0;
    int data = 0;
    bool hmac = false;
    bool twt_awake = pm_is_twt_awake();

    while ((eb = ppDequeueTxDone_Locked())) {
        struct esf_tx_info *txinfo;
        uint32_t flags;

        ppProcTxCallback(eb, 0);
        pp_coex_tx_release(eb);
        txinfo = eb->txinfo;
        flags = txinfo->flags;
        if (flags & PP_TXINFO_FLAG_BIT13) {
            struct trc *trc = eb->trc;

            if (trc && !(trc->half12 & TRC_FLAG_BIT7)) {
                ifidx = txinfo->ifidx;
                if (!ifidx)
                    data = 1;
                if (!ifidx && txinfo->byte19 == 1) {
                    acked = g_mesh_is_started;
                    if (!acked) {
                        acked = 1;
                    } else {
                        multicast = txinfo->key_type != 0;
                        data = acked;
                    }
                }

                if ((flags & (PP_TXINFO_FLAG_BIT19 | BIT(3))) == BIT(3))
                    trc_onPPTxDone(trc, eb);
            }

            if (g_tx_done_cb_func)
                g_tx_done_cb_func(ifidx, (uint8_t *)PP_EB_FRAME(eb), &eb->payload_len, eb->txinfo->byte19 == 1);
        } else if (flags & BIT(23)) {
            eb->payload_len -= 4;
            eb->last_desc->length -= 4;
            txinfo->flags = flags & ~BIT(23);
            if (eb->bit13) {
                eb->desc->buf = (union esf_buf_head *)((uint8_t *)eb->desc->buf + 8);
                eb->prefix_len -= 8;
                eb->bit13 = 0;
                eb->desc->length -= 8;
            }
            continue;
        } else if (eb->type == 5) {
            WIFI_LOGI(18, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "Ignore BAR free!");
            continue;
        }

        if (eb->type == 1)
            hmac = true;
        esf_buf_recycle(eb);
    }

    if (hmac)
        pp_process_hmac_waiting_txq();

    pm_on_data_tx_done(acked, multicast, data, twt_awake);
}

WIFI_SLP_RX_IRAM_SECTION(46) void ppEnqueueRxq(struct esf_buf *eb)
{
    struct tx_rx_cxt *cxt = pTxRx;

    eb->next = NULL;
    *cxt->rxq_tail = eb;
    cxt->rxq_tail = &eb->next;
}

WIFI_SLP_RX_IRAM_SECTION(47) struct esf_buf *ppDequeueRxq_Locked(void)
{
    struct tx_rx_cxt *cxt = pTxRx;
    struct esf_buf *eb = cxt->rxq_head;

    if (eb) {
        cxt->rxq_head = eb->next;
        if (!cxt->rxq_head)
            cxt->rxq_tail = &cxt->rxq_head;
        eb->next = NULL;
    }

    return eb;
}

WIFI_SLP_RX_IRAM_SECTION(27) void ppRxPkt(void)
{
    struct esf_buf *eb;

    while ((eb = ppDequeueRxq_Locked())) {
        struct wdev_rx_ctrl *rx_ctrl;
        struct ieee80211_frame *wh;
        uint8_t state;
        bool own;

        wDevCheckBlockError(eb);
        rx_ctrl = eb->buf;
        eb->desc->buf = (union esf_buf_head *)(rx_ctrl + 1);
        if (!(eb->rxinfo->flags & ESF_RX_INFO_AMPDU)) {
            if (ppRxProtoProc(eb, rx_ctrl)) {
                ppRecycleRxPkt(eb);
                continue;
            }

            eb = ppRxFragmentProc(eb);
            if (!eb)
                continue;
        } else if (ppRxProtoProc(eb, rx_ctrl) || is_fragmented_pkt(eb)) {
            ppRecycleRxPkt(eb);
            continue;
        }

        if (rx_ctrl->rxmatch0 || rx_ctrl->rxmatch2) {
            state = rx_ctrl->rx_state;
            if (state && state != 245 && state != 198) {
                ppRecycleRxPkt(eb);
                continue;
            }

            wh = PP_EB_FRAME(eb);
            own = false;
            if ((wh->i_fc[1] & IEEE80211_FC1_DIR_MASK) == IEEE80211_FC1_DIR_FROMDS)
                own = !memcmp(wh->i_addr3, g_ic.sta_macaddr, sizeof(g_ic.sta_macaddr));
            if (!pTxRx->rx_cb[0] || own) {
                ppRecycleRxPkt(eb);
                continue;
            }

            if (state == 245) {
                if (s_michael_mic_failure_cb)
                    s_michael_mic_failure_cb(!rx_ctrl->is_group);
                else
                    WIFI_LOGE(28, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(5), "invalid micahel mic failure cb");
                ppRecycleRxPkt(eb);
                continue;
            }

            pTxRx->rx_cb[0](eb, rx_ctrl->rssi, rx_ctrl->noise_floor);
            continue;
        }

        if (rx_ctrl->rxmatch1 && pTxRx->rx_cb[1]) {
            pTxRx->rx_cb[1](eb, rx_ctrl->rssi, rx_ctrl->noise_floor);
            continue;
        }

        ppRecycleRxPkt(eb);
    }
}

void emul_timeout(void)
{
}

void pp_deattach(void)
{
    for (int i = 0; i < 4; i++) {
        if (pTxRx->bar_eb[i]) {
            esf_buf_recycle(pTxRx->bar_eb[i]);
            pTxRx->bar_eb[i] = NULL;
        }

        if (s_bars[i]) {
            g_osi_funcs_p->_free(s_bars[i]);
            s_bars[i] = NULL;
        }
    }

    esf_buf_setdown();
}

WIFI_EXTRA_IRAM_SECTION(56) struct esf_buf *ppGetTxframe(uint8_t q)
{
    struct tx_rx_ac *ac;
    struct esf_buf *eb;

    GetAccess(PP_TID_TO_AC(pTxRx->ac[q].tid));

    ac = &pTxRx->ac[q];
    if (ac->ampdu_paused)
        return NULL;

    if (ac->ampdu)
        return ac->ampdu;

    eb = ac->pending_head;
    if (!eb)
        return NULL;

    ac->pending_head = eb->next;
    if (!ac->pending_head)
        ac->pending_tail = &ac->pending_head;
    eb->next = NULL;
    lmacAdjustTimestamp(eb);

    return eb;
}

void ppInitTxq(void)
{
    struct tx_rx_cxt *cxt = pTxRx;

    for (int q = 0; q < PP_TXQ_NUM; q++) {
        cxt->ac[q].pending_head = NULL;
        cxt->ac[q].pending_tail = &cxt->ac[q].pending_head;
        cxt->ac[q].blocked = 0;
    }

    cxt->ac[0].blocked = 1;
    cxt->ac[0].tid = 7;
    cxt->ac[1].blocked = 1;
    cxt->ac[1].tid = 7;
    cxt->ac[2].blocked = 1;
    cxt->ac[2].tid = 8;

    cxt->enabled_queues = 0;
    cxt->queue_bitmaps[0] = 0;
    cxt->queue_bitmaps[1] = 0;
    cxt->queue_bitmaps[2] = 0;
    cxt->queue_bitmaps[3] = 0;
    cxt->queue_bitmaps[4] = 0;
    cxt->cur_queue[0] = 3;
    cxt->cur_queue[1] = 6;
    cxt->cur_queue[2] = 9;
    cxt->cur_queue[3] = 12;
}

int pp_attach(uint32_t static_tx_num)
{
    uint8_t i;
    int ret;
    uint32_t ac;

    memset(pp_sig_cnt, 0, sizeof(pp_sig_cnt));
    for (i = 0; i < 4; i++) {
        s_bars[i] = g_osi_funcs_p->_malloc_internal(sizeof(struct pp_bar_buffer));
        if (!s_bars[i]) {
            WIFI_LOGW(55, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "fail to malloc bars[%d], size:%d, heap:%d",
                      i, sizeof(struct pp_bar_buffer), g_osi_funcs_p->_get_free_heap_size());
            for (int j = 0; j < i; j++) {
                g_osi_funcs_p->_free(s_bars[j]);
                s_bars[j] = NULL;
            }
            return 0x101;
        }
        memset(s_bars[i], 0, sizeof(struct pp_bar_buffer));
    }

    memset(&TxRxCxt, 0, sizeof(TxRxCxt));
    ac = 0;
    pTxRx->word1024 = 0x6a4;
    dbg_lmac_init();
    ppInitTxq();
    pTxRx->wait_txq[0].tail = &pTxRx->wait_txq[0].head;
    pTxRx->wait_txq[0].head = NULL;
    pTxRx->wait_txq[1].head = NULL;
    pTxRx->wait_txq[1].tail = &pTxRx->wait_txq[1].head;
    pTxRx->txdone_head = NULL;
    pTxRx->txdone_tail = &pTxRx->txdone_head;
    pTxRx->rxq_head = NULL;
    pTxRx->rxq_tail = &pTxRx->rxq_head;
    ret = esf_buf_setup(static_tx_num);
    if (ret) {
        pp_deattach();
    } else {
        for (; ac < 4; ac++)
            pTxRx->bar_eb[ac] = ppPrepareBarFrame(ac);
        pTxRx->byte29 = 1;
        pTxRx->word880 = 0;
        pTxRx->half920 = 0x100;
        pTxRx->byte30 = 0;
    }
    return ret;
}

void ppEnableQueue(uint8_t q, uint8_t ifidx, uint8_t byte13, uint8_t tid, uint8_t bitmap)
{
    struct tx_rx_cxt *cxt = pTxRx;
    uint32_t bit;

    cxt->ac[q].tid = tid;
    cxt->ac[q].byte13 = byte13;
    cxt->ac[q].ifidx = ifidx;
    cxt->ac[q].byte17 = 0;

    bit = 1 << q;
    cxt->queue_bitmaps[bitmap] |= bit;
    cxt->enabled_queues |= bit;
}

WIFI_IRAM_SECTION(59) uint8_t ppSearchTxQueue(uint8_t ifidx, uint8_t byte13, uint8_t tid, uint8_t bitmap)
{
    struct tx_rx_cxt *cxt = pTxRx;
    uint32_t queues = cxt->queue_bitmaps[bitmap];
    uint32_t enabled = cxt->enabled_queues;
    uint32_t used;
    uint32_t free;
    uint32_t x;
    int top;
    int bottom;
    int n;
    uint8_t q;

    if (!queues) {
        q = cxt->cur_queue[bitmap];
        if (!((enabled >> q) & 1)) {
            ppEnableQueue(q, ifidx, byte13, tid, bitmap);
            return q;
        }
    } else {
        do {
            int i = __builtin_ctz(queues);

            if (cxt->ac[i].tid == tid && cxt->ac[i].byte13 == byte13 && cxt->ac[i].ifidx == ifidx)
                return i;

            queues &= ~(1 << i);
        } while (queues);
    }

    used = enabled | 7;
    free = used ^ 0xffff;
    x = free & ~(-1 << cxt->cur_queue[bitmap]);
    if (used == 0xffff)
        return PP_TXQ_NUM;

    if (x)
        top = 31 - __builtin_clz(x);
    else
        top = 31 - __builtin_clz(free & (-1 << cxt->cur_queue[bitmap]));

    x = enabled & ~(-1 << top);
    if (x) {
        bottom = 31 - __builtin_clz(x);
        n = (top + bottom + 1) / 2;
    } else {
        bottom = 31 - __builtin_clz(enabled & (-1 << top)) + 13;
        n = (top + bottom + 1) / 2;
        if (n > 15)
            n -= 13;
    }

    q = n;
    ppEnableQueue(q, ifidx, byte13, tid, bitmap);

    return q;
}

int ppTxqEmpty(void)
{
    struct tx_rx_cxt *cxt;
    int empty = is_lmac_idle();

    if (empty) {
        cxt = pTxRx;
        if (cxt->wait_txq[0].head || cxt->wait_txq[1].head)
            return 0;

        for (int q = 0; q < PP_TXQ_NUM; q++) {
            if (!cxt->ac[q].ampdu_paused && cxt->ac[q].ampdu)
                return 0;
            if (cxt->ac[q].pending_head || cxt->txdone_head)
                return 0;
        }
    }

    return empty;
}

IRAM_SECTION(63) int pp_post(uint32_t sig, uint32_t par)
{
    struct pp_sig msg = { .sig = sig, .par = par };
    int woken;
    uint32_t state;
    int ret;

    if (sig > 17) {
        woken = 0;
        state = g_osi_funcs_p->_wifi_int_disable(g_intr_lock_mux);
        if (pp_sig_cnt[sig]) {
            g_osi_funcs_p->_wifi_int_restore(g_intr_lock_mux, state);
            return 0;
        }

        pp_sig_cnt[sig]++;
        g_osi_funcs_p->_wifi_int_restore(g_intr_lock_mux, state);
        ret = g_osi_funcs_p->_queue_send_from_isr(xphyQueue, &msg, &woken);
        if (woken)
            g_osi_funcs_p->_task_yield_from_isr();

        return ret != 1;
    }

    state = g_osi_funcs_p->_wifi_int_disable(g_intr_lock_mux);
    if (pp_sig_cnt[sig]) {
        if (sig < 6 || sig > 8) {
            g_osi_funcs_p->_wifi_int_restore(g_intr_lock_mux, state);
            return 0;
        }
    } else if (sig == 13) {
        goto unlock;
    }
    pp_sig_cnt[sig]++;
unlock:
    g_osi_funcs_p->_wifi_int_restore(g_intr_lock_mux, state);

    if (sig == 13 && (g_osi_funcs_p->_queue_msg_waiting(xphyQueue) > 149 || pTxRx->sig_count > 48))
        return 1;

    if (g_osi_funcs_p->_queue_send(xphyQueue, &msg, g_osi_funcs_p->_task_ms_to_tick(10)) != 1) {
        WIFI_LOGW(64, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(11), "pp task q full: s=%d p=%x\n", sig, par);
        return 1;
    }

    return 0;
}

int pp_delete_task(void)
{
    if (pp_task_hdl && s_wifi_queue) {
        s_pp_task_del_sem = g_osi_funcs_p->_semphr_create(1, 0);
        if (!s_pp_task_del_sem)
            return pp_delete_task_manually();

        if (pp_post(15, 0))
            pp_delete_task_manually();
        else
            g_osi_funcs_p->_semphr_take(s_pp_task_del_sem, OSI_FUNCS_TIME_BLOCKING);

        g_osi_funcs_p->_task_delay(1);
        g_osi_funcs_p->_semphr_delete(s_pp_task_del_sem);
        s_pp_task_del_sem = NULL;

        return 0;
    }

    return pp_delete_task_manually();
}

WIFI_EXTRA_IRAM_SECTION(60) bool ppMapWaitTxq(uint8_t ifidx)
{
    struct tx_rx_cxt *cxt = pTxRx;
    struct esf_buf *eb;

    if ((cxt->enabled_queues | 7) == 0xffff)
        return false;

    eb = cxt->wait_txq[ifidx].head;
    if (!eb)
        return false;

    cxt->wait_txq[ifidx].head = NULL;
    cxt->wait_txq[ifidx].tail = &cxt->wait_txq[ifidx].head;
    do {
        struct esf_buf *cur = eb;
        struct trc *trc;
        struct ieee80211_frame *wh;
        struct esf_tx_info *txinfo;
        uint8_t q;

        eb = cur->next;
        trc = cur->trc;
        wh = PP_EB_FRAME(cur);
        txinfo = cur->txinfo;
        cxt = pTxRx;
        if (!(wh->i_fc[0] & IEEE80211_FC0_TYPE_MASK)) {
            q = txinfo->ac;
        } else {
            q = ppSearchTxQueue(txinfo->ifidx, trc->index, txinfo->tid, txinfo->lmac_ac);
            if (q == PP_TXQ_NUM) {
                cur->next = NULL;
                *cxt->wait_txq[ifidx].tail = cur;
                cxt->wait_txq[ifidx].tail = &cur->next;
                continue;
            }
        }

        txinfo->ac = q;
        cur->next = NULL;
        *cxt->ac[txinfo->ac].pending_tail = cur;
        cxt->ac[txinfo->ac].pending_tail = &cur->next;
        pp_post(txinfo->lmac_ac, 0);
    } while (eb);

    return true;
}

WIFI_EXTRA_IRAM_SECTION(61) void ppProcessWaitingQueue(void)
{
    static uint8_t current_ifidx;
    uint8_t ifidx = current_ifidx;
    int last = -1;

    do {
        if (pm_allow_tx(ifidx) && ppMapWaitTxq(ifidx))
            last = ifidx;

        ifidx++;
        if (ifidx == 2)
            ifidx = 0;
    } while (ifidx != current_ifidx);

    if (last != -1) {
        ifidx = last + 1;
        if (ifidx != 2)
            current_ifidx = ifidx;
        else
            current_ifidx = 0;
    }
}

void ppProcessWaitQ(void)
{
    ppProcessWaitingQueue();
}

void ppDisableQueue(uint8_t q, uint8_t bitmap)
{
    struct tx_rx_cxt *cxt = pTxRx;
    uint32_t bit = 1 << q;

    cxt->queue_bitmaps[bitmap] &= ~bit;
    cxt->enabled_queues &= ~bit;
    ppProcessWaitingQueue();
}

bool ppCheckTxIdle(int arg)
{
    struct tx_rx_cxt *cxt;
    int q;

    for (uint8_t ac = 0; ac < 5; ac++) {
        if (!lmacIsIdle(ac))
            return true;
    }

    while (pTxRx->enabled_queues) {
        cxt = pTxRx;
        q = __builtin_ctz(cxt->enabled_queues);
        if (cxt->ac[q].pending_head || cxt->ac[q].ampdu)
            return true;

        ppDisableQueue(q, PP_TID_TO_AC(cxt->ac[q].tid));
    }

    cxt = pTxRx;
    if (cxt->ac[0].pending_head || cxt->ac[1].pending_head || cxt->ac[2].pending_head || cxt->wait_txq[0].head)
        return true;

    return cxt->wait_txq[1].head != NULL;
}

WIFI_EXTRA_IRAM_SECTION(58) void ppSelectNextQueue(uint8_t ac)
{
    struct tx_rx_cxt *cxt = pTxRx;
    uint8_t q = cxt->cur_queue[ac];
    uint32_t queues;
    uint32_t next;
    uint32_t mask;

    if (!((cxt->queue_bitmaps[ac] >> q) & 1))
        return;

    if (!cxt->ac[q].byte17)
        return;

    cxt->ac[q].byte17 = 0;
    if (!cxt->ac[q].pending_head && !cxt->ac[q].ampdu)
        ppDisableQueue(q, ac);

    cxt = pTxRx;
    queues = cxt->queue_bitmaps[ac];
    if (!queues)
        return;

    mask = -1 << q;
    next = queues & mask;
    next &= ~(1 << q);
    if (next) {
        cxt->cur_queue[ac] = __builtin_ctz(next);
        return;
    }

    next = queues & ~mask;
    if (next)
        cxt->cur_queue[ac] = __builtin_ctz(next);
}

void ppDiscardMPDU(struct esf_buf *eb)
{
    eb->txinfo->tx_cb_bitmap = 0;
    eb->txinfo->byte19 = 4;
    ppEnqueueTxDone(eb);
    pp_post(16, 0);
}

WIFI_IRAM_SECTION(65) uint32_t ppProcTxSecFrame(struct esf_buf *eb)
{
    struct esf_tx_info *txinfo = eb->txinfo;
    struct trc *trc = eb->trc;
    struct esf_tx_head *head;
    struct ieee80211_frame *wh;
    uint32_t ret;
    uint16_t len;
    uint8_t trailer;

    switch (txinfo->key_type) {
    case 1:
        trailer = 8;
        break;
    case 2:
        trailer = 16;
        break;
    case 3:
        trailer = 12;
        break;
    case 4:
    case 9:
        trailer = 20;
        break;
    default:
        trailer = 4;
        break;
    }
    eb->payload_len += trailer;
    eb->last_desc->length += trailer;

    if ((txinfo->flags & PP_TXINFO_FLAG_HE) || (txinfo->flags & (PP_TXINFO_FLAG_BIT24 | PP_TXINFO_FLAG_BIT18))) {
        ret = txinfo->flags & PP_TXINFO_FLAG_BIT14;
        if (!ret) {
            if (!trc)
                return 1;

            eb->desc->sosf = 1;
            if (txinfo->key_type != 3 && txinfo->key_type != 0 && txinfo->key_type != 4 && txinfo->key_type != 9)
                PP_ASSERT_FAIL(66, 4519);

            head = (struct esf_tx_head *)eb->desc->buf;
            wh = PP_EB_FRAME(eb);
            memset(head, 0, sizeof(*head));
            head->head.len = eb->payload_len + eb->prefix_len - 8;
            head->head.seqno = wh->i_seq >> 4;
            head->omc = eb->txinfo->he_flags.omc;
            len = roundup2(head->head.len + 4, 4);
            if (!(eb->txinfo->flags & PP_TXINFO_FLAG_HE) && !(eb->txinfo->flags & PP_TXINFO_FLAG_BIT24)) {
                uint8_t delimiters = 0;

                if (len <= trc->half130)
                    delimiters = (trc->half130 - len) >> 2;
                head->delimiters = delimiters;
                head->byte5 = delimiters;
            }
            head->head.bits29 = 0;

            return ret;
        }
    }

    eb->last_desc->eof = 1;
    if (!eb->bit13) {
        eb->desc->data -= 8;
        eb->prefix_len += 8;
        eb->bit13 = 1;
        eb->desc->length += 8;
    }

    head = (struct esf_tx_head *)eb->desc->buf;
    memset(head, 0, sizeof(*head));
    head->head.len = eb->payload_len + eb->prefix_len - 8;

    return 0;
}

WIFI_IRAM_SECTION(10) int ppTxPkt(struct esf_buf *eb, int post)
{
    uint8_t type;
    int ret;

    if (!ic_interface_enabled(eb->txinfo->ifidx)) {
        WIFI_LOGW(11, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "lmac if%d stop, discard packet",
                  eb->txinfo->ifidx);
        goto drop;
    }

    if (PP_TID_TO_AC(eb->txinfo->tid) != eb->txinfo->lmac_ac)
        PP_ASSERT_FAIL(12, 917);

    ppTxProtoProc(eb);
    if (ppProcTxSecFrame(eb) == 1)
        goto drop;

    rcGetSched(eb->trc, eb->txinfo);
    ret = ppMapTxQueue(eb);
    if (ret == 0) {
        eb->txinfo->timestamp = WIFI_PWR_NOW_REG;
        eb->next = NULL;
        *pTxRx->ac[eb->txinfo->ac].pending_tail = eb;
        pTxRx->ac[eb->txinfo->ac].pending_tail = &eb->next;
        if (post && lmacIsIdle(eb->txinfo->lmac_ac))
            return pp_post(eb->txinfo->lmac_ac, 0);
    } else if (ret == 1) {
        eb->txinfo->timestamp = WIFI_PWR_NOW_REG;
        eb->next = NULL;
        *pTxRx->wait_txq[eb->txinfo->ifidx].tail = eb;
        pTxRx->wait_txq[eb->txinfo->ifidx].tail = &eb->next;
    } else if (ret == 2) {
        WIFI_LOGW(13, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "map fail\n");
        goto drop;
    }

    return 0;

drop:
    type = eb->type;
    esf_buf_recycle(eb);
    if (type == 1)
        pp_process_hmac_waiting_txq();

    return 1;
}

uint16_t ppCalTxopDur(struct esf_buf *eb, uint16_t txop_limit)
{
    uint16_t duration;
    struct esf_tx_info *txinfo = eb->txinfo;
    uint8_t ac = txinfo->ac;
    struct esf_buf *next = pTxRx->ac[ac].pending_head;
    struct esf_buf *last;
    struct ieee80211_frame *wh;
    uint16_t count = 0;
    uint16_t extra;
    uint16_t cts;
    uint8_t rate;

    if (!next)
        return 0;

    rate = txinfo->rate;
    extra = txinfo->duration;
    cts = RC_GetCtsTime(rate, eb->payload_len + eb->prefix_len, extra);
    last = eb;
    duration = extra;
    while (1) {
        uint32_t flags = next->txinfo->flags;
        struct esf_buf *more;
        uint16_t total;

        if ((flags & (PP_TXINFO_FLAG_BIT30 | PP_TXINFO_FLAG_AMPDU | PP_TXINFO_FLAG_BIT19)) == PP_TXINFO_FLAG_AMPDU ||
            (flags & PP_TXINFO_FLAG_HE) ||
            (flags & (PP_TXINFO_FLAG_BIT24 | PP_TXINFO_FLAG_BIT18 | PP_TXINFO_FLAG_BIT10 | PP_TXINFO_FLAG_BIT1)) ||
            !(next->txinfo->flags & BIT(3)) || (next->txinfo->flags & BIT(7)) || pTxRx->ac[ac].blocked)
            return count;

        total = RC_GetCtsTime(rate, next->payload_len + next->prefix_len, extra) + duration;
        if (count == 15) {
            duration = total;
            break;
        }

        if (total + cts > txop_limit)
            break;

        more = next->next;
        pTxRx->ac[ac].pending_head = pTxRx->ac[ac].pending_head->next;
        if (!pTxRx->ac[ac].pending_head)
            pTxRx->ac[ac].pending_tail = &pTxRx->ac[ac].pending_head;
        next->next = NULL;
        last->next = next;
        last = next;
        count++;
        if (!more) {
            duration = total;
            break;
        }

        next = more;
        duration = total;
    }

    wh = PP_EB_FRAME(eb);
    wh->i_dur = duration;

    return count;
}

WIFI_IRAM_SECTION(67) void ppCalFrameTimes(struct esf_buf *eb)
{
}

WIFI_EXTRA_IRAM_SECTION(68) void ppDirectRecycleAmpdu(struct esf_buf *eb)
{
    uint8_t q = eb->txinfo->ac;
    struct esf_buf *next;

    pTxRx->ac[q].ampdu = NULL;
    ppResumeTxAMPDU(q);

    do {
        next = eb->next;
        eb->next = NULL;
        eb->last_desc->next = NULL;
        eb->txinfo->flags |= PP_TXINFO_FLAG_AMPDU;
        esf_buf_recycle(eb);
        eb = next;
    } while (eb);
}

void ppClearTxq(uint8_t q)
{
    struct esf_buf *eb;

    if (!pTxRx->ac[q].ampdu_paused && pTxRx->ac[q].ampdu)
        ppDirectRecycleAmpdu(pTxRx->ac[q].ampdu);

    while ((eb = ppDequeueTxQ(q)))
        esf_buf_recycle(eb);
}

void ppClearAlldataTxq_ifx(uint8_t ifidx)
{
    struct esf_buf *eb;

    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    while ((eb = pTxRx->wait_txq[ifidx].head)) {
        pTxRx->wait_txq[ifidx].head = eb->next;
        if (!pTxRx->wait_txq[ifidx].head)
            pTxRx->wait_txq[ifidx].tail = &pTxRx->wait_txq[ifidx].head;
        eb->next = NULL;
        esf_buf_recycle(eb);
    }
    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);

    for (uint8_t q = 3; q < PP_TXQ_NUM; q++) {
        if (pTxRx->ac[q].ifidx == ifidx) {
            g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
            ppClearTxq(q);
            g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
        }
    }
}

void pp_stop_sw_txq(void)
{
    struct esf_buf *eb;
    uint8_t q;

    for (int i = 0; i < 2; i++) {
        while ((eb = pTxRx->wait_txq[i].head)) {
            if (!(pTxRx->wait_txq[i].head = eb->next))
                pTxRx->wait_txq[i].tail = &pTxRx->wait_txq[i].head;
            eb->next = NULL;
            esf_buf_recycle(eb);
        }
    }
    for (q = 0; q < PP_TXQ_NUM; q++)
        ppClearTxq(q);
    while ((eb = ppDequeueTxDone_Locked()))
        esf_buf_recycle(eb);
    ppClearRxFragment();
}

WIFI_EXTRA_IRAM_SECTION(69) void ppRecycleAmpdu(struct esf_buf *eb, uint32_t arg)
{
    uint8_t q = eb->txinfo->ac;
    struct lmac_txq *txq = GetAccess(eb->txinfo->lmac_ac);
    struct esf_buf *next;

    pTxRx->ac[q].ampdu = NULL;
    ppResumeTxAMPDU(q);

    while (1) {
        next = eb->next;
        eb->next = NULL;
        eb->last_desc->next = NULL;
        eb->txinfo->flags |= PP_TXINFO_FLAG_AMPDU;
        if (!next)
            break;

        lmacDiscardAgedMSDU(txq, eb, 0);
        eb = next;
    }

    lmacDiscardAgedMSDU(txq, eb, arg);
}

WIFI_EXTRA_IRAM_SECTION(70) void ppRegressAmpdu(struct esf_buf *eb, bool post)
{
    uint8_t q = eb->txinfo->ac;
    struct tx_rx_ac *ac;
    struct esf_buf *last;

    for (last = eb; last->next; last = last->next)
        last->last_desc->next = NULL;

    eb->bit14 = 1;
    ppHEAMPDU2Normal(eb);
    eb->bit14 = 0;

    ac = &pTxRx->ac[q];
    last->next = ac->pending_head;
    if (!last->next)
        ac->pending_tail = &last->next;
    ac->pending_head = eb;
    ac->ampdu = NULL;
    ppResumeTxAMPDU(q);

    if (post)
        pp_post(eb->txinfo->lmac_ac, 0);
}

void *ppGetTaskHdl(void)
{
    return pp_task_hdl;
}

uint32_t ppMessageInQ(void)
{
    return g_osi_funcs_p->_queue_msg_waiting(xphyQueue);
}

WIFI_IRAM_SECTION(71) void ppProcessLifeTime(struct esf_buf *eb, uint32_t now, uint32_t *lifetime)
{
    struct esf_tx_info *txinfo = eb->txinfo;
    uint32_t duration = (txinfo->flags & PP_TXINFO_FLAG_AMPDU ? lmacConfMib.word0 : lmacConfMib.word8) << 10;

    if (txinfo->flags & (BIT(5) | BIT(16))) {
        struct ieee80211_frame *wh = PP_EB_FRAME(eb);
        uint8_t type = wh->i_fc[0] & IEEE80211_FC0_TYPE_MASK;
        uint8_t subtype = wh->i_fc[0] & IEEE80211_FC0_SUBTYPE_MASK;

        if (type == IEEE80211_FC0_TYPE_MGT && subtype == IEEE80211_FC0_SUBTYPE_PROBE_REQ) {
            duration = 120 << 10;
        } else if (type == IEEE80211_FC0_TYPE_DATA) {
            duration = pm_get_null_max_tx_time((wh->i_fc[1] & BIT(4)) != 0, txinfo->timestamp);
        } else if (type == IEEE80211_FC0_TYPE_MGT && subtype == IEEE80211_FC0_SUBTYPE_ACTION) {
            if (g_offchan_packet_lifetime)
                duration = g_offchan_packet_lifetime << 10;
        } else {
            PP_ASSERT_FAIL(72, 4741);
        }
    }

    *lifetime = duration;
}

int config_get_wifi_task_stack_size(void);
void ppTask(void *arg);

int pp_create_task(void)
{
    uint32_t core = g_wifi_menuconfig.wifi_task_core_id;
    uint8_t priority = g_osi_funcs_p->_task_get_max_priority();

    if (pp_task_hdl) {
        WIFI_LOGW(48, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(0), "create wifi task: task not null");
        g_osi_funcs_p->_task_delete(pp_task_hdl);
    }
    if (s_wifi_queue) {
        WIFI_LOGW(49, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(0), "create wifi task: queue not null");
        g_osi_funcs_p->_wifi_delete_queue(s_wifi_queue);
    }
    s_wifi_queue = g_osi_funcs_p->_wifi_create_queue(200, sizeof(struct pp_sig));
    if (!s_wifi_queue) {
        WIFI_LOGE(50, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(0), "create wifi task: failed to create queue");
        return 257;
    }
    xphyQueue = ((wifi_static_queue_t *)s_wifi_queue)->handle;
    if (!xphyQueue) {
        WIFI_LOGE(51, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(11), "create wifi task: failed to create queue");
        goto failed;
    }
    s_pp_task_create_sem = g_osi_funcs_p->_semphr_create(1, 0);
    if (!s_pp_task_create_sem) {
        WIFI_LOGE(52, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(11), "create wifi task: failed to create sem");
        goto failed;
    }
    if (g_osi_funcs_p->_task_create_pinned_to_core(ppTask, "wifi", config_get_wifi_task_stack_size(),
                                                  NULL, g_osi_funcs_p->_task_get_max_priority() - 2,
                                                  &pp_task_hdl, core) != 1) {
        WIFI_LOGE(53, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(11), "create wifi task: failed to create task");
        goto failed;
    }
    g_osi_funcs_p->_semphr_take(s_pp_task_create_sem, OSI_FUNCS_TIME_BLOCKING);
    g_osi_funcs_p->_task_delay(1);
    g_osi_funcs_p->_semphr_delete(s_pp_task_create_sem);
    {
        void *task = pp_task_hdl;
        int stack;

        s_pp_task_create_sem = NULL;
        stack = config_get_wifi_task_stack_size();
        WIFI_LOGI(54, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(0),
                  "wifi driver task: %x, prio:%d, stack:%d, core=%d",
                  task, (uint8_t)(priority - 2), stack, core);
    }
    return 0;

failed:
    if (s_wifi_queue) {
        g_osi_funcs_p->_wifi_delete_queue(s_wifi_queue);
        s_wifi_queue = NULL;
    }
    if (s_pp_task_create_sem)
        g_osi_funcs_p->_semphr_delete(s_pp_task_create_sem);
    pp_task_hdl = NULL;
    return 257;
}

uint16_t ppCheckTxAMPDUlength(struct trc *trc, uint32_t length, uint8_t seqno, struct esf_buf *eb, int ht40)
{
    struct esf_tx_head *head = (struct esf_tx_head *)eb->desc->buf;
    uint16_t len = roundup2(head->head.len, 4);
    uint32_t q = eb->txinfo->ac;

    if (trc->half126 < len + length) {
        pTxRx->ac[q].ampdu_limit_reached = true;
        if (!ht40)
            return 0;
    }
    if (trc->half128 < len + length ||
        pTxRx->ac[q].winsize <= (uint8_t)(((const uint8_t *)&head->head)[2] - seqno))
        return 0;
    return (head->delimiters + 1) * 4 + len;
}

void ppSelectNextQueue(uint8_t ac);

WIFI_IRAM_SECTION(57) struct esf_buf *ppSearchTxframe(uint8_t ac)
{
    uint8_t current;
    uint32_t queues;
    uint32_t mask;
    uint32_t bitmap;
    struct esf_buf *eb;

    if (ac == 4)
        return ppGetTxframe(2);
    ppSelectNextQueue(ac);
    current = pTxRx->cur_queue[ac];
    if (!ac && (!((pTxRx->queue_bitmaps[0] >> current) & 1) || !pTxRx->ac[current].byte17)) {
        eb = ppGetTxframe(0);
        if (eb)
            return eb;
        eb = ppGetTxframe(1);
        if (eb)
            return eb;
    }
    queues = pTxRx->queue_bitmaps[ac];
    mask = ~0U << current;
    bitmap = queues & mask;
    while (bitmap) {
        uint32_t q = __builtin_ctz(bitmap);

        eb = ppGetTxframe((uint8_t)q);
        if (eb) {
            pTxRx->cur_queue[ac] = q;
            pTxRx->ac[q].byte17 = 1;
            return eb;
        }
        bitmap &= ~(1U << q);
    }
    bitmap = queues & ~mask;
    while (bitmap) {
        uint32_t q = __builtin_ctz(bitmap);

        eb = ppGetTxframe((uint8_t)q);
        if (eb) {
            pTxRx->cur_queue[ac] = q;
            pTxRx->ac[q].byte17 = 1;
            return eb;
        }
        bitmap &= ~(1U << q);
    }
    return NULL;
}

WIFI_IRAM_SECTION(20) int ppProcessTxQ(uint8_t ac)
{
    struct esf_buf *eb;
    struct trc *trc;
    uint32_t flags;

    if (!lmacIsIdle(ac))
        return -1;

    if (pm_is_twt_start() && pm_twt_disallow_tx())
        return -1;

    if (g_mesh_is_started && !g_mesh_is_root && !pm_is_waked())
        return -1;

    eb = ppSearchTxframe(ac);
    if (!eb)
        return -2;

    flags = eb->txinfo->flags;
    trc = eb->trc;
    if ((flags & PP_TXINFO_FLAG_HE) || (flags & (PP_TXINFO_FLAG_BIT24 | PP_TXINFO_FLAG_BIT18))) {
        if (!trc || !trc_isTxAmpduOperational(trc) || !trc_tid_isTxAmpduOperational(eb->trc, eb->txinfo->tid) ||
            !ppCalTxAMPDULength(eb)) {
            ppHEAMPDU2Normal(eb);
            if (eb->next) {
                struct esf_buf *more = eb->next;
                struct esf_buf *last;
                struct esf_buf *e = more;
                struct tx_rx_ac *pending;

                eb->next = NULL;
                eb->last_desc->next = NULL;
                do {
                    e->last_desc->next = NULL;
                    last = e;
                    e = e->next;
                } while (e);

                pending = &pTxRx->ac[eb->txinfo->ac];
                last->next = pending->pending_head;
                if (!last->next)
                    pending->pending_tail = &last->next;
                pTxRx->ac[eb->txinfo->ac].pending_head = more;
                pTxRx->ac[eb->txinfo->ac].ampdu = NULL;
            } else if (!(eb->txinfo->flags & PP_TXINFO_FLAG_BIT30)) {
                pTxRx->ac[eb->txinfo->ac].ampdu = NULL;
            }
        }
    } else if (trc && (trc->byte135 == 1 || is_easy_fragment) && eb->payload_len > lmacConfMib.half24 &&
               !(flags & PP_TXINFO_FLAG_BIT1) && lmacRequestTxopQueue(ac) && !ppTxFragmentProc(eb)) {
        lmacReleaseTxopQueue(ac);
    }

    pp_coex_tx_request(eb);
    lmacTxFrame(eb, ac);

    return 0;
}

WIFI_IRAM_SECTION(7) void ppTask(void *arg)
{
    struct pp_sig msg;
    bool deleting = false;

    g_osi_funcs_p->_semphr_give(s_pp_task_create_sem);
    while (1) {
        if (g_osi_funcs_p->_queue_recv(xphyQueue, &msg, OSI_FUNCS_TIME_BLOCKING) == 1) {
            if (msg.sig < 36 && msg.sig != 13) {
                uint32_t state = g_osi_funcs_p->_wifi_int_disable(g_intr_lock_mux);

                pp_sig_cnt[msg.sig]--;
                g_osi_funcs_p->_wifi_int_restore(g_intr_lock_mux, state);
            }

            switch (msg.sig) {
            case 8:
                pp_timer_do_process((struct pp_timer_msg *)msg.par);
                break;

            case 7:
                if (g_timer_func)
                    g_timer_func(msg.par);
                break;

            case 6:
                if (g_config_func)
                    g_config_func(msg.par);
                break;

            case 0:
            case 1:
            case 2:
            case 3:
                ppProcessTxQ(msg.sig);
                break;

            case 4:
                ppProcessTxQ(4);
                break;

            case 5:
                g_net80211_tx_func();
                break;

            case 15:
                deleting = true;
                break;

            case 16:
                ppProcTxDone(1);
                break;

            case 17:
                ppRxPkt();
                break;

            case 18:
                ppResortTxAMPDU(msg.par);
                break;

            case 13:
                ppProcessRxPktHdr((struct pp_promis_pkt *)msg.par);
                break;

            case 19:
            case 20:
            case 21:
                break;

            case 22:
                lmacProcessTxTimeout();
                wifi_gpio_debug(10, 4);
                break;

            case 23:
                lmacProcessTxComplete();
                break;

            case 24:
                lmacProcessCollisions_task();
                wifi_gpio_debug(10, 4);
                break;

            case 25:
                wdevProcessRxSucDataAll();
                break;

            case 29:
                pm_on_beacon_rx(0, 0, 0, 1);
                break;

            case 14:
                WIFI_LOGE(8, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(11), "wifi assert: %d", msg.par);
                while (1)
                    ;

            case 30:
                wifi_process_bsscolor_collision();
                bss_color_clear_collision_detection();
                break;

            case 26:
                pm_on_tbtt(msg.par);
                break;

            case 27:
                pm_on_tsf_timer(msg.par);
                break;

            case 31:
                pm_on_mac_modem_beacon_miss(msg.par);
                break;

            case 32:
                wdevProcessModemStateRxBeacon(msg.par);
                break;

            default:
                pp_default_event_handler(msg.sig, msg.par);
                break;
            }
        }

        if (deleting && !g_osi_funcs_p->_queue_msg_waiting(xphyQueue))
            break;
    }

    if (s_pp_task_del_sem)
        g_osi_funcs_p->_semphr_give(s_pp_task_del_sem);
    g_osi_funcs_p->_wifi_delete_queue(s_wifi_queue);
    pp_task_hdl = NULL;
    s_wifi_queue = NULL;
    g_osi_funcs_p->_task_delete(NULL);
}

WIFI_IRAM_SECTION(62) uint32_t ppMapTxQueue(struct esf_buf *eb)
{
    struct trc *trc = eb->trc;
    struct ieee80211_frame *wh = PP_EB_FRAME(eb);
    struct esf_tx_info *txinfo;
    uint32_t ret;
    uint8_t ifidx;
    uint8_t fc0;
    uint8_t type;
    uint8_t q;

    ppProcessWaitingQueue();
    txinfo = eb->txinfo;
    if (txinfo->lmac_ac == 4) {
        txinfo->ac = 2;
        return 0;
    }

    ifidx = txinfo->ifidx;
    fc0 = wh->i_fc[0];
    type = fc0 & IEEE80211_FC0_TYPE_MASK;
    if (!trc || (trc->half12 & TRC_FLAG_BIT7)) {
        txinfo->tid = 7;
        txinfo->lmac_ac = 0;
        txinfo->ac = ifidx;
        pm_on_data_tx(ifidx, 0);

        return 0;
    }

    if (type == IEEE80211_FC0_TYPE_MGT) {
        txinfo->tid = 7;
        txinfo->lmac_ac = 0;
        txinfo->ac = ifidx;
        if (pm_on_twt_force_tx(eb) || !pm_on_data_tx(eb->txinfo->ifidx, 1))
            return 0;

        if (!g_mesh_is_started) {
            if ((fc0 & IEEE80211_FC0_SUBTYPE_MASK) == IEEE80211_FC0_SUBTYPE_PROBE_REQ) {
                wh->i_fc[1] |= IEEE80211_FC1_PWR_MGT;
                return 0;
            }

            if (eb->txinfo->flags & BIT(16))
                return 0;
        }

        return 1;
    }

    ret = txinfo->flags & PP_TXINFO_FLAG_BIT13;
    if (ret) {
        q = ppSearchTxQueue(ifidx, eb->trc->index, txinfo->tid, txinfo->lmac_ac);
        if (q == PP_TXQ_NUM)
            return 1;

        txinfo->ac = q;

        return pm_on_data_tx(ifidx, 1);
    }

    if (type == IEEE80211_FC0_TYPE_DATA && (fc0 & 0x70) == IEEE80211_FC0_SUBTYPE_NODATA) {
        txinfo->tid = 7;
        txinfo->lmac_ac = 0;
        txinfo->ac = ifidx;

        return ret;
    }

    q = ppSearchTxQueue(ifidx, eb->trc->index, txinfo->tid, txinfo->lmac_ac);
    if (q == PP_TXQ_NUM)
        return 1;

    txinfo->ac = q;

    return ret;
}

WIFI_IRAM_SECTION(40) int ppResortTxAMPDU(uint8_t q)
{
    uint8_t tid = pTxRx->ac[q].tid;
    struct lmac_txq *txq = GetAccess(PP_TID_TO_AC(tid));
    struct esf_buf *eb = pTxRx->ac[q].ampdu;
    struct esf_tx_info *txinfo;
    register struct esf_tx_info *completion_info __asm__("a4");
    uint32_t publish_mask;
    struct esf_tx_info info;
    struct esf_dma_desc desc;
    struct esf_buf head;
    struct esf_buf *prev;
    struct esf_buf *cur;
    struct esf_buf *last;
    struct esf_tx_head *tx_head;
    struct ieee80211_frame *bar_wh;
    struct ieee80211_frame *wh;
    struct trc *trc;
    uint32_t bitmap0;
    uint32_t bitmap1;
    uint8_t eofs;
    uint8_t count;
    uint32_t sub_len;
    uint32_t len;
    register uint32_t flags __asm__("a5");
    uint16_t ssn;
    uint8_t bar_rrc;
    uint8_t tries;
    uint32_t limit;
    uint32_t diff;
    bool acked;
    register int result __asm__("a0");

    if (!eb)
        goto resume;

    if (!pTxRx->ac[q].ampdu_paused)
        PP_ASSERT_FAIL(41, 3330);

    memcpy(&info, eb->txinfo, sizeof(info));
    info.byte19 = 5;
    info.bytes.byte6 = 0;
    info.bytes.byte7 = 0;
    limit = txq->tb_sent;
    if (!txq->byte45) {
        register uint32_t last_condition __asm__("a4") = txq->last_tb;
        __asm__ volatile ("" : : "r"(last_condition));
        limit = (uint8_t)(limit + (last_condition ? txq->tb_sent_last : 0));
    }

    txinfo = eb->txinfo;
    if ((txinfo->flags & PP_TXINFO_FLAG_BIT30) && txq->byte19 == 3) {
        if (!txq->last_tb && eb->trc) {
            info.bytes.byte6 = 1;
            info.bytes.byte7 = 1;
            info.byte19 = 1;
            info.ack_rssi = txinfo->ack_rssi;
            info.bytes.tries = txinfo->tries;
            rcUpdateTxDoneAmpdu2(eb->trc, &info, eb->payload_len + eb->prefix_len);
        }
        lmacRecycleMPDU(txq, eb, false);
        pTxRx->ac[q].ampdu = NULL;
        ppResumeTxAMPDU(q);

        result = ppProcessTxQ(PP_TID_TO_AC(tid));
        goto queue_return;
    }

    if (!pTxRx->ac[q].ampdu_paused)
        PP_ASSERT_FAIL(42, 3379);

    goto continuation_body;
queue_return:
    return result;
resume:
    ppResumeTxAMPDU(q);
    result = ppProcessTxQ(PP_TID_TO_AC(tid));
    goto queue_return;
continuation_body: ;
    head.last_desc = &desc;
    desc.next = eb->desc;
    head.next = eb;
    if (!pTxRx->ac[q].cbw40 && pTxRx->ac[q].ht40_eof_num == 2)
        len = pTxRx->ac[q].ht20_len;
    else
        len = eb->payload_len + eb->prefix_len;

    tries = txinfo->tries;
    trc = eb->trc;
    sub_len = 0;
    count = 0;
    eofs = 0;
    last = NULL;
    bar_wh = NULL;
    ssn = pTxRx->ac[q].half10;
    bitmap0 = pTxRx->ac[q].word28;
    bitmap1 = pTxRx->ac[q].word24;
    bar_rrc = pTxRx->ac[q].bar_rrc;
    prev = &head;
    while ((cur = prev->next)) {
        if (!pTxRx->ac[q].cbw40 && pTxRx->ac[q].ht40_eof_num == 2) {
            if (!eofs)
                info.bytes.byte7++;
            if (cur->last_desc->eof == 1)
                eofs++;
        } else {
            info.bytes.byte7++;
        }

        count++;
        tx_head = (struct esf_tx_head *)cur->desc->buf;
        if (count <= limit) {
            uint32_t partial;
            uint32_t rounded;
            register uint32_t unit __asm__("a1") = 4;
            uint32_t loaded = tx_head->head.len;
            __asm__ volatile ("" : : "r"(loaded), "r"(unit));
            rounded = roundup2(loaded, unit);
            partial = (tx_head->delimiters + 1) * 4 + sub_len;
            {
                register uint32_t fixed_partial __asm__("a4") = partial;
                register uint32_t fixed_rounded __asm__("a0") = rounded;
                __asm__ volatile ("" : "=r"(partial), "=r"(rounded) : "0"(fixed_partial), "1"(fixed_rounded));
            }
            sub_len = partial + rounded;
        }

        diff = (tx_head->head.seqno - ssn) & 0xff;
        if (diff < 64 && ((diff < 32 ? bitmap0 >> diff : bitmap1 >> (diff - 32)) & 1)) {
            info.bytes.byte6++;
            acked = true;
        } else if (lmacMSDUAged(cur)) {
            acked = false;
        } else {
            if ((!eofs && (!txq->last_tb || count <= limit)) || (eofs == 1 && cur->last_desc->eof == 1)) {
                wh = PP_EB_FRAME(cur);
                wh->i_fc[1] |= IEEE80211_FC1_RETRY;
                esp_test_tx_count_retry(txq->queue, count <= limit, 1);
            }
            last = cur;
            prev = prev->next;
            continue;
        }

        ppSubFromAMPDU(prev, cur);
        flags = cur->txinfo->flags;
        cur->txinfo->flags = flags | PP_TXINFO_FLAG_AMPDU;
        if (acked) {
            if ((trc->byte40 & (1 << tid)) == (1 << tid)) {
                bar_wh = NULL;
                if (flags & PP_TXINFO_FLAG_BIT19)
                    bar_wh = PP_EB_FRAME(cur);
                trc->byte40 &= ~(1 << tid);
            }
            lmacRecycleMPDU(txq, cur, false);
        } else {
            bar_wh = NULL;
            if (flags & PP_TXINFO_FLAG_BIT19)
                bar_wh = PP_EB_FRAME(cur);
            lmacDiscardAgedMSDU(txq, cur, 0);
        }
    }

    if (!bar_rrc) {
        info.byte19 = 1;
        info.ack_rssi = eb->txinfo->ack_rssi;
    } else {
        tries++;
    }
    info.bytes.tries = tries;
    if (!txq->last_tb) {
        {
            register uint32_t constrained __asm__("s5") = limit;
            __asm__ volatile ("" : "+r"(constrained));
            limit = constrained;
        }
        if (limit)
            len -= sub_len;
        rcUpdateTxDoneAmpdu2(trc, &info, len);
    }

    eb = head.next;
    if (trc_isTxAmpduOperational(trc) && trc_tid_isTxAmpduOperational(trc, tid)) {
        pTxRx->ac[q].ampdu = eb;
        if (eb) {
            completion_info = eb->txinfo;
            register uint32_t tested_bit __asm__("a3") = PP_TXINFO_FLAG_BIT30;
            __asm__ volatile ("" : "+r"(completion_info) : "r"(tested_bit));
            flags = completion_info->flags;
            if (flags & PP_TXINFO_FLAG_BIT30) {
                flags &= ~PP_TXINFO_FLAG_BIT19;
                publish_mask = PP_TXINFO_FLAG_AMPDU;
            } else goto publish_retry_mask;
publish_flags:
            __asm__ volatile ("" : "+r"(flags) : "r"(publish_mask));
            completion_info->flags = flags | publish_mask;
            if (bar_wh) {
                ppFillAMPDUBar(tid, bar_wh->i_addr1, bar_wh->i_addr2, ((bar_wh->i_seq >> 4) + 1) & 0xfff);
                ppReSendBar(tid, q);

                result = 0;
                goto queue_return;
            }
        }
    } else {
        if (eb) {
            if (pTxRx->ac[q].ampdu == eb) {
                eb->bit14 = 1;
                ppHEAMPDU2Normal(eb);
                eb->bit14 = 0;
            }
            for (cur = eb; cur != last; cur = cur->next)
                cur->last_desc->next = NULL;
            cur->next = pTxRx->ac[q].pending_head;
            if (!cur->next)
                pTxRx->ac[q].pending_tail = &cur->next;
            pTxRx->ac[q].pending_head = eb;
        }
        pTxRx->ac[q].ampdu = NULL;
    }

    goto resume;
publish_retry_mask:
    __asm__ goto ("" : "=r"(publish_mask) : : : mask_ready);
mask_ready: ;
    publish_mask = PP_TXINFO_FLAG_AMPDU | PP_TXINFO_FLAG_BIT19;
    __asm__ volatile ("" : : "r"(publish_mask));
    goto publish_flags;
}

static inline void pp_set_tx_desc(struct esf_dma_desc *desc, uint16_t len)
{
    desc->owner = 1;
    desc->eof = 1;
    desc->sosf = 0;
    desc->length = len;
}

static __attribute__((always_inline)) inline uint32_t pp_fragment_key_word(struct esf_buf *packet, uint32_t key_mask)
{
    struct esf_tx_info *info = packet->txinfo;
    register struct esf_tx_info *key_info __asm__("a4") = info;
    __asm__ ("" : : "r"(key_info));
    uint32_t key_word;
    __builtin_memcpy(&key_word, __builtin_assume_aligned((const uint8_t *)info + 16, 4), sizeof(key_word));
    key_word &= key_mask;
    register uint32_t key_result __asm__("a3") = key_word;
    __asm__ ("" : : "r"(key_result));
    return key_word;
}

uint16_t ppTxFragmentProc(struct esf_buf *eb)
{
    uint16_t fragno;
    struct ieee80211_frame *fwh;
    uint8_t pn_inc;
    uint16_t len = eb->payload_len;
    uint8_t mic[8] = { 0 };
    uint32_t frag_len = lmacConfMib.half24;
    struct ieee80211_frame *wh;
    struct esf_buf *prev;
    struct esf_buf *frag;
    struct esf_buf *last;
    uint8_t *data;
    int hdrlen;
    uint32_t hlen;
    uint32_t ivlen;
    uint8_t trailer;
    uint32_t offset;
    int remaining;

    if (len / frag_len > 3)
        frag_len = 512;

    wh = PP_EB_FRAME(eb);
    hdrlen = pp_hdrsize(wh);
    switch (eb->txinfo->key_type) {
    case 0:
        trailer = 4;
        ivlen = 0;
        break;
    case 1:
        trailer = 8;
        ivlen = 4;
        break;
    case 2:
        trailer = 16;
        ivlen = 8;
        break;
    case 3:
        trailer = 12;
        ivlen = 8;
        break;
    case 9:
        trailer = 20;
        ivlen = 8;
        break;
    case 4:
        trailer = 20;
        ivlen = 18;
        break;
    default:
        goto fail;
    }

    wh->i_fc[1] |= IEEE80211_FC1_MORE_FRAG;
    eb->txinfo->flags |= PP_TXINFO_FLAG_BIT7;

    hlen = (int)ivlen + hdrlen;
    offset = frag_len + 8 + hlen;
    uint32_t prefix_rest = eb->prefix_len + len;
    {
        register uint32_t bind_prefix_rest __asm__("a5") = prefix_rest;
        __asm__ ("" : "=r"(prefix_rest) : "0"(bind_prefix_rest));
    }
    prefix_rest -= trailer;
    register uint32_t fragment_key_upper __asm__("a4") = 0x1000;
    __asm__ ("" : "+r"(fragment_key_upper) : : "s8");
    remaining = prefix_rest - offset;
    uint32_t fragment_key_mask = fragment_key_upper - 256;
    prev = eb;
    last = NULL;
    while (remaining > 0) {
        uint32_t n = remaining;
        uint32_t size;

        if (n > frag_len)
            n = frag_len;
        if (pp_fragment_key_word(eb, fragment_key_mask) == 0x200 && remaining <= frag_len)
            size = ivlen + 8 + n;
        else
            size = n + ivlen;

        last = esf_buf_alloc(NULL, 10, size);
        if (!last)
            goto fail;

        {
            register int bound_remaining __asm__("s8") = remaining;
            register struct esf_buf * bound_prev __asm__("s9") = prev;
            register uint32_t bound_n __asm__("s10") = n;
            register struct esf_buf * bound_last __asm__("s11") = last;
            __asm__ volatile ("" : : "r"(bound_remaining), "r"(bound_prev), "r"(bound_n), "r"(bound_last));
        }
        struct esf_dma_desc *copy_destination = last->desc;
        {
            register struct esf_dma_desc * bind_copy_destination __asm__("a3") = copy_destination;
            __asm__ ("" : : "r"(bind_copy_destination));
        }
        {
            register int copy_remaining __asm__("s8") = remaining;
            register uint32_t copy_count __asm__("a2") = n;
            register struct esf_dma_desc *copy_desc __asm__("a3") = copy_destination;
            __asm__ volatile ("" : "+r"(copy_remaining) : "r"(copy_count), "r"(copy_desc));
            remaining = copy_remaining;
        }
        remaining -= n;
        {
            register struct esf_dma_desc *copy_desc_after __asm__("a3") = copy_destination;
            register int copy_remaining_after __asm__("s8") = remaining;
            __asm__ ("" : "=r"(copy_destination) : "0"(copy_desc_after), "r"(copy_remaining_after));
        }
        uint8_t *copy_output = (uint8_t *)copy_destination->data + ivlen;
        struct esf_dma_desc *copy_source = eb->desc;
        {
            register struct esf_dma_desc * bind_copy_source __asm__("a3") = copy_source;
            __asm__ ("" : : "r"(bind_copy_source));
        }
        const uint8_t *copy_input = (const uint8_t *)copy_source->data + offset;
        memcpy(copy_output, copy_input, n);
        {
            register uint32_t keep_offset __asm__("s7") = offset;
            __asm__ volatile ("" : : "r"(keep_offset));
        }
        prev->next = last;
        last->next = NULL;
        offset += n;
        prev = last;
    }

    if (pp_fragment_key_word(eb, fragment_key_mask) == 0x200) {
        int mic_prefix = eb->prefix_len;
        int mic_payload = eb->payload_len;
        uint32_t mic_round_alignment = 4;
        {
            register int bind_mic_prefix __asm__("a4") = mic_prefix;
            register int bind_mic_payload __asm__("a5") = mic_payload;
            register uint32_t bind_mic_round_alignment __asm__("a1") = mic_round_alignment;
            __asm__ ("" : : "r"(bind_mic_prefix), "r"(bind_mic_payload), "r"(bind_mic_round_alignment));
        }
        {
            register int zero_prefix __asm__("a4") = mic_prefix;
            register int zero_payload __asm__("a5") = mic_payload;
            register uint32_t zero_alignment __asm__("a1") = mic_round_alignment;
            __asm__ volatile ("" : : "r"(zero_prefix), "r"(zero_payload), "r"(zero_alignment) : "memory");
        }
        uint8_t ifidx = 0;
        {
            register int zero_prefix __asm__("a4") = mic_prefix;
            register int zero_payload __asm__("a5") = mic_payload;
            __asm__ volatile ("" : : "r"(zero_prefix), "r"(zero_payload));
        }
        int mic_length = mic_payload + mic_prefix - hdrlen;
        {
            register int bind_mic_length __asm__("a5") = mic_length;
            __asm__ ("" : : "r"(bind_mic_length));
        }
        int msdu_len = mic_length - ivlen - trailer;
        int alg = 0;
        int keyidx = 0;
        uint8_t addr[6] = { 0 };
        uint32_t size = roundup2(msdu_len + 13, 4);
        uint32_t allocation_scratch = size + 15u;
        {
            register uint32_t bind_allocation_scratch __asm__("a4") = allocation_scratch;
            register uint32_t bind_size __asm__("a0") = size;
            __asm__ ("" : : "r"(bind_allocation_scratch), "r"(bind_size));
        }
        __asm__ goto ("" : : "r"(allocation_scratch) : : mic_extent_ready);
mic_extent_ready:
        uint32_t end = msdu_len + 8;
        uint32_t pad = size - end - 1;
        {
        uint8_t buf[size];
        {
            register uint32_t allocated_size __asm__("a0") = size;
            register uint8_t *allocated_buffer __asm__("a1") = buf;
            __asm__ ("" : "=r"(size) : "0"(allocated_size), "r"(allocated_buffer));
        }
        uint8_t key[32];
        uint32_t l;
        uint32_t r;

        ppAssembleMicHdr(wh, buf);
        {
            register int bound_msdu_len __asm__("s8") = msdu_len;
            register uint32_t bound_size __asm__("s7") = size;
            __asm__ volatile ("" : "=r"(msdu_len), "=r"(size) : "0"(bound_msdu_len), "1"(bound_size));
        }
        memcpy(buf + 16, (uint8_t *)wh + hlen, msdu_len - 8);
        uint32_t marker_value = 0x5a;
        {
            register uint32_t bind_pad __asm__("a3") = pad;
            register uint32_t bind_marker_value __asm__("a4") = marker_value;
            __asm__ volatile ("" : "=r"(pad), "=r"(marker_value) : "0"(bind_pad), "1"(bind_marker_value));
        }
        uint8_t *mic_tail = buf + end;
        {
            register uint8_t * bound_mic_tail __asm__("s9") = mic_tail;
            __asm__ volatile ("" : : "r"(bound_mic_tail));
        }
        *mic_tail = marker_value;
        uint8_t *pad_base = buf + msdu_len;
        for (uint32_t pad_index = 0; pad_index < pad; pad_index = (uint8_t)(pad_index + 1)) {
            {
                register uint8_t * bind_pad_base __asm__("a5") = pad_base;
                register uint32_t bind_pad __asm__("a3") = pad;
                __asm__ volatile ("" : "+r"(bind_pad_base), "+r"(bind_pad));
                pad_base = bind_pad_base;
                pad = bind_pad;
            }
            {
                register uint32_t bind_pad_index __asm__("a4") = pad_index;
                __asm__ volatile ("" : : "r"(bind_pad_index));
            }
            pad_base[9 + pad_index] = 0;
        }

        if (ic_get_key(&ifidx, &alg, &keyidx, addr, eb->txinfo->keyslot & ~BIT(6), key, sizeof(key)))
            goto fail;

        l = getle32(key + 24);
        r = getle32(key + 28);
        for (uint32_t i = 0; i < size; i += 4) {
            l ^= getle32(buf + i);
            r ^= rotl(l, 17);
            l += r;
            r ^= xswap(l);
            l += r;
            r ^= rotl(l, 3);
            l += r;
            r ^= rotr(l, 2);
            l += r;
        }

        trailer -= 8;
        putle32(mic, l);
        putle32(mic + 4, r);
        }
    }

    pn_inc = 0;
    fwh = NULL;
    fragno = 0;
    for (frag = eb->next; frag; frag = frag->next) {
        struct esf_tx_info *ti;
        struct esf_tx_info *eti;
        union esf_buf_head *head;
        uint16_t flen;
        uint16_t *seq;

        if (ivlen) {
            memcpy((uint8_t *)frag->desc->data, (const uint8_t *)eb->desc->data + hdrlen + 8, ivlen);
            if (eb->txinfo->key_type == 3 || eb->txinfo->key_type == 9) {
                uint8_t *iv = (uint8_t *)frag->desc->data;
                uint64_t pn;

                pn_inc++;
                pn = (((uint32_t)iv[0] | (uint32_t)iv[1] << 8 |
                       (uint32_t)iv[4] << 16 | (uint32_t)iv[5] << 24) |
                      (uint64_t)((uint32_t)iv[6] | (uint32_t)iv[7] << 8) << 32) + pn_inc;
                iv[0] = pn;
                iv[1] = pn >> 8;
                iv[4] = pn >> 16;
                iv[5] = pn >> 24;
                iv[6] = pn >> 32;
                iv[7] = pn >> 40;
            } else if (eb->txinfo->key_type == 2) {
                uint8_t *iv = (uint8_t *)frag->desc->data;
                uint64_t pn;

                pn_inc++;
                pn = (((uint32_t)iv[2] | (uint32_t)iv[0] << 8 |
                       (uint32_t)iv[4] << 16 | (uint32_t)iv[5] << 24) |
                      (uint64_t)((uint32_t)iv[6] | (uint32_t)iv[7] << 8) << 32) + pn_inc;
                iv[0] = pn >> 8;
                iv[1] = (iv[0] | 0x20) & 0x7f;
                iv[2] = pn;
                iv[4] = pn >> 16;
                iv[5] = pn >> 24;
                iv[6] = pn >> 32;
                iv[7] = pn >> 40;
            } else if (eb->txinfo->key_type == 4) {
                uint8_t *iv = (uint8_t *)frag->desc->data;
                uint64_t pn;

                pn_inc++;
                pn = (((uint32_t)iv[2] | (uint32_t)iv[3] << 8 |
                       (uint32_t)iv[4] << 16 | (uint32_t)iv[5] << 24) |
                      (uint64_t)((uint32_t)iv[6] | (uint32_t)iv[7] << 8) << 32) + pn_inc;
                iv[2] = pn;
                iv[3] = pn >> 8;
                iv[4] = pn >> 16;
                iv[5] = pn >> 24;
                iv[6] = pn >> 32;
                iv[7] = pn >> 40;
            }
        }

        data = (uint8_t *)frag->desc->data;
        frag->desc->data -= roundup2(hdrlen, 4);
        frag->payload_len += roundup2(hdrlen, 4);
        frag->payload_len -= roundup2(hdrlen, 4);
        fwh = PP_EB_FRAME(frag);
        memcpy(fwh, wh, hdrlen);
        frag->prefix_len = hdrlen;
        seq = &fwh->i_seq;
        uint16_t sequence_word = *seq;
        uint32_t sequence_count = (uint32_t)fragno + 1;
        {
            register uint32_t dependency __asm__("a4") = sequence_count;
            __asm__ ("" : "+m"(eb->txinfo) : "r"(dependency));
        }
        eti = eb->txinfo;
        {
            register uint32_t bind_sequence_count __asm__("a4") = sequence_count;
            register struct esf_tx_info * bind_eti __asm__("a0") = eti;
            register uint16_t bind_sequence_word __asm__("a2") = sequence_word;
            __asm__ volatile ("" : "=r"(sequence_count), "=r"(eti), "=r"(sequence_word) : "0"(bind_sequence_count), "1"(bind_eti), "2"(bind_sequence_word));
        }
        fragno = sequence_count;
        *seq = sequence_word | (sequence_count & IEEE80211_SEQ_FRAG_MASK);

        ti = frag->txinfo;
        ti->keyslot = eti->keyslot;
        ti->flags |= PP_TXINFO_FLAG_BIT7;
        ti->key_type = eti->key_type;
        ti->flags |= eti->flags;
        ti->rate = eti->rate;
        ti->timestamp = eti->timestamp;
        ti->ac = eti->ac;
        ti->lmac_ac = eti->lmac_ac;
        ti->tid = eti->tid;
        ti->bits12 = eti->bits12;
        ti->word16_bit16 = eti->word16_bit16;
        frag->trc = eb->trc;
        rcGetSched(frag->trc, ti);
        frag->last_desc->eof = 1;

        if (roundup2(hdrlen, 4) != hdrlen)
            memmove(data + hdrlen - roundup2(hdrlen, 4), data, frag->payload_len);

        struct esf_dma_desc *tail_desc = frag->last_desc;
        {
            register struct esf_dma_desc * bind_tail_desc __asm__("a0") = tail_desc;
            __asm__ volatile ("" : : "r"(bind_tail_desc));
        }
        uint32_t length_high = 0x4000;
        {
            register uint32_t bind_length_high __asm__("a2") = length_high;
            __asm__ ("" : : "r"(bind_length_high));
        }
        {
            register struct esf_dma_desc *descriptor_target __asm__("a0") = tail_desc;
            uint32_t descriptor_mask = 0x3fff;
            __asm__ ("" : "=r"(tail_desc) : "0"(descriptor_target), "r"(descriptor_mask));
        }
        tail_desc->length += trailer;
        frag->payload_len += trailer;
        if (!frag->bit13) {
            struct esf_dma_desc *payload_desc = frag->desc;
            {
                register struct esf_dma_desc * bind_payload_desc __asm__("a0") = payload_desc;
                __asm__ volatile ("" : : "r"(bind_payload_desc));
            }
            payload_desc->data -= 8;
            frag->prefix_len += 8;
            frag->bit13 = 1;
            struct esf_dma_desc *head_desc = eb->desc;
            {
                register struct esf_dma_desc * bind_head_desc __asm__("t1") = head_desc;
                __asm__ volatile ("" : : "r"(bind_head_desc));
            }
            uint32_t head_length = head_desc->length;
            {
                register uint32_t bind_head_length __asm__("a4") = head_length;
                __asm__ ("" : : "r"(bind_head_length));
            }
            head_length = (uint16_t)head_length;
            {
                register uint32_t bind_head_length __asm__("a4") = head_length;
                __asm__ ("" : : "r"(bind_head_length));
            }
            head_length = (head_length + 8) & 0x3fff;
            {
                register uint32_t bind_head_length __asm__("a4") = head_length;
                __asm__ ("" : "=r"(head_length) : "0"(bind_head_length));
            }
            uint32_t head_preserved = *(volatile uint32_t *)&head_desc->ctrl;
            {
                register uint32_t bind_head_preserved __asm__("a2") = head_preserved;
                __asm__ ("" : : "r"(bind_head_preserved));
            }
            head_length = (uint16_t)head_length;
            {
                register uint32_t bind_head_length __asm__("a4") = head_length;
                __asm__ ("" : : "r"(bind_head_length));
            }
            uint32_t head_encoded = head_length << 14;
            {
                register uint32_t bind_head_encoded __asm__("a4") = head_encoded;
                __asm__ ("" : : "r"(bind_head_encoded));
            }
            head_preserved &= 0xf0003fff;
            uint32_t head_updated = head_encoded | head_preserved;
            {
                register uint32_t bind_head_updated __asm__("a4") = head_updated;
                __asm__ ("" : : "r"(bind_head_updated));
            }
            *(volatile uint32_t *)&head_desc->ctrl = head_updated;
            uint32_t required_control_mask = 0xf0003fff;
            {
                register uint32_t bind_required_control_mask __asm__("a1") = required_control_mask;
                __asm__ volatile ("" : : "r"(bind_required_control_mask));
            }
        }

        head = frag->desc->buf;
        memset(head, 0, 8);
        flen = frag->payload_len + frag->prefix_len;
        head->len = flen - 8;
        pp_set_tx_desc(frag->desc, flen);
        last = frag;
    }

    struct esf_dma_desc *initial_desc = eb->desc;
    eb->payload_len = frag_len + ivlen + trailer;
    pp_set_tx_desc(initial_desc, eb->payload_len + eb->prefix_len);
    {
        register struct esf_dma_desc *initial_consumer __asm__("a4") = initial_desc;
        __asm__ ("" : : "r"(initial_consumer));
    }
    if (!last || !fwh)
        goto fail;

    fwh->i_fc[1] &= ~IEEE80211_FC1_MORE_FRAG;
    last->txinfo->flags |= PP_TXINFO_FLAG_BITS6_M;
    last->next = NULL;
    if (eb->txinfo->key_type == 2)
        memcpy((uint8_t *)last->desc->data + (last->payload_len + last->prefix_len - trailer - 8), mic, sizeof(mic));

    fragno++;
    eb->desc->buf->len = eb->payload_len + eb->prefix_len - 8;

    return fragno;

fail:
    for (frag = eb->next; frag; frag = prev) {
        prev = frag->next;
        frag->next = NULL;
        esf_buf_recycle(frag);
    }

    wh->i_fc[1] &= ~IEEE80211_FC1_MORE_FRAG;
    eb->txinfo->flags &= ~PP_TXINFO_FLAG_BIT7;
    eb->next = NULL;
    eb->payload_len = len;
    pp_set_tx_desc(eb->desc, len + eb->prefix_len);

    return 0;
}
