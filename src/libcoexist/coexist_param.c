#include <stdbool.h>
#include <stdint.h>

#include "esp_coex_i154.h"
#include "esp_coexist.h"
#include "private/esp_coexist_adapter.h"
#include "private/esp_coexist_debug.h"
#include "private/esp_coexist_internal.h"

#include "coex_internal.h"
#include "coex_log.h"

static bool s_coex_rom_data_init;

void coex_rom_data_init(void)
{
    if (s_coex_rom_data_init)
        return;

    coex_env_ptr = &coex_env;
    coex_schm_env_ptr = &coex_schm_env;
    coex_pti_tab_ptr = coex_pti_tab;
    g_coex_param_ptr = &g_coex_param;
    s_coex_rom_data_init = true;
}

esp_err_t coex_rom_osi_funcs_init(void)
{
    esp_err_t ret = ESP_OK;

    coexist_printf("coexist rom version %s\n", esp_coex_rom_version_get());
    coex_rom_data_init();

    if (coexist_funcs)
        return ret;

    coexist_funcs = g_coa_funcs_p->_malloc_internal(sizeof(*coexist_funcs));
    if (!coexist_funcs) {
        COEX_LOG(1, "No memory to allocate coexist osi funcs\n");
        return ESP_ERR_NO_MEM;
    }

    coexist_funcs->pti_get = coex_core_pti_get;
    coexist_funcs->timer_idx_get = coex_core_timer_idx_get;
    coexist_funcs->request = coex_core_request;
    coexist_funcs->release = coex_core_release;
    coexist_funcs->ble_conn_dyn_prio_get = coex_core_ble_conn_dyn_prio_get;
    coexist_funcs->event_duration_get = coex_core_event_duration_get;
    coexist_funcs->status_get = coex_core_status_get;
    coexist_funcs->timer_set = coex_hw_timer_set;
    coexist_funcs->timer_enable = coex_hw_timer_enable;
    coexist_funcs->timer_disable = coex_hw_timer_disable;
    coexist_funcs->schm_lock = coex_schm_lock;
    coexist_funcs->schm_unlock = coex_schm_unlock;
    coexist_funcs->timer_tick_get = coex_hw_timer_tick_get;
    coexist_funcs->schm_status_bitmap_get = coex_schm_status_bitmap_get;

    return ret;
}

void coex_rom_osi_funcs_deinit(void)
{
    if (coexist_funcs) {
        g_coa_funcs_p->_free(coexist_funcs);
        coexist_funcs = NULL;
    }
}
