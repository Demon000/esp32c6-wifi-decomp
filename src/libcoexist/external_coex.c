#include <stdbool.h>
#include <stdint.h>

#include "esp_coex_api.h"

/* The external request and grant status bits of the coexistence scheduler. */
#define EXT_COEX_ST_REQUEST 0x1
#define EXT_COEX_ST_GRANT 0x2

/* The PTI that each external level maps to. */
#define EXT_COEX_PTI_HIGH 12
#define EXT_COEX_PTI_MID 8
#define EXT_COEX_PTI_LOW 3

extern esp_err_t coex_core_enable(void);
extern void coex_core_disable(void);
extern void coex_schm_status_bit_set(uint32_t type, uint32_t status);
extern void coex_schm_status_bit_clear(uint32_t type, uint32_t status);
extern void hal_set_extern_pti(uint8_t pti0, uint8_t pti1, uint8_t pti2, uint8_t pti3, uint8_t pti4, uint8_t pti5);
extern void hal_clr_extern_pti(void);
extern void hal_set_extern_pti_mode(esp_extern_coex_work_mode_t mode);
extern void hal_set_extern_coex_delay(uint8_t delay);
extern void hal_set_extern_coex_validity(bool high_valid);
extern void hal_enable_extern_coex(void);
extern void hal_disable_extern_coex(void);

static external_coex_wire_t g_external_coex_wire_type;

esp_err_t ic_set_extern_coex(esp_coex_pti_level_t level1, esp_coex_pti_level_t level2, esp_coex_pti_level_t level3)
{
    coex_core_enable();
    coex_schm_status_bit_set(COEX_SCHM_ST_TYPE_EXTERNAL_COEX, EXT_COEX_ST_REQUEST);
    coex_schm_status_bit_set(COEX_SCHM_ST_TYPE_EXTERNAL_COEX, EXT_COEX_ST_GRANT);
    uint8_t pti2, pti3;

    if (level2 == EXTERN_COEX_PTI_HIGH)
        pti2 = EXT_COEX_PTI_HIGH;
    else if (level2 == EXTERN_COEX_PTI_MID)
        pti2 = EXT_COEX_PTI_MID;
    else
        pti2 = EXT_COEX_PTI_LOW;
    if (level3 == EXTERN_COEX_PTI_HIGH)
        pti3 = EXT_COEX_PTI_HIGH;
    else if (level3 == EXTERN_COEX_PTI_MID)
        pti3 = EXT_COEX_PTI_MID;
    else
        pti3 = EXT_COEX_PTI_LOW;

    hal_set_extern_pti(EXT_COEX_PTI_LOW, pti2, pti3, 0, 0, 0);
    hal_enable_extern_coex();

    return ESP_OK;
}


void ic_stop_extern_coex(void)
{
    coex_schm_status_bit_clear(COEX_SCHM_ST_TYPE_EXTERNAL_COEX, EXT_COEX_ST_GRANT);
    coex_schm_status_bit_clear(COEX_SCHM_ST_TYPE_EXTERNAL_COEX, EXT_COEX_ST_REQUEST);
    coex_core_disable();
    hal_clr_extern_pti();
    hal_disable_extern_coex();
}

esp_err_t ic_set_extern_coex_params(esp_external_coex_advance_t coex_info, uint32_t out_pti1, uint32_t out_pti2)
{
    hal_set_extern_pti_mode(coex_info.work_mode);
    hal_set_extern_coex_delay(coex_info.delay_us << 4);
    hal_set_extern_coex_validity(coex_info.is_high_valid);

    return ESP_OK;
}

esp_err_t esp_coex_external_set(esp_coex_pti_level_t level1, esp_coex_pti_level_t level2,
                                esp_coex_pti_level_t level3)
{
    return ic_set_extern_coex(level1, level2, level3);
}

esp_err_t esp_coex_external_params(esp_external_coex_advance_t coex_info, uint32_t out_pti1, uint32_t out_pti2)
{
    return ic_set_extern_coex_params(coex_info, out_pti1, out_pti2);
}

void esp_coex_external_stop(void)
{
    ic_stop_extern_coex();
}

void esp_coex_external_set_wire_type(external_coex_wire_t wire_type)
{
    g_external_coex_wire_type = wire_type;
}

external_coex_wire_t esp_coex_external_get_wire_type(void)
{
    return g_external_coex_wire_type;
}
