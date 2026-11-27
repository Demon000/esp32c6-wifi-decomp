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

int get_user_num(uint8_t ru_allocation, int8_t position, uint8_t *ru_type, uint8_t *multiplexed)
{
    uint8_t users1;
    uint8_t users2;

    if (position >= 0 && (!ru_type || !multiplexed))
        return 0;

    if (ru_allocation <= 15) {
        if (ru_type)
            *ru_type = sigb_common_ru_allocation[ru_allocation][position] != 26;
        return sigb_ru_allocation_user_num[ru_allocation];
    } else if (ru_allocation >= 16 && ru_allocation <= 23) {
        if (ru_type)
            *ru_type = (position > 1) + 1;
        if (multiplexed)
            *multiplexed = ru_allocation & 7;
        return (ru_allocation & 7) + 3;
    } else if (ru_allocation >= 24 && ru_allocation <= 31) {
        if (ru_type)
            *ru_type = (position < 1) + 1;
        if (multiplexed)
            *multiplexed = ru_allocation & 7;
        return (ru_allocation & 7) + 3;
    } else if ((ru_allocation >= 32 && ru_allocation <= 39) || (ru_allocation >= 64 && ru_allocation <= 71)) {
        if (ru_type) {
            if (ru_allocation >= 32 && ru_allocation <= 39)
                *ru_type = position == 5 ? 2 : 0;
            else
                *ru_type = position == 0 ? 2 : 0;
        }
        if (multiplexed)
            *multiplexed = ru_allocation & 7;
        return (ru_allocation & 7) + 6;
    } else if ((ru_allocation >= 40 && ru_allocation <= 47) || (ru_allocation >= 72 && ru_allocation <= 79)) {
        if (ru_type) {
            if (ru_allocation >= 40 && ru_allocation <= 47)
                *ru_type = position == 2 ? 1 : position == 4 ? 2 : 0;
            else
                *ru_type = position == 4 ? 1 : position == 0 ? 2 : 0;
        }
        if (multiplexed)
            *multiplexed = ru_allocation & 7;
        return (ru_allocation & 7) + 5;
    } else if ((ru_allocation >= 48 && ru_allocation <= 55) || (ru_allocation >= 80 && ru_allocation <= 87)) {
        if (ru_type) {
            if (ru_allocation >= 48 && ru_allocation <= 55)
                *ru_type = position == 0 ? 1 : position == 4 ? 2 : 0;
            else
                *ru_type = position == 2 ? 1 : position == 0 ? 2 : 0;
        }
        if (multiplexed)
            *multiplexed = ru_allocation & 7;
        return (ru_allocation & 7) + 5;
    } else if ((ru_allocation >= 56 && ru_allocation <= 63) || (ru_allocation >= 88 && ru_allocation <= 95)) {
        if (ru_type) {
            if (ru_allocation >= 56 && ru_allocation <= 63)
                *ru_type = position <= 1 ? 1 : position == 3 ? 2 : 0;
            else
                *ru_type = position > 1 ? 1 : position == 0 ? 2 : 0;
        }
        if (multiplexed)
            *multiplexed = ru_allocation & 7;
        return (ru_allocation & 7) + 4;
    } else if (ru_allocation >= 96 && ru_allocation <= 111) {
        if (ru_type)
            *ru_type = 2;
        users1 = ((ru_allocation & 0xc) >> 2) + 1;
        users2 = (ru_allocation & 3) + 1;
        if (multiplexed)
            *multiplexed = (position < users1 ? users1 : users2) > 1;
        return users1 + users2;
    } else if (ru_allocation == 112) {
        if (ru_type)
            *ru_type = 1;
        if (multiplexed)
            *multiplexed = 0;
        return 4;
    } else if (ru_allocation >= 113 && ru_allocation <= 127) {
        return 0;
    } else if (ru_allocation >= 128 && ru_allocation <= 191) {
        if (ru_type)
            *ru_type = 2;
        users1 = ((ru_allocation & 0x8) >> 3) + 1;
        users2 = (ru_allocation & 7) + 1;
        if (multiplexed)
            *multiplexed = (position < users1 ? users1 : users2) > 1;
        return users1 + users2 + 1;
    } else if (ru_allocation >= 192 && ru_allocation <= 199) {
        if (ru_type)
            *ru_type = 3;
        if (multiplexed)
            *multiplexed = ru_allocation & 7;
        return (ru_allocation & 7) + 1;
    } else if (ru_allocation >= 200 && ru_allocation <= 207) {
        if (ru_type)
            *ru_type = 4;
        if (multiplexed)
            *multiplexed = ru_allocation & 7;
        return (ru_allocation & 7) + 1;
    } else if (ru_allocation >= 208 && ru_allocation <= 216) {
        if (ru_type)
            *ru_type = 5;
        if (multiplexed)
            *multiplexed = ru_allocation & 7;
        return (ru_allocation & 7) + 1;
    }

    if (ru_type && multiplexed)
        WIFI_LOGW(2, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(14),
                  "[%d]unexpected ru_allocation:0x%x, ru_size:%d(%s), multiplexed:%d", position, ru_allocation,
                  *ru_type, rutype2str(*ru_type), *multiplexed);
    else
        WIFI_LOGW(3, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(14), "[%d]unexpected ru_allocation:0x%x", position,
                  ru_allocation);

    return 0;
}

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

static int8_t test_mimo_find_user(esp_test_rx_mu_statistics_t *stats, uint16_t aid)
{
    for (uint8_t i = 0; i < ESP_TEST_RX_MU_USER_NUM; i++) {
        if (stats->mimo[i].aid == aid)
            return i;
    }

    return -1;
}

void test_mimo_update_user_info(uint16_t aid, uint8_t mcs, uint8_t ss)
{
    if (aid < 1 || aid > 2007 || ss > 7 || (aid == hal_he_get_aid() && mcs > 11)) {
        WIFI_LOGW(11, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
                  "(rx)mu-mimo, unexpected aid:%d, mcs:%d, ss:%d", aid, mcs, ss);
        WIFI_IPENCIL(12, 544);
    }

    esp_test_rx_mu_statistics_t *stats = esp_test_rx_mu_statistics;
    int8_t index;

    if (aid == hal_he_get_aid())
        stats->mimo_rx++;

    index = test_mimo_find_user(stats, aid);
    if (index == -1)
        index = test_mimo_find_user(stats, 0);

    if (index >= 0) {
        stats->mimo[index].aid = aid;
        stats->mimo[index].occu_mcs[mcs]++;
        stats->mimo[index].occu_ss[ss]++;
    } else {
        WIFI_LOGW(13, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
                  "(rx)mu-mimo, no space for aid:%d, mcs:%d, ss:%d", aid, mcs, ss);
        WIFI_IPENCIL(14, 569);
    }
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

int test_rx_parse_mumimo(const struct wdev_rx_ctrl *rx_ctrl)
{
    const esp_wifi_mu_siga1_t *siga1 = (const esp_wifi_mu_siga1_t *)&rx_ctrl->he_siga1;
    const esp_wifi_mu_siga2_t *siga2 = (const esp_wifi_mu_siga2_t *)&rx_ctrl->he_siga2;
    union {
        uint32_t value;
        esp_wifi_mu_sigb_user_mimo_t user;
    } user0, user1, user2, user3;
    uint8_t spatial_config[8] = { 0 };
    uint8_t user_num;
    esp_test_rx_mu_statistics_t *stats = esp_test_rx_mu_statistics;
    uint8_t sigb_len = rx_ctrl->he_sigb_len;
    uint8_t nsts_tot;
    int nltf;
    int last;

    if (!siga1->sigb_sym_num_or_mu_mimo_users) {
        WIFI_LOGW(19, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "(mimo)unexpected mu_mimo_users:%d, sigb_len:%d",
                  siga1->sigb_sym_num_or_mu_mimo_users, sigb_len);
        WIFI_IPENCIL(20, 692);
        return -1;
    }

    user_num = siga1->sigb_sym_num_or_mu_mimo_users + 1;
    stats->mimo_sigb_mcs[siga1->sigb_mcs]++;
    stats->mimo_user_num_occu[user_num - 2]++;

    user0.value = rx_ctrl->he_sigb0 & 0x1fffff;
    spatial_config[0] = user0.user.spatial_config;
    test_parse_rx_mu_mimo(user_num, 0, &user0.user);
    if (user_num == 1)
        goto check;

    user1.value = rx_ctrl->he_sigb0 >> 21 | (rx_ctrl->he_sigb1 & 0x3ff) << 11;
    spatial_config[1] = user1.user.spatial_config;
    test_parse_rx_mu_mimo(user_num, 1, &user1.user);
    if (user_num == 2)
        goto check;

    user2.value = rx_ctrl->he_sigb1 >> 20 | (rx_ctrl->he_sigb2 & 0x1ff) << 12;
    spatial_config[2] = user2.user.spatial_config;
    test_parse_rx_mu_mimo(user_num, 2, &user2.user);
    if (user_num == 3)
        goto check;

    user3.value = (rx_ctrl->he_sigb3 >> 9) & 0x1fffff;
    spatial_config[3] = user3.user.spatial_config;
    test_parse_rx_mu_mimo(user_num, 3, &user3.user);

check:
    last = spatial_config[0];
    for (int i = 1; i < user_num; i++) {
        if (spatial_config[i] != last) {
            WIFI_LOGW(21, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
                      "(mimo)spatial_config should be same, mu_users_num:%d, user[0]:%d, user[1]:%d, user[2]:%d, "
                      "user[3]:%d", user_num, spatial_config[0], spatial_config[1], spatial_config[2],
                      spatial_config[3]);
            WIFI_IPENCIL(22, 755);
        }
        last = spatial_config[i - 1];
    }

    nsts_tot = mumimo_spatial_cfg_get_nsts_tot(user_num, spatial_config[0]);
    nltf = siga2->nltf_and_midamble_periodicity ? siga2->nltf_and_midamble_periodicity * 2 : 1;
    if (nltf < nsts_tot) {
        WIFI_LOGW(23, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
                  "(mimo)unexpected, nltf:%d, spatial_config_tot_nsts:%d, spatial_config:%d", nltf, nsts_tot,
                  spatial_config[0]);
        WIFI_IPENCIL(24, 763);
    }

    return 0;
}

int test_rx_parse_nonmumimo(const struct wdev_rx_ctrl *rx_ctrl)
{
    esp_test_rx_mu_statistics_t *stats = esp_test_rx_mu_statistics;
    union {
        uint32_t value;
        esp_wifi_mu_sigb_common_t sigb;
    } common = { .value = rx_ctrl->he_sigb0 };
    uint8_t ru_allocation = common.sigb.ru_allocation;
    uint32_t sigb_len_bits = rx_ctrl->he_sigb_len * 8;
    uint8_t user_num = get_user_num(ru_allocation, -1, NULL, NULL);
    union {
        uint32_t value;
        esp_wifi_mu_sigb_user_non_mimo_t user;
    } user;

    if (!user_num) {
        WIFI_LOGW(25, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
                  "(nonmimo)unexpected mu_users_num:%d, sigb_len:%d, ru_allocation:0x%x", user_num,
                  rx_ctrl->he_sigb_len, common.sigb.ru_allocation);
        WIFI_IPENCIL(26, 788);
        return -1;
    }

    if (esp_test_mu_print_ru_allocation)
        WIFI_LOGW(27, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(14), "ru_allocation:0x%x(%d), mu_users_num:%d, sigb_len:%d",
                  common.sigb.ru_allocation, common.sigb.ru_allocation, user_num, rx_ctrl->he_sigb_len);

    stats->nonmimo_sigb_mcs[((const esp_wifi_mu_siga1_t *)&rx_ctrl->he_siga1)->sigb_mcs]++;
    stats->nonmimo_user_num_occu[user_num - 1]++;

    user.value = rx_ctrl->he_sigb0 >> 18 | (rx_ctrl->he_sigb1 & 0x7f) << 14;
    test_parse_rx_mu_nonmimo(ru_allocation, 0, user.user);
    if (user_num == 1)
        return 0;

    user.value = (rx_ctrl->he_sigb1 >> 7) & 0x1fffff;
    test_parse_rx_mu_nonmimo(ru_allocation, 1, user.user);
    if (user_num == 2)
        return 0;

    user.value = (rx_ctrl->he_sigb2 >> 6) & 0x1fffff;
    test_parse_rx_mu_nonmimo(ru_allocation, 2, user.user);
    if (user_num == 3)
        return 0;

    user.value = rx_ctrl->he_sigb2 >> 27 | (rx_ctrl->he_sigb3 & 0xffff) << 5;
    test_parse_rx_mu_nonmimo(ru_allocation, 3, user.user);
    if (user_num == 4)
        return 0;

    user.value = rx_ctrl->he_sigb3 >> 26 | (rx_ctrl->he_sigb4 & 0x7fff) << 6;
    test_parse_rx_mu_nonmimo(ru_allocation, 4, user.user);
    if (user_num == 5)
        return 0;

    user.value = rx_ctrl->he_sigb4 >> 15 | (rx_ctrl->he_sigb5 & 0xf) << 17;
    test_parse_rx_mu_nonmimo(ru_allocation, 5, user.user);
    if (user_num == 6)
        return 0;

    user.value = rx_ctrl->he_sigb5 >> 14 | (rx_ctrl->he_sigb6 & 0x7) << 18;
    test_parse_rx_mu_nonmimo(ru_allocation, 6, user.user);
    if (user_num == 7)
        return 0;

    user.value = (rx_ctrl->he_sigb6 >> 3) & 0x1ffff;
    test_parse_rx_mu_nonmimo(ru_allocation, 7, user.user);
    if (user_num == 8)
        return 0;

    user.value = (rx_ctrl->he_sigb7 >> 2) & 0x1ffff;
    test_parse_rx_mu_nonmimo(ru_allocation, 8, user.user);
    if (user_num == 9)
        return 0;

    WIFI_LOGW(28, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6), "(mimo)unexpected sigb_len_bits:%d, rx_sigb_len:%d",
              sigb_len_bits - 992, rx_ctrl->he_sigb_len);
    WIFI_IPENCIL(29, 882);

    return 0;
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
