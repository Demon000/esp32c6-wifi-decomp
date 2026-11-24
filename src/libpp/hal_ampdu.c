#include <stdint.h>

#include "pp_api.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"

#define RX_BA_CONF_ADD (WIFI_RX_BA_CONF_EN_M | WIFI_RX_BA_CONF_BIT30_M | 5)

void hal_agreement_add_rx_ba(uint32_t idx, uint32_t ifidx, const uint8_t *ta, uint32_t tid, uint32_t ssn,
                             uint32_t win)
{
    WIFI_RX_BA_TA_LO_REG(idx) = ta[0] | ta[1] << 8 | ta[2] << 16 | ta[3] << 24;
    WIFI_RX_BA_TA_HI_REG(idx) = ((ifidx << WIFI_RX_BA_IFIDX_S) & WIFI_RX_BA_IFIDX_M) |
                                ((win << WIFI_RX_BA_WIN_S) & WIFI_RX_BA_WIN_M) | ta[4] | ta[5] << 8;
    WIFI_REG_SET_FIELD(WIFI_RX_BA_SSN_REG(idx), WIFI_RX_BA_SSN, ssn);
    WIFI_RX_BA_CONF_REG(idx) &= ~WIFI_RX_BA_CONF_EN_M;
    WIFI_RX_BA_BITMAP0_REG(idx) = 0;
    WIFI_RX_BA_BITMAP1_REG(idx) = 0;
    WIFI_RX_BA_UPDATE_REG |= BIT(idx);
    WIFI_RX_BA_CONF_REG(idx) = ((tid << WIFI_RX_BA_CONF_TID_S) & WIFI_RX_BA_CONF_TID_M) | RX_BA_CONF_ADD;

    WIFI_LOGW(2, WIFI_LOG_MODULE_5, WIFI_LOG_SUBMODULE(13),
              "<ba-add>idx:%d, ifx:%d, tid:%d, TAHI:0x%x, TALO:0x%x, (ssn:%d, win:%d, cur_ssn:%d), CONF:0x%x", idx,
              ifidx, WIFI_REG_GET_FIELD(WIFI_RX_BA_CONF_REG(idx), WIFI_RX_BA_CONF_TID), WIFI_RX_BA_TA_HI_REG(idx),
              WIFI_RX_BA_TA_LO_REG(idx), WIFI_RX_BA_SSN_REG(idx) & WIFI_RX_BA_SSN_M,
              WIFI_REG_GET_FIELD(WIFI_RX_BA_TA_HI_REG(idx), WIFI_RX_BA_WIN),
              WIFI_RX_BA_CUR_SSN_REG(idx) & WIFI_RX_BA_SSN_M, WIFI_RX_BA_CONF_REG(idx));
}

void hal_agreement_clr_rx_ba(uint32_t idx, uint32_t tid, uint32_t ssn, uint32_t win)
{
    WIFI_LOGI(3, WIFI_LOG_MODULE_5, WIFI_LOG_SUBMODULE(13), "<ba-clr>idx:%d, tid:%d, ssn:%d, winSize:%d", idx, tid,
              ssn, win);

    WIFI_RX_BA_CONF_REG(idx) = 0;
    WIFI_REG_SET_FIELD(WIFI_RX_BA_SSN_REG(idx), WIFI_RX_BA_SSN, ssn);
    WIFI_SET_FIELD(WIFI_RX_BA_TA_HI_REG(idx), WIFI_RX_BA_WIN, win);
    WIFI_RX_BA_BITMAP0_REG(idx) = 0;
    WIFI_RX_BA_BITMAP1_REG(idx) = 0;
    WIFI_RX_BA_UPDATE_REG |= BIT(idx);
    WIFI_RX_BA_CONF_REG(idx) = ((tid << WIFI_RX_BA_CONF_TID_S) & WIFI_RX_BA_CONF_TID_M) | RX_BA_CONF_ADD;
}

void hal_agreement_del_rx_ba(uint32_t idx)
{
    WIFI_LOGI(4, WIFI_LOG_MODULE_5, WIFI_LOG_SUBMODULE(13), "<ba-del>idx:%d, tid:%d", idx,
              WIFI_REG_GET_FIELD(WIFI_RX_BA_CONF_REG(idx), WIFI_RX_BA_CONF_TID));

    WIFI_RX_BA_CONF_REG(idx) &= ~WIFI_RX_BA_CONF_EN_M;
    WIFI_RX_BA_BITMAP0_REG(idx) = 0;
    WIFI_RX_BA_BITMAP1_REG(idx) = 0;
    WIFI_RX_BA_CONF_REG(idx) |= WIFI_RX_BA_CONF_EN_M;
    WIFI_RX_BA_CONF_REG(idx) = 0;
}

void hal_ba_session_store(uint32_t *ssn, uint32_t *bitmap0, uint32_t *bitmap1)
{
    for (int i = 0; i < WIFI_RX_BA_NUM; i++) {
        if (WIFI_RX_BA_CONF_REG(i) & WIFI_RX_BA_CONF_EN_M) {
            ssn[i] = WIFI_RX_BA_CUR_SSN_REG(i) & WIFI_RX_BA_SSN_M;
            bitmap0[i] = WIFI_RX_BA_CUR_BITMAP0_REG(i);
            bitmap1[i] = WIFI_RX_BA_CUR_BITMAP1_REG(i);
        }
    }
}

void hal_ba_session_restore(const uint32_t *ssn, const uint32_t *bitmap0, const uint32_t *bitmap1)
{
    for (int i = 0; i < WIFI_RX_BA_NUM; i++) {
        if (WIFI_RX_BA_CONF_REG(i) & WIFI_RX_BA_CONF_EN_M) {
            WIFI_RX_BA_CONF_REG(i) &= ~WIFI_RX_BA_CONF_EN_M;
            WIFI_REG_SET_FIELD(WIFI_RX_BA_SSN_REG(i), WIFI_RX_BA_SSN, ssn[i]);
            WIFI_RX_BA_BITMAP0_REG(i) = bitmap0[i];
            WIFI_RX_BA_BITMAP1_REG(i) = bitmap1[i];
            WIFI_RX_BA_CONF_REG(i) |= WIFI_RX_BA_CONF_EN_M;
        }
    }
}

void hal_ba_session_restore_by_hw_index(uint32_t idx, const uint32_t *ssn, const uint32_t *bitmap0,
                                        const uint32_t *bitmap1)
{
    if (!(WIFI_RX_BA_CONF_REG(idx) & WIFI_RX_BA_CONF_EN_M))
        return;

    WIFI_RX_BA_CONF_REG(idx) &= ~WIFI_RX_BA_CONF_EN_M;
    WIFI_RX_BA_BITMAP0_REG(idx) = bitmap0[idx];
    WIFI_RX_BA_BITMAP1_REG(idx) = bitmap1[idx];
    WIFI_REG_SET_FIELD(WIFI_RX_BA_SSN_REG(idx), WIFI_RX_BA_SSN, ssn[idx]);
    WIFI_RX_BA_CONF_REG(idx) |= WIFI_RX_BA_CONF_EN_M;
}
