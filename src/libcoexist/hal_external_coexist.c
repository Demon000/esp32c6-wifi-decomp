#include <stdbool.h>
#include <stdint.h>

#include "esp_coex_api.h"
#include "modem_reg.h"

#define COEX_DRAM_STR(n, str)                                                         \
    (__extension__({                                                                  \
        static char coex_str[] __attribute__((section(".dram1." #n))) = (str);       \
        (const char *)&coex_str;                                                      \
    }))

#define COEX_LOG(n, format, ...) \
    coexist_printf(COEX_DRAM_STR(n, "[%u] " format), (uint32_t)g_coa_funcs_p->_esp_timer_get_time(), ##__VA_ARGS__)

#define EXT_COEX_LEADER_SYNC 20

extern int coexist_printf(const char *format, ...);
extern external_coex_wire_t esp_coex_external_get_wire_type(void);
extern uint8_t hal_get_IEEE802154_pti_offset(void);
extern uint8_t ieee802154_pti_offset_backup;

static bool s_external_coex_is_slv_mode;

void hal_set_extern_coex_sync(uint32_t sync)
{
    WIFI_REG_SET_FIELD(EXT_COEX_CONF_REG, EXT_COEX_SYNC, sync);
}

void hal_set_extern_coex_mode(uint8_t mode)
{
    WIFI_REG_SET_FIELD(EXT_COEX_PTI_REG, EXT_COEX_MODE, mode);
}

void hal_set_extern_coex_delay(uint8_t delay)
{
    WIFI_REG_SET_FIELD(EXT_COEX_CONF_REG, EXT_COEX_DELAY, delay);
}

void hal_set_extern_coex_validity(bool high_valid)
{
    if (high_valid)
        EXT_COEX_CONF_REG |= EXT_COEX_HIGH_VALID_M;
    else
        EXT_COEX_CONF_REG &= ~EXT_COEX_HIGH_VALID_M;
}

void hal_enable_extern_coex(void)
{
    COEX_REG_4D0 |= COEX_REG_4D0_BITS0_M;
    COEX_PTI_OFFSET_REG |= COEX_PTI_OFFSET_M;
    ieee802154_pti_offset_backup = hal_get_IEEE802154_pti_offset();
    EXT_COEX_CONF1_REG |= EXT_COEX_CONF1_EN_M;
    EXT_COEX_CONF_REG |= EXT_COEX_EN_M;
}

void hal_disable_extern_coex(void)
{
    COEX_REG_4D0 &= ~COEX_REG_4D0_BITS0_M;
    COEX_PTI_OFFSET_REG &= ~COEX_PTI_OFFSET_M;
    ieee802154_pti_offset_backup = hal_get_IEEE802154_pti_offset();
    EXT_COEX_CONF1_REG &= ~EXT_COEX_CONF1_EN_M;
    EXT_COEX_CONF_REG &= ~EXT_COEX_EN_M;
}

void hal_set_extern_pti(uint8_t pti0, uint8_t pti1, uint8_t pti2, uint8_t pti3, uint8_t pti4, uint8_t pti5)
{
    if (s_external_coex_is_slv_mode) {
        external_coex_wire_t wire = esp_coex_external_get_wire_type();
        uint8_t pti = 0;

        if (wire != EXTERN_COEX_WIRE_1 && wire != EXTERN_COEX_WIRE_4)
            pti = 0xf;

        WIFI_REG_SET_FIELD(EXT_COEX_PTI_REG, EXT_COEX_PTI3, pti);
        EXT_COEX_PTI_REG &= ~EXT_COEX_PTI2_M;
        EXT_COEX_PTI_REG |= EXT_COEX_PTI1_M;
        EXT_COEX_PTI_REG &= ~EXT_COEX_PTI0_M;
    } else {
        EXT_COEX_PTI_REG &= ~EXT_COEX_PTI3_M;
        WIFI_REG_SET_FIELD(EXT_COEX_PTI_REG, EXT_COEX_PTI2, pti0);
        WIFI_REG_SET_FIELD(EXT_COEX_PTI_REG, EXT_COEX_PTI1, pti1);
        WIFI_REG_SET_FIELD(EXT_COEX_PTI_REG, EXT_COEX_PTI0, pti2);
    }
}


void hal_clr_extern_pti(void)
{
    if (s_external_coex_is_slv_mode) {
        EXT_COEX_PTI_REG |= EXT_COEX_BITS24_M;
        EXT_COEX_PTI_REG |= EXT_COEX_BITS20_M;
        EXT_COEX_PTI_REG |= EXT_COEX_BITS16_M;
    }

    EXT_COEX_PTI_REG &= ~EXT_COEX_PTI3_M;
    EXT_COEX_PTI_REG &= ~EXT_COEX_PTI2_M;
    EXT_COEX_PTI_REG &= ~EXT_COEX_PTI1_M;
    EXT_COEX_PTI_REG &= ~EXT_COEX_PTI0_M;
}

void hal_set_extern_pti_mode(esp_extern_coex_work_mode_t mode)
{
    hal_set_extern_coex_sync(0);
    hal_set_extern_coex_mode(mode);

    switch (mode) {
    case EXTERNAL_COEX_LEADER_ROLE:
        s_external_coex_is_slv_mode = false;
        hal_set_extern_coex_sync(EXT_COEX_LEADER_SYNC);
        break;
    case 1:
        s_external_coex_is_slv_mode = false;
        EXT_COEX_PTI_REG |= EXT_COEX_BITS30_M;
        break;
    case EXTERNAL_COEX_FOLLOWER_ROLE:
        s_external_coex_is_slv_mode = true;
        external_coex_wire_t wire = esp_coex_external_get_wire_type();

        WIFI_REG_SET_FIELD(EXT_COEX_PTI_REG, EXT_COEX_BITS24, 1);
        if (wire == EXTERN_COEX_WIRE_1) {
            WIFI_REG_SET_FIELD(EXT_COEX_PTI_REG, EXT_COEX_BITS20, 1);
            WIFI_REG_SET_FIELD(EXT_COEX_PTI_REG, EXT_COEX_BITS16, 1);
        } else {
            WIFI_REG_SET_FIELD(EXT_COEX_PTI_REG, EXT_COEX_BITS20, 8);
            WIFI_REG_SET_FIELD(EXT_COEX_PTI_REG, EXT_COEX_BITS16, 0xc);
        }
        break;
    default:
        COEX_LOG(1, "HW coexistence setups the unexpected work mode.");
        break;
    }
}
