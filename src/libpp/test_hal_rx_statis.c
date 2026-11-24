#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "esp_wifi_api.h"
#include "esp_wifi_he_types.h"
#include "ieee80211.h"
#include "pp_api.h"
#include "pp_types.h"
#include "wdev_types.h"
#include "wifi_log.h"
#include "wifi_osi.h"

/* The values of cur_bb_format in the receive control header, as
 * rxformat2str() names them. */
enum rx_bb_format {
    RX_BB_FORMAT_11B,
    RX_BB_FORMAT_11G,
    RX_BB_FORMAT_HT,
    RX_BB_FORMAT_VHT,
    RX_BB_FORMAT_HE_SU,
    RX_BB_FORMAT_HE_MU,
    RX_BB_FORMAT_HE_ERSU,
    RX_BB_FORMAT_HE_TB,
};

/* The rx_state values that esp_test_rx_error_occurs_t counts. */
#define RX_STATE_SAME_BITMAP 0xc6
#define RX_STATE_TKIP_ERROR 0xf5

/* Statistics of TID 0 and TID 7. */
extern esp_test_rx_statistics_t *esp_test_rx_statistics[2];
extern esp_test_rx_error_occurs_t *esp_test_rx_error_occurs;

int esp_test_enable_rx_mu_statistics(void);
void esp_test_disable_rx_mu_statistics(void);

static inline const struct ieee80211_frame *rx_frame(const struct wdev_rx_ctrl *rx_ctrl)
{
    return (const struct ieee80211_frame *)(rx_ctrl + 1);
}

int test_rx_process_complete_noeb(const struct wdev_rx_ctrl *rx_ctrl, uint32_t idx, uint32_t nblks)
{
    switch (rx_ctrl->cur_bb_format) {
    case RX_BB_FORMAT_11B:
    case RX_BB_FORMAT_11G:
        esp_test_rx_statistics[idx]->legacy_noeb += nblks;
        break;
    case RX_BB_FORMAT_HT:
        esp_test_rx_statistics[idx]->ht_noeb += nblks;
        break;
    case RX_BB_FORMAT_HE_SU:
        esp_test_rx_statistics[idx]->su_noeb += nblks;
        break;
    case RX_BB_FORMAT_HE_ERSU:
        esp_test_rx_statistics[idx]->ersu_noeb += nblks;
        break;
    case RX_BB_FORMAT_HE_MU:
        esp_test_rx_statistics[idx]->mu_noeb += nblks;
        break;
    case RX_BB_FORMAT_HE_TB:
        WIFI_LOGW(2, WIFI_LOG_MODULE_PP, WIFI_LOG_SUBMODULE(21), "(rx)unexpected cur_bb_format:%d",
                  RX_BB_FORMAT_HE_TB);
        break;
    default:
        break;
    }

    return 0;
}

int test_rx_process_complete_retry(const struct wdev_rx_ctrl *rx_ctrl, uint32_t idx, uint32_t retry, uint32_t frag)
{
    esp_test_rx_statistics_t *stats;

    if (!esp_test_rx_statistics[0])
        return 0;

    switch (rx_ctrl->cur_bb_format) {
    case RX_BB_FORMAT_11B:
    case RX_BB_FORMAT_11G:
        esp_test_rx_statistics[idx]->legacy++;
        break;
    case RX_BB_FORMAT_HT:
        stats = esp_test_rx_statistics[idx];
        stats->ht++;
        stats->ht_retry += retry;
        break;
    case RX_BB_FORMAT_HE_SU:
        stats = esp_test_rx_statistics[idx];
        stats->su++;
        stats->su_stbc += ((const esp_wifi_su_siga2_t *)&rx_ctrl->he_siga2)->stbc;
        stats->su_txbf += ((const esp_wifi_su_siga2_t *)&rx_ctrl->he_siga2)->beamformed;
        stats->su_retry += retry;
        break;
    case RX_BB_FORMAT_HE_ERSU:
        stats = esp_test_rx_statistics[idx];
        stats->ersu++;
        stats->ersu_dcm += ((const esp_wifi_su_siga1_t *)&rx_ctrl->he_siga1)->dcm;
        break;
    case RX_BB_FORMAT_HE_MU:
        stats = esp_test_rx_statistics[idx];
        stats->mu++;
        stats->mu_stbc += ((const esp_wifi_mu_siga2_t *)&rx_ctrl->he_siga2)->stbc;
        if (((const esp_wifi_mu_siga1_t *)&rx_ctrl->he_siga1)->sigb_compression)
            stats->mu_mimo++;
        else
            stats->mu_ofdma++;
        stats->mu_retry += retry;
        break;
    case RX_BB_FORMAT_HE_TB:
        WIFI_LOGW(3, WIFI_LOG_MODULE_PP, WIFI_LOG_SUBMODULE(21), "(rx)unexpected cur_bb_format:%d",
                  RX_BB_FORMAT_HE_TB);
        break;
    default:
        break;
    }

    return 0;
}

int esp_test_rx_process_complete(struct esf_dma_desc *desc, uint32_t tid, uint32_t arg2, int nblks, bool noeb)
{
    const struct wdev_rx_ctrl *rx_ctrl;
    const struct ieee80211_frame *wh;

    if (!esp_test_rx_statistics[0] || tid != 0)
        return 0;

    rx_ctrl = desc->rx_ctrl;
    wh = rx_frame(rx_ctrl);
    if ((wh->i_fc[0] & IEEE80211_FC0_TYPE_MASK) != IEEE80211_FC0_TYPE_DATA)
        return 0;

    if (noeb)
        return test_rx_process_complete_noeb(rx_ctrl, 0, nblks);

    test_rx_process_complete_retry(rx_ctrl, 0, (wh->i_fc[1] & IEEE80211_FC1_RETRY) >> 3,
                                   (wh->i_fc[1] & IEEE80211_FC1_MORE_FRAG) >> 2);
    for (uint8_t i = 1; i < nblks; i++) {
        desc = desc->next;
        if (desc) {
            wh = rx_frame(desc->rx_ctrl);
            if ((wh->i_fc[0] & IEEE80211_FC0_TYPE_MASK) == IEEE80211_FC0_TYPE_DATA) {
                if ((wh->i_fc[0] & IEEE80211_FC0_SUBTYPE_MASK) == IEEE80211_FC0_SUBTYPE_QOS)
                    test_rx_process_complete_retry(rx_ctrl, 0, (wh->i_fc[1] & IEEE80211_FC1_RETRY) >> 3,
                                                   (wh->i_fc[1] & IEEE80211_FC1_MORE_FRAG) >> 2);
            }
        } else {
            WIFI_LOGW(4, WIFI_LOG_MODULE_PP, WIFI_LOG_SUBMODULE(6), "(links)unexpected, i:%d, nblks:%d", i, nblks);
        }
    }

    return 0;
}

int esp_test_clr_rx_statistics(uint32_t tid)
{
    if (!esp_test_rx_statistics[0])
        return 0;

    if (tid > 7) {
        memset(esp_test_rx_statistics[0], 0, sizeof(esp_test_rx_statistics_t));
        memset(esp_test_rx_statistics[1], 0, sizeof(esp_test_rx_statistics_t));
    } else {
        if (tid != 0 && tid != 7) {
            WIFI_LOGW(5, WIFI_LOG_MODULE_PP, WIFI_LOG_SUBMODULE(14), "(statis)invalid tid:%d, only accept 0, 7 or 8",
                      tid);
            return -1;
        }
        memset(esp_test_rx_statistics[tid != 0], 0, sizeof(esp_test_rx_statistics_t));
    }

    return 0;
}

int esp_test_get_rx_statistics(uint32_t tid, esp_test_rx_statistics_t *rx_stats)
{
    if (!rx_stats)
        return -1;

    if (!esp_test_rx_statistics[0])
        return -1;

    if (tid == 0)
        memcpy(rx_stats, esp_test_rx_statistics[0], sizeof(*rx_stats));
    else if (tid == 7)
        memcpy(rx_stats, esp_test_rx_statistics[1], sizeof(*rx_stats));
    else
        WIFI_LOGW(6, WIFI_LOG_MODULE_PP, WIFI_LOG_SUBMODULE(14),
                  "(test)invalid tid:%d(only accepts 0 and 7), rx_stats:%p", tid, rx_stats);

    return 0;
}

void test_free_rx_statistics(void)
{
    if (!esp_test_rx_statistics[0])
        return;

    g_osi_funcs_p->_free(esp_test_rx_statistics[0]);
    esp_test_rx_statistics[0] = NULL;
    if (esp_test_rx_statistics[1]) {
        g_osi_funcs_p->_free(esp_test_rx_statistics[1]);
        esp_test_rx_statistics[1] = NULL;
    }
}

int esp_test_set_rx_error_occurs(const struct esf_dma_desc *desc)
{
    esp_test_rx_error_occurs_t *occurs = esp_test_rx_error_occurs;
    uint8_t rx_state;

    if (!occurs)
        return 0;

    rx_state = desc->rx_ctrl->rx_state;
    if (!rx_state)
        return 0;

    occurs->tot++;
    if (rx_state == RX_STATE_SAME_BITMAP)
        occurs->occurs[0]++;
    else if (rx_state == RX_STATE_TKIP_ERROR)
        occurs->occurs[1]++;

    return 0;
}

int esp_test_get_rx_error_occurs(esp_test_rx_error_occurs_t *err_occurs)
{
    if (!esp_test_rx_error_occurs)
        return -1;

    memcpy(err_occurs, esp_test_rx_error_occurs, sizeof(*err_occurs));

    return 0;
}

int esp_test_clr_rx_error_occurs(void)
{
    if (!esp_test_rx_error_occurs)
        return -1;

    memset(esp_test_rx_error_occurs, 0, sizeof(*esp_test_rx_error_occurs));

    return 0;
}

void esp_test_disable_rx_statistics(void)
{
    if (esp_test_rx_error_occurs) {
        g_osi_funcs_p->_free(esp_test_rx_error_occurs);
        esp_test_rx_error_occurs = NULL;
    }

    test_free_rx_statistics();
}

int esp_test_enable_rx_statistics(void)
{
    esp_test_rx_error_occurs = g_osi_funcs_p->_zalloc_internal(sizeof(esp_test_rx_error_occurs_t));
    if (!esp_test_rx_error_occurs)
        return ESP_ERR_NO_MEM;

    for (int i = 0; i < 2; i++) {
        esp_test_rx_statistics_t *stats = g_osi_funcs_p->_zalloc_internal(sizeof(*stats));

        if (!stats)
            return ESP_ERR_NO_MEM;
        esp_test_rx_statistics[i] = stats;
    }

    return 0;
}

int hal_enable_rx_statistics(bool enable, bool mu_enable)
{
    int ret;

    if (enable) {
        ret = esp_test_enable_rx_statistics();
    } else {
        esp_test_disable_rx_statistics();
        ret = 0;
    }

    if (mu_enable)
        ret = esp_test_enable_rx_mu_statistics();
    else
        esp_test_disable_rx_mu_statistics();

    if (ret) {
        esp_test_disable_rx_statistics();
        esp_test_disable_rx_mu_statistics();
    }

    return 0;
}
