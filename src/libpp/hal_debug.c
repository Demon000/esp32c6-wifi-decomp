#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "esp_private/esp_wifi_he_types_private.h"
#include "esp_private/esp_wifi_he_private.h"
#include "esp_wifi.h"
#include "esp_wifi_he_types.h"

#include "pp_api.h"
#include "he_frame_types.h"
#include "ieee80211.h"
#include "net80211_api.h"
#include "wdev_types.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"
#include "wifi_phy_rate.h"
#include "wifi_pwr_reg.h"

extern uint32_t esp_test_rx_trs_count;

/* The UL Power Headroom control of an HE A-Control field, after the HE
 * variant bits and the control ID. */
struct he_uph_control {
    uint32_t vht_he : 2;
    uint32_t control_id : 4;
    uint32_t ul_power_headroom : 5;
    uint32_t min_transmit_power_flag : 1;
    uint32_t reserved : 2;
    uint32_t : 18;
};

/* The Trigger Dependent User Info of a Basic Trigger frame. */
struct he_trig_basic_dependent {
    uint8_t mpdu_mu_spacing_factor : 2;
    uint8_t tid_aggregation_limit : 3;
    uint8_t reserved : 1;
    uint8_t preferred_ac : 2;
};

/* The User Info field of an NDP Feedback Report Poll Trigger frame. */
struct he_trig_nfrp_user {
    uint32_t starting_aid : 12;
    uint32_t reserved : 9;
    uint32_t feedback_type : 4;
    uint32_t reserved1 : 7;
    uint8_t ul_target_rssi : 7;
    uint8_t multiplexing_flag : 1;
} __attribute__((packed));

int ets_printf(const char *format, ...);
const char *txformat2str(int format);
bool is_use_muedca(uint32_t ac);
void esp_test_clr_hw_statistics(void);
uint32_t hal_he_get_aid(void);
void dbg_dump_rx_ba(const struct esf_dma_desc *desc, const struct wdev_rx_ctrl *rx_ctrl);

extern struct tx_rx_cxt *pTxRx;

void dbg_read_tx_sig(uint32_t queue)
{
    uint32_t mode = (WIFI_TXQ_PLCP1_REG(queue) >> 25) & 3;

    if (mode == 2) {
        dbg_read_txq_conf1();
        WIFI_LOGW(64, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
                  "HESIG1(%d):0x%8x, HESIG2(%d):0x%8x, QNULL_APPEND_EN:%d, ERSU:%d, (APEP_INIT)HE_LEN:%d",
                  queue, WIFI_TXQ_HESIG_A1_REG(queue), queue, WIFI_TXQ_HESIG_A2_REG(queue),
                  (WIFI_TXQ_HESIG_A2_REG(queue) >> 28) & 1, (WIFI_TXQ_HESIG_A2_REG(queue) >> 10) & 1,
                  (WIFI_TXQ_HESIG_A2_REG(queue) & 0xfffffff) >> 11);
        uint32_t siga1 = WIFI_TXQ_HESIG_A1_REG(queue);

        WIFI_LOGW(65, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
                  "(hesiga1)format:%d, beam_change:%d, ul_dl:%d, he_mcs:%d, dcm:%d, bss_color:%d, rsvd:%d, spatial_reuse:%d, bw:%d, gi_and_he_ltf_size:%d, nsts_and_midamble_periodicity:%d",
                  siga1 & 1, (siga1 >> 1) & 1, (siga1 >> 2) & 1, (siga1 >> 3) & 15, (siga1 >> 7) & 1,
                  (siga1 >> 8) & 63, (siga1 >> 14) & 1, (siga1 >> 15) & 15, (siga1 >> 19) & 3,
                  (siga1 >> 21) & 3, (siga1 >> 23) & 7);
        uint32_t siga2 = WIFI_TXQ_HESIG_A2_REG(queue);

        WIFI_LOGW(66, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
                  "(hesiga2)txop:0x%x, coding:%d, ldpc_extra_symbol_segment:%d, stbc:%d, beamformed:%d, pre_fec_padding_factor:%d, pe_disambiguity:%d, rsvd:%d, doppler:%d",
                  siga2 & 127, (siga2 >> 7) & 1, (siga2 >> 8) & 1, (siga2 >> 9) & 1, (siga2 >> 10) & 1,
                  (siga2 >> 11) & 3, (siga2 >> 13) & 1, (siga2 >> 14) & 1, (siga2 >> 15) & 1);
    } else if (mode == 1) {
        WIFI_LOGW(67, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "(ht)sig, mcs:0x%x, len:%d",
                  WIFI_TXQ_HTSIG_REG(queue) & 15, (WIFI_TXQ_HTSIG_REG(queue) >> 8) & 0xffff);
    } else if (mode == 3) {
        uint32_t vhtsig = WIFI_TXQ_SLOT_REG(0x600a5498, queue);

        WIFI_LOGW(68, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
                  "(vht)vhtsig1:0x%8x, mcs:%d, cbw:%d, group_id:%d, nsts:%d, su_partial_aid:0x%x, sgi:%d, sgi_nsym_disambigution:%d, coding:%d",
                  vhtsig, vhtsig >> 28, vhtsig & 3, (vhtsig >> 4) & 63, (vhtsig >> 10) & 7,
                  (vhtsig >> 13) & 511, (vhtsig >> 24) & 1, (vhtsig >> 25) & 1, (vhtsig >> 26) & 1);
        WIFI_LOGW(69, WIFI_LOG_MODULE_5, WIFI_LOG_SUBMODULE(0),
                  "(vht)sig_mode:%d, su_cbw20_pre_eofpad_unit4bytes_len:%d",
                  3, (WIFI_TXQ_SLOT_REG(0x600a549c, queue) & 0x7ffff) >> 2);
    }
    WIFI_LOGW(70, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(0),
              "TXQ:%d, PACK_NUM(%d, %d, %d), MIN_MPDU_LEN(%d, %d, %d)", queue,
              WIFI_TXQ_REG_54B0(queue) & 127, (WIFI_TXQ_REG_54B0(queue) >> 7) & 127,
              (WIFI_TXQ_REG_54B0(queue) >> 14) & 127, WIFI_TXQ_CONF0_REG(queue) & 1023,
              (WIFI_TXQ_CONF0_REG(queue) >> 10) & 1023, (WIFI_TXQ_CONF0_REG(queue) >> 20) & 1023);
    WIFI_LOGW(71, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
              "WDEVTXQ_HT40LEN[%d]:0x%8x, HT40TXOP_NUM:%d, HT40EOF_NUM:%d, HT40MCS:0x%x, HT40LEN:%d",
              queue, WIFI_TXQ_TXLEN_REG(queue), (WIFI_TXQ_TXLEN_REG(queue) >> 24) & 15,
              (WIFI_TXQ_TXLEN_REG(queue) >> 22) & 3, WIFI_TXQ_TXLEN_REG(queue) >> 28,
              WIFI_TXQ_TXLEN_REG(queue) & 0x7ffff);
    uint32_t plcp2 = WIFI_TXQ_PLCP2_REG(queue);
    uint32_t txop = WIFI_TXQ_PLCP2_REG(queue);
    uint32_t eof = WIFI_TXQ_PLCP2_REG(queue);
    uint32_t rate = WIFI_TXQ_PLCP2_REG(queue);
    const char *rate_name = rate2str((WIFI_TXQ_PLCP2_REG(queue) >> 6) & 255);

    WIFI_LOGW(72, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
              "WDEVTXQ_HT20LEN[%d]:0x%8x, HT20TXOP_NUM:%d, HT20EOF_NUM:%d, RTS_RATE:0x%x(%s), TXQ_ANT(%d, VALUE:%d, LAST:%d), TXRXQ_ANT(%d, VALUE:%d, LAST:%d)",
              queue, plcp2, (txop >> 24) & 15, (eof >> 22) & 3, (rate >> 6) & 255, rate_name,
              (WIFI_TXQ_PLCP2_REG(queue) >> 5) & 1, (WIFI_TXQ_PLCP2_REG(queue) >> 4) & 1,
              (WIFI_TXQ_PLCP2_REG(queue) >> 3) & 1, (WIFI_TXQ_PLCP2_REG(queue) >> 2) & 1,
              (WIFI_TXQ_PLCP2_REG(queue) >> 1) & 1, WIFI_TXQ_PLCP2_REG(queue) & 1);
}

void dbg_read_tx_ppdu(struct lmac_txq *txq, uint32_t queue)
{
    struct esf_buf *eb;
    struct esf_dma_desc *desc;
    struct esf_tx_info *txinfo;
    struct ieee80211_frame *wh;
    struct esf_tx_head *head;
    uint8_t *entry;
    uint32_t qid;
    uint16_t duration;
    int retry;
    uint16_t seqno;
    uint8_t rate;
    const char *rate_name;
    int flags;
    uint8_t count;
    int i;

    if (!txq)
        return;

    eb = txq->eb;
    if (eb->bit13)
        wh = (struct ieee80211_frame *)((uint8_t *)eb->desc->buf + sizeof(struct esf_tx_head));
    else
        wh = (struct ieee80211_frame *)eb->desc->buf;
    duration = wh->i_dur;
    retry = (wh->i_fc[1] & IEEE80211_FC1_RETRY) >> 3;

    WIFI_LOGW(105, WIFI_LOG_MODULE_5, WIFI_LOG_SUBMODULE(6),
              "(eb)%p, eb->head(lldesc):%p, eb->ds_head->buf:%p, eb->ds_tail:%p, s-mpdu:%d, ampdu_count:%d, "
              "proto:%d(%s), omc:%d, dcm:%d, msdu_len:%d, state:%d, ac:%d",
              eb, eb->desc, eb->desc->buf, eb->last_desc, (eb->txinfo->flags >> 30) & 1, eb->ampdu_count,
              eb->txinfo->tx_format_word, txformat2str(eb->txinfo->tx_format_word), eb->txinfo->he_flags.omc,
              eb->txinfo->dcm, eb->msdu_len, txq->state, txq->queue);
    seqno = eb->seqno;
    rate = eb->txinfo->rate;
    rate_name = rate2str(rate);
    flags = eb->txinfo->flags;
    WIFI_LOGW(106, WIFI_LOG_MODULE_5, WIFI_LOG_SUBMODULE(6),
              "(eb)seqno:%d, rate:0x%x(%s), i_dur:%d, retry:%d, rts:%d, ampdu:%d, bar:%d, he:%d, vht:%d, lrc:%d, "
              "src:%d, rrc:%d",
              seqno, rate, rate_name, duration, retry, (flags >> 8) & 1, (flags >> 22) & 1,
              (flags >> 21) & 1, (flags >> 31) & 1, (flags >> 24) & 1, eb->txinfo->byte7, eb->txinfo->byte6,
              eb->txinfo->tries);

    printf("head :%p, 0x%lx, WDEV_TXQ_LINK_ADDR:0x%lx\n", eb->desc, eb->desc->ctrl,
           WIFI_TXQ_PLCP0_REG(txq->queue) & 0xfffff);
    printf("tail :%p, 0x%lx, eof:%d\n", eb->last_desc, eb->last_desc->ctrl, eb->last_desc->eof);

    entry = (uint8_t *)eb->desc->buf;
    printf("entry:%p, ", entry);
    for (i = 0; i < 8; i++)
        printf("%02x ", entry[i]);
    putchar('\n');

    desc = eb->desc;
    count = eb->ampdu_count;
    if (!count)
        count = 1;
    i = 0;
    do {
        int j;

        printf("[%d/%d]%p, 0x%lx, buf:%p, next:0x%08lx, entry(0x%08lx, 0x%08lx)\n", i, count, desc, desc->ctrl,
               desc->buf, desc->empty, desc->buf->word, ((uint32_t *)desc->buf)[1]);
        printf("(dump)link->length:%d\n", desc->length);
        entry = (uint8_t *)desc->buf;
        for (j = 0; j < desc->length; j++)
            printf("%02x ", entry[j]);
        putchar('\n');
        desc = desc->next;
        printf("[%d/%d]link:%p\n", i, count, desc);
        i++;
    } while (i < count);

    desc = eb->desc;
    printf("(link )size:%d, length:%d, sosf:%d, eof:%d, owner:%d, buf:%p\n", desc->size, desc->length, desc->sosf,
           desc->eof, desc->owner, desc->buf);

    head = (struct esf_tx_head *)eb->desc->buf;
    printf("(entry)mpdu_len:%d, htc:%d, seq:%d, single:%d, null_byte:%d\n(entry)deli_num:%d, cbw40_deli_num:%d, "
           "cbw80_deli_num:%d\n",
           head->head.len, head->omc, head->head.seqno, head->head.single, head->head.word >> 29, head->delimiters,
           head->byte5, head->byte6);

    txinfo = eb->txinfo;
    qid = txinfo->ac;
    printf("(eb   )len(entry:%d, header:%d, data:%d, tot:%d, qid:%d, ht20_len:%ld), ac:%d/%d, tid:%d, "
           "PHY_SIG_MODE:%d, WDEV_TXQ_HE_LEN(apep_init_len):%ld\n",
           8, eb->prefix_len - 8, eb->payload_len, eb->prefix_len + eb->payload_len, qid, pTxRx->ac[qid].ht20_len,
           txq->queue, txinfo->lmac_ac, txinfo->tid,
           txinfo->rate >= WIFI_PHY_RATE_MCS0_LGI && txinfo->rate <= WIFI_PHY_RATE_MCS9_SGI,
           (WIFI_TXQ_HESIG_A2_REG(txq->queue) & 0xfffffff) >> 11);
    printf("(eb   )seqno:%d, ampdu_count:%d(cbw20:%d, cbw40:%d), ch_num:%d\n", eb->seqno, eb->ampdu_count,
           eb->txinfo->byte42, eb->txinfo->byte46, wDevCtrl.channel);
    puts("=================== end ===================\n");
}

void dbg_read_tx_mplen(const void *arg, uint8_t queue)
{
    const struct lmac_txq *txq = arg;

    if (txq) {
        WIFI_LOGW(107, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
                  "(mplen)txq:%d, seqno:%d, ampdu_count:%d", queue, txq->eb->seqno, txq->eb->ampdu_count);
    }
    WIFI_LOGW(108, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
              "(mplen)(hw)DR_REG_WDEV_TXQMEM_BASE         :0x%x", 0x600a5000);
    WIFI_LOGW(109, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
              "(mplen)(hw)HAL_TXQ_MPDU_LEN_INFO_OFFSET    :0x%x", 0x5f0);
    WIFI_LOGW(110, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
              "(mplen)(hw)HAL_TXQ_TB_MPLEN_CONF_ADDR_SIZE :%d", 120);
    WIFI_LOGW(111, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
              "(mplen)(sw)HAL_TXQ_TB_MPLEN_CONF_ADDR_BASE :0x%x", &WIFI_MPLEN_ENTRY_REG(0));
    WIFI_LOGW(112, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
              "(mplen)(sw)HAL_TXQ_TB_MPLEN_CONF_ADDR_START:0x%x", &WIFI_MPLEN_ENTRY_REG(0));

    for (int index = 0; index < 120; index++) {
        uint32_t addr = WIFI_MPLEN_ENTRY_ADDR(index);
        uint32_t entry = REG_READ(addr);
        uint16_t mpdu_len = entry & 0x3fff;

        ets_printf("[%d]0x%x: 0x%8x, mpdu_len:%4d, next:%d\n", index, addr, entry, mpdu_len, (entry >> 14) & 0x7f);
    }
    ets_printf("\n");
}

void dbg_dump_rx_links(void)
{
    struct esf_dma_desc *desc = wDevCtrl.rx_base;

    for (uint32_t index = 0; index < g_wifi_menuconfig.static_rx_buf_num; index++) {
        ets_printf("[%02d]%p, size:%d, length:%d, offset:%d, sosf:%d, eof:%d, owner:%d, buf:%p(0x%x), next:0x%x\n",
                   index, desc, desc->size, desc->length, desc->bit28, desc->sosf, desc->eof, desc->owner,
                   desc->buf, desc->buf->word, desc->empty);
        if (!desc->empty && index < g_wifi_menuconfig.static_rx_buf_num - 1) {
            WIFI_LOGW(2, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
                      "(links)unexpected, [%d]%p->next:0x%x, rx_buf_num:%d", index, desc, desc->empty,
                      g_wifi_menuconfig.static_rx_buf_num);
            break;
        }
        desc = desc->next;
    }

    WIFI_LOGW(3, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "wDevCtrl.rx_head   :0x%x", wDevCtrl.rx_base);
    WIFI_LOGW(4, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "wDevCtrl.rx_tail   :0x%x", wDevCtrl.rx_last);
    WIFI_LOGW(5, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "WDEVRXBASE         :0x%x", WIFI_MAC_RX_BASE_DSCR_REG);
    WIFI_LOGW(6, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "WDEVRXBUFDSCR_START:0x%x", WIFI_MAC_REG_0090);
    WIFI_LOGW(7, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "WDEVRXBUFDSCR_LAST :0x%x", WIFI_MAC_RX_LAST_DSCR_REG);
    WIFI_LOGW(8, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "WDEVRXBUFDSCR_NEXT :0x%x", WIFI_MAC_RX_NEXT_DSCR_REG);
    WIFI_LOGW(9, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "WDEVRXBUFDSCR_COM  :0x%x", WIFI_MAC_REG_0094);
}

void dbg_read_rx_ba(void)
{
    for (int queue = 0; queue < 8; queue++) {
        printf("WDEVTXQBA_TAHI(%d): 0x%lx, WDEV_TXQBA_TAHI:0x%x\n"
               "WDEVTXQBA_TALO(%d): 0x%lx\nWDEVTXQBA_BMHI(%d): 0x%lx\nWDEVTXQBA_BMLO(%d): 0x%lx\n"
               "WDEVTXQBA_SSN(%d) : 0x%lx, tid:%ld, ssc:0x%lx, ssn:%ld\n\n",
               queue, WIFI_TXQ_TB_ACK(queue).val, WIFI_TXQ_TB_ACK(queue).val & 0xffff,
               queue, WIFI_TXQ_SLOT_REG(0x600a54e4, queue), queue, WIFI_TXQ_BA_BITMAP0_REG(queue),
               queue, WIFI_TXQ_BA_BITMAP1_REG(queue), queue, WIFI_TXQ_BA_INFO_REG(queue),
               (WIFI_TXQ_BA_INFO_REG(queue) >> 16) & 0xf, WIFI_TXQ_BA_INFO_REG(queue) & 0xffff,
               (WIFI_TXQ_BA_INFO_REG(queue) >> 4) & 0xfff);
    }
}

void dbg_read_wdevdelay(void)
{
    WIFI_LOGW(10, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "WDEVDELAY:0x%x, WDEV_RXCCK_DELAY:%d",
              WIFI_MAC_HE_MAC_DELAY1_REG, (WIFI_MAC_HE_MAC_DELAY1_REG >> 10) & 0x7ff);
    WIFI_LOGW(11, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "WDEVDELAY1:0x%x, WDEV_TXCCK_DELAY:%d",
              WIFI_MAC_HE_MAC_DELAY0_REG, (WIFI_MAC_HE_MAC_DELAY0_REG >> 10) & 0x7ff);
}

void dbg_read_rx_misc(uint32_t ifidx, uint32_t state)
{
    WIFI_LOGW(12, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "state:%d", state);
    ets_printf("WDEVRX_ABORT(%d):0x%x\n"
               "DUMP: UCAST_CHECK(DA:%d, BSSID:%d), BCAST_CHECK_BSSID:%d, MGMT_NOT_CHECK_BSSID:%d\n"
               "RECV: UCAST_CHECK(DA:%d, BSSID:%d), BCAST_CHECK_BSSID:%d, MGMT_NOT_CHECK_BSSID:%d\n"
               "ABORT_GROUP:%d, PASS_BEACON:%d\n"
               "AUTOACK(DISABLE:%d, TODS:%d, FRDS:%d, BSSID:%d, DA:%d, BCAST_BSSID:%d, NOT_GROUP:%d, "
               "SEC_ERR_DISABLE:%d, SEC_TKIPERR_FORCE_ON:%d)\n\n",
               ifidx, WIFI_MAC_RX_POLICY_REG(ifidx), WIFI_MAC_RX_POLICY_REG(ifidx) & 1,
               (WIFI_MAC_RX_POLICY_REG(ifidx) >> 1) & 1, (WIFI_MAC_RX_POLICY_REG(ifidx) >> 2) & 1,
               (WIFI_MAC_RX_POLICY_REG(ifidx) >> 6) & 1, (WIFI_MAC_RX_POLICY_REG(ifidx) >> 9) & 1,
               (WIFI_MAC_RX_POLICY_REG(ifidx) >> 8) & 1, (WIFI_MAC_RX_POLICY_REG(ifidx) >> 7) & 1,
               (WIFI_MAC_RX_POLICY_REG(ifidx) >> 10) & 1, (WIFI_MAC_RX_POLICY_REG(ifidx) >> 3) & 1,
               (WIFI_MAC_RX_POLICY_REG(ifidx) >> 4) & 1, (WIFI_MAC_RX_POLICY_REG(ifidx) >> 17) & 1,
               (WIFI_MAC_RX_POLICY_REG(ifidx) >> 11) & 1, (WIFI_MAC_RX_POLICY_REG(ifidx) >> 12) & 1,
               (WIFI_MAC_RX_POLICY_REG(ifidx) >> 13) & 1, (WIFI_MAC_RX_POLICY_REG(ifidx) >> 14) & 1,
               (WIFI_MAC_RX_POLICY_REG(ifidx) >> 15) & 1, (WIFI_MAC_RX_POLICY_REG(ifidx) >> 16) & 1,
               (WIFI_MAC_RX_POLICY_REG(ifidx) >> 18) & 1, (WIFI_MAC_RX_POLICY_REG(ifidx) >> 19) & 1);
    ets_printf("WDEVDAHI(%d):0x%x, DALO(%d):0x%x, MACDA_EN:%d\n", ifidx, WIFI_MAC_ADDR_HI_REG(ifidx),
               ifidx, WIFI_MAC_ADDR_LO_REG(ifidx), (WIFI_MAC_ADDR_HI_REG(ifidx) >> 16) & 1);
    ets_printf("WDEVBSSIDHI(%d):0x%x, BSSIDLO(%d):0x%x, MACBSSID_EN:%d, INF_IS_SOFTAP:%d, MMSS:%d, AID:%d\n\n",
               ifidx, WIFI_MAC_BSSID_HI_REG(ifidx), ifidx, WIFI_MAC_BSSID_LO_REG(ifidx),
               WIFI_MAC_BSSID_HI_REG(ifidx) >> 31, (WIFI_MAC_BSSID_HI_REG(ifidx) >> 30) & 1,
               (WIFI_MAC_BSSID_HI_REG(ifidx) >> 27) & 7, (WIFI_MAC_BSSID_HI_REG(ifidx) >> 16) & 0x7ff);
    ets_printf("WDEVTXRX_TAB:0x%x\nCUSTOM_TYPE0(EN:%d, VAL:0x%x, ACK_IDX:%d)\n"
               "CUSTOM_TYPE1(EN:%d, VAL:0x%x, ACK_IDX:%d)\nCUSTOM_TYPE2(EN:%d, VAL:0x%x, ACK_IDX:%d)\n\n",
               WIFI_MAC_TXRX_TAB_REG, (WIFI_MAC_TXRX_TAB_REG >> 29) & 1, (WIFI_MAC_TXRX_TAB_REG >> 23) & 0x3f,
               (WIFI_MAC_TXRX_TAB_REG >> 20) & 7, (WIFI_MAC_TXRX_TAB_REG >> 19) & 1,
               (WIFI_MAC_TXRX_TAB_REG >> 13) & 0x3f, (WIFI_MAC_TXRX_TAB_REG >> 10) & 7,
               (WIFI_MAC_TXRX_TAB_REG >> 9) & 1, (WIFI_MAC_TXRX_TAB_REG >> 3) & 0x3f, WIFI_MAC_TXRX_TAB_REG & 7);
    ets_printf("WDEV_HE_BSSID0_CONF:0x%x, EN:0x%x, SEL:%d, PARTIAL_COLOR_EN:%d, COLOR_ENA:%d, COLOR:%d, "
               "MULTI_BSSID(EN:%d, BSSID[5]:0x%x), CO-HOSTED_EN:%d, BITMASK:0x%x\n\n",
               WIFI_MAC_HE_BSS_CONF_REG(0), WIFI_MAC_HE_BSS_CONF_REG(0) >> 31,
               (WIFI_MAC_HE_BSS_CONF_REG(0) >> 29) & 3, (WIFI_MAC_HE_BSS_CONF_REG(0) >> 28) & 1,
               (WIFI_MAC_HE_BSS_CONF_REG(0) >> 27) & 1, (WIFI_MAC_HE_BSS_CONF_REG(0) >> 21) & 0x3f,
               (WIFI_MAC_HE_BSS_CONF_REG(0) >> 8) & 1, WIFI_MAC_HE_BSS_CONF_REG(0) & 0xff,
               (WIFI_MAC_HE_BSS_CONF_REG(0) >> 17) & 1, (WIFI_MAC_HE_BSS_CONF_REG(0) >> 9) & 0xff);
    ets_printf("WDEVAXOPTIONS1:0x%x, HE_RESP_ACK:%d, AUTOACK_ALLOW_ERSU:%d, TB_NORES_CONTI_TX:%d\n",
               WIFI_MAC_HE_CTRL_REG, (WIFI_MAC_HE_CTRL_REG >> 11) & 1,
               (WIFI_MAC_HE_CTRL_REG >> 10) & 1, (WIFI_MAC_HE_CTRL_REG >> 9) & 1);
    ets_printf("WDEVAXOPTIONS2:0x%x, MPDU_LEN_OFFSET:0x%x, TRS_DEF_PE:%d, NFRP_BUF_THRESHOLD:%d, HE_USE_SW_TXOP:%d "
               "NOMINAL_PKT_PADDING:(BPSK:%d,  QPSK:%d, 16-QAM:%d, 64-QAM:%d, 256-QAM:%d), "
               "TB_STOP_OPTION:%d, HE_TRS_SUPPORT:%d, UL_DATA_DISABLE:%d, UL_MU_DISABLE:%d\n\n",
               WIFI_MAC_HE_CONF_REG, (WIFI_MAC_HE_CONF_REG >> 3) & 0x1ff, WIFI_MAC_HE_CONF_REG & 7,
               (WIFI_MAC_HE_CONF_REG >> 13) & 0xff, (WIFI_MAC_HE_CONF_REG >> 12) & 1,
               WIFI_MAC_HE_PADDING_REG & 0x1f, (WIFI_MAC_HE_PADDING_REG >> 5) & 0x1f,
               (WIFI_MAC_HE_PADDING_REG >> 10) & 0x1f, (WIFI_MAC_HE_PADDING_REG >> 15) & 0x1f,
               (WIFI_MAC_HE_PADDING_REG >> 20) & 0x1f, (WIFI_MAC_HE_CONF_REG >> 28) & 1,
               (WIFI_MAC_HE_CONF_REG >> 29) & 1, (WIFI_MAC_HE_CONF_REG >> 30) & 1, WIFI_MAC_HE_CONF_REG >> 31);
    ets_printf("WDEVRXCTR_BSSIDLIST:0x%x, RXCTL9_BSSID_POS:%d\n\n",
               WIFI_MAC_REG_010C, (WIFI_MAC_REG_010C >> 18) & 3);
    ets_printf("WDEVRX_POWER_SAVE_CONF:0x%x\nINTRA_PPDU_PS_ENA:%d\nINTRA_PS_CHK_BSS_COLOR_ENA:%d\nPS_READY:%d\n"
               "RX_PS_ENA:%d\nRX_PS_THRESHOLD:%d\nSTOP_RF:%d\nRX_VHT_TXOP_PS_ENA:%d\nRX_VHT_TXOP_PS_CHECK_ADDR:%d\n"
               "RX_PHY_SIG_DELAY:%d\nFE_FREQ_HOP_TIME:%d\n\n",
               WIFI_MAC_REG_00A0, (WIFI_MAC_REG_00A0 >> 29) & 1, (WIFI_MAC_REG_00A0 >> 28) & 1,
               (WIFI_MAC_REG_00A0 >> 12) & 1, (WIFI_MAC_REG_00A0 >> 10) & 1, WIFI_MAC_REG_00A0 & 0x3ff,
               (WIFI_MAC_REG_00A0 >> 11) & 1, WIFI_MAC_REG_00A0 >> 31, (WIFI_MAC_REG_00A0 >> 30) & 1,
               (WIFI_MAC_REG_00A0 >> 23) & 0x1f, (WIFI_MAC_REG_00A0 >> 13) & 0xff);
    ets_printf("WDEVBEAMFORMCONF:0x%x\nBEAM_RU_SEL:%d\nNON-TB_BEAM_RU_SEL:%d\nHE_BEAM_ENA:%d\nHE_BEAM_HWSEQ_EN:%d\n"
               "HE_BEAM_HWSEQ_SEL:%d\nHE_BEAM_NDP_TIME:%d\nHE_BEAM_BFRP_TIME:%d\nBF_MEM_WR_EN:%d\n\n",
               WIFI_MAC_REG_0C78, (WIFI_MAC_REG_0C78 >> 22) & 1, (WIFI_MAC_REG_0C78 >> 21) & 1,
               (WIFI_MAC_REG_0C78 >> 20) & 1, (WIFI_MAC_REG_0C78 >> 19) & 1, (WIFI_MAC_REG_0C78 >> 16) & 7,
               (WIFI_MAC_REG_0C78 >> 8) & 0xff, (WIFI_MAC_REG_0C78 >> 1) & 0x7f, WIFI_MAC_REG_0C78 & 1);
}

void dbg_dump_trs_control(const struct he_trs_control *trs)
{
    ets_printf("\n====================== TRS info ======================\n");
    ets_printf("UL Data Symbols                     :%d\nRU Allocation Region                :%d\n"
               "RU Allocation                       :%d (%s)\nAP Tx Power                         :%d (%s)(%d dBm)\n"
               "UL Target RSSI                      :%d (%s)(%d dBm)\nMCS                                 :%d\n\n",
               trs->ul_data_symbols, trs->ru_allocation_region, trs->ru_allocation, ru2str(trs->ru_allocation),
               trs->ap_tx_power, trs->ap_tx_power == 31 ? "Reserved" : "",
               trs->ul_target_rssi == 31 ? 0 : (trs->ap_tx_power - 10) * 2,
               trs->ul_target_rssi, trs->ul_target_rssi == 31 ? "Max Transmit Power" : "",
               trs->ul_target_rssi == 31 ? 0 : (trs->ul_target_rssi - 45) * 2, trs->mcs);
}

void dbg_dump_uph_control(const struct he_uph_control *uph)
{
    ets_printf("\n====================== UPH info ======================\n");
    ets_printf("UL Power Headroom                     :%d\nMin Transmit Power Flag               :%d\n"
               "Reserved                              :%d\n\n",
               uph->ul_power_headroom, uph->min_transmit_power_flag, uph->reserved);
}

void dbg_dump_trig_common_info(const struct he_trig_common_info *info)
{
    ets_printf("====================== common info =====================\n");
    ets_printf("Trigger Type                                     :%d (%s)\n"
               "UL Length                                        :%d\n"
               "More TF                                          :%d\n"
               "CS Required                                      :%d\n"
               "UL BW                                            :%d\n"
               "GI And LTF Type                                  :%d (%s)\n"
               "MU-MIMO LTF Mode                                 :%d\n"
               "Number of HE-LTF Symbols and Midamble Periodicity:%d\n"
               "UL STBC                                          :%d\n"
               "LDPC Extra Symbol Segment                        :%d\n"
               "AP Tx Power                                      :%d (%d dBm)\n"
               "Pre-FEC Padding Factor                           :%d (Factor:%d)\n"
               "PE Disambiguity                                  :%d\n"
               "UL Spatial Reuse                                 :%d\n"
               "Dopper                                           :%d\n"
               "UL HE-SIGA2 Reserved                             :0x%x\n",
               info->trigger_type, trig2str(info->trigger_type), info->ul_length, info->more_tf, info->cs_required,
               info->ul_bw, info->gi_and_ltf_type, giltf2str(info->gi_and_ltf_type), info->mu_mimo_ltf_mode,
               info->num_he_ltf_symbols, info->ul_stbc, info->ldpc_extra_symbol_segment,
               info->ap_tx_power, info->ap_tx_power - 20, info->pre_fec_padding_factor,
               info->pre_fec_padding_factor == 0 ? 4 : info->pre_fec_padding_factor,
               info->pe_disambiguity, info->ul_spatial_reuse, info->doppler, info->ul_he_siga2_reserved);
}

void dbg_dump_trig_user_ru(const struct he_trig_user *user, uint32_t aid)
{
    ets_printf("\n====================== user info ======================\n");
    ets_printf("AID12                     :%d (%s)\nRU Allocation Region      :%d\n"
               "RU Allocation             :%d (%s)\nCoding Type               :%d\nMCS                       :%d\n"
               "DCM                       :%d\nNumber of RA-RU           :%d\nMore RA-RU                :%d\n"
               "Target RSSI               :%d (%s)(%d dBm)\n",
               user->aid12, user->aid12 == aid ? "me" : "not me", user->ru_allocation_region,
               user->ru_allocation, ru2str(user->ru_allocation), user->coding, user->mcs, user->dcm,
               user->number_ra_ru, user->more_ra_ru, user->target_rssi,
               user->target_rssi == 127 ? "Max Transmit Power" : "",
               user->target_rssi == 127 ? 0 : user->target_rssi - 110);
}

void dbg_dump_trig_user_ss(const struct he_trig_user *user, uint32_t aid)
{
    if (user->aid12 == 4095)
        return;

    ets_printf("\n====================== user info ======================\n");
    ets_printf("AID12                     :%d (%s)\nRU Allocation Region      :%d\n"
               "RU Allocation             :%d (%s)\nCoding Type               :%d\nMCS                       :%d\n"
               "DCM                       :%d\nStarting Spatial Stream   :%d (%d)\n"
               "Number of Spatial Streams :%d (%d)\nTarget RSSI               :%d (%s)(%d dBm)\n",
               user->aid12, user->aid12 == aid ? "me" : "not me", user->ru_allocation_region,
               user->ru_allocation, ru2str(user->ru_allocation), user->coding, user->mcs, user->dcm,
               user->starting_spatial_stream, user->starting_spatial_stream + 1, user->nsts, user->nsts + 1,
               user->target_rssi, user->target_rssi == 127 ? "Max Transmit Power" : "",
               user->target_rssi == 127 ? 0 : user->target_rssi - 110);
}

void dbg_dump_trig_basic_dependent(const struct he_trig_basic_dependent *info)
{
    if (!info)
        return;

    ets_printf("== dependent user info:\n");
    ets_printf("MPDU MU Spacing Factor    :%d\nTID Aggregation Limit     :%d\nPreferred AC              :%d\n\n",
               info->mpdu_mu_spacing_factor, info->tid_aggregation_limit, info->preferred_ac);
}

void dbg_dump_trig_bfrp_dependent(const uint8_t *feedback_segment_retransmission_bitmap)
{
    ets_printf("== dependent user info:\n");
    ets_printf("Feedback Segment Retransmission Bitmap:0x%x\n\n", *feedback_segment_retransmission_bitmap);
}

void dbg_dump_trig_mubar_dependent(const struct he_mubar_dependent *bar)
{
    const struct he_bar_control *ctrl = (const struct he_bar_control *)&bar->control;

    if ((bar->control & 0x1c) != 4)
        WIFI_IPENCIL(13, 389);

    ets_printf("== dependent user info:\n");
    ets_printf("bar_ctrl:0x%4x, ack policy:%d, type:%d(%s), tid:%d\n",
               bar->control, ctrl->ack_policy, ctrl->type,
               ctrl->type == 2 ? "Compressed BAR" : ctrl->type == 3 ? "Multi-STA BAR" : "??", ctrl->tid);
    ets_printf("bar_info:0x%4x, ssn:%d                        \n\n",
               bar->starting_sequence_control, bar->starting_sequence_control >> 4);
}

void dbg_dump_trig_nfrp_user(const struct he_trig_nfrp_user *user)
{
    ets_printf("\n====================== user info ======================\n");
    ets_printf("Starting Aid         :%d\nReserved(9 bits)     :%d\nFeedback Type        :%d\n"
               "Reserved(7 bits)     :%d\nUL Target RSSI       :%d\nMultiplexing Flag    :%d\n\n",
               user->starting_aid, user->reserved, user->feedback_type, user->reserved1, user->ul_target_rssi,
               user->multiplexing_flag);
}

void dbg_dump_musigb_non_mimo(uint32_t idx, const esp_wifi_mu_sigb_user_non_mimo_t *user)
{
    if (user->sta_id == 2046) {
        WIFI_LOGW(14, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(14), "[%d]non-mu mimo, sta_id:%4d", idx, user->sta_id);
        return;
    }

    WIFI_LOGW(15, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(14),
              "[%d]sta_id:%4d, nsts:%d, beamformed:%d, mcs:%d, dcm:%d, coding:%d(non-mu mimo)", idx, user->sta_id,
              user->nsts, user->beamformed, user->he_mcs, user->dcm, user->coding);
}

void dbg_dump_musigb_mimo(uint32_t idx, const esp_wifi_mu_sigb_user_mimo_t *user)
{
    WIFI_LOGW(16, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(14),
              "[%d]sta_id:%4d, spatial_config:%d, mcs:%d, rsvd:%d, coding:%d(mimo)0x%x", idx, user->sta_id,
              user->spatial_config, user->he_mcs, user->rsvd, user->coding, *(const uint32_t *)user);
}

int get_queue_size(uint32_t scaling_factor, int value)
{
    switch (scaling_factor) {
    case 0:
        return value * 16;
    case 1:
        return (value << 8) + 1024;
    case 2:
        return value * 2048 + 17408;
    case 3:
        if (value == 63)
            return 255;
        WIFI_IPENCIL(17, 444);
        break;
    }

    return 0;
}

void dbg_read_internal_txba(void)
{
    WIFI_LOGW(18, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(5),
              "WDEVTXBA, ta[0x%lx, 0x%lx], tid:%ld, ssc:0x%lx, ssn:%ld, bitmap(high:0x%lx, low:0x%lx)",
              WIFI_MAC_TXBA_TA_HI_REG, WIFI_MAC_TXBA_TA_LO_REG,
              WIFI_REG_GET_FIELD(WIFI_MAC_TXBA_SSC_REG, WIFI_MAC_TXBA_TID),
              WIFI_MAC_TXBA_SSC_REG & WIFI_MAC_TXBA_SSC_M,
              (WIFI_MAC_TXBA_SSC_REG & WIFI_MAC_TXBA_SSC_M) >> 4,
              WIFI_MAC_TXBA_BITMAP_HI_REG, WIFI_MAC_TXBA_BITMAP_LO_REG);
}

void test_rx_ba_check(uint32_t bitmap_high, uint32_t bitmap_low, const uint8_t *ta, uint8_t tid, uint16_t ssc)
{
    uint16_t ta_hi;
    uint32_t ta_lo;

    dbg_read_internal_txba();
    ta_hi = ta[4] | ta[5] << 8;
    ta_lo = ta[0] | ta[1] << 8 | ta[2] << 16 | ta[3] << 24;

    if (ta_hi != WIFI_MAC_TXBA_TA_HI_REG)
        WIFI_IPENCIL(19, 471);
    if (ta_lo != WIFI_MAC_TXBA_TA_LO_REG)
        WIFI_IPENCIL(20, 472);
    if (WIFI_MAC_TXBA_BITMAP_HI_REG != bitmap_high)
        WIFI_IPENCIL(21, 473);
    if (WIFI_MAC_TXBA_BITMAP_LO_REG != bitmap_low)
        WIFI_IPENCIL(22, 474);
    if (tid != WIFI_REG_GET_FIELD(WIFI_MAC_TXBA_SSC_REG, WIFI_MAC_TXBA_TID))
        WIFI_IPENCIL(23, 475);
    if (ssc != (WIFI_MAC_TXBA_SSC_REG & WIFI_MAC_TXBA_SSC_M))
        WIFI_IPENCIL(24, 477);

    if (ta_hi != WIFI_MAC_TXBA_TA_HI_REG)
        WIFI_LOGW(25, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(5), "ta_hi:0x%x, WDEVTXBA_TAHI:0x%x", ta_hi,
                  WIFI_MAC_TXBA_TA_HI_REG);
    if (ta_lo != WIFI_MAC_TXBA_TA_LO_REG)
        WIFI_LOGW(26, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(5), "ta_lo:0x%lx, WDEVTXBA_TALO:0x%x", ta_lo,
                  WIFI_MAC_TXBA_TA_LO_REG);
    if (WIFI_MAC_TXBA_BITMAP_HI_REG != bitmap_high)
        WIFI_LOGW(27, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(5), "bitmap_high:0x%lx, WDEVTXBA_BMHI:0x%x", bitmap_high,
                  WIFI_MAC_TXBA_BITMAP_HI_REG);
    if (WIFI_MAC_TXBA_BITMAP_LO_REG != bitmap_low)
        WIFI_LOGW(28, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(5), "bitmap_low:0x%lx, WDEVTXBA_BMLO:0x%x", bitmap_low,
                  WIFI_MAC_TXBA_BITMAP_LO_REG);
    if (tid != WIFI_REG_GET_FIELD(WIFI_MAC_TXBA_SSC_REG, WIFI_MAC_TXBA_TID))
        WIFI_LOGW(29, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(5), "tid:0x%x, WDEV_TXBA_TID:0x%x", tid,
                  WIFI_REG_GET_FIELD(WIFI_MAC_TXBA_SSC_REG, WIFI_MAC_TXBA_TID));
    if (ssc != (WIFI_MAC_TXBA_SSC_REG & WIFI_MAC_TXBA_SSC_M))
        WIFI_LOGW(30, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(5), "ssc:0x%x, WDEV_TXBA_SSC:0x%x", ssc,
                  WIFI_MAC_TXBA_SSC_REG & WIFI_MAC_TXBA_SSC_M);
    putchar('\n');
}

void dbg_dump_rx_ba(const struct esf_dma_desc *desc, const struct wdev_rx_ctrl *rx_ctrl)
{
    struct rx_ba_packet {
        struct wdev_rx_ctrl control;
        struct ieee80211_frame_ba frame;
    };
    const struct rx_ba_packet *packet = (const struct rx_ba_packet *)rx_ctrl;
    const struct ieee80211_frame_ba *ba = &packet->frame;
    const uint8_t *frm = (const uint8_t *)ba;
    uint8_t mac[6] = { 0 };
    wifi_mode_t mode = WIFI_MODE_NULL;
    const uint8_t *ta;
    uint32_t ctl;

    esp_wifi_get_mode(&mode);
    if (mode == WIFI_MODE_STA)
        esp_wifi_get_mac(WIFI_IF_STA, mac);
    else
        esp_wifi_get_mac(WIFI_IF_AP, mac);

    ctl = ba->i_ctl;
    if ((ctl & IEEE80211_BA_TYPE_M) != IEEE80211_BA_TYPE_COMPRESSED && (ctl & IEEE80211_BA_TYPE_M) != IEEE80211_BA_TYPE_MULTI_STA)
        WIFI_IPENCIL(31, 512);

    ta = ba->i_ta;

    WIFI_LOGW(32, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(5), "(rx)ba_ctrl:0x%4x, ack policy:%d, type:%d(%s)", ctl,
              ctl & IEEE80211_BA_ACK_POLICY, ((ctl & IEEE80211_BA_TYPE_M) >> IEEE80211_BA_TYPE_S), (ctl & IEEE80211_BA_TYPE_M) == IEEE80211_BA_TYPE_COMPRESSED ? "Compressed BA" : "Multi-STA BA");

    if ((ctl & IEEE80211_BA_TYPE_M) == IEEE80211_BA_TYPE_COMPRESSED) {
        uint32_t tid = ctl >> IEEE80211_BA_TID_S;
        uint16_t ssc = ba->i_ssc;
        uint32_t bitmap_low = ba->i_bitmap_low;
        uint32_t bitmap_high = ba->i_bitmap_high;

        WIFI_LOGW(33, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(5),
                  "(rx)Compressed BA, tid:%d, ssc:0x%x, ssn:%d, bitmap(high:0x%lx, low:0x%lx)", tid, ssc, ssc >> 4,
                  bitmap_high, bitmap_low);
        if (!memcmp(mac, ba->i_ra, sizeof(mac)))
            test_rx_ba_check(bitmap_high, bitmap_low, ta, tid, ssc);
        else
            dbg_read_internal_txba();
    } else if ((ctl & IEEE80211_BA_TYPE_M) == IEEE80211_BA_TYPE_MULTI_STA) {
        int offset = offsetof(struct ieee80211_frame_ba, i_ssc);

        do {
            const struct ieee80211_ba_aid_tid_info *info =
                (const struct ieee80211_ba_aid_tid_info *)(frm + offset);

            uint16_t aid_tid = frm[offset] | frm[offset + 1] << 8;

            if ((aid_tid & IEEE80211_BA_AID_M) == 2045) {
                offset += sizeof(*info);
                WIFI_LOGW(34, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(5),
                          "(rx)Multi-STA, aid11:%d, ack_type:%d, tid:%d, RA:%02x:%02x:%02x:%02x:%02x:%02x, offset:%d",
                          info->aid11, info->ack_type, info->tid, info->ra[0], info->ra[1], info->ra[2], info->ra[3],
                          info->ra[4], info->ra[5], offset);
                dbg_read_internal_txba();
            } else if (!info->ack_type && (frm[offset + 1] >> 4) <= 7) {
                uint32_t bitmap_low = info->bitmap_low;
                uint32_t bitmap_high = info->bitmap_high;

                offset += sizeof(*info);
                WIFI_LOGW(35, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(5),
                          "(rx)Multi-STA, aid11:%d, ack_type:%d, tid:%d, ssc:0x%x, ssn:%d, bitmap(high:0x%lx, "
                          "low:0x%lx), offset:%d",
                          info->aid11, info->ack_type, info->tid, info->ssc, info->ssc >> 4, bitmap_high,
                          bitmap_low, offset);
                if (info->aid11 == hal_he_get_aid())
                    test_rx_ba_check(bitmap_high, bitmap_low, ta, info->tid, info->ssc);
            } else if (info->ack_type) {
                if ((frm[offset + 1] >> 4) <= 7)
                    WIFI_LOGW(36, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(5),
                              "(rx)Multi-STA(Ack), aid11:%d, ack_type:%d, tid:%d, offset:%d", info->aid11,
                              info->ack_type, info->tid, offset);
                else if (info->tid == 14)
                    WIFI_LOGW(37, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(5),
                              "(rx)Multi-STA(All ack), aid11:%d, ack_type:%d, tid:%d, offset:%d", info->aid11,
                              info->ack_type, info->tid, offset);
                else if (info->tid == 15)
                    WIFI_LOGW(38, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(5),
                              "(rx)Multi-STA(acknowledgment to MGMT/PS-Poll), aid11:%d, ack_type:%d, tid:%d, offset:%d",
                              info->aid11, info->ack_type, info->tid, offset);
                offset += sizeof(info->aid_tid);
            } else {
                WIFI_LOGW(39, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(5),
                          "(rx)Multi-STA(N/A), aid11:%d, ack_type:%d, tid:%d, offset:%d", info->aid11,
                          info->ack_type, info->tid, offset);
                offset += sizeof(info->aid_tid);
            }
        } while (offset < packet->control.sig_len - 4);
    }
}

int8_t get_immediate_response_txtime(uint8_t rate)
{
    switch (rate) {
    case WIFI_PHY_RATE_24M:
        return 28;
    case WIFI_PHY_RATE_12M:
        return 32;
    case WIFI_PHY_RATE_6M:
        return 44;
    default:
        return -1;
    }
}

void print_link(const char *label, struct esf_dma_desc *const *links, int count)
{
    for (int index = 0; index < count; index++) {
        struct esf_dma_desc *desc = links[index];

        if (!desc || !desc->buf)
            continue;

        uint32_t ctrl = desc->ctrl;

        printf("(%s)[%d]%p, 0x%lx, link(size:%ld, len:%ld), buf:%p, next:0x%08lx\n",
               label, index, desc, ctrl, ctrl & 0xfff, (ctrl >> 12) & 0xfff, desc->buf, desc->next);

        const uint8_t *buf = (const uint8_t *)links[index]->buf;

        for (int byte = 0; byte < links[index]->length; byte++)
            ets_printf("%02x ", buf[byte]);
        ets_printf("\n\n");
    }
}

void dbg_dump_tx_link(const struct esf_dma_desc *desc)
{
    if (!desc)
        return;

    WIFI_LOGW(43, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
              "lldesc_config(%p), size:%d, len:%d(mpdu_len+entry), sosf:%d, eof:%d, owner:%d, buf:%p",
              desc, desc->size, desc->length, desc->sosf, desc->eof, desc->owner, desc->buf);

    const uint8_t *buf = (const uint8_t *)desc->buf;

    for (int index = 0; index < 8; index++)
        ets_printf("%02x ", buf[index]);
    ets_printf("\n\n");
    for (int index = 8; index < desc->length; index++)
        ets_printf("%02x ", buf[index]);
    ets_printf("\n\n");
}

void dbg_dump_tx_end(const struct lmac_txq *txq)
{
    uint8_t queue = txq->queue;
    struct esf_buf *eb = txq->eb;
    const struct ieee80211_frame *wh;
    struct esf_tx_info *txinfo;
    const uint8_t *buf;
    uint8_t type;
    uint8_t subtype;
    uint16_t seqno;

    WIFI_LOGW(44, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "BIT(%d):0x%x, ac:%d, hal_now:%u", queue, 1 << queue,
              queue, hal_now());

    if (eb->bit13)
        wh = (const struct ieee80211_frame *)((const uint8_t *)eb->desc->buf + 8);
    else
        wh = (const struct ieee80211_frame *)eb->desc->buf;
    type = wh->i_fc[0] & IEEE80211_FC0_TYPE_MASK;
    subtype = wh->i_fc[0] & IEEE80211_FC0_SUBTYPE_MASK;
    seqno = wh->i_seq >> 4;

    WIFI_LOGW(45, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
              "addr1:%02x:%02x:%02x:%02x:%02x:%02x, addr2:%02x:%02x:%02x:%02x:%02x:%02x, "
              "addr3:%02x:%02x:%02x:%02x:%02x:%02x, DIR:0x%x(%s), hal_now:%u",
              wh->i_addr1[0], wh->i_addr1[1], wh->i_addr1[2], wh->i_addr1[3], wh->i_addr1[4], wh->i_addr1[5],
              wh->i_addr2[0], wh->i_addr2[1], wh->i_addr2[2], wh->i_addr2[3], wh->i_addr2[4], wh->i_addr2[5],
              wh->i_addr3[0], wh->i_addr3[1], wh->i_addr3[2], wh->i_addr3[3], wh->i_addr3[4], wh->i_addr3[5],
              wh->i_fc[1] & IEEE80211_FC1_DIR_MASK, (wh->i_fc[1] & IEEE80211_FC1_RETRY) ? "retry" : "", hal_now());

    txinfo = eb->txinfo;

    WIFI_LOGW(46, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
              "(%s)ac:%d, cw:%d, backoff:%d, rate:0x%x, tid:%d, seqno:%d(%s)(%s)(%s)(%s), type:0x%x, subtype:0x%x, "
              "txseq:%d(%s), hal_now:%u",
              (txinfo->flags & BIT(31)) ? "he" : "", txq->queue, txq->cw, txq->backoff, txinfo->rate, txinfo->tid,
              eb->seqno, (txinfo->flags & BIT(3)) ? "data" : (txinfo->flags & BIT(23)) ? "beacon" : "",
              (txinfo->flags & BIT(1)) ? "mcast" : "ucast",
              (txinfo->flags & PP_TXINFO_FLAG_AMPDU) ? "ampdu" : "",
              (txinfo->flags & PP_TXINFO_FLAG_PROTECTION) ? "rts" : "", type, subtype,
              seqno, (wh->i_fc[1] & IEEE80211_FC1_RETRY) ? "retry" : "", hal_now());
    WIFI_LOGW(47, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "");

    buf = (const uint8_t *)eb->desc->buf;
    for (int i = 0; i < eb->desc->length; i++)
        ets_printf("%x ", buf[i]);
    ets_printf("\n\n");
}

void dbg_dump_txq_txinfo(uint32_t queue)
{
    WIFI_LOGW(48, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
              "WDEVTXQ_TXINFO(%d):0x%x, BA:%d, ACK:%d, ACK_TID:%d, LAST_TX_IS_TB:%d, TB_PACK_SENT:%d",
              queue, WIFI_TXQ_TB_STATUS(queue).val,
              WIFI_REG_GET_FIELD(WIFI_TXQ_TB_ACK(queue).val, WIFI_TXQ_BA),
              WIFI_REG_GET_FIELD(WIFI_TXQ_TB_ACK(queue).val, WIFI_TXQ_ACK),
              WIFI_REG_GET_FIELD(WIFI_TXQ_TB_ACK(queue).val, WIFI_TXQ_ACK_TID),
              WIFI_REG_GET_FIELD(WIFI_TXQ_TB_STATUS(queue).val, WIFI_TXQ_LAST_TB),
              WIFI_REG_GET_FIELD(WIFI_TXQ_TB_STATUS(queue).val, WIFI_TXQ_TB_SENT));
}

void dbg_read_bsr_info(void)
{
    uint32_t tid_bitmap = (WIFI_MAC_TID_BITMAP_REG >> WIFI_MAC_TID_BITMAP_S) & WIFI_MAC_TID_BITMAP_V;

    WIFI_LOGW(49, WIFI_LOG_MODULE_5, WIFI_LOG_SUBMODULE(0),
              "WDEVTXQBSR_CTRL:0x%x, tid_bitmap:0x%x(popcount:%d)",
              WIFI_MAC_TID_BITMAP_REG, tid_bitmap, __builtin_popcount(tid_bitmap));
    WIFI_LOGW(50, WIFI_LOG_MODULE_5, WIFI_LOG_SUBMODULE(0),
              "WDEVTXQBSR_CTRL:0x%x, TID_LIMIT0_BSR_SEQ:%d, BASIC_SPECIAL_BSR_SEQ:%d, AC_EMPTY_USE_SW_TID:%d(TID:%d)",
              WIFI_MAC_TID_BITMAP_REG, (WIFI_MAC_TID_BITMAP_REG >> 22) & 1, (WIFI_MAC_TID_BITMAP_REG >> 21) & 1,
              (WIFI_MAC_TID_BITMAP_REG >> 12) & 1, (WIFI_MAC_TID_BITMAP_REG >> 8) & 0xf);
    WIFI_LOGW(51, WIFI_LOG_MODULE_5, WIFI_LOG_SUBMODULE(0),
              "WDEVTXQBSR_VD[0-7]: %d, %d, %d, %d, %d, %d, %d, %d",
              WIFI_MAC_TID_BITMAP_REG & 1, (WIFI_MAC_TID_BITMAP_REG >> 1) & 1,
              (WIFI_MAC_TID_BITMAP_REG >> 2) & 1, (WIFI_MAC_TID_BITMAP_REG >> 3) & 1,
              (WIFI_MAC_TID_BITMAP_REG >> 4) & 1, (WIFI_MAC_TID_BITMAP_REG >> 5) & 1,
              (WIFI_MAC_TID_BITMAP_REG >> 6) & 1, (WIFI_MAC_TID_BITMAP_REG >> 7) & 1);
    WIFI_LOGW(52, WIFI_LOG_MODULE_5, WIFI_LOG_SUBMODULE(0),
              "WDEVTXQBSR_HW[0-7]: %d, %d, %d, %d, %d, %d, %d, %d",
              WIFI_TXQ_REG_4D70(0) & 0xfffff, WIFI_TXQ_REG_4D70(1) & 0xfffff,
              WIFI_TXQ_REG_4D70(2) & 0xfffff, WIFI_TXQ_REG_4D70(3) & 0xfffff,
              WIFI_TXQ_REG_4D70(4) & 0xfffff, WIFI_TXQ_REG_4D70(5) & 0xfffff,
              WIFI_TXQ_REG_4D70(6) & 0xfffff, WIFI_TXQ_REG_4D70(7) & 0xfffff);
    WIFI_LOGW(53, WIFI_LOG_MODULE_5, WIFI_LOG_SUBMODULE(0),
              "WDEVTXQBSR_SW[0-7]: %d, %d, %d, %d, %d, %d, %d, %d",
              WIFI_TXQ_REG_4D74(0) & 0xfffff, WIFI_TXQ_REG_4D74(1) & 0xfffff,
              WIFI_TXQ_REG_4D74(2) & 0xfffff, WIFI_TXQ_REG_4D74(3) & 0xfffff,
              WIFI_TXQ_REG_4D74(4) & 0xfffff, WIFI_TXQ_REG_4D74(5) & 0xfffff,
              WIFI_TXQ_REG_4D74(6) & 0xfffff, WIFI_TXQ_REG_4D74(7) & 0xfffff);
    WIFI_LOGW(54, WIFI_LOG_MODULE_5, WIFI_LOG_SUBMODULE(0), "WDEVOPTIONS:0x%x", WIFI_MAC_REG_0C8C);
    WIFI_LOGW(55, WIFI_LOG_MODULE_5, WIFI_LOG_SUBMODULE(0),
              "WDEVAXOPTIONS1:0x%x, IGNORE_VALID(EDCA:%d, TB:%d), QOS_DATA_UPDATE_BSR:%d, PREAC_NORES_ENA_BSR:%d, "
              "AC_EMPTY_SINGLE_BSR:%d, PREAC_DIS_LOWACTX(NORES:%d, EMPTY:%d), CMP_BSR_METHOD:%d",
              WIFI_MAC_HE_CTRL_REG, (WIFI_MAC_HE_CTRL_REG >> 8) & 1, (WIFI_MAC_HE_CTRL_REG >> 7) & 1,
              (WIFI_MAC_HE_CTRL_REG >> 6) & 1, (WIFI_MAC_HE_CTRL_REG >> 5) & 1,
              (WIFI_MAC_HE_CTRL_REG >> 4) & 1, (WIFI_MAC_HE_CTRL_REG >> 3) & 1,
              (WIFI_MAC_HE_CTRL_REG >> 2) & 1, WIFI_MAC_HE_CTRL_REG & 3);
    WIFI_LOGW(56, WIFI_LOG_MODULE_5, WIFI_LOG_SUBMODULE(0),
              "WDEVAXOPTIONS2:0x%x, BSR_UPDATE_EN:%d, TX_ACK_ENABLED_AMPDU_EN:%d",
              WIFI_MAC_HE_CONF_REG, (WIFI_MAC_HE_CONF_REG >> 27) & 1, (WIFI_MAC_HE_CONF_REG >> 26) & 1);
}

void dbg_read_txq_conf2(void)
{
    for (int queue = 0; queue < 4; queue++) {
        WIFI_LOGW(57, WIFI_LOG_MODULE_5, WIFI_LOG_SUBMODULE(0),
                  "WDEVTXQ_CONF2(%d):0x%8x, TXQ_MIN_MPDU_LEN(cbw20:%d, cbw40:%d, cbw80:%d), SW_RTS:%d, SW_CTS:%d",
                  queue, WIFI_TXQ_CONF0_REG(queue), WIFI_TXQ_CONF0_REG(queue) & 0x3ff,
                  (WIFI_TXQ_CONF0_REG(queue) >> 10) & 0x3ff, (WIFI_TXQ_CONF0_REG(queue) >> 20) & 0x3ff,
                  WIFI_TXQ_CONF0_REG(queue) >> 31, (WIFI_TXQ_CONF0_REG(queue) >> 30) & 1);
    }
}

uint32_t get_txtb_sym_num(void)
{
    return WIFI_REG_GET_FIELD(WIFI_MAC_TXTB0_REG, WIFI_MAC_TXTB_SYM_NUM);
}

uint32_t get_txtb_psdu_len(void)
{
    return WIFI_MAC_TXTB1_REG & WIFI_MAC_TXTB_PSDU_LEN_M;
}

uint32_t get_txtb_min_subframe(void)
{
    return WIFI_REG_GET_FIELD(WIFI_MAC_TXTB1_REG, WIFI_MAC_TXTB_MIN_SUBFRAME);
}

uint32_t get_txtb_time_pe(void)
{
    return WIFI_MAC_TXTB1_REG >> WIFI_MAC_TXTB_TIME_PE_S;
}

void dbg_read_tb_diag(void)
{
    int diag = WIFI_MAC_TXTB0_REG;

    WIFI_LOGW(58, WIFI_LOG_MODULE_5, WIFI_LOG_SUBMODULE(0),
              "WDEVAXTBDIAG0:0x%x, txtime:%d, symbol_num:%d, pre_fec_padding_phy:%d",
              diag, diag & 0xffff, (diag >> 16) & 0x3ff, (uint32_t)diag >> 26);
    diag = WIFI_MAC_TXTB1_REG;
    WIFI_LOGW(59, WIFI_LOG_MODULE_5, WIFI_LOG_SUBMODULE(0),
              "WDEVAXTBDIAG1:0x%x, psdu_length:%d, min_subframe_num:%d, tpe:%d",
              diag, diag & 0x1ffff, (diag >> 17) & 0x3ff, (uint32_t)diag >> 27);
    diag = WIFI_MAC_TXTB2_REG;
    WIFI_LOGW(60, WIFI_LOG_MODULE_5, WIFI_LOG_SUBMODULE(0),
              "WDEVAXTBDIAG2:0x%x, tx_20pack_num:%d, qos_null_append_num:%d, trig_type:%d, ul_length:%d, "
              "gi_and_ltf:%d, tid_limit:%d",
              diag, diag & 0x7f, (diag >> 7) & 0xf, (diag >> 11) & 0xf, (diag >> 15) & 0xfff,
              (diag >> 27) & 3, (uint32_t)diag >> 29);
    diag = WIFI_MAC_TXTB3_REG;
    WIFI_LOGW(61, WIFI_LOG_MODULE_5, WIFI_LOG_SUBMODULE(0),
              "WDEVAXTBDIAG3:0x%x, aid:%d, ru_alloc(%d):%d, ul_mcs:%d, basic_prefer_ac:%d, "
              "basic_spacing_factor:%d, ul_packet_ext:%d",
              diag, diag & 0xfff, (diag >> 12) & 1, (diag >> 13) & 0x3f, (diag >> 20) & 0xf,
              (diag >> 24) & 3, (diag >> 26) & 3, (diag >> 28) & 7);
}

void dbg_dump_rx_errors(uint32_t error_mask)
{
    wifi_mode_t mode = WIFI_MODE_NULL;

    esp_wifi_get_mode(&mode);
    if (mode == WIFI_MODE_STA) {
        WIFI_SET_FIELD(WIFI_MAC_RX_DUMP_CONF_REG, WIFI_MAC_RX_DUMP_MODE, 1);

        WIFI_SET_FIELD(WIFI_MAC_REG_00E8(0), WIFI_MAC_RX_DUMP_ERR_MASK, error_mask);
        WIFI_MAC_REG_00E8(0) |= WIFI_MAC_BB_ERR_M;
        WIFI_LOGW(62, WIFI_LOG_MODULE_5, WIFI_LOG_SUBMODULE(0),
                  "WDEVRX_DUMP_ERRCODE(ifx:0):0x%x, ERR_BIT_MASK:0x%x, BB_ERRCODE_ENA:%d, BB_ERRCODE:0x%x",
                  WIFI_MAC_REG_00E8(0), (WIFI_MAC_REG_00E8(0) >> 9) & 0x3ff,
                  (WIFI_MAC_REG_00E8(0) >> 8) & 1, WIFI_MAC_REG_00E8(0) & 0xff);
    } else if (mode == WIFI_MODE_AP) {
        WIFI_SET_FIELD(WIFI_MAC_RX_DUMP_CONF_REG, WIFI_MAC_RX_DUMP_MODE, 2);

        WIFI_SET_FIELD(WIFI_MAC_REG_00E8(1), WIFI_MAC_RX_DUMP_ERR_MASK, error_mask);
        WIFI_MAC_REG_00E8(1) |= WIFI_MAC_BB_ERR_M;
        WIFI_LOGW(63, WIFI_LOG_MODULE_5, WIFI_LOG_SUBMODULE(0),
                  "WDEVRX_DUMP_ERRCODE(ifx:1):0x%x, ERR_BIT_MASK:0x%x, BB_ERRCODE_ENA:%d, BB_ERRCODE:0x%x",
                  WIFI_MAC_REG_00E8(1), (WIFI_MAC_REG_00E8(1) >> 9) & 0x3ff,
                  (WIFI_MAC_REG_00E8(1) >> 8) & 1, WIFI_MAC_REG_00E8(1) & 0xff);
    } else if (mode == WIFI_MODE_APSTA) {
        WIFI_SET_FIELD(WIFI_MAC_RX_DUMP_CONF_REG, WIFI_MAC_RX_DUMP_MODE, 3);
    }
}

void dbg_read_nav_misc(void)
{
}

void dbg_read_color_collision(void)
{
    WIFI_LOGW(73, WIFI_LOG_MODULE_5, WIFI_LOG_SUBMODULE(0),
              "RX_HE_BSS_COLOR_MAPHI:0x%x, RX_HE_BSS_COLOR_MAPLO:0x%x",
              WIFI_MAC_COLOR_BITMAP_HI_REG, WIFI_MAC_COLOR_BITMAP_LO_REG);
    WIFI_LOGW(74, WIFI_LOG_MODULE_5, WIFI_LOG_SUBMODULE(0),
              "RX_HE_BSS_COLOR_CONF:0x%x, THRESHOLD:%d times, TIMEOUT_SEC:%d, IND:%d, COLOR_BITMAP_CLR:%d",
              WIFI_MAC_REG_0048, WIFI_REG_GET_FIELD(WIFI_MAC_REG_0048, WIFI_MAC_COLOR_THRESHOLD),
              WIFI_REG_GET_FIELD(WIFI_MAC_REG_0048, WIFI_MAC_COLOR_TIMEOUT_SEC),
              WIFI_REG_GET_FIELD(WIFI_MAC_REG_0048, WIFI_MAC_COLOR_IND),
              WIFI_MAC_REG_0048 & WIFI_MAC_COLOR_BITMAP_CLR_M);
}

void dbg_read_tx_power(void)
{
    struct phy_max_pwr pwr = { { -1, -1 } };

    for (int rate = 0; rate < WIFI_PHY_RATE_MCS0_SGI; rate++) {
        if (rate == 4)
            continue;

        phy_get_max_pwr(rate, &pwr);
        if (rate >= WIFI_PHY_RATE_MCS0_LGI && rate < WIFI_PHY_RATE_MCS0_LGI + 20) {
            WIFI_LOGW(75, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5),
                      "(phy)rate:0x%x, mcs:0x%x, pwr(bw20:%d, bw40:%d), txing:%d",
                      rate, rate - WIFI_PHY_RATE_MCS0_LGI, pwr.pwr[0], pwr.pwr[1], hal_get_tx_pwr(rate, false));
        } else {
            WIFI_LOGW(76, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5),
                      "(phy)rate:0x%x(%10s), pwr:%d, txing:%d", rate, rate2str(rate), pwr.pwr[0],
                      hal_get_tx_pwr(rate, false));
        }
    }
}

void dbg_read_imrsp_power(void)
{
    for (int index = 0; index < 10; index++) {
        uint32_t mode = (WIFI_MAC_IMRSP_PWR_REG(index) >> 22) & 3;
        uint32_t rate = (WIFI_MAC_IMRSP_PWR_REG(index) >> 16) & 0x3f;

        WIFI_LOGW(77, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5),
                  "PWR_TAB[%d]:0x%8x, sig_mode:%d, rate:0x%x (%s), cbw20(analog:%d, %d), cbw40(analog:%d, %d)",
                  WIFI_MAC_IMRSP_PWR_REG(0), index, mode, rate, mode == 0 ? rate2str(rate) : "",
                  (WIFI_MAC_IMRSP_PWR_REG(index) >> 14) & 3,
                  (WIFI_MAC_IMRSP_PWR_REG(index) >> 8) & 0x3f, (WIFI_MAC_IMRSP_PWR_REG(index) >> 6) & 3,
                  WIFI_MAC_IMRSP_PWR_REG(index) & 0x3f);
    }
}

void dbg_read_ack_rate(void)
{
    WIFI_LOGW(78, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5),
              "ACK_TAB0   :0x%8x, QAM16:0x%x (%s), QPSK:0x%x (%s), BPSK:0x%x (%s)",
              WIFI_MAC_REG_0440, (WIFI_MAC_REG_0440 >> 16) & 0xff, rate2str((WIFI_MAC_REG_0440 >> 16) & 0xff),
              (WIFI_MAC_REG_0440 >> 8) & 0xff, rate2str((WIFI_MAC_REG_0440 >> 8) & 0xff),
              WIFI_MAC_REG_0440 & 0xff, rate2str(WIFI_MAC_REG_0440 & 0xff));
    WIFI_LOGW(79, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5),
              "ACK_TAB1   :0x%8x, 2M-SP:0x%x, 2M:0x%x, 1M:0x%x",
              WIFI_MAC_REG_0444, (WIFI_MAC_REG_0444 >> 16) & 0xff, (WIFI_MAC_REG_0444 >> 8) & 0xff,
              WIFI_MAC_REG_0444 & 0xff);
    WIFI_LOGW(80, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5),
              "ACK_SCCKTAB:0x%8x, LR3:0x%x, LR2:0x%x, LR1:0x%x, LR0:0x%x",
              WIFI_MAC_ACK_SCCK_RATE_REG, WIFI_MAC_ACK_SCCK_RATE_REG >> 24,
              (WIFI_MAC_ACK_SCCK_RATE_REG >> 16) & 0xff, (WIFI_MAC_ACK_SCCK_RATE_REG >> 8) & 0xff,
              WIFI_MAC_ACK_SCCK_RATE_REG & 0xff);
}

void dbg_read_cts_rate(void)
{
    WIFI_LOGW(81, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5),
              "CTS_TAB0   :0x%8x, QAM16:0x%x (%s), QPSK:0x%x (%s), BPSK:0x%x (%s)",
              WIFI_MAC_REG_044C, (WIFI_MAC_REG_044C >> 16) & 0xff, rate2str((WIFI_MAC_REG_044C >> 16) & 0xff),
              (WIFI_MAC_REG_044C >> 8) & 0xff, rate2str((WIFI_MAC_REG_044C >> 8) & 0xff),
              WIFI_MAC_REG_044C & 0xff, rate2str(WIFI_MAC_REG_044C & 0xff));
    WIFI_LOGW(82, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5),
              "CTS_TAB1   :0x%8x, 2M-SP:0x%x, 2M:0x%x, 1M:0x%x",
              WIFI_MAC_REG_0450, (WIFI_MAC_REG_0450 >> 16) & 0xff, (WIFI_MAC_REG_0450 >> 8) & 0xff,
              WIFI_MAC_REG_0450 & 0xff);
    WIFI_LOGW(83, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5),
              "CTS_SCCKTAB:0x%8x, LR3:0x%x, LR2:0x%x, LR1:0x%x, LR0:0x%x",
              WIFI_MAC_CTS_SCCK_RATE_REG, WIFI_MAC_CTS_SCCK_RATE_REG >> 24,
              (WIFI_MAC_CTS_SCCK_RATE_REG >> 16) & 0xff, (WIFI_MAC_CTS_SCCK_RATE_REG >> 8) & 0xff,
              WIFI_MAC_CTS_SCCK_RATE_REG & 0xff);
}

void dbg_read_bfr_rate(void)
{
    uint32_t mode = (WIFI_MAC_BF_REPORT_RATE_REG >> 26) & 3;
    uint32_t rate = (WIFI_MAC_BF_REPORT_RATE_REG >> 21) & 0x1f;

    WIFI_LOGW(84, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5),
              "BFR_TAB    :0x%8x, QAM64:0x%x(sig_mode:%d, rate:0x%x %s)", WIFI_MAC_BF_REPORT_RATE_REG,
              (WIFI_MAC_BF_REPORT_RATE_REG >> 21) & 0x7f, mode, rate, mode == 0 ? rate2str(rate) : "");
    mode = (WIFI_MAC_BF_REPORT_RATE_REG >> 19) & 3;
    rate = (WIFI_MAC_BF_REPORT_RATE_REG >> 14) & 0x1f;
    WIFI_LOGW(85, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5),
              "BFR_TAB    :0x%8x, QAM16:0x%x(sig_mode:%d, rate:0x%x %s)", WIFI_MAC_BF_REPORT_RATE_REG,
              (WIFI_MAC_BF_REPORT_RATE_REG >> 14) & 0x7f, mode, rate, mode == 0 ? rate2str(rate) : "");
    mode = (WIFI_MAC_BF_REPORT_RATE_REG >> 12) & 3;
    rate = (WIFI_MAC_BF_REPORT_RATE_REG >> 7) & 0x1f;
    WIFI_LOGW(86, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5),
              "BFR_TAB    :0x%8x, QPSK :0x%x(sig_mode:%d, rate:0x%x %s)", WIFI_MAC_BF_REPORT_RATE_REG,
              (WIFI_MAC_BF_REPORT_RATE_REG >> 7) & 0x7f, mode, rate, mode == 0 ? rate2str(rate) : "");
    mode = (WIFI_MAC_BF_REPORT_RATE_REG >> 5) & 3;
    rate = WIFI_MAC_BF_REPORT_RATE_REG & 0x1f;
    WIFI_LOGW(87, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5),
              "BFR_TAB    :0x%8x, BPSK :0x%x(sig_mode:%d, rate:0x%x %s)", WIFI_MAC_BF_REPORT_RATE_REG,
              WIFI_MAC_BF_REPORT_RATE_REG & 0x7f, mode, rate, mode == 0 ? rate2str(rate) : "");
}

void print_maxpwr_rate(void)
{
    struct phy_max_pwr pwr = { { -1, -1 } };

    for (int rate = 0; rate < WIFI_PHY_RATE_MCS0_SGI; rate++) {
        if (rate == 4)
            continue;

        phy_get_max_pwr(rate, &pwr);
        WIFI_LOGW(88, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5),
                  "%10s, maxpwr(%d, %d)", rate2str(rate), pwr.pwr[0], pwr.pwr[1]);
    }
}

void dbg_read_key_entry(uint32_t queue)
{
    uint32_t bssid = (WIFI_TXQ_PLCP1_REG(queue) >> 23) & 3;
    uint32_t slot = (WIFI_TXQ_PLCP1_REG(queue) >> 17) & 0x3f;

    WIFI_LOGW(89, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
              "WDEV_TXQ_KID:0x%x, bssid_sel:%d, key_entry_idx:%d",
              (WIFI_TXQ_PLCP1_REG(queue) >> 17) & 0xff, bssid, slot);
    WIFI_LOGW(90, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "WDEVENTRY_WORD0:0x%x", WIFI_CRYPTO_KEY_ADDR_REG(slot));
    WIFI_LOGW(91, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "WDEVENTRY_WORD1:0x%x", WIFI_CRYPTO_KEY_CONF_REG(slot));
    WIFI_LOGW(92, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "WDEVENTRY_WORD2:0x%x", WIFI_CRYPTO_KEY_DATA_REG(slot, 0));
    WIFI_LOGW(93, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "WDEVENTRY_WORD3:0x%x", WIFI_CRYPTO_KEY_DATA_REG(slot, 1));
    WIFI_LOGW(94, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "WDEVENTRY_WORD4:0x%x", WIFI_CRYPTO_KEY_DATA_REG(slot, 2));
    WIFI_LOGW(95, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "WDEVENTRY_WORD5:0x%x", WIFI_CRYPTO_KEY_DATA_REG(slot, 3));
    WIFI_LOGW(96, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "WDEVENTRY_WORD6:0x%x", WIFI_CRYPTO_KEY_DATA_REG(slot, 4));
    WIFI_LOGW(97, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "WDEVENTRY_WORD7:0x%x", WIFI_CRYPTO_KEY_DATA_REG(slot, 5));
    WIFI_LOGW(98, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "WDEVENTRY_WORD8:0x%x", WIFI_CRYPTO_KEY_DATA_REG(slot, 6));
    WIFI_LOGW(99, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "WDEVENTRY_WORD9:0x%x", WIFI_CRYPTO_KEY_DATA_REG(slot, 7));
    WIFI_LOGW(100, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "WDEVSEC_CONF3:0x%x",
              (WIFI_CRYPTO_KEY_VALID_REG >> slot) & 1);
}

void dbg_tb_ignore_cca_enable(bool enable)
{
    if (!enable) {
        WIFI_MAC_HE_CTRL_REG |= WIFI_MAC_TB_IGNORE_CCA_M;
        WIFI_LOGW(101, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "tb care CCA and NAV");
    } else {
        WIFI_MAC_HE_CTRL_REG &= ~WIFI_MAC_TB_IGNORE_CCA_M;
        WIFI_LOGW(102, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "tb ignore CCA and NAV");
    }
}

bool dbg_complete_ignore_no_key(const struct lmac_txq *txq, int ac, const struct test_txq_result *res)
{
    struct esf_buf *eb = txq->eb;
    struct esf_tx_info *txinfo;
    wifi_mode_t mode = WIFI_MODE_NULL;
    uint32_t conf3;

    esp_wifi_get_mode(&mode);
    if (((!eb->txinfo->ifidx && !ieee80211_sta_is_connected() && mode == WIFI_MODE_STA) ||
         ((mode == WIFI_MODE_AP || mode == WIFI_MODE_APSTA) && res->error == 0xc0)) &&
        res->state == 4) {
        conf3 = WIFI_CRYPTO_KEY_VALID_REG;
        txinfo = eb->txinfo;
        if (txinfo->flags & BIT(1)) {
            if (!(conf3 & 0x3))
                return true;
        } else if (!(conf3 & 0xf0)) {
            return true;
        }

        WIFI_LOGW(103, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
                  "(txq:%d)disconnect, complete(mcast:%d), proto:%d(%s), crypto_type:0x%x, kid:%d/%d, "
                  "state:0x%x, match:0x%x, error:0x%x(WDEVSEC_CONF3:0x%x)",
                  ac, (txinfo->flags >> 1) & 1, txinfo->tx_format_word, txformat2str(txinfo->tx_format_word),
                  eb->txinfo->key_type, eb->txinfo->keyslot, (WIFI_TXQ_PLCP1_REG(txq->queue) >> 17) & 0xff,
                  res->state, res->match, res->error, conf3);
    }

    return false;
}

void dbg_read_axtb_diag(void)
{
    ets_printf("WDEV_MACBSSID_MMSS:%d\n", (WIFI_MAC_BSSID_HI_REG(0) >> 27) & 7);

    uint32_t diag0 = WIFI_MAC_TXTB0_REG;
    uint32_t diag1 = WIFI_MAC_TXTB1_REG;
    uint32_t diag2 = WIFI_MAC_TXTB2_REG;
    uint32_t diag3 = WIFI_MAC_TXTB3_REG;

    ets_printf("WDEVAXTBDIAG0:0x%8x, txtime:%d, symbol_num:%d, pre_fec_padding_phy:%d\n",
               diag0, diag0 & 0xffff, (diag0 >> 16) & 0x3ff, diag0 >> 26);
    ets_printf("WDEVAXTBDIAG1:0x%8x, psdu_length:%d, min_subframe_len:%d, tpe:%d\n",
               diag1, diag1 & 0x1ffff, (diag1 >> 17) & 0x3ff, diag1 >> 27);
    ets_printf("WDEVAXTBDIAG2:0x%8x, tx_20pack_num:%d, qos_null_append_pack_num:%d, trig_type:%d, ul_length:%d, "
               "gi_and_ltf:%d, tid_limit:%d\n",
               diag2, diag2 & 0x7f, (diag2 >> 7) & 0xf, (diag2 >> 11) & 0xf, (diag2 >> 15) & 0xfff,
               (diag2 >> 27) & 3, diag2 >> 29);
    ets_printf("WDEVAXTBDIAG3:0x%8x, aid:%d, ru_alloc:%d, ul_mcs:%d, basic_prefer_ac:%d, "
               "basic_spacing_factor:%d, ul_packet_ext:%d\n\n",
               diag3, diag3 & 0xfff, (diag3 >> 13) & 0x7f, (diag3 >> 20) & 0xf,
               (diag3 >> 24) & 3, (diag3 >> 26) & 3, (diag3 >> 28) & 7);
}

void dbg_read_txq_conf1(void)
{
    for (int queue = 0; queue < 8; queue++) {
        WIFI_LOGW(104, WIFI_LOG_MODULE_5, WIFI_LOG_SUBMODULE(0),
                  "WDEVTXQ_CONF1(%d):0x%8x, TID:%d, TB_ENA:%d, MUEDCA_TIMER:%d, MPDU_LEN_LINK_ADDR:%2d, TXPWR_MIN:%d",
                  queue, WIFI_TXQ_MPLEN_REG(queue), (WIFI_TXQ_MPLEN_REG(queue) >> 13) & 0xf,
                  (WIFI_TXQ_MPLEN_REG(queue) >> 3) & 1, (WIFI_TXQ_MPLEN_REG(queue) >> 4) & 3,
                  (WIFI_TXQ_MPLEN_REG(queue) >> 6) & 0x7f, (WIFI_TXQ_MPLEN_REG(queue) >> 17) & 0x1f);
    }
}

void dbg_read_muedca_timer(uint8_t ac)
{
    WIFI_LOGW(113, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
              "WDEVMUEDCA_TIMER(%d):0x%x, aifs:%d, timer:%d(8TU), cur_count:%d(8TU), en:%d, reach:%d, reset:%d",
              ac, WIFI_MAC_MUEDCA_REG(ac), WIFI_REG_GET_FIELD(WIFI_MAC_MUEDCA_REG(ac), WIFI_MAC_MUEDCA_AIFSN),
              WIFI_MAC_MUEDCA_REG(ac) & WIFI_MAC_MUEDCA_TIMER_M,
              WIFI_REG_GET_FIELD(WIFI_MAC_MUEDCA_REG(ac), WIFI_MAC_MUEDCA_CUR_COUNT),
              (WIFI_MAC_MUEDCA_REG(ac) & WIFI_MAC_MUEDCA_EN_M) >> 8,
              (WIFI_MAC_MUEDCA_REG(ac) & WIFI_MAC_MUEDCA_BIT18_M) >> 18,
              (WIFI_MAC_MUEDCA_REG(ac) & WIFI_MAC_MUEDCA_TIMER_RESET_M) >> 9);
}

void dbg_read_ax_diag(bool print)
{
    uint32_t diag;
    uint32_t ru_alloc;
    uint32_t pe;
    uint16_t num_sym;
    uint16_t ul_length;

    if (!print) {
        WIFI_LOGW(114, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "WDEVAXDIAG0:0x%x", WIFI_MAC_AXDIAG_REG(0));
        WIFI_LOGW(115, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "WDEVAXDIAG1:0x%x", WIFI_MAC_AXDIAG_REG(1));
        WIFI_LOGW(116, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "WDEVAXDIAG2:0x%x", WIFI_MAC_AXDIAG_REG(2));
        WIFI_LOGW(117, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "WDEVAXDIAG3:0x%x", WIFI_MAC_AXDIAG_REG(3));
        WIFI_LOGW(118, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "WDEVAXDIAG4:0x%x", WIFI_MAC_AXDIAG_REG(4));
        WIFI_LOGW(119, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "WDEVAXDIAG5:0x%x", WIFI_MAC_AXDIAG_REG(5));
        WIFI_LOGW(120, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "WDEVAXDIAG6:0x%x", WIFI_MAC_AXDIAG_REG(6));
        WIFI_LOGW(121, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "WDEVAXDIAG7:0x%x", WIFI_MAC_AXDIAG_REG(7));
        WIFI_LOGW(122, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "WDEVAXDIAG8:0x%x", WIFI_MAC_AXDIAG_REG(8));
        WIFI_LOGW(123, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "WDEVAXDIAG9:0x%x", WIFI_MAC_AXDIAG_REG(9));
        return;
    }

    diag = WIFI_MAC_AXDIAG_REG(0);
    ets_printf("WDEVAXDIAGn: not reliable, might be updated by the following rx\n");
    ets_printf("WDEVAXDIAG0:0x%8x, fsm_trig_st_cs:%d, txrx(beam:%d, cts:%d, ba:%d, ack:%d, is_tb:%d, is_waiting:%d), "
               "bfrp(timer:%d, det_en:%d), beam_timer:%d, ndp_det_suc:%d\n",
               diag, diag & 7, (diag >> 4) & 1, (diag >> 5) & 1, (diag >> 6) & 1, (diag >> 7) & 1, (diag >> 8) & 1,
               (diag >> 9) & 1, (diag >> 12) & 0x7f, (diag >> 19) & 1, (diag >> 20) & 0x3f, (diag >> 27) & 1);
    diag = WIFI_MAC_AXDIAG_REG(1);
    num_sym = diag & 0xfff;
    ets_printf("WDEVAXDIAG1:0x%8x, num_sym:%d, tb_apep_len:%d\n", diag, num_sym, diag >> 16);
    diag = WIFI_MAC_AXDIAG_REG(2);
    ets_printf("WDEVAXDIAG2:0x%8x, eof_padding(tb:%d, su:%d)bytes (excluding the final subframe padding bytes)\n",
               diag, diag & 0xffff, diag >> 16);
    diag = WIFI_MAC_AXDIAG_REG(3);
    ets_printf("WDEVAXDIAG3:0x%8x, time_pe:%d, su(a:%d, pe_disambiguity:%d, pre_fec_padding:%d), feedback_status:%d, "
               "tb(pre_fec_padding:%d)\n",
               diag, diag & 0x1f, (diag >> 8) & 3, (diag >> 10) & 1, (diag >> 12) & 0x1f, (diag >> 11) & 1,
               (diag >> 20) & 0x1f);
    diag = WIFI_MAC_AXDIAG_REG(4);
    ets_printf("WDEVAXDIAG4:0x%8x, sta_match:%d, basic(prefer_ac:%d, target_rssi:%d, ul_dcm:%d, ss_alloc:%d, mmsf:%d), "
               "nfrp(multiplex_flag:%d, fb_type:%d), bfrp(fb_bitmap:%d)\n",
               diag, diag & 1, (diag >> 2) & 3, (diag >> 16) & 0x7f, (diag >> 23) & 1, (diag >> 24) & 0x3f, diag >> 30,
               (diag >> 1) & 1, (diag >> 4) & 0xf, (diag >> 8) & 0xff);
    diag = WIFI_MAC_AXDIAG_REG(5);
    ru_alloc = (diag >> 8) & 0xff;
    ets_printf("WDEVAXDIAG5:0x%8x, basic, tid_limit:%d, ul_mcs:%d, fec_coding_type:%d, ru_alloc:0x%x(allocation:%d), "
               "rx_aid:%d\n",
               diag, diag & 7, (diag >> 3) & 0xf, (diag >> 7) & 1, ru_alloc, ru_alloc >> 1, (diag >> 16) & 0xfff);
    diag = WIFI_MAC_AXDIAG_REG(6);
    ets_printf("WDEVAXDIAG6:0x%8x, siga2_reserved:%d, doppler:%d, stbc:%d, mimo_ltf:%d, gi_and_ltf_type:%d, ul_bw:%d, "
               "spatial_reuse:%d\n",
               diag, diag & 0x1ff, (diag >> 9) & 1, (diag >> 10) & 1, (diag >> 11) & 1, (diag >> 12) & 3,
               (diag >> 14) & 3, diag >> 16);
    diag = WIFI_MAC_AXDIAG_REG(7);
    ul_length = diag & 0xfff;
    ets_printf("WDEVAXDIAG7:0x%8x, trigger_type:%d, ul_length:%d, ul_packet_ext:%d, ap_tx_power:%d, num_ltf:%d, "
               "cs_required:%d, more_tf:%d\n",
               diag, (diag >> 12) & 0xf, ul_length, (diag >> 16) & 7, (diag >> 19) & 0x3f, (diag >> 25) & 7,
               (diag >> 28) & 1, (diag >> 29) & 1);
    diag = WIFI_MAC_AXDIAG_REG(8);
    ets_printf("WDEVAXDIAG8:0x%8x, contain_trs:%d, trs(ru:%d, mcs:%d, target_rssi:%d, dl_power:%d, ul_symbol:%d)\n",
               diag, (diag >> 25) & 1, diag & 0xff, (diag >> 8) & 3, (diag >> 10) & 0x1f, (diag >> 15) & 0x1f,
               (diag >> 20) & 0x1f);
    diag = WIFI_MAC_AXDIAG_REG(9);
    ets_printf("WDEVAXDIAG9:0x%8x, pack_num(cbw80:%d, cbw40:%d, cbw20:%d), qos_null_append_pack_num:%d, "
               "ax_match(bssid1:%d, bssid0:%d), bss_color_valid:%d, rx_ampdu_autoack_valid:%d\n",
               diag, diag & 0x3f, (diag >> 6) & 0x3f, (diag >> 12) & 0x3f, (diag >> 18) & 0x3f, (diag >> 24) & 1,
               (diag >> 25) & 1, (diag >> 26) & 1, (diag >> 27) & 1);
    diag = WIFI_MAC_AXPSDUDIAG_REG(6);
    ets_printf("WDEVAXPSDUDIAG6:0x%x, %d bits\n", diag, diag);
    diag = WIFI_MAC_AXPSDUDIAG_REG(2);
    ets_printf("WDEVAXPSDUDIAG2:0x%x, tb_txtime:%d\n", diag, diag >> 16);
    pe = WIFI_MAC_HE_CONF_REG & 7;
    ets_printf("WDEV_TRS_DEFAULT_PE:%d (unit:4us), %d us\n", pe, pe << 2);
    ets_printf("esp_test_rx_trs_count:%d\n", esp_test_rx_trs_count);
    ets_printf("\n");
}

void dbg_check_mutimer(const struct lmac_txq *txq, const struct test_txq_result *res, const struct hal_txq_end *end)
{
    static uint32_t last_tb_succ_time;
    static struct test_txq_result last_tb_succ_complete;
    static struct hal_txq_end last_tb_succ_end;
    static uint32_t last_tb_succ_start_seqno;
    static uint32_t last_tb_succ_final_seqno;
    static uint32_t last_tb_succ_ampdu_count;
    struct esf_buf *eb;
    uint32_t delta;

    if (!txq->bit2)
        return;

    if (txq->queue != 1)
        return;

    eb = txq->eb;
    if (last_tb_succ_time) {
        delta = hal_now() - last_tb_succ_time + 100;
        if (delta <= txq->mu_timer << 13) {
            WIFI_LOGW(124, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
                      "(lasttx)state:0x%x, tb(times:%d, last:%d, succ_sent:%d, last_sent:%d), seqno:%d-%d, "
                      "ampdu_count:%d",
                      last_tb_succ_complete.state, last_tb_succ_end.tb_times, last_tb_succ_end.last_tb,
                      last_tb_succ_end.tb_sent, last_tb_succ_end.tb_sent_last, last_tb_succ_start_seqno,
                      last_tb_succ_final_seqno, last_tb_succ_ampdu_count);
            WIFI_LOGW(125, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
                      "(muedca)state:0x%x, tb(times:%d, last:%d, succ_sent:%d, last_sent:%d), is_use_muedca:%d, "
                      "aifs:%d, backoff:%d, ecw:%d[%d, %d], (muedca)aifs:%d, ecw[%d, %d]timer:%d, seqno:%d-%d, "
                      "ampdu_count:%d, delta_us:%d",
                      res->state, end->tb_times, end->last_tb, end->tb_sent, end->tb_sent_last,
                      is_use_muedca(txq->queue), txq->aifs, txq->backoff, txq->cw, txq->cwmin, txq->cwmax,
                      txq->mu_aifsn, txq->mu_ecw_min, txq->mu_ecw_max, txq->mu_timer, eb->seqno, txq->tb_final,
                      eb->ampdu_count, delta);
            WIFI_IPENCIL(126, 1913);
        }
    }

    if (end->last_tb && !res->state) {
        last_tb_succ_time = hal_now();
        last_tb_succ_complete = *res;
        last_tb_succ_end = *end;
        last_tb_succ_start_seqno = eb->seqno;
        last_tb_succ_final_seqno = txq->tb_final;
        last_tb_succ_ampdu_count = eb->ampdu_count;
    } else {
        last_tb_succ_time = 0;
        last_tb_succ_ampdu_count = 0;
    }
}

esp_err_t esp_test_get_hw_tb_statistics(esp_test_hw_tb_statistics_t *hw_tb_stats)
{
    if (!hw_tb_stats)
        return ESP_ERR_INVALID_ARG;

    hw_tb_stats->rx_trig = WIFI_MAC_HE_RX_TRIGGER_CNT_REG;
    hw_tb_stats->tx_bfrpt = WIFI_MAC_HE_RX_TRIGGER_CNT_REG >> 16;
    hw_tb_stats->tb_times = WIFI_MAC_HE_TB_CNT_REG;
    hw_tb_stats->tb_qos_null = WIFI_MAC_HE_TB_CNT_REG >> WIFI_MAC_TB_QOSNULL_CNT_S;
    hw_tb_stats->tb_cca_cancel = WIFI_MAC_HE_TB_CNT2_REG >> WIFI_MAC_TB_CCA_CANCEL_CNT_S;
    hw_tb_stats->tb_sifs_abort = WIFI_MAC_HE_TB_CNT2_REG;
    hw_tb_stats->tb_pwr_outof_range = WIFI_MAC_REG_0DF8 & WIFI_MAC_TB_PWR_OUTOF_RANGE_CNT_M;

    return ESP_OK;
}

void hal_bb_count_fixed_err_code(uint32_t type, uint32_t code)
{
    if (!code) {
        if (type == 2)
            WIFI_MAC_REG_0318 &= ~WIFI_MAC_BB_ERR_CODE_EN_M;
    } else if (type == 2) {
        WIFI_MAC_REG_0318 |= WIFI_MAC_BB_ERR_CODE_EN_M;
        WIFI_SET_FIELD(WIFI_MAC_REG_0318, WIFI_MAC_BB_ERR_CODE, code);
    }
}

esp_err_t esp_test_get_hw_rx_statistics(esp_test_hw_rx_statistics_t *stats)
{
    if (!stats)
        return ESP_ERR_INVALID_ARG;

    uint32_t rx_mpdu = WIFI_MAC_CNT_RX_MPDU_REG;

    stats->rx_fcs_err = WIFI_MAC_CNT_RX_FCS_REG;
    stats->rx_abort = WIFI_MAC_CNT_RX_ABORT_REG;
    stats->rx_abort_fcs_pass = WIFI_MAC_CNT_RX_ABORT_REG >> 16;
    stats->nrx_err_pwrdrop = WIFI_MAC_CNT_NRX_PWRDROP_REG & 0x3ff;
    stats->nrx_hesigb_err = WIFI_MAC_CNT_NRX_HESIGB_REG;
    stats->rx_samebm_errcnt = WIFI_MAC_CNT_SAMEBM_REG;
    stats->rx_mpdu = WIFI_MAC_CNT_RX_MPDU_REG;
    stats->rx_end_cnt = WIFI_MAC_CNT_RX_END_REG;
    stats->rx_datasuc = WIFI_MAC_CNT_RX_SUC_REG;
    stats->rx_cfo_hz = (rx_mpdu >> 16) * 40;
    stats->rx_sf = WIFI_MAC_CNT_RXSF_REG;
    stats->rx_other_ucast = WIFI_MAC_CNT_RX_OTH_REG;
    stats->rx_buf_fullcnt = WIFI_MAC_CNT_FULL1_REG;
    stats->rx_fifo_ovfcnt = WIFI_MAC_CNT_FIFOFULL_REG;
    stats->rx_tkip_errcnt = WIFI_MAC_CNT_TKIPERR_REG;
    stats->rx_btblock_err = WIFI_MAC_CNT_RX_BTBLOCK_REG;
    stats->rx_freqhop_err = WIFI_MAC_CNT_HOPERR_REG;
    stats->rx_lastunmatch_err = WIFI_MAC_CNT_FULL2_REG;
    stats->rx_ack_int_cnt = WIFI_MAC_CNT_ACK_INT_REG;
    stats->rx_rts_int_cnt = WIFI_MAC_CNT_RTS_INT_REG;
    stats->brx_err_agc = WIFI_MAC_CNT_BRX_AGC_REG & 0x3ff;
    stats->brx_err = WIFI_MAC_CNT_BRX_ERR_REG & 0x3ff;
    stats->nrx_err = WIFI_MAC_REG_0318 & 0x3ff;
    stats->nrx_err_abort = WIFI_MAC_CNT_NRX_ABORT_REG & 0x3ff;
    stats->nrx_err_agcexit = WIFI_MAC_CNT_NRX_AGCEXIT_REG & 0x3ff;
    stats->nrx_err_bboff = WIFI_MAC_CNT_NRX_BBOFF_REG & 0x3ff;
    stats->nrx_err_fdm_wdg = WIFI_MAC_CNT_NRX_FDM_WDG_REG & 0x3ff;
    stats->nrx_err_restart = WIFI_MAC_CNT_NRX_RESTART_REG & 0x3ff;
    stats->nrx_err_serv = WIFI_MAC_CNT_NRX_SERV_REG & 0x3ff;
    stats->nrx_err_txover = WIFI_MAC_CNT_NRX_TXOVER_REG & 0x3ff;
    stats->nrx_err_unsupport = WIFI_MAC_CNT_NRX_UNSUPPORT_REG & 0x3ff;
    stats->nrx_htsig_err = WIFI_MAC_CNT_NRX_HTSIG_REG & 0x3ff;
    uint32_t heunsupport = WIFI_MAC_CNT_NRX_HEUNSUPPORT_REG;
    uint32_t hesiga_crc = WIFI_MAC_CNT_NRX_HESIGA_CRC_REG;

    stats->nrx_heunsupport = heunsupport & 0x3ff;
    stats->nrx_hesiga_crc = hesiga_crc & 0x3ff;
    stats->rxhung_statis = WIFI_MAC_HUNG_STAT_REG >> 24;
    stats->txhung_statis = (WIFI_MAC_HUNG_STAT_REG >> 16) & 0xff;
    stats->rxtxhung = WIFI_MAC_CNT_TXHUNG_REG;

    return ESP_OK;
}

void esp_test_clr_hw_statistics(void)
{
    WIFI_MAC_CTRL_REG |= WIFI_MAC_HW_STAT_CLR_M;
    WIFI_MAC_REG_0308 |= WIFI_MAC_REG_0308_CLR_M;
    WIFI_MAC_REG_0308 &= ~WIFI_MAC_REG_0308_CLR_M;
    WIFI_MAC_CTRL_REG &= ~WIFI_MAC_HW_STAT_CLR_M;
}

void dbg_read_rx_count(void)
{
    int32_t rx_mpdu = WIFI_MAC_CNT_RX_MPDU_REG;

    ets_printf("WDEVRX_FCS_ERR            :%d\nWDEVRX_ABORT              :%d\nWDEVRX_ABORT_FCS_PASS     :%d\n"
               "NRX_ERR_PWRDROP           :%d\nNRX_HESIGB_ERR            :%d\nWDEVRX_SAMEBM_ERRCNT      :%d\n"
               "WDEVRX_MPDU               :%d\nWDEVRX_END_CNT            :%d\nWDEVRX_DATASUC            :%d\n"
               "WDEVRX_CFO                :%d\nWDEVRX_SF                 :%d\nWDEVRX_OTHER_UCAST        :%d\n"
               "WDEVRX_BUF_FULLCNT        :%d\nWDEVRX_FIFO_OVFCNT        :%d\nWDEVRX_TKIP_ERRCNT        :%d\n"
               "WDEVRX_BTBLOCK_ERR        :%d\nWDEVRX_FREQHOP_ERR        :%d\nWDEVRX_LASTUNMATCH_ERR    :%d\n"
               "WDEVRX_ACK_INT_CNT        :%d\nWDEVRX_RTS_INT_CNT        :%d\n",
               WIFI_MAC_CNT_RX_FCS_REG & 0xffff, WIFI_MAC_CNT_RX_ABORT_REG & 0xffff,
               WIFI_MAC_CNT_RX_ABORT_REG >> 16, WIFI_MAC_CNT_NRX_PWRDROP_REG & 0x3ff,
               WIFI_MAC_CNT_NRX_HESIGB_REG & 0xffff, WIFI_MAC_CNT_SAMEBM_REG & 0xffff,
               WIFI_MAC_CNT_RX_MPDU_REG & 0xffff, WIFI_MAC_CNT_RX_END_REG & 0xffff, WIFI_MAC_CNT_RX_SUC_REG & 0xffff,
               (rx_mpdu >> 16) * 40, WIFI_MAC_CNT_RXSF_REG & 0xffff,
               WIFI_MAC_CNT_RX_OTH_REG & 0xffff, WIFI_MAC_CNT_FULL1_REG & 0xffff, WIFI_MAC_CNT_FIFOFULL_REG & 0xffff,
               WIFI_MAC_CNT_TKIPERR_REG & 0xffff, WIFI_MAC_CNT_RX_BTBLOCK_REG & 0xffff,
               WIFI_MAC_CNT_HOPERR_REG & 0xffff, WIFI_MAC_CNT_FULL2_REG & 0xffff,
               WIFI_MAC_CNT_ACK_INT_REG & 0xffff, WIFI_MAC_CNT_RTS_INT_REG & 0xffff);
    ets_printf("BRX_ERR_AGC               :%d\nBRX_ERR                   :%d\nNRX_ERR                   :%d\n"
               "NRX_ERR_ABORT             :%d\nNRX_ERR_AGCEXIT           :%d\nNRX_ERR_BBOFF             :%d\n"
               "NRX_ERR_FDM_WDG           :%d\nNRX_ERR_RESTART           :%d\nNRX_ERR_SERV              :%d\n"
               "NRX_ERR_TXOVER            :%d\nNRX_ERR_UNSUPPORT         :%d\nNRX_HTSIG_ERR             :%d\n"
               "NRX_HEUNSUPPORT           :%d\nNRX_HESIGA_CRC            :%d\n",
               WIFI_MAC_CNT_BRX_AGC_REG & 0x3ff, WIFI_MAC_CNT_BRX_ERR_REG & 0x3ff, WIFI_MAC_REG_0318 & 0x3ff,
               WIFI_MAC_CNT_NRX_ABORT_REG & 0x3ff, WIFI_MAC_CNT_NRX_AGCEXIT_REG & 0x3ff,
               WIFI_MAC_CNT_NRX_BBOFF_REG & 0x3ff, WIFI_MAC_CNT_NRX_FDM_WDG_REG & 0x3ff,
               WIFI_MAC_CNT_NRX_RESTART_REG & 0x3ff, WIFI_MAC_CNT_NRX_SERV_REG & 0x3ff,
               WIFI_MAC_CNT_NRX_TXOVER_REG & 0x3ff, WIFI_MAC_CNT_NRX_UNSUPPORT_REG & 0x3ff,
               WIFI_MAC_CNT_NRX_HTSIG_REG & 0x3ff, WIFI_MAC_CNT_NRX_HEUNSUPPORT_REG & 0x3ff,
               WIFI_MAC_CNT_NRX_HESIGA_CRC_REG & 0x3ff);
}

void dbg_clr_hw_count(void)
{
    esp_test_clr_hw_statistics();
}

void dbg_disable_report_cbf(bool disable)
{
    if (disable)
        WIFI_MAC_REG_0C78 &= ~WIFI_MAC_HE_BEAM_ENA_M;
    else
        WIFI_MAC_REG_0C78 |= WIFI_MAC_HE_BEAM_ENA_M;

    WIFI_LOGW(127, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "(cbf)WDEV_HE_BEAM_ENA:%d",
              (WIFI_MAC_REG_0C78 >> WIFI_MAC_HE_BEAM_ENA_S) & 1);
}

float esp_test_get_bfr_avgsnr(void)
{
    int raw_snr = WIFI_MAC_BFR_AVGSNR_REG & WIFI_MAC_BFR_AVGSNR_M;
    const char *prefix = raw_snr == 127 ? ">=" : "";
    float snr = (raw_snr + 88.0f) * 0.25f;

    WIFI_LOGW(128, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0),
              "Average SNR, addr:0x%8x, stream[0]:%s%0.2f dB(0x%02x)",
              &WIFI_MAC_BFR_AVGSNR_REG, prefix, snr, raw_snr);

    return snr;
}

uint32_t hal_get_dump_ctrl_frame_cfg(uint32_t ifidx)
{
    return WIFI_MAC_RX_FILTER_REG(ifidx) >> WIFI_MAC_RX_FILTER_CTRL_S;
}

void hal_set_dump_ctrl_frame_cfg(uint32_t ifidx, uint32_t config)
{
    WIFI_LOGW(129, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(14),
              "(test)cur WDEV_RXCTLDUMP_ENA:(0)0x%x, (1)0x%x, (2)0x%x, (3)0x%x",
              WIFI_MAC_RX_FILTER_REG(0) >> 16, WIFI_MAC_RX_FILTER_REG(1) >> 16,
              WIFI_MAC_RX_FILTER_REG(2) >> 16, WIFI_MAC_RX_FILTER_REG(3) >> 16);

    if (ifidx < 4) {
        WIFI_MAC_RX_FILTER_REG(ifidx) = (WIFI_MAC_RX_FILTER_REG(ifidx) & 0xffff) | config << 16;
    } else {
        WIFI_MAC_RX_FILTER_REG(0) = (WIFI_MAC_RX_FILTER_REG(0) & 0xffff) | config << 16;
        WIFI_MAC_RX_FILTER_REG(1) = (WIFI_MAC_RX_FILTER_REG(1) & 0xffff) | config << 16;
        WIFI_MAC_RX_FILTER_REG(2) = (WIFI_MAC_RX_FILTER_REG(2) & 0xffff) | config << 16;
        WIFI_MAC_RX_FILTER_REG(3) = (WIFI_MAC_RX_FILTER_REG(3) & 0xffff) | config << 16;
    }

    WIFI_LOGW(130, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(14),
              "(test)new WDEV_RXCTLDUMP_ENA:(0)0x%x, (1)0x%x, (2)0x%x, (3)0x%x",
              WIFI_MAC_RX_FILTER_REG(0) >> 16, WIFI_MAC_RX_FILTER_REG(1) >> 16,
              WIFI_MAC_RX_FILTER_REG(2) >> 16, WIFI_MAC_RX_FILTER_REG(3) >> 16);
}

void print_isr_regs(void)
{
    ets_printf("INT_ST_WDEV : 0x%8x\r\nINT_RAW_WDEV: 0x%8x\r\nINT_ENA_WDEV: 0x%8x\r\nINT1_ST_WDEV : 0x%8x\r\n"
               "INT1_RAW_WDEV: 0x%8x\r\nINT1_ENA_WDEV: 0x%8x\r\nINT_ST_WDEVPWR        : 0x%8x\r\n"
               "INT_RAW_WDEVPWR(using): 0x%8x\r\nINT_ENA_WDEVPWR       : 0x%8x\r\n",
               WIFI_MAC_INT_ST_REG, WIFI_MAC_REG_0C44, WIFI_MAC_INT_ENA_REG, WIFI_MAC_REG_0C34, WIFI_MAC_REG_0C30,
               WIFI_MAC_REG_0C2C, WIFI_PWR_INT_ST_REG, WIFI_PWR_INT_RAW_REG, WIFI_PWR_INT_ENA_REG);
}

static void dbg_dump_rx_frame(const struct ieee80211_qosframe_htc *wh, uint8_t type, uint8_t subtype,
                              int duration, uint16_t fc, int seq, const char *caller)
{
    struct he_bsr_control bsr;
    struct ieee80211_qos_control qos;
    int seqno;
    uint8_t tid;
    bool bit4;
    uint8_t ack_policy;
    uint8_t amsdu;
    uint8_t scaling_factor;
    uint8_t queue_size;

    seqno = seq >> 4;
    printf("(rx)frame: 0x%x, subtype:0x%x, duration:%d, retry:%d, seqno:%d, %02x:%02x:%02x:%02x:%02x:%02x, "
           "%02x:%02x:%02x:%02x:%02x:%02x, %02x:%02x:%02x:%02x:%02x:%02x\n",
           type, subtype, duration, (fc >> 11) & 1, seqno, wh->i_addr1[0], wh->i_addr1[1], wh->i_addr1[2],
           wh->i_addr1[3], wh->i_addr1[4], wh->i_addr1[5], wh->i_addr2[0], wh->i_addr2[1], wh->i_addr2[2],
           wh->i_addr2[3], wh->i_addr2[4], wh->i_addr2[5], wh->i_addr3[0], wh->i_addr3[1], wh->i_addr3[2],
           wh->i_addr3[3], wh->i_addr3[4], wh->i_addr3[5]);

    memcpy(&qos, wh->i_qos, sizeof(qos));
    tid = qos.tid;
    bit4 = qos.bit4;
    ack_policy = qos.ack_policy;
    amsdu = qos.amsdu_present;
    scaling_factor = qos.scaling_factor;
    queue_size = qos.queue_size;
    if (type == 2 && subtype == IEEE80211_FC0_SUBTYPE_QOS) {
        printf("(qos)tid:%d, seqno:%d, ack_policy:%d(%s), amsdu_present:%d, bit4:%d, (sf:%d, uv:%d)queue_size:%d\n",
               tid, seqno, ack_policy, qos.ack_policy == 1 ? "no ack" : "", amsdu, bit4, scaling_factor,
               queue_size, get_queue_size(scaling_factor, queue_size));
        if (fc & (IEEE80211_FC1_ORDER << 8)) {
            memcpy(&bsr, wh->i_htc, sizeof(bsr));
            if (bsr.vht_he == 3) {
                if (bsr.control_id == 3) {
                    printf("(htc)control_id:%d, aci_bitmap:%d, delta_tid:%d, aci_high:%d, scaling_factor:%d, "
                           "queue_size_high:%d, queue_size_all:%d\n",
                           bsr.control_id, bsr.aci_bitmap, bsr.delta_tid, bsr.aci_high, bsr.scaling_factor,
                           bsr.queue_size_high, bsr.queue_size_all);
                }
            }
        }
    }
    if (type == 2 && subtype == IEEE80211_FC0_SUBTYPE_QOS_NULL) {
        if (!qos.bit4)
            WIFI_LOGW(41, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(13), "ipencil %s %d\n", caller, 849);
        if (qos.ack_policy != 1)
            WIFI_LOGW(42, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(13), "ipencil %s %d\n", caller, 851);
    }
}

void dbg_dump_rx_ppdu(const struct esf_dma_desc *desc, const struct wdev_rx_ctrl *rx_ctrl)
{
    const struct ieee80211_qosframe_htc *wh =
        (const struct ieee80211_qosframe_htc *)((const uint8_t *)rx_ctrl + WDEV_RX_CTRL_LEN);
    uint16_t fc;
    int duration;
    int seq;
    uint8_t type;
    uint8_t subtype;
    uint8_t rate;

    printf("wDevCtrl.rx_head->length:%d\r\n", wDevCtrl.rx_base->length);
    for (int i = 0; i < wDevCtrl.rx_base->length; i++)
        printf("%02x ", wDevCtrl.rx_base->data[i]);
    putchar('\n');

    if (desc) {
        printf("(rx)link, size:%d, len:%d, sosf:%d, eof:%d, owner:%d, buf:%p, sizeof(rxctl):%d\n", desc->size,
               desc->length, desc->sosf, desc->eof, desc->owner, desc->buf, WDEV_RX_CTRL_LEN);
    }

    printf("(rx)cur_bb_format:%d(%s), rx_state:0x%x, rxend_state:0x%x, sig_mode:%d, sig_len(mpdu_len):%d, "
           "cur_single_mpdu:%d\n",
           rx_ctrl->cur_bb_format, rxformat2str(rx_ctrl->cur_bb_format), rx_ctrl->rx_state, rx_ctrl->rxend_state,
           rx_ctrl->sig_mode, rx_ctrl->sig_len, rx_ctrl->cur_single_mpdu);
    printf("(rx)rx_channel_estimate_len:%d, valid:%d\n", rx_ctrl->rx_channel_estimate_len,
           rx_ctrl->rx_channel_estimate_info_vld);
    printf("(rx)rssi:%d, rate:0x%x, cur_service:0x%x, sig_mode:%d, legacy_length:%d, rxmatch(%d, %d, %d, %d)\n",
           rx_ctrl->rssi, rx_ctrl->rate, rx_ctrl->cur_service, rx_ctrl->sig_mode, rx_ctrl->legacy_length,
           rx_ctrl->rxmatch0, rx_ctrl->rxmatch1, rx_ctrl->rxmatch2, rx_ctrl->rxmatch3);

    if (rx_ctrl->cur_bb_format == RX_BB_FORMAT_HE_SU || rx_ctrl->cur_bb_format == RX_BB_FORMAT_HE_ERSU) {
        const esp_wifi_su_siga1_t *siga1 = (const esp_wifi_su_siga1_t *)&rx_ctrl->he_siga1;
        const esp_wifi_su_siga2_t *siga2 = (const esp_wifi_su_siga2_t *)&rx_ctrl->he_siga2;

        printf("(rx)(siga1)format:%d, beam_change:%d, ul_dl:%d, he_mcs:%d, dcm:%d, bss_color:%d, rsvd:%d, "
               "spatial_reuse:%d, bw:%d, gi_and_he_ltf_size:%d, nsts_and_midamble_periodicity:%d, siga1:0x%lx\n",
               siga1->format, siga1->beam_change, siga1->ul_dl, siga1->he_mcs, siga1->dcm, siga1->bss_color,
               siga1->rsvd, siga1->spatial_reuse, siga1->bw, siga1->gi_and_he_ltf_size,
               siga1->nsts_and_midamble_periodicity, rx_ctrl->he_siga1);
        printf("(rx)(siga2)txop:0x%x, coding:%d, ldpc_extra_symbol_segment:%d, stbc:%d, beamformed:%d, "
               "pre_fec_padding_factor:%d, pe_disambiguity:%d, rsvd:%d, doppler:%d, siga2:0x%x\n",
               siga2->txop, siga2->coding, siga2->ldpc_extra_symbol_segment, siga2->stbc, siga2->beamformed,
               siga2->pre_fec_padding_factor, siga2->pe_disambiguity, siga2->rsvd, siga2->doppler,
               rx_ctrl->he_siga2);
    } else if (rx_ctrl->cur_bb_format == RX_BB_FORMAT_HE_TB) {
        const esp_wifi_tb_siga1_t *siga1 = (const esp_wifi_tb_siga1_t *)&rx_ctrl->he_siga1;
        const esp_wifi_tb_siga2_t *siga2 = (const esp_wifi_tb_siga2_t *)&rx_ctrl->he_siga2;

        printf("(rx)(siga1)format:%d, bss_color:%d, spatial_reuse1:%d, spatial_reuse2:%d, spatial_reuse3:%d, "
               "spatial_reuse4:%d, rsvd:%d, bw:%d, siga1:0x%lx\n",
               siga1->format, siga1->bss_color, siga1->spatial_reuse1, siga1->spatial_reuse2, siga1->spatial_reuse3,
               siga1->spatial_reuse4, siga1->rsvd, siga1->bw, rx_ctrl->he_siga1);
        printf("(rx)(siga2)txop:0x%x, sig2_rsvd:0x%x, siga2:0x%x\n", siga2->txop, siga2->siga2_rsvd,
               rx_ctrl->he_siga2);
    } else if (rx_ctrl->cur_bb_format == RX_BB_FORMAT_HE_MU) {
        const esp_wifi_mu_siga1_t *siga1 = (const esp_wifi_mu_siga1_t *)&rx_ctrl->he_siga1;
        const esp_wifi_mu_siga2_t *siga2 = (const esp_wifi_mu_siga2_t *)&rx_ctrl->he_siga2;
        uint32_t nltf;

        printf("(mu)(siga1)ul_dl:%d, sigb_mcs:%d, sigb_dcm:%d, bss_color:%d, spatial_reuse:%d, bw:%d, "
               "sigb_compression:%d, %s:%d, gi_and_he_ltf_size:%d, doppler:%d, siga1:0x%lx\n",
               siga1->ul_dl, siga1->sigb_mcs, siga1->sigb_dcm, siga1->bss_color, siga1->spatial_reuse, siga1->bw,
               siga1->sigb_compression, siga1->sigb_compression ? "(mimo)num_mumimo_users" : "num_sigb_syms",
               siga1->sigb_sym_num_or_mu_mimo_users + 1, siga1->gi_and_he_ltf_size, siga1->doppler,
               *(const uint32_t *)siga1);
        nltf = siga2->nltf_and_midamble_periodicity;
        printf("(mu)(siga2)txop:0x%x, rsvd:0x%x, nsts_and_midamble_periodicity:%d(%d he-ltf symbols), "
               "ldpc_extra_symbol_segment:%d, stbc:%d, pre_fec_padding_factor:%d, pe_disambiguation:%d, "
               "siga2:0x%x\n",
               siga2->txop, siga2->rsvd, nltf, nltf ? nltf * 2 : 1, siga2->ldpc_extra_symbol_segment, siga2->stbc,
               siga2->pre_fec_padding_factor, siga2->pe_disambiguation, rx_ctrl->he_siga2);
        printf("(mu)sigb_len:%d, 0x%x, 0x%x, 0x%x, 0x%x, 0x%x, 0x%x, 0x%x, 0x%x, 0x%x\n", rx_ctrl->he_sigb_len,
               rx_ctrl->he_sigb0, rx_ctrl->he_sigb1, rx_ctrl->he_sigb2, rx_ctrl->he_sigb3, rx_ctrl->he_sigb4,
               rx_ctrl->he_sigb5, rx_ctrl->he_sigb6, rx_ctrl->he_sigb7, rx_ctrl->byte72);
    } else if (rx_ctrl->cur_bb_format == RX_BB_FORMAT_HT) {
        const esp_wifi_htsig_t *htsig = (const esp_wifi_htsig_t *)&rx_ctrl->he_siga1;

        printf("(rx)(ht)MCS         :%d\nCWB                      :%d\nHT_length                :%d\n"
               "Smoothing                :%d\nNot_Sounding             :%d\nAggregation              :%d\n"
               "STBC                     :%d\nFEC_CODING               :%d\nSGI                      :%d\n",
               htsig->mcs, htsig->cbw, htsig->ht_length, htsig->smoothing, htsig->not_sounding, htsig->aggregation,
               htsig->stbc, htsig->fec_coding, htsig->sgi);
    }

    printf("(rx)rxend_state:0x%x, is_group:%d, timestamp:0x%x, noise_floor:%d, sig_len:%d, dump_len:%d, "
           "rx_state:0x%x\n",
           rx_ctrl->rxend_state, rx_ctrl->is_group, rx_ctrl->timestamp, rx_ctrl->noise_floor, rx_ctrl->sig_len,
           rx_ctrl->dump_len, rx_ctrl->rx_state);

    type = (wh->i_fc[0] & IEEE80211_FC0_TYPE_MASK) >> 2;
    subtype = wh->i_fc[0] & IEEE80211_FC0_SUBTYPE_MASK;
    seq = wh->i_seq[0] | wh->i_seq[1] << 8;
    duration = wh->i_dur[0] | wh->i_dur[1] << 8;
    fc = wh->i_fc[1] << 8 | wh->i_fc[0];

    if (type == 1) {
        if (subtype == IEEE80211_FC0_SUBTYPE_ACK) {
            printf("(rx)frame: Ack, type:0x%x, subtype:0x%x, %02x:%02x:%02x:%02x:%02x:%02x\n", type, subtype,
                   wh->i_addr1[0], wh->i_addr1[1], wh->i_addr1[2], wh->i_addr1[3], wh->i_addr1[4], wh->i_addr1[5]);
        } else if (subtype == IEEE80211_FC0_SUBTYPE_BA) {
            printf("(rx)frame: BlockAck, type:0x%x, subtype:0x%x, %02x:%02x:%02x:%02x:%02x:%02x, "
                   "%02x:%02x:%02x:%02x:%02x:%02x\n",
                   type, subtype, wh->i_addr1[0], wh->i_addr1[1], wh->i_addr1[2], wh->i_addr1[3], wh->i_addr1[4],
                   wh->i_addr1[5], wh->i_addr2[0], wh->i_addr2[1], wh->i_addr2[2], wh->i_addr2[3], wh->i_addr2[4],
                   wh->i_addr2[5]);
            dbg_dump_rx_ba(desc, rx_ctrl);
        } else if (subtype == IEEE80211_FC0_SUBTYPE_CTS) {
            const char *rate = lratecoding2str(rx_ctrl->rate);
            int8_t txtime = get_immediate_response_txtime(rx_ctrl->rate);

            printf("(rx)frame: CTS, %s(%d us), duration:%d, txRTS:%d us, type:0x%x, subtype:0x%x, "
                   "%02x:%02x:%02x:%02x:%02x:%02x\n",
                   rate, txtime, duration, txtime + duration + 16, type, subtype, wh->i_addr1[0], wh->i_addr1[1],
                   wh->i_addr1[2], wh->i_addr1[3], wh->i_addr1[4], wh->i_addr1[5]);
        } else if (subtype == IEEE80211_FC0_SUBTYPE_RTS) {
            const char *rate = lratecoding2str(rx_ctrl->rate);
            int8_t txtime = get_immediate_response_txtime(rx_ctrl->rate);

            printf("(rx)frame: RTS, %s(%d us), duration:%d, type:0x%x, subtype:0x%x, %02x:%02x:%02x:%02x:%02x:%02x, "
                   "%02x:%02x:%02x:%02x:%02x:%02x\n",
                   rate, txtime, duration, type, subtype, wh->i_addr1[0], wh->i_addr1[1], wh->i_addr1[2],
                   wh->i_addr1[3], wh->i_addr1[4], wh->i_addr1[5], wh->i_addr2[0], wh->i_addr2[1], wh->i_addr2[2],
                   wh->i_addr2[3], wh->i_addr2[4], wh->i_addr2[5]);
        }
        rate = (rx_ctrl->header_word >> 8) & 31;
        if (rate < 9 || rate > 11)
            WIFI_IPENCIL(40, 820);
        return;
    }

    dbg_dump_rx_frame(wh, type, subtype, duration, fc, seq, __func__);
}
