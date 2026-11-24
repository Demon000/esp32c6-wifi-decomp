/*
 * SPDX-FileCopyrightText: 2022-2026 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <stddef.h>
#include <stdint.h>

/* The REG DMA retention link configuration of ESP-IDF soc/regdma.h, which
 * the Wi-Fi libraries hand to the sleep retention driver. */

#define ENTRY(n) (1u << (n))

typedef enum regdma_link_mode {
    REGDMA_LINK_MODE_CONTINUOUS = 0,
    REGDMA_LINK_MODE_ADDR_MAP,
    REGDMA_LINK_MODE_WRITE,
    REGDMA_LINK_MODE_WAIT,
} regdma_link_mode_t;

typedef struct regdma_link_head {
    volatile uint32_t length : 10, reserve0 : 6, mode : 4, reserve1 : 8, branch : 1, skip_r : 1, skip_b : 1, eof : 1;
} regdma_link_head_t;

typedef struct regdma_link_continuous_body {
    volatile void *next;
    volatile void *backup;
    volatile void *restore;
    volatile void *mem;
} regdma_link_continuous_body_t;

typedef struct regdma_link_addr_map_body {
    volatile void *next;
    volatile void *backup;
    volatile void *restore;
    volatile void *mem;
    volatile uint32_t map[4];
} regdma_link_addr_map_body_t;

typedef struct regdma_link_write_wait_body {
    volatile void *next;
    volatile void *backup;
    volatile uint32_t value;
    volatile uint32_t mask;
} regdma_link_write_wait_body_t;

typedef struct regdma_link_config {
    regdma_link_head_t head;
    union {
        regdma_link_continuous_body_t continuous;
        regdma_link_addr_map_body_t addr_map;
        regdma_link_write_wait_body_t write_wait;
    };
    int id;
} regdma_link_config_t;

typedef struct {
    regdma_link_config_t config;
    uint32_t owner;
} regdma_entries_config_t;

typedef regdma_entries_config_t sleep_retention_entries_config_t;

#define REGDMA_LINK_HEAD_INIT(_l, _m, _b, _sr, _sb) \
    {                                               \
        .length = (_l),                             \
        .mode = (_m),                               \
        .branch = (_b),                             \
        .skip_r = (_sr),                            \
        .skip_b = (_sb),                            \
        .eof = 0                                    \
    }

#define REGDMA_LINK_CONTINUOUS_INIT(_id, _backup, _restore, _len, _skip_b, _skip_r)                  \
    {                                                                                                \
        .head = REGDMA_LINK_HEAD_INIT(_len, REGDMA_LINK_MODE_CONTINUOUS, 0, _skip_r, _skip_b),       \
        .continuous = {.next = NULL, .backup = (void *)(_backup), .restore = (void *)(_restore), .mem = NULL}, \
        .id = (_id)                                                                                  \
    }

#define REGDMA_LINK_ADDR_MAP_INIT(_id, _backup, _restore, _len, _skip_b, _skip_r, ...)               \
    {                                                                                                \
        .head = REGDMA_LINK_HEAD_INIT(_len, REGDMA_LINK_MODE_ADDR_MAP, 0, _skip_r, _skip_b),         \
        .addr_map = {.next = NULL,                                                                   \
                     .backup = (void *)(_backup),                                                    \
                     .restore = (void *)(_restore),                                                  \
                     .mem = NULL,                                                                    \
                     .map = {__VA_ARGS__}},                                                          \
        .id = (_id)                                                                                  \
    }

#define REGDMA_LINK_WRITE_INIT(_id, _backup, _val, _mask, _skip_b, _skip_r)                          \
    {                                                                                                \
        .head = REGDMA_LINK_HEAD_INIT(0, REGDMA_LINK_MODE_WRITE, 0, _skip_r, _skip_b),               \
        .write_wait = {.next = NULL, .backup = (void *)(_backup), .value = (_val), .mask = (_mask)},  \
        .id = (_id)                                                                                  \
    }
