#include <stdbool.h>
#include <stdint.h>

#include "pp_api.h"
#include "wifi_mac_reg.h"

/* The CSI dump configuration of the test interface. A negative field
 * leaves its bit unchanged. */
struct esp_test_csi_dump_cfg {
    int8_t mu;
    int8_t su;
    int8_t ht40;
    int8_t ht20;
    int8_t legacy;
    int8_t dcm;
    int8_t beamformed;
    int8_t he_stbc;
    int8_t bit8;
    int8_t bit7;
    int8_t byte10;
};

#define CSI_DUMP_CFG_SET(cfg, field, mask)               \
    do {                                                 \
        if ((cfg)->field >= 0) {                         \
            if ((cfg)->field)                            \
                WIFI_MAC_CSI_FILTER_REG |= (mask);       \
            else                                         \
                WIFI_MAC_CSI_FILTER_REG &= ~(mask);      \
        }                                                \
    } while (0)

void esp_test_get_csi_dump_cfg(struct esp_test_csi_dump_cfg *cfg)
{
    if (!cfg)
        return;

    cfg->mu = (WIFI_MAC_CSI_FILTER_REG >> 6) & 1;
    cfg->su = (WIFI_MAC_CSI_FILTER_REG >> 5) & 1;
    cfg->ht40 = (WIFI_MAC_CSI_FILTER_REG >> 4) & 1;
    cfg->ht20 = (WIFI_MAC_CSI_FILTER_REG >> 3) & 1;
    cfg->legacy = (WIFI_MAC_CSI_FILTER_REG >> 2) & 1;
    cfg->dcm = (WIFI_MAC_CSI_FILTER_REG >> 1) & 1;
    cfg->beamformed = WIFI_MAC_CSI_FILTER_REG & 1;
    cfg->byte10 = WIFI_REG_GET_FIELD(WIFI_MAC_REG_0C78, WIFI_MAC_REG_0C78_BITS1);
    cfg->bit8 = (WIFI_MAC_CSI_FILTER_REG >> 8) & 1;
    cfg->bit7 = (WIFI_MAC_CSI_FILTER_REG >> 7) & 1;
    cfg->he_stbc = (WIFI_MAC_CSI_FILTER_REG >> 9) & 1;
}

void esp_test_set_csi_dump_cfg(const struct esp_test_csi_dump_cfg *cfg)
{
    CSI_DUMP_CFG_SET(cfg, mu, WIFI_MAC_CSI_FILTER_MU_M);
    CSI_DUMP_CFG_SET(cfg, su, WIFI_MAC_CSI_FILTER_SU_M);
    CSI_DUMP_CFG_SET(cfg, ht40, WIFI_MAC_CSI_FILTER_HT40_M);
    CSI_DUMP_CFG_SET(cfg, ht20, WIFI_MAC_CSI_FILTER_HT20_M);
    CSI_DUMP_CFG_SET(cfg, legacy, WIFI_MAC_CSI_FILTER_LEGACY_M);
    CSI_DUMP_CFG_SET(cfg, dcm, WIFI_MAC_CSI_FILTER_DCM_M);
    CSI_DUMP_CFG_SET(cfg, beamformed, WIFI_MAC_CSI_FILTER_BEAMFORMED_M);
    if (cfg->byte10 >= 0)
        WIFI_MAC_REG_0C78 = (WIFI_MAC_REG_0C78 & ~WIFI_MAC_REG_0C78_BITS1_M) | cfg->byte10 << WIFI_MAC_REG_0C78_BITS1_S;
    CSI_DUMP_CFG_SET(cfg, he_stbc, WIFI_MAC_CSI_FILTER_HE_STBC_M);
    CSI_DUMP_CFG_SET(cfg, bit8, WIFI_MAC_CSI_FILTER_BIT8_M);
    CSI_DUMP_CFG_SET(cfg, bit7, WIFI_MAC_CSI_FILTER_BIT7_M);
}

void esp_test_set_seed(void)
{
}
