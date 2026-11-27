#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "esp_private/esp_wifi_he_types_private.h"
#include "esp_wifi.h"
#include "esp_wifi_he_types.h"

#include "ieee80211.h"
#include "pp_api.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"
#include "wifi_osi.h"

/* The failure statistics of one AC, one block per failed step. */
struct esp_test_tx_fail_statistics_ac {
    esp_test_tx_fail_statistics_t *state[TEST_TX_FAIL_MAX];
};

extern uint8_t esp_test_tx_statistics_aci_bitmap;
extern esp_test_tx_statistics_t *esp_test_tx_statistics[ESP_WIFI_ACI_MAX];
extern esp_test_tx_tb_statistics_t *esp_test_tx_tb_statistics[ESP_WIFI_ACI_MAX];
extern struct esp_test_tx_fail_statistics_ac esp_test_tx_fail_statistics[ESP_WIFI_ACI_MAX];

struct lmac_txq *GetAccess(uint8_t queue);
bool is_use_muedca(uint8_t ac);
int hal_mac_get_txq_complete(struct lmac_txq *txq, uint8_t queue, struct hal_txq_complete *result,
                             struct hal_txq_end *end);
int esp_test_tx_process_complete(esp_wifi_aci_t aci, const struct test_txq_result *res, const struct hal_txq_end *end);
int test_tx_succ_statistics(bool succ, esp_wifi_aci_t aci, esp_test_tx_statistics_t *st, const struct hal_txq_end *end);

WIFI_IRAM_SECTION(5) int esp_test_tx_process_txq_state(uint32_t arg, const uint32_t *state)
{
    struct hal_txq_end end = { 0 };
    struct hal_txq_complete result = { 0 };
    uint32_t queue;

    for (uint32_t pending = *state & 15; pending; pending &= ~(1u << queue)) {
        queue = __builtin_ctz(pending);

        GetAccess((uint8_t)queue)->bit2 = 1;
        hal_mac_get_txq_complete(GetAccess((uint8_t)queue), queue, &result, &end);
        GetAccess((uint8_t)queue)->bit2 = 0;
        esp_test_tx_process_complete(queue, (const struct test_txq_result *)&result, &end);
    }
    return 0;
}

int esp_test_tx_enab_statistics(esp_wifi_aci_t aci)
{
    esp_test_tx_statistics_t *stats;
    struct ieee80211_frame *wh;
    struct esf_buf *eb;
    uint32_t bitmap;
    int64_t now;

    if (!esp_test_tx_statistics[aci])
        return 0;

    eb = GetAccess(aci)->eb;
    if (eb->bit13)
        wh = (struct ieee80211_frame *)((uint8_t *)eb->desc->buf + 8);
    else
        wh = (struct ieee80211_frame *)eb->desc->buf;

    stats = esp_test_tx_statistics[aci];
    stats->tx_enable++;
    now = g_osi_funcs_p->_esp_timer_get_time();
    if (!(wh->i_fc[1] & IEEE80211_FC1_RETRY))
        stats->tx_seqno_time = now;
    stats->tx_start_time = now;

    if (eb->txinfo->format != PP_TXINFO_FORMAT_HE_TB)
        return 0;

    bitmap = wifi_he_get_hetb_tid_bitmap();
    if (!(bitmap >> eb->txinfo->tid & 1))
        return 0;

    if (is_use_muedca(aci)) {
        stats->tx_muedca_enable++;
        if (!stats->tx_muedca_time) {
            stats->tx_muedca_time = now;
            stats->muedca_times++;
        }
    } else if (stats->tx_muedca_time) {
        int time = g_osi_funcs_p->_esp_timer_get_time() - stats->tx_muedca_time;

        stats->tx_max_muedca_time = stats->tx_max_muedca_time < time ? time : stats->tx_max_muedca_time;
        stats->tx_min_muedca_time = stats->tx_min_muedca_time && stats->tx_min_muedca_time < time ?
                                    stats->tx_min_muedca_time : time;
        stats->tx_tot_muedca_time += time;
        stats->tx_muedca_time = 0;
    }

    return 0;
}

WIFI_IRAM_SECTION(6) void esp_test_tx_tb_complete(esp_wifi_aci_t aci, const struct test_txq_result *result,
                                               const struct hal_txq_end *end)
{
    esp_test_tx_statistics_t *stats = esp_test_tx_statistics[aci];
    esp_test_tx_tb_statistics_t *tb;
    uint8_t count;

    if (!stats)
        return;

    tb = esp_test_tx_tb_statistics[aci];
    stats->tb_last += end->last_tb;
    count = end->tb_sent;
    if (result->state)
        count += end->last_tb ? end->tb_sent_last : 0;

    tb->complete_tb_tot_count += count;
    tb->complete_tb_pack_sent = tb->complete_tb_pack_sent < count ? count : tb->complete_tb_pack_sent;

    switch (result->state) {
    case TEST_TX_SUCCESS:
        if (end->last_tb)
            tb->complete_suc_tb++;
        tb->complete_tb_suc_count += count;
        break;
    case TEST_TX_WAIT_ACK:
        if (end->last_tb)
            tb->complete_ack_tb++;
        tb->complete_tb_ack_count += count;
        break;
    case TEST_TX_FAIL_DATA:
        if (end->last_tb)
            tb->complete_err_tb++;
        tb->complete_tb_err_count += count;
        break;
    }
}

static inline bool test_tx_statistics_enabled(esp_wifi_aci_t aci)
{
    uint32_t bitmap = esp_test_tx_statistics_aci_bitmap;

    return (bitmap >> aci) & 1;
}

void esp_test_disable_tx_statistics(esp_wifi_aci_t aci)
{
    if (!test_tx_statistics_enabled(aci))
        return;

    if (esp_test_tx_statistics[aci]) {
        g_osi_funcs_p->_free(esp_test_tx_statistics[aci]);
        esp_test_tx_statistics[aci] = NULL;
    }

    if (esp_test_tx_tb_statistics[aci]) {
        g_osi_funcs_p->_free(esp_test_tx_tb_statistics[aci]);
        esp_test_tx_tb_statistics[aci] = NULL;
    }

    if (esp_test_tx_fail_statistics[aci].state[0]) {
        g_osi_funcs_p->_free(esp_test_tx_fail_statistics[aci].state[0]);
        esp_test_tx_fail_statistics[aci].state[0] = NULL;
    }

    esp_test_tx_statistics_aci_bitmap &= ~BIT(aci);
}

esp_err_t esp_test_enable_tx_statistics(esp_wifi_aci_t aci)
{
    if (aci > ESP_WIFI_ACI_BK) {
        WIFI_LOGW(2, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(10), "(statis)invalid aci:%d", aci);
        return ESP_ERR_INVALID_ARG;
    }

    if (test_tx_statistics_enabled(aci))
        return ESP_OK;

    esp_test_tx_statistics[aci] = g_osi_funcs_p->_wifi_zalloc(sizeof(esp_test_tx_statistics_t));
    if (!esp_test_tx_statistics[aci])
        return ESP_ERR_NO_MEM;

    esp_test_tx_tb_statistics[aci] = g_osi_funcs_p->_wifi_zalloc(sizeof(esp_test_tx_tb_statistics_t));
    if (!esp_test_tx_tb_statistics[aci]) {
        esp_test_disable_tx_statistics(aci);
        return ESP_ERR_NO_MEM;
    }

    esp_test_tx_fail_statistics[aci].state[0] =
        g_osi_funcs_p->_wifi_zalloc(TEST_TX_FAIL_MAX * sizeof(esp_test_tx_fail_statistics_t));
    if (!esp_test_tx_fail_statistics[aci].state[0]) {
        esp_test_disable_tx_statistics(aci);
        return ESP_ERR_NO_MEM;
    }

    for (int i = 1; i < TEST_TX_FAIL_MAX; i++)
        esp_test_tx_fail_statistics[aci].state[i] = esp_test_tx_fail_statistics[aci].state[0] + i;

    esp_test_tx_statistics_aci_bitmap |= 1u << aci;

    return ESP_OK;
}

esp_err_t esp_test_clr_tx_statistics(esp_wifi_aci_t aci)
{
    if (!test_tx_statistics_enabled(aci))
        return ESP_FAIL;

    memset(esp_test_tx_statistics[aci], 0, sizeof(esp_test_tx_statistics_t));
    memset(esp_test_tx_fail_statistics[aci].state[0], 0, TEST_TX_FAIL_MAX * sizeof(esp_test_tx_fail_statistics_t));

    return ESP_OK;
}

esp_err_t esp_test_get_tx_statistics(esp_wifi_aci_t aci, esp_test_tx_statistics_t *tx_stats,
                                     esp_test_tx_fail_statistics_t *tx_fail)
{
    if (!test_tx_statistics_enabled(aci))
        return ESP_FAIL;

    if (tx_stats)
        memcpy(tx_stats, esp_test_tx_statistics[aci], sizeof(*tx_stats));

    if (tx_fail)
        memcpy(tx_fail, esp_test_tx_fail_statistics[aci].state[0],
               TEST_TX_FAIL_MAX * sizeof(esp_test_tx_fail_statistics_t));

    return ESP_OK;
}

esp_err_t esp_test_clr_tx_tb_statistics(esp_wifi_aci_t aci)
{
    if (!test_tx_statistics_enabled(aci))
        return ESP_FAIL;

    memset(esp_test_tx_tb_statistics[aci], 0, sizeof(esp_test_tx_tb_statistics_t));

    return ESP_OK;
}

esp_err_t esp_test_get_tx_tb_statistics(esp_wifi_aci_t aci, esp_test_tx_tb_statistics_t *tb_stats)
{
    if (!test_tx_statistics_enabled(aci))
        return ESP_FAIL;

    if (tb_stats)
        memcpy(tb_stats, esp_test_tx_tb_statistics[aci], sizeof(*tb_stats));

    return ESP_OK;
}

int test_tx_fail_statistics(const struct test_txq_result *result, esp_test_tx_fail_statistics_t *fail)
{
    uint32_t match = result->match;

    switch (result->error) {
    case 0x00:
        fail->match[match][TEST_TX_FAIL_ERROR_H00]++;
        break;
    case 0x53:
        fail->match[match][TEST_TX_FAIL_ERROR_H53]++;
        break;
    case 0x63:
        fail->match[match][TEST_TX_FAIL_ERROR_H63]++;
        break;
    case 0x75:
        fail->match[match][TEST_TX_FAIL_ERROR_H75]++;
        break;
    case 0x41:
        fail->match[match][TEST_TX_FAIL_ERROR_H41]++;
        break;
    case 0x42:
        fail->match[match][TEST_TX_FAIL_ERROR_H42]++;
        break;
    case 0x47:
        fail->match[match][TEST_TX_FAIL_ERROR_H47]++;
        break;
    case 0x80:
        fail->match[match][TEST_TX_FAIL_ERROR_H80]++;
        break;
    case 0x5a:
        fail->match[match][TEST_TX_FAIL_ERROR_H5A]++;
        break;
    default:
        fail->match[match][TEST_TX_FAIL_ERROR_HXX]++;
        break;
    }

    return 0;
}

WIFI_IRAM_SECTION(3) int test_tx_succ_statistics(bool success, esp_wifi_aci_t aci, esp_test_tx_statistics_t *stats,
                                                 const struct hal_txq_end *end)
{
    union esf_buf_head *head;
    struct esf_dma_desc *desc;
    struct esf_tx_info *txinfo;
    struct lmac_txq *txq;
    struct esf_buf *eb;
    uint8_t received = 0;
    uint8_t mcs;
    uint8_t i;
    int count;

    txq = GetAccess(aci);
    if (!txq)
        return 0;

    eb = txq->eb;
    if (!eb)
        return 0;

    txinfo = eb->txinfo;
    mcs = txinfo->rate - WIFI_PHY_RATE_MCS0_LGI;
    if (mcs >= 20) {
        stats->rx_ack++;
        stats->tx_succ++;
        return 0;
    }

    desc = eb->desc;
    head = desc->buf;
    if (end->tb_times) {
        received = end->tb_times;
        if (!success)
            received -= end->last_tb;
        stats->tb_rx_ba += received;
        if (end->ack) {
            stats->tx_succ++;
            return 0;
        }
    } else {
        if (head->single || !(txinfo->flags & PP_TXINFO_FLAG_BIT19)) {
            stats->rx_ack++;
            stats->tx_succ++;
            return 0;
        }

        stats->rx_ba++;
    }

    if (!success && !received)
        return 0;

    struct hal_mac_tx_blockack ba = { 0 };

    hal_mac_tx_get_blockack(aci, &ba);
    count = 0;
    for (i = 0; i != eb->ampdu_count; i++) {
        uint8_t offset = desc->buf->seqno - ba.ssn;

        if (offset < 64) {
            if (offset < 32) {
                if (ba.bitmap1 >> offset & 1)
                    count++;
            } else {
                if (ba.bitmap0 >> (offset - 32) & 1)
                    count++;
            }
        }
        desc = desc->next;
    }

    stats->rx_max_bitmap = stats->rx_max_bitmap < count ? count : stats->rx_max_bitmap;
    stats->rx_min_bitmap = !stats->rx_min_bitmap ? count :
                           stats->rx_min_bitmap < count ? stats->rx_min_bitmap : count;
    stats->rx_tot_bitmap += count;
    stats->tx_succ += count;

    return 0;
}

WIFI_IRAM_SECTION(4) int esp_test_tx_process_complete(esp_wifi_aci_t aci, const struct test_txq_result *result,
                                                   const struct hal_txq_end *end)
{
    esp_test_tx_statistics_t *stats = esp_test_tx_statistics[aci];
    esp_test_tx_fail_statistics_t *fail;
    uint32_t now;
    uint32_t rtt;

    if (!stats)
        return 0;

    fail = esp_test_tx_fail_statistics[aci].state[result->state];
    now = g_osi_funcs_p->_esp_timer_get_time();
    rtt = now - stats->tx_start_time;
    stats->tx_tot_rtt += rtt;
    stats->tx_max_rtt = stats->tx_max_rtt < rtt ? rtt : stats->tx_max_rtt;
    stats->tx_min_rtt = stats->tx_min_rtt && stats->tx_min_rtt < rtt ? stats->tx_min_rtt : rtt;
    if (aci < ESP_WIFI_ACI_MAX) {
        rtt = now - stats->tx_seqno_time;
        stats->tx_seq_max_rtt = stats->tx_seq_max_rtt < rtt ? rtt : stats->tx_seq_max_rtt;
        stats->tx_seq_min_rtt = stats->tx_seq_min_rtt && stats->tx_seq_min_rtt < rtt ? stats->tx_seq_min_rtt : rtt;
    }

    stats->tx_complete++;
    stats->tb_times += end->tb_times;
    fail->count++;
    if (!result->state) {
        test_tx_succ_statistics(true, aci, stats, end);
        return 0;
    }

    if (end->tb_sent)
        test_tx_succ_statistics(false, aci, stats, end);
    test_tx_fail_statistics(result, fail);
    if (result->error == 0xa0)
        stats->tx_error_a0++;

    return 0;
}

WIFI_IRAM_SECTION(7) void esp_test_tx_count_retry(esp_wifi_aci_t aci, bool tb, uint32_t count)
{
    esp_test_tx_statistics_t *stats = esp_test_tx_statistics[aci];

    if (!stats)
        return;

    if (tb)
        stats->retry_tb += count;
    else
        stats->retry_edca += count;
}

WIFI_IRAM_SECTION(8) void esp_test_tx_count_collision(esp_wifi_aci_t aci)
{
    if (esp_test_tx_statistics[aci])
        esp_test_tx_statistics[aci]->collision++;
}

WIFI_IRAM_SECTION(9) void esp_test_tx_count_timeout(esp_wifi_aci_t aci)
{
    if (esp_test_tx_statistics[aci])
        esp_test_tx_statistics[aci]->timeout++;
}

esp_err_t hal_enable_tx_statistics(esp_wifi_aci_t aci, bool enable)
{
    esp_err_t ret;

    if (enable) {
        ret = esp_test_enable_tx_statistics(aci);
        if (ret)
            esp_test_disable_tx_statistics(aci);
    } else {
        esp_test_disable_tx_statistics(aci);
        ret = ESP_OK;
    }

    return ret;
}
