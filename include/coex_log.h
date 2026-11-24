#pragma once

#include <stdint.h>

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

#define COEX_DRAM_SECTION(n) __attribute__((section(".dram1." #n)))
#define COEX_IRAM_SECTION(n) __attribute__((section(".coexiram." #n)))
#define COEX_IRAM1_SECTION(n) __attribute__((section(".iram1." #n)))

int coexist_printf(const char *format, ...);
