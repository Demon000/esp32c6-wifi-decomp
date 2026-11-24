#pragma once

#include <stdint.h>

/* ESP-IDF places IRAM functions in ".<name>.<__COUNTER__>" sections, so the
 * suffix is the counter value in the vendor's translation unit. */
#define WIFI_IRAM_SECTION(n) __attribute__((section(".wifi0iram." #n)))

#define WIFI_SLP_RX_IRAM_SECTION(n) __attribute__((section(".wifislprxiram." #n)))

#define WIFI_MAC_REG(addr) (*(volatile uint32_t *)(addr))

/* Receive descriptor ring. The last descriptor's address is split: its low
 * 20 bits in RX_LAST_DSCR, its high 12 bits in RX_LAST_DSCR_HI. */
#define WIFI_MAC_RX_CTRL_REG WIFI_MAC_REG(0x600a4080)
#define WIFI_MAC_RX_CTRL_DSCR_RELOAD_M 0x00000001
#define WIFI_MAC_RX_BASE_DSCR_REG WIFI_MAC_REG(0x600a4084)
#define WIFI_MAC_RX_NEXT_DSCR_REG WIFI_MAC_REG(0x600a4088)
#define WIFI_MAC_RX_LAST_DSCR_REG WIFI_MAC_REG(0x600a408c)
#define WIFI_MAC_RX_LAST_DSCR_LO_M 0x000fffff
#define WIFI_MAC_RX_LAST_DSCR_HI_REG WIFI_MAC_REG(0x600a4c70)
#define WIFI_MAC_RX_LAST_DSCR_HI_M 0xfff00000

/* Receive end status. wdev logs the upper half as rxend_state. */
#define WIFI_MAC_RX_END_REG WIFI_MAC_REG(0x600a40a8)
#define WIFI_MAC_RX_END_STATE_S 16
#define WIFI_MAC_RX_END_INFO_M 0x000000ff

/* Read together by hal_mac_rx_get_end_info(); their fields are unknown. */
#define WIFI_MAC_RX_END_INFO0_REG WIFI_MAC_REG(0x600a4e24)
#define WIFI_MAC_RX_END_INFO1_REG WIFI_MAC_REG(0x600a4e28)
#define WIFI_MAC_RX_END_INFO3_REG WIFI_MAC_REG(0x600a43b0)
#define WIFI_MAC_RX_END_INFO4_REG WIFI_MAC_REG(0x600a43ac)
#define WIFI_MAC_RX_END_INFO5_REG WIFI_MAC_REG(0x600a43a8)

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
