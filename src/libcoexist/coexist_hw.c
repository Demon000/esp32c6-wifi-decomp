#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "esp_coex_api.h"
#include "modem_reg.h"

#define COEX_DRAM_STR(n, str)                                                         \
    (__extension__({                                                                  \
        static char coex_str[] __attribute__((section(".dram1." #n))) = (str);       \
        (const char *)&coex_str;                                                      \
    }))

#define COEX_LOG(n, format, ...) \
    coexist_printf(COEX_DRAM_STR(n, "[%u] " format), (uint32_t)g_coa_funcs_p->_esp_timer_get_time(), ##__VA_ARGS__)

#define COEX_IRAM_SECTION(n) __attribute__((section(".coexiram." #n)))

/* Microseconds in units of 2^-19, so that a tick period keeps its fraction. */
#define COEX_US_SHIFT 19
#define COEX_US_SCALED (1000000ull << COEX_US_SHIFT)

#define COEX_TIMER_UNFORCE_TICKS 1000
#define COEX_DEBUG_SIGNAL_BASE 0x4a

extern int coexist_printf(const char *format, ...);

uint8_t ieee802154_pti_offset_backup = 0xf;

bool coex_hw_timer_tick_get(uint32_t us, uint32_t *ticks)
{
    uint32_t sel = WIFI_REG_GET_FIELD(MODEM_LPCON_COEX_LP_CLK_CONF_REG, MODEM_LPCON_CLK_COEX_LP_SEL);
    uint32_t div = WIFI_REG_GET_FIELD(MODEM_LPCON_COEX_LP_CLK_CONF_REG, MODEM_LPCON_CLK_COEX_LP_DIV_NUM);
    uint32_t period;

    if (sel == MODEM_LPCON_CLK_COEX_LP_SEL_XTAL32K)
        period = g_coa_funcs_p->_env_is_chip() ? 16000000 : 16384000;
    else if (sel == MODEM_LPCON_CLK_COEX_LP_SEL_XTAL)
        period = (div + 1) * COEX_US_SCALED / (g_coa_funcs_p->_xtal_freq_get() * 1000000);
    else if (sel == MODEM_LPCON_CLK_COEX_LP_SEL_OSC_FAST)
        period = (div + 1) * COEX_US_SCALED / 20000000;
    else if (sel == MODEM_LPCON_CLK_COEX_LP_SEL_OSC_SLOW)
        period = 1;
    else
        return false;

    *ticks = ((uint64_t)us << COEX_US_SHIFT) / period;

    return true;
}

bool coex_hw_timer_freq_set(uint32_t sel, uint32_t div)
{
    if ((sel == MODEM_LPCON_CLK_COEX_LP_SEL_XTAL32K && div == 1) ||
        (sel == MODEM_LPCON_CLK_COEX_LP_SEL_XTAL && div > 49) ||
        (sel == MODEM_LPCON_CLK_COEX_LP_SEL_OSC_FAST && div > 39) ||
        (sel == MODEM_LPCON_CLK_COEX_LP_SEL_OSC_SLOW && div > 2)) {
        WIFI_REG_SET_FIELD(MODEM_LPCON_COEX_LP_CLK_CONF_REG, MODEM_LPCON_CLK_COEX_LP_SEL, sel);
        WIFI_REG_SET_FIELD(MODEM_LPCON_COEX_LP_CLK_CONF_REG, MODEM_LPCON_CLK_COEX_LP_DIV_NUM, div - 1);
        return true;
    }

    return false;
}



COEX_IRAM_SECTION(1) void coex_hw_timer_set(uint32_t timer, uint32_t bits28, uint32_t bits24, uint32_t time1_us,
                                            uint32_t time0_us)
{
    uint32_t ticks;

    WIFI_REG_SET_FIELD_M(COEX_TIMER_CONF0_REG(timer), COEX_TIMER_BITS28, bits28);
    WIFI_REG_SET_FIELD_M(COEX_TIMER_CONF0_REG(timer), COEX_TIMER_BITS24, bits24);
    coex_hw_timer_tick_get(time0_us, &ticks);
    WIFI_REG_SET_FIELD(COEX_TIMER_CONF0_REG(timer), COEX_TIMER_TICKS, ticks);
    coex_hw_timer_tick_get(time1_us, &ticks);
    WIFI_REG_SET_FIELD(COEX_TIMER_CONF1_REG(timer), COEX_TIMER_TICKS, ticks);
}

COEX_IRAM_SECTION(2) void coex_hw_timer_enable(uint32_t timer)
{
    COEX_TIMER_DISABLE_REG(timer) &= ~BIT(0);
    COEX_TIMER_ENABLE_REG(timer) |= BIT(0);
}

COEX_IRAM_SECTION(3) void coex_hw_timer_disable(uint32_t timer)
{
    COEX_TIMER_ENABLE_REG(timer) &= ~BIT(0);
    COEX_TIMER_DISABLE_REG(timer) |= BIT(0);
}

void coex_hw_timer_force(uint32_t timer)
{
    WIFI_REG_SET_FIELD(COEX_TIMER_CONF0_REG(timer), COEX_TIMER_TICKS, 0);
}

void coex_hw_timer_unforce(uint32_t timer)
{
    WIFI_REG_SET_FIELD(COEX_TIMER_CONF0_REG(timer), COEX_TIMER_TICKS, COEX_TIMER_UNFORCE_TICKS);
}

void coex_hw_clear_reg(void)
{
    MODEM_LPCON_CLK_CONF_REG |= MODEM_LPCON_CLK_COEX_EN_M;

    for (uint32_t addr = COEX_REG_FIRST; addr != COEX_REG_END; addr += 4) {
        uint32_t regs[5] = { 0x600af49c, 0x600af4a0, 0x600af4c0, 0x600af4c4, 0x600af4c8 };
        uint32_t defaults[5] = { 0x40000000, 1, 1, 2, 3 };
        uint32_t value = 0;

        for (int i = 0; i < 5; i++) {
            if (regs[i] == addr) {
                value = defaults[i];
                break;
            }
        }
        WIFI_MAC_REG(addr) = value;
    }

    MODEM_LPCON_CLK_CONF_REG &= ~MODEM_LPCON_CLK_COEX_EN_M;
}

void hal_set_IEEE802154_TXRX_pti(uint8_t pti)
{
    WIFI_REG_SET_FIELD(IEEE802154_COEX_PTI_REG, IEEE802154_COEX_PTI, pti);
}

void hal_set_IEEE802154_ACK_pti(uint8_t pti)
{
    WIFI_REG_SET_FIELD(IEEE802154_COEX_PTI_REG, IEEE802154_COEX_ACK_PTI, pti);
}

void hal_set_IEEE802154_force_rx_enable(bool enable)
{
    WIFI_REG_SET_FIELD(IEEE802154_CTRL_CFG_REG, IEEE802154_FORCE_RX_ENB, enable);
}

void hal_set_IEEE802154_coex_delay(uint8_t delay)
{
    WIFI_REG_SET_FIELD(IEEE802154_CTRL_CFG_REG, IEEE802154_COEX_ARB_DELAY, delay);
}

void hal_set_IEEE802154_pti_offset(uint8_t offset)
{
    WIFI_REG_SET_FIELD(COEX_PTI_OFFSET_REG, COEX_PTI_OFFSET, offset);
}

uint8_t hal_get_IEEE802154_pti_offset(void)
{
    return WIFI_REG_GET_FIELD(COEX_PTI_OFFSET_REG, COEX_PTI_OFFSET);
}

void hal_ieee802154_coex_break_notify(void)
{
    if (IEEE802154_TX_CCM_SCHEDULE_STATUS_REG & BIT(18))
        return;

    uint8_t pti = IEEE802154_COEX_PTI_REG;

    IEEE802154_COEX_PTI_REG = 0xff;
    IEEE802154_COMMAND_REG = IEEE802154_CMD_TX_START;

    uint64_t start = g_coa_funcs_p->_esp_timer_get_time();
    uint64_t now = g_coa_funcs_p->_esp_timer_get_time();

    while (now - start <= 3)
        now = g_coa_funcs_p->_esp_timer_get_time();

    IEEE802154_COMMAND_REG = IEEE802154_CMD_STOP;
    IEEE802154_COEX_PTI_REG = pti;
}



esp_err_t coex_hw_debug_matrix_config(uint32_t event)
{
    esp_err_t ret = ESP_ERR_INVALID_ARG;

    if (event == 0)
        ret = g_coa_funcs_p->_debug_matrix_init(event, COEX_DEBUG_SIGNAL_BASE, false);
    else if (event == 1)
        ret = g_coa_funcs_p->_debug_matrix_init(event, COEX_DEBUG_SIGNAL_BASE - 1, false);
    else if (event == 2)
        ret = g_coa_funcs_p->_debug_matrix_init(event, COEX_DEBUG_SIGNAL_BASE - 2, false);
    else if (event == 3)
        ret = g_coa_funcs_p->_debug_matrix_init(event, COEX_DEBUG_SIGNAL_BASE - 3, false);

    if (ret == ESP_OK) {
        MODEM_REG_901C = 2;
        IO_MUX_MODEM_DIAG_EN_REG = 0xf;
    } else {
        COEX_LOG(4, "coex event %u invalid (0x%x)\n", event, ret);
    }

    return ret;
}



esp_err_t coex_hw_debug_matrix_init(void)
{
    coex_hw_debug_matrix_config(3);
    coex_hw_debug_matrix_config(2);
    coex_hw_debug_matrix_config(1);
    coex_hw_debug_matrix_config(0);

    return ESP_OK;
}
