#pragma once

#include <stdint.h>

/* wifi_log() levels, from ESP-IDF esp_private/wifi.h. */
enum wifi_log_level {
    WIFI_LOG_NONE = 0,
    WIFI_LOG_ERROR,
    WIFI_LOG_WARNING,
    WIFI_LOG_INFO,
    WIFI_LOG_DEBUG,
    WIFI_LOG_VERBOSE,
};

/* Module 1 is ESP-IDF's WIFI_LOG_MODULE_WIFI and the one libnet80211 passes
 * most often. libpp passes 6 and sometimes 5, and some functions of
 * libnet80211 pass 6 as well. ESP-IDF defines neither. */
#define WIFI_LOG_MODULE_WIFI 1
#define WIFI_LOG_MODULE_5 5
#define WIFI_LOG_MODULE_6 6

/* Submodules are bit masks. ESP-IDF names only the low four bits. */
#define WIFI_LOG_SUBMODULE(bit) (1u << (bit))

void wifi_log(uint32_t module, uint32_t submodule, enum wifi_log_level level, const char *format, ...);

/* The vendor places each format string in its own section, named after the
 * level and suffixed with the __COUNTER__ value, like the IRAM sections.
 * ESP-IDF's linker.lf collects the ".rodata_wlog_<level>" sections. */
#define WIFI_LOG_STRINGIFY(x) #x
#define WIFI_LOG_SECTION(level, n) __attribute__((section(".rodata_wlog_" level "." WIFI_LOG_STRINGIFY(n))))

#define WIFI_LOG_AT(n, level, name, module, submodule, format, ...)                        \
    do {                                                                                  \
        static const char wlog_format[] WIFI_LOG_SECTION(name, n) = format;              \
        wifi_log(module, submodule, level, wlog_format, ##__VA_ARGS__);                   \
    } while (0)

#define WIFI_LOGE(n, module, submodule, format, ...) \
    WIFI_LOG_AT(n, WIFI_LOG_ERROR, "error", module, submodule, format, ##__VA_ARGS__)

#define WIFI_LOGW(n, module, submodule, format, ...) \
    WIFI_LOG_AT(n, WIFI_LOG_WARNING, "warning", module, submodule, format, ##__VA_ARGS__)

#define WIFI_LOGI(n, module, submodule, format, ...) \
    WIFI_LOG_AT(n, WIFI_LOG_INFO, "info", module, submodule, format, ##__VA_ARGS__)

/* A failed internal check in libpp logs the function and the vendor's source
 * line. */
#define WIFI_IPENCIL(n, line) \
    WIFI_LOGW(n, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(13), "ipencil %s %d\n", __func__, line)

#define WIFI_LOGD(n, module, submodule, format, ...) \
    WIFI_LOG_AT(n, WIFI_LOG_DEBUG, "debug", module, submodule, format, ##__VA_ARGS__)

#define WIFI_LOGV(n, module, submodule, format, ...) \
    WIFI_LOG_AT(n, WIFI_LOG_VERBOSE, "verbose", module, submodule, format, ##__VA_ARGS__)

/* A failed check in libnet80211 logs the source file and the vendor's line,
 * then hangs. */
#define NET80211_ASSERT(n, cond, file, line)                                                          \
    do {                                                                                              \
        if (!(cond)) {                                                                                \
            WIFI_LOGE(n, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(11), "%s %d\n", file, line);       \
            while (1) {                                                                               \
            }                                                                                         \
        }                                                                                             \
    } while (0)
