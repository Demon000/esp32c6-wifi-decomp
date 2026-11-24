#include <stdint.h>
#include <string.h>

#include "esp_private/esp_wifi_he_types_private.h"
#include "esp_wifi_he_types.h"

#include "pp_api.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"

/* The EDCA parameters test_disable_edca_tx() gives a queue. */
struct esp_test_muedca_para {
    uint8_t aifsn;
    uint32_t backoff;
    uint32_t word8;
};

uint8_t esp_test_is_disable_edca[8];
struct esp_test_muedca_para esp_test_muedca_paras[ESP_WIFI_ACI_MAX];

int esp_test_set_muedca_paras(uint32_t aci, const struct esp_test_muedca_para *paras)
{
    if (aci > ESP_WIFI_ACI_BK) {
        WIFI_LOGW(2, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(14), "invalid aci:%d", aci);
        return -1;
    }

    memcpy(&esp_test_muedca_paras[aci], paras, sizeof(*paras));

    return 0;
}

int esp_test_get_muedca_paras(uint32_t aci, struct esp_test_muedca_para *paras)
{
    if (!paras) {
        WIFI_LOGW(3, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(14), "paras NULL");
        return -1;
    }

    if (aci < ESP_WIFI_ACI_MAX)
        memcpy(paras, &esp_test_muedca_paras[aci], sizeof(*paras));
    else
        memcpy(paras, esp_test_muedca_paras, sizeof(esp_test_muedca_paras));

    return 0;
}

void test_disable_edca_tx(uint32_t q)
{
    const struct esp_test_muedca_para *paras;

    WIFI_TXQ_CONF_REG(q) |= WIFI_TXQ_CONF_TIMEOUT_M;
    paras = &esp_test_muedca_paras[q & 3];
    WIFI_SET_FIELD(WIFI_TXQ_CONF_REG(q), WIFI_TXQ_CONF_AIFS, paras->aifsn);
    WIFI_SET_FIELD(WIFI_TXQ_CONF_REG(q), WIFI_TXQ_CONF_BACKOFF, paras->backoff);
    WIFI_MAC_TX_CCA_REG |= WIFI_MAC_TX_CCA_M;
}

void esp_test_disable_edca_tx(esp_wifi_aci_t aci)
{
    esp_test_is_disable_edca[aci] = 1;
}

void esp_test_enable_edca_tx(esp_wifi_aci_t aci)
{
    WIFI_MAC_TX_CCA_REG &= ~WIFI_MAC_TX_CCA_M;
    esp_test_is_disable_edca[aci] = 0;
}
