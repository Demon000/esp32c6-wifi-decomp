#include <stdint.h>

#include "esp_coex_api.h"

#define COEX_GPIO_DEBUG_MAX_EVENT 5

extern esp_err_t coex_hw_debug_matrix_init(void);
extern esp_err_t coex_hw_debug_matrix_config(uint32_t event);

uint32_t coex_log_level __attribute__((section(".dram1.1"))) = 1;
static void (*s_gpio_debug_cb)(int evt, coex_gpio_debug_sig_t sig) __attribute__((section(".dram1.2")));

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

__attribute__((section(".iram1.3"))) void coex_dbg_output(int evt, coex_gpio_debug_sig_t sig)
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
