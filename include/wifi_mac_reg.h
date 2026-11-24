#pragma once

#include <stdint.h>

/* ESP-IDF places IRAM functions in ".<name>.<__COUNTER__>" sections, so the
 * suffix is the counter value in the vendor's translation unit. */
#define WIFI_IRAM_SECTION(n) __attribute__((section(".wifi0iram." #n)))

#define WIFI_MAC_REG(addr) (*(volatile uint32_t *)(addr))

/* Per transmit queue registers, 16 bytes apart, queue 0 highest. */
#define WIFI_TXQ_CONF_REG(q) WIFI_MAC_REG(0x600a4d68 - (q) * 16)
#define WIFI_TXQ_CONF_AIFS_M 0x0f000000
#define WIFI_TXQ_CONF_AIFS_S 24
#define WIFI_TXQ_CONF_HE_M 0x00c00000
#define WIFI_TXQ_CONF_HE_S 22
#define WIFI_TXQ_CONF_BACKOFF_M 0x003ff000
#define WIFI_TXQ_CONF_BACKOFF_S 12

#define WIFI_TXQ_PLCP0_REG(q) WIFI_MAC_REG(0x600a4d6c - (q) * 16)
#define WIFI_TXQ_PLCP0_START_M 0xc0000000

/* The vendor shifts the value before masking it, and the order of those two
 * steps decides the instruction sequence. */
#define WIFI_SET_FIELD(reg, field, value) \
    ((reg) = ((reg) & ~(field##_M)) | (((uint32_t)(value) << (field##_S)) & (field##_M)))
