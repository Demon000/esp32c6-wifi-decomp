#include <stdint.h>

#include "esp_coex_i154.h"
#include "esp_coexist.h"
#include "private/esp_coexist_adapter.h"
#include "private/esp_coexist_debug.h"
#include "private/esp_coexist_internal.h"

#include "coex_internal.h"
#include "coex_log.h"

#define COEX_GPIO_DEBUG_MAX_EVENT 5

uint32_t coex_log_level COEX_DRAM_SECTION(1) = 1;
static void (*s_gpio_debug_cb)(int evt, coex_gpio_debug_sig_t sig) COEX_DRAM_SECTION(2);

esp_err_t coex_gpio_debug_matrix_init(void)
{
    return coex_hw_debug_matrix_init();
}

esp_err_t coex_gpio_debug_matrix_config(int event)
{
    return coex_hw_debug_matrix_config(event);
}

void coex_set_gpio_debug_cb(void (*cb)(int evt, coex_gpio_debug_sig_t sig))
{
    s_gpio_debug_cb = cb;
}

COEX_IRAM1_SECTION(3) void coex_dbg_output(int evt, coex_gpio_debug_sig_t sig)
{
    if (s_gpio_debug_cb)
        s_gpio_debug_cb(evt, sig);
}

int coex_gpio_debug_max_event_get(void)
{
    return COEX_GPIO_DEBUG_MAX_EVENT;
}

void coex_dbg_set_log_level(uint32_t level)
{
    coex_log_level = level;
}
