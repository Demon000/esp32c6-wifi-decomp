#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "esp_coex_api.h"

/* ESP-IDF's DRAM_STR(): a string in its own ".dram1.<__COUNTER__>" section. */
#define COEX_DRAM_STR(n, str)                                                         \
    (__extension__({                                                                  \
        static char coex_str[] __attribute__((section(".dram1." #n))) = (str);       \
        (const char *)&coex_str;                                                      \
    }))

/* Prints a message with the time in microseconds, the low 32 bits of it. */
#define COEX_LOG(n, format, ...) \
    coexist_printf(COEX_DRAM_STR(n, "[%u] " format), (uint32_t)g_coa_funcs_p->_esp_timer_get_time(), ##__VA_ARGS__)

#define COEX_IRAM_SECTION(n) __attribute__((section(".coexiram." #n)))
#define IRAM_SECTION(n) __attribute__((section(".iram1." #n)))

/* The 802.15.4 events of coex_pti_get() follow the others. */
#define COEX_IEEE802154_EVENT_BASE 40

extern int coexist_printf(const char *format, ...);
extern void coex_schm_status_bit_set(uint32_t type, uint32_t status);
extern void coex_schm_status_bit_clear(uint32_t type, uint32_t status);
extern uint32_t coex_schm_status_bitmap_get(void);
extern int coex_core_event_duration_get(uint32_t event, uint32_t *duration);
extern int coex_core_pti_set(uint32_t event, uint8_t pti);
extern int coex_core_pti_get(uint32_t event, uint8_t *pti);
extern int coex_core_request(uint32_t module, uint32_t event, uint32_t latency, uint32_t duration);
extern int coex_core_release(uint32_t module, uint32_t event);
extern esp_err_t coex_core_pre_init(void);
extern esp_err_t coex_core_init(void);
extern void coex_core_deinit(void);
extern esp_err_t coex_core_enable(void);
extern void coex_core_disable(void);
extern uint32_t coex_core_status_get(void);
extern int coex_core_register_start_cb(int (*cb)(void));
extern void hal_set_IEEE802154_TXRX_pti(uint8_t pti);
extern void hal_set_IEEE802154_ACK_pti(uint8_t pti);
extern void hal_ieee802154_coex_break_notify(void);
extern void hal_set_IEEE802154_pti_offset(uint8_t offset);
extern void hal_set_IEEE802154_force_rx_enable(bool enable);
extern void hal_set_IEEE802154_coex_delay(uint8_t delay);
extern uint8_t ieee802154_pti_offset_backup;

int coex_pti_get(uint32_t event, uint8_t *pti);

const char *libcoexist_reversion_git = "a830d28";
const char *libcoexist_reversion_remote = "a830d28-remote";
const char *g_coex_adapter_funcs_md5 = "6964e7f";
const char *g_coex_i154_funcs_md5 = "85dae7a";
const char *g_coex_basic_md5 = "7d9bf44";

static coex_set_lpclk_source_callback_t s_set_lpclk_source_cb;

static const char coex_version_str[] = "2.0.0";

esp_err_t esp_coex_adapter_funcs_md5_check(const char *md5)
{
    const char *internal = g_coex_adapter_funcs_md5;

    if (!md5)
        return ESP_OK;

    if (strncmp(internal, md5, strlen(internal))) {
        coexist_printf("Invalid coexist adapter function md5, internal: %s, idf: %s\n", internal, md5);
        return ESP_ERR_INVALID_ARG;
    }

    return ESP_OK;
}

esp_err_t esp_coex_i154_funcs_md5_check(const char *md5)
{
    const char *internal = g_coex_i154_funcs_md5;

    if (!md5)
        return ESP_OK;

    if (strncmp(internal, md5, strlen(internal))) {
        coexist_printf("Invalid coexist i154 event type function md5, internal: %s, idf: %s\n", internal, md5);
        return ESP_ERR_INVALID_ARG;
    }

    return ESP_OK;
}

esp_err_t esp_coex_adapter_register(coex_adapter_funcs_t *funcs)
{
    if (g_coa_funcs_p)
        return ESP_OK;

    if (!funcs) {
        puts("coexist adapter function is NULL");
        return ESP_ERR_INVALID_ARG;
    }

    if (funcs->_version != COEX_ADAPTER_VERSION) {
        coexist_printf("coexist adapter function version error! Version %x is expected, but it is %x\n",
                       COEX_ADAPTER_VERSION, funcs->_version);
        return ESP_ERR_INVALID_ARG;
    }

    if (funcs->_magic != (int32_t)COEX_ADAPTER_MAGIC) {
        coexist_printf("coexist adapter function magic error! Magic %x is expected, but it is %x\n",
                       COEX_ADAPTER_MAGIC, funcs->_magic);
        return ESP_ERR_INVALID_ARG;
    }

    g_coa_funcs_p = funcs;

    return ESP_OK;
}

esp_err_t esp_coex_status_bit_set(esp_coex_status_type_t type, uint32_t status)
{
    if (type == ESP_COEX_ST_TYPE_WIFI) {
        COEX_LOG(1, "Do not support set coexistence WiFi status\n");
        return ESP_ERR_INVALID_ARG;
    }

    if (type == ESP_COEX_ST_TYPE_BLE) {
        if (status != ESP_COEX_BLE_ST_MESH_CONFIG && status != ESP_COEX_BLE_ST_MESH_TRAFFIC &&
            status != ESP_COEX_BLE_ST_MESH_STANDBY) {
            COEX_LOG(2, "Incorrect coexistence BLE status: %d\n", status);
            return ESP_ERR_INVALID_ARG;
        }
    } else if (type == ESP_COEX_ST_TYPE_BT) {
        if (status != ESP_COEX_BT_ST_A2DP_STREAMING && status != ESP_COEX_BT_ST_A2DP_PAUSED) {
            COEX_LOG(3, "Incorrect coexistence BT status: %d\n", status);
            return ESP_ERR_INVALID_ARG;
        }
    } else if (type == COEX_SCHM_ST_TYPE_I154 && status != COEX_SCHM_I154_ST_ENABLE) {
        COEX_LOG(4, "Incorrect coexistence 802.15.4 status: %d\n", status);
        return ESP_ERR_INVALID_ARG;
    }

    coex_schm_status_bit_set(type, status);

    return ESP_OK;
}

esp_err_t esp_coex_status_bit_clear(esp_coex_status_type_t type, uint32_t status)
{
    if (type == ESP_COEX_ST_TYPE_WIFI) {
        COEX_LOG(5, "Do not support set coexistence WiFi status\n");
        return ESP_ERR_INVALID_ARG;
    }

    if (type == ESP_COEX_ST_TYPE_BLE) {
        if (status != ESP_COEX_BLE_ST_MESH_CONFIG && status != ESP_COEX_BLE_ST_MESH_TRAFFIC &&
            status != ESP_COEX_BLE_ST_MESH_STANDBY) {
            COEX_LOG(6, "Incorrect coexistence BLE status: %d\n", status);
            return ESP_ERR_INVALID_ARG;
        }
    } else if (type == ESP_COEX_ST_TYPE_BT) {
        if (status != ESP_COEX_BT_ST_A2DP_STREAMING && status != ESP_COEX_BT_ST_A2DP_PAUSED) {
            COEX_LOG(7, "Incorrect coexistence BT status: %d\n", status);
            return ESP_ERR_INVALID_ARG;
        }
    } else if (type == COEX_SCHM_ST_TYPE_I154 && status != COEX_SCHM_I154_ST_ENABLE) {
        COEX_LOG(8, "Incorrect coexistence 802.15.4 status: %d\n", status);
        return ESP_ERR_INVALID_ARG;
    }

    coex_schm_status_bit_clear(type, status);

    return ESP_OK;
}

int coex_event_duration_get(uint32_t event, uint32_t *duration)
{
    return coex_core_event_duration_get(event, duration);
}

int coex_pti_set(uint32_t event, uint8_t pti)
{
    return coex_core_pti_set(event, pti);
}

int coex_pti_get(uint32_t event, uint8_t *pti)
{
    return coex_core_pti_get(event, pti);
}

static uint8_t coex_ieee802154_pti_get(ieee802154_coex_event_t event)
{
    uint8_t pti;

    if (event < IEEE802154_HIGH || event >= IEEE802154_EVENT_MAX) {
        COEX_LOG(13, "Invalid IEEE802154 event\n");
        return 0;
    }

    coex_pti_get(event + COEX_IEEE802154_EVENT_BASE, &pti);

    return pti;
}

int coex_wifi_request(uint32_t event, uint32_t latency, uint32_t duration)
{
    return coex_core_request(1, event, latency, duration);
}

COEX_IRAM_SECTION(9) int coex_wifi_release(uint32_t event)
{
    return coex_core_release(1, event);
}

IRAM_SECTION(10) int coex_bt_request(uint32_t event, uint32_t latency, uint32_t duration)
{
    return coex_core_request(0, event, latency, duration);
}

IRAM_SECTION(11) int coex_bt_release(uint32_t event)
{
    return coex_core_release(0, event);
}

esp_err_t coex_pre_init(void)
{
    coexist_printf("coex firmware version: %s\n", libcoexist_reversion_git);

    return coex_core_pre_init();
}

esp_err_t coex_init(void)
{
    return coex_core_init();
}

void coex_deinit(void)
{
    coex_core_deinit();
}

esp_err_t coex_enable(void)
{
    return coex_core_enable();
}

void coex_disable(void)
{
    coex_core_disable();
}

COEX_IRAM_SECTION(12) uint32_t coex_status_get(uint8_t bitmap)
{
    if (!(coex_schm_status_bitmap_get() & ~bitmap))
        return 0;

    return coex_core_status_get();
}

bool coex_is_running(void)
{
    return coex_core_status_get() == 1;
}

esp_err_t coex_preference_set(coex_prefer_t prefer)
{
    return ESP_OK;
}

const char *coex_version_get(void)
{
    return coex_version_str;
}

esp_err_t coex_version_get_value(coex_version_t *version)
{
    if (!version)
        return ESP_ERR_INVALID_ARG;

    version->major = 2;
    version->minor = 0;
    version->patch = 0;

    return ESP_OK;
}

void coex_wifi_register_update_lpclk_callback(coex_set_lpclk_source_callback_t callback)
{
    s_set_lpclk_source_cb = callback;
}

void coex_update_lpclk_interval(void)
{
    if (s_set_lpclk_source_cb)
        s_set_lpclk_source_cb();
}

int coex_register_start_cb(int (*cb)(void))
{
    return coex_core_register_start_cb(cb);
}

void esp_coex_ieee802154_txrx_pti_set(ieee802154_coex_event_t event)
{
    hal_set_IEEE802154_TXRX_pti(coex_ieee802154_pti_get(event));
}

void esp_coex_ieee802154_ack_pti_set(ieee802154_coex_event_t event)
{
    hal_set_IEEE802154_ACK_pti(coex_ieee802154_pti_get(event));
}

void esp_coex_ieee802154_coex_break_notify(void)
{
    hal_ieee802154_coex_break_notify();
}

void esp_coex_ieee802154_extcoex_tx_stage(void)
{
    hal_set_IEEE802154_pti_offset(0);
}

void esp_coex_ieee802154_extcoex_rx_stage(void)
{
    hal_set_IEEE802154_pti_offset(ieee802154_pti_offset_backup);
}

void esp_coex_ieee802154_status_enable(void)
{
    coex_schm_status_bit_set(COEX_SCHM_ST_TYPE_I154, COEX_SCHM_I154_ST_ENABLE);
}

void esp_coex_ieee802154_status_disable(void)
{
    coex_schm_status_bit_clear(COEX_SCHM_ST_TYPE_I154, COEX_SCHM_I154_ST_ENABLE);
}

void esp_coex_ieee802154_force_rx_enable(bool enable)
{
    hal_set_IEEE802154_force_rx_enable(enable);
    hal_set_IEEE802154_coex_delay(8);
}
