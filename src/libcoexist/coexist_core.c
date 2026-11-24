#include <stdbool.h>
#include <stdint.h>

#include "coex_internal.h"
#include "coex_log.h"
#include "esp_coex_api.h"
#include "modem_reg.h"

#define ESP_FAIL -1
#define ESP_ERR_NO_MEM 0x101
#define ESP_ERR_INVALID_STATE 0x103

#define pdTRUE 1
#define COEX_ADAPTER_FUNCS_TIME_BLOCKING 0xffffffff

#define COEX_EVENT_NUM 48
#define COEX_PTI_MAX 15
#define COEX_TIMER_NONE 0xff

/* The coexistence state of the core: the lock, whether the scheduler runs,
 * and the callback that coex_core_enable() calls when it starts. */
struct coex_env {
    void *semphr;
    uint32_t status;
    uint8_t byte8;
    uint8_t byte9;
    int (*start_cb)(void);
};

/* Default durations in microseconds of the events that coex_core_event_duration_get()
 * reports: events 4, 7, 9, 45 and 46. */
struct coex_param {
    uint32_t event_duration[5];
};

struct coex_param g_coex_param = {
    .event_duration = { 25000, 20000, 5000, 25000, 50000 },
};

struct coex_env coex_env COEX_DRAM_SECTION(1) = {
    .byte9 = 1,
};

uint8_t coex_pti_tab[COEX_EVENT_NUM] COEX_DRAM_SECTION(2) = {
    10, 5, 7, 7, 10, 1, 1, 1, 1, 7, 3, 2, 1, 1, 1, 1,
    4, 9, 4, 4, 9, 4, 9, 4, 4, 5, 5, 5, 5, 4, 4, 4,
    4, 2, 2, 2, 15, 10, 4, 14, 0, 12, 8, 3, 1, 10, 10, 15,
};

static uint8_t coex_enabled_ref;

static int coex_core_lock(void)
{
    int32_t hptw = 0;
    int32_t ret;

    if (!coex_env.semphr)
        return ESP_ERR_INVALID_STATE;

    if (g_coa_funcs_p->_is_in_isr()) {
        ret = g_coa_funcs_p->_semphr_take_from_isr(coex_env.semphr, &hptw);
        if (hptw)
            g_coa_funcs_p->_task_yield_from_isr();
    } else {
        ret = g_coa_funcs_p->_semphr_take(coex_env.semphr, COEX_ADAPTER_FUNCS_TIME_BLOCKING);
    }

    return ret == pdTRUE ? ESP_OK : ESP_FAIL;
}

static int coex_core_unlock(void)
{
    int32_t hptw = 0;
    int32_t ret = ESP_ERR_INVALID_STATE;

    if (!coex_env.semphr)
        return ret;

    if (g_coa_funcs_p->_is_in_isr()) {
        ret = g_coa_funcs_p->_semphr_give_from_isr(coex_env.semphr, &hptw);
        if (hptw)
            g_coa_funcs_p->_task_yield_from_isr();
    } else {
        ret = g_coa_funcs_p->_semphr_give(coex_env.semphr);
    }

    if (ret != pdTRUE)
        return ESP_FAIL;

    return ESP_OK;
}

esp_err_t coex_core_pti_set(uint32_t event, uint32_t pti)
{
    if (event >= COEX_EVENT_NUM || pti > COEX_PTI_MAX)
        return ESP_ERR_INVALID_ARG;

    coex_pti_tab[event] = pti;

    return ESP_OK;
}

COEX_IRAM_SECTION(3) esp_err_t coex_core_pti_get(uint32_t event, uint8_t *pti)
{
    if (!pti)
        return ESP_ERR_INVALID_ARG;

    *pti = coex_pti_tab[event];

    return ESP_OK;
}

COEX_IRAM1_SECTION(4) uint8_t coex_core_timer_idx_get(uint32_t event)
{
    switch (event) {
    case 1:
        return 0;
    case 2:
        return 1;
    case 36:
        return 4;
    case 38:
        return 2;
    case 45:
    case 46:
        return 3;
    default:
        return COEX_TIMER_NONE;
    }
}

COEX_IRAM1_SECTION(5) esp_err_t coex_core_request(uint32_t module, uint32_t event, uint32_t latency,
                                                  uint32_t duration)
{
    uint8_t timer = coex_core_timer_idx_get(event);

    if (timer == COEX_TIMER_NONE)
        return ESP_ERR_INVALID_ARG;

    coex_hw_timer_set(timer, module, coex_pti_tab[event], latency, duration);
    coex_hw_timer_enable(timer);

    return ESP_OK;
}

COEX_IRAM1_SECTION(6) esp_err_t coex_core_release(uint32_t module, uint32_t event)
{
    uint8_t timer = coex_core_timer_idx_get(event);
    esp_err_t ret = ESP_ERR_INVALID_ARG;

    if (timer != COEX_TIMER_NONE) {
        coex_hw_timer_disable(timer);
        ret = ESP_OK;
    }

    return ret;
}

int coex_core_event_duration_get(uint32_t event, uint32_t *duration)
{
    if (!duration)
        return -1;

    switch (event) {
    case 4:
        *duration = g_coex_param.event_duration[0];
        return 0;
    case 7:
        *duration = g_coex_param.event_duration[1];
        return 0;
    case 9:
        *duration = g_coex_param.event_duration[2];
        return 0;
    case 45:
        *duration = g_coex_param.event_duration[3];
        return 0;
    case 46:
        *duration = g_coex_param.event_duration[4];
        return 0;
    default:
        *duration = 0;
        return -1;
    }
}

esp_err_t coex_core_pre_init(void)
{
    if (!coex_env.semphr) {
        coex_env.semphr = g_coa_funcs_p->_semphr_create(1, 1);
        if (!coex_env.semphr) {
            COEX_LOG(7, "CO: create semaphore error!\n");
            return ESP_ERR_NO_MEM;
        }
    }

    if (coex_schm_init()) {
        COEX_LOG(8, "CO: init coex schm error!\n");
        g_coa_funcs_p->_semphr_delete(coex_env.semphr);
        return ESP_ERR_NO_MEM;
    }

    if (coex_core_lock())
        return ESP_FAIL;

    esp_err_t ret = coex_rom_osi_funcs_init();

    if (g_coa_funcs_p->_env_is_chip())
        coex_hw_timer_freq_set(MODEM_LPCON_CLK_COEX_LP_SEL_XTAL, 50);
    else
        coex_hw_timer_freq_set(MODEM_LPCON_CLK_COEX_LP_SEL_XTAL32K, 1);
    coex_hw_clear_reg();
    coex_core_unlock();

    return ret;
}

esp_err_t coex_core_init(void)
{
    return ESP_OK;
}

esp_err_t coex_core_deinit(void)
{
    return ESP_OK;
}

esp_err_t coex_core_enable(void)
{
    esp_err_t ret = ESP_FAIL;

    if (!coex_core_lock()) {
        ret = ESP_OK;
        coex_enabled_ref++;
        if (coex_enabled_ref <= 1) {
            coex_core_unlock();
        } else {
            coex_env.status = 1;
            coex_core_unlock();
            if (coex_env.start_cb)
                coex_env.start_cb();
        }
    }

    return ret;
}

esp_err_t coex_core_disable(void)
{
    esp_err_t ret = ESP_FAIL;

    if (!coex_core_lock()) {
        ret = ESP_OK;
        coex_enabled_ref--;
        if (coex_enabled_ref != 1) {
            coex_core_unlock();
        } else {
            coex_env.status = 0;
            coex_core_unlock();
        }
    }

    return ret;
}

COEX_IRAM_SECTION(9) uint32_t coex_core_status_get(void)
{
    return coex_env.status;
}

esp_err_t coex_core_register_start_cb(int (*cb)(void))
{
    esp_err_t ret = coex_core_lock();

    if (ret)
        return ESP_ERR_INVALID_STATE;

    coex_env.start_cb = cb;
    coex_core_unlock();

    return ret;
}
