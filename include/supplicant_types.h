#pragma once

#include <stdint.h>

/* The integer types of the ESP-IDF supplicant, which esp_wifi_driver.h uses
 * without including them. Its utils/common.h defines them, but through
 * port/include/os.h it also adds a static memset_func to every object,
 * which the vendor objects do not have. */
typedef uint64_t u64;
typedef uint32_t u32;
typedef uint16_t u16;
typedef uint8_t u8;
typedef int64_t s64;
typedef int32_t s32;
typedef int16_t s16;
typedef int8_t s8;
