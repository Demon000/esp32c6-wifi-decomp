#include <stdint.h>
#include <string.h>

#include "esp_private/esp_wifi_he_types_private.h"
#include "esp_wifi.h"
#include "esp_wifi_he_types.h"

#include "pp_api.h"
#include "wdev_types.h"
#include "wifi_log.h"
#include "wifi_osi.h"

#define RX_BB_FORMAT_HE_MU 5

extern esp_test_rx_mu_statistics_t *esp_test_rx_mu_statistics;
extern esp_test_rx_statistics_t *esp_test_rx_statistics[2];
extern bool esp_test_mu_print_ru_allocation;
extern const uint8_t sigb_common_ru_allocation[][9];
extern const uint8_t sigb_ru_allocation_user_num[];

uint32_t hal_he_get_aid(void);
uint8_t mumimo_spatial_cfg_get_nsts(uint8_t user_num, uint8_t spatial_config, uint8_t user_idx);
void test_mimo_update_user_info(uint16_t aid, uint8_t mcs, uint8_t ss);
int get_user_num(uint8_t ru_allocation, int8_t position, uint8_t *ru_type, uint8_t *multiplexed);
const char *rutype2str(int type);
int test_rx_parse_mumimo(const struct wdev_rx_ctrl *rx_ctrl);
int test_rx_parse_nonmumimo(const struct wdev_rx_ctrl *rx_ctrl);
void esp_test_disable_rx_mu_statistics(void);

uint8_t mumimo_spatial_cfg_get_nsts(uint8_t user_num, uint8_t spatial_config, uint8_t user_idx)
{
    switch (user_num) {
    case 2:
        if (spatial_config <= 9) {
            return mu_mimo_special_cfg_user_num_2[spatial_config][user_idx];
        } else {
            WIFI_LOGW(4, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "error spatial_config:%d, max:9", spatial_config);
            return 0;
        }
    case 3:
        if (spatial_config <= 12) {
            return mu_mimo_special_cfg_user_num_3[spatial_config][user_idx];
        } else {
            WIFI_LOGW(5, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "error spatial_config:%d, max:12", spatial_config);
            return 0;
        }
    case 4:
        if (spatial_config <= 10) {
            return mu_mimo_special_cfg_user_num_4[spatial_config][user_idx];
        } else {
            WIFI_LOGW(6, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "error spatial_config:%d, max:10", spatial_config);
            return 0;
        }
    case 5:
        if (spatial_config <= 6) {
            return mu_mimo_special_cfg_user_num_5[spatial_config][user_idx];
        } else {
            WIFI_LOGW(7, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "error spatial_config:%d, max:6", spatial_config);
            return 0;
        }
    case 6:
        if (spatial_config <= 3) {
            return mu_mimo_special_cfg_user_num_6[spatial_config][user_idx];
        } else {
            WIFI_LOGW(8, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "error spatial_config:%d, max:3", spatial_config);
            return 0;
        }
    case 7:
        if (spatial_config <= 1) {
            return mu_mimo_special_cfg_user_num_7[spatial_config][user_idx];
        } else {
            WIFI_LOGW(9, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "error spatial_config:%d, max:1", spatial_config);
            return 0;
        }
    case 8:
        if (spatial_config == 0) {
            return mu_mimo_special_cfg_user_num_8[0][user_idx];
        } else {
            WIFI_LOGW(10, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "error spatial_config:%d, max:0", spatial_config);
            return 0;
        }
    default:
        return 0;
    }
}

uint8_t mumimo_spatial_cfg_get_nsts_tot(uint8_t user_num, uint8_t spatial_config)
{
    uint8_t i;
    uint8_t nsts = 0;

    for (i = 0; i < user_num; i++)
        nsts += mumimo_spatial_cfg_get_nsts(user_num, spatial_config, i);

    return nsts;
}

uint8_t test_mumimo_get_heltf_num(uint8_t user_num, uint8_t spatial_config)
{
    uint8_t heltf_num[8] = { 1, 2, 4, 4, 6, 6, 8, 8 };

    return heltf_num[mumimo_spatial_cfg_get_nsts_tot(user_num, spatial_config) - 1];
}

void test_parse_rx_mu_mimo(uint8_t user_num, uint8_t user_idx, const esp_wifi_mu_sigb_user_mimo_t *user)
{
    uint8_t ss = 0;

    for (uint8_t i = 0; i < user_idx; i++)
        ss += mumimo_spatial_cfg_get_nsts(user_num, user->spatial_config, i);

    test_mimo_update_user_info(user->sta_id, user->he_mcs, ss);
}

void test_nonmimo_update_user_info(uint8_t ru_allocation, uint32_t position, uint16_t aid, uint8_t nsts, uint8_t mcs,
                                   uint8_t txbf, uint8_t dcm)
{
    esp_test_rx_mu_statistics_t *stats = esp_test_rx_mu_statistics;
    int8_t index = -1;

    if (aid == hal_he_get_aid()) {
        stats->nonmimo_rx++;
        if (position < 9)
            stats->nonmimo_ru_alloc[ru_allocation][position]++;
        if (esp_test_rx_statistics[0])
            esp_test_rx_statistics[0]->mu_txbf += txbf;
    }

    if (aid == 2046) {
        if (ru_allocation == 96)
            stats->ru_alloc_96_num_2046++;
        else if (ru_allocation == 112)
            stats->ru_alloc_112_num_2046++;

        if (esp_test_mu_print_ru_allocation)
            WIFI_LOGW(15, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "(rx)non-mimo, position:%d, aid:%d",
                      position + 1, aid);
        return;
    }

    if (aid > 2007) {
        WIFI_LOGW(16, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
                  "(rx)non-mimo, unexpected aid:%d, nsts:%d, mcs:%d, txbf:%d, dcm:%d", aid, nsts, mcs, txbf, dcm);
        WIFI_IPENCIL(17, 629);
    }

    for (uint8_t i = 0; i < ESP_TEST_RX_MU_USER_NUM; i++) {
        if (stats->nonmimo[i].aid == aid) {
            index = i;
            break;
        }
    }

    if (index == -1) {
        for (uint8_t i = 0; i < ESP_TEST_RX_MU_USER_NUM; i++) {
            if (stats->nonmimo[i].aid == 0) {
                index = i;
                break;
            }
        }
    }

    if (index >= 0) {
        stats->nonmimo[index].aid = aid;
        stats->nonmimo[index].occu_nsts[nsts]++;
        stats->nonmimo[index].txbf += txbf;
        stats->nonmimo[index].occu_mcs[mcs]++;
        stats->nonmimo[index].dcm += dcm;
    }

    uint8_t ru_type = 0;
    uint8_t multiplexed = 0;

    get_user_num(ru_allocation, position, &ru_type, &multiplexed);

    if (multiplexed || esp_test_mu_print_ru_allocation)
        WIFI_LOGW(18, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
                  "(rx)non-mimo, multiplexed:%d, position:%d, (%s)aid:%d, mcs:%d, user_idx:%d, ru_size:%d(%s)",
                  multiplexed, position + 1, aid == hal_he_get_aid() ? "#" : " ", aid, mcs, index, ru_type,
                  rutype2str(ru_type));
}

void test_parse_rx_mu_nonmimo(uint8_t ru_allocation, uint32_t position, esp_wifi_mu_sigb_user_non_mimo_t user)
{
    test_nonmimo_update_user_info(ru_allocation, position, user.sta_id, user.nsts, user.he_mcs, user.beamformed,
                                  user.dcm);
}

int esp_test_rx_parse_mu(void *arg, const struct wdev_rx_ctrl *rx_ctrl)
{
    if (!esp_test_rx_mu_statistics)
        return 0;

    if (rx_ctrl->cur_bb_format != RX_BB_FORMAT_HE_MU)
        return 0;

    if (((const esp_wifi_mu_siga1_t *)&rx_ctrl->he_siga1)->sigb_compression)
        return test_rx_parse_mumimo(rx_ctrl);

    return test_rx_parse_nonmumimo(rx_ctrl);
}

esp_err_t esp_test_get_rx_mu_statistics(esp_test_rx_mu_statistics_t *mu_stats)
{
    if (!mu_stats || !esp_test_rx_mu_statistics) {
        WIFI_LOGW(30, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(14), "(statis)mu_stats:%p%s", mu_stats,
                  !esp_test_rx_mu_statistics ? "(rx mu statistics is not enabled)" : "");
        return ESP_FAIL;
    }

    esp_test_rx_mu_statistics->aid = hal_he_get_aid();
    memcpy(mu_stats, esp_test_rx_mu_statistics, sizeof(*mu_stats));

    return ESP_OK;
}

esp_err_t esp_test_clr_rx_mu_statistics(void)
{
    if (!esp_test_rx_mu_statistics)
        return ESP_FAIL;

    memset(esp_test_rx_mu_statistics, 0, sizeof(*esp_test_rx_mu_statistics));

    return ESP_OK;
}

void esp_test_disable_rx_mu_statistics(void)
{
    if (esp_test_rx_mu_statistics) {
        g_osi_funcs_p->_free(esp_test_rx_mu_statistics);
        esp_test_rx_mu_statistics = NULL;
    }
}

esp_err_t esp_test_enable_rx_mu_statistics(void)
{
    if (esp_test_rx_mu_statistics)
        esp_test_disable_rx_mu_statistics();

    esp_test_rx_mu_statistics = g_osi_funcs_p->_wifi_zalloc(sizeof(*esp_test_rx_mu_statistics));
    if (!esp_test_rx_mu_statistics)
        return ESP_ERR_NO_MEM;

    return ESP_OK;
}
