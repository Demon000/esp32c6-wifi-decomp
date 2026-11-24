#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "wdev_types.h"
#include "wifi_log.h"
#include "wifi_osi.h"

#define ESP_OK 0
#define ESP_ERR_NO_MEM 0x101

#define NVS_READWRITE 1

#define MISC_NVS_LOGW(n, format, ...) \
    WIFI_LOGW(n, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(8), format, ##__VA_ARGS__)

/* The settings of libcore kept in the "misc" namespace of NVS, 60 bytes. */
struct misc_nvs {
    uint8_t pad0[8];
    uint32_t word8;
    uint8_t pad12[44];
    uint32_t handle;
};

static bool g_misc_nvs_init;

const char *libcore_reversion_git = "0c344e0";

struct misc_nvs *g_misc_nvs;

/* The log configuration of the libraries. Its layout is unknown. */
uint32_t g_log_level;
uint32_t g_log_mod[6];

int misc_nvs_load(bool loaded)
{
    if (!loaded) {
        g_misc_nvs = g_osi_funcs_p->_malloc_internal(sizeof(*g_misc_nvs));
        if (!g_misc_nvs) {
            MISC_NVS_LOGW(2, "misc nvs f\n");
            return ESP_ERR_NO_MEM;
        }

        memset(g_misc_nvs, 0, sizeof(*g_misc_nvs));
        if (g_wifi_menuconfig.nvs_enable) {
            int ret = g_osi_funcs_p->_nvs_open("misc", NVS_READWRITE, &g_misc_nvs->handle);

            if (ret) {
                MISC_NVS_LOGW(3, "wifi osi_nvs_open fail ret=%d\n", ret);
                return ret;
            }
        }
    }

    g_misc_nvs->word8 = 0;

    return ESP_OK;
}

int misc_nvs_deinit(void)
{
    if (g_misc_nvs) {
        if (g_wifi_menuconfig.nvs_enable && g_misc_nvs->handle) {
            g_osi_funcs_p->_nvs_close(g_misc_nvs->handle);
            g_misc_nvs->handle = 0;
        }
        g_osi_funcs_p->_free(g_misc_nvs);
    }

    g_misc_nvs = NULL;
    g_misc_nvs_init = false;

    return ESP_OK;
}

int misc_nvs_init(void)
{
    int ret = ESP_OK;

    if (!g_misc_nvs_init) {
        g_misc_nvs_init = true;
        ret = misc_nvs_load(false);
        if (ret)
            misc_nvs_deinit();
    }

    return ret;
}

int misc_nvs_restore(void)
{
    g_misc_nvs->word8 = 0;

    return ESP_OK;
}
