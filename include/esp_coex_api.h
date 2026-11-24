/*
 * SPDX-FileCopyrightText: 2018-2026 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* Declarations of ESP-IDF v6.1 components/esp_coex that libcoexist
 * implements or calls. coex_adapter_funcs_t is resolved for the ESP32-C6
 * without the two IEEE 802.15.4 interrupt functions: the vendor library
 * reads the magic at offset 76, where it sits without them. */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef int esp_err_t;

#define ESP_OK 0
#define ESP_ERR_INVALID_ARG 0x102

#define COEX_ADAPTER_VERSION 0x00000002
#define COEX_ADAPTER_MAGIC 0xDEADBEAF

typedef struct {
    int32_t _version;
    void (*_task_yield_from_isr)(void);
    void *(*_semphr_create)(uint32_t max, uint32_t init);
    void (*_semphr_delete)(void *semphr);
    int32_t (*_semphr_take_from_isr)(void *semphr, void *hptw);
    int32_t (*_semphr_give_from_isr)(void *semphr, void *hptw);
    int32_t (*_semphr_take)(void *semphr, uint32_t block_time_tick);
    int32_t (*_semphr_give)(void *semphr);
    int (*_is_in_isr)(void);
    void *(*_malloc_internal)(size_t size);
    void (*_free)(void *p);
    int64_t (*_esp_timer_get_time)(void);
    bool (*_env_is_chip)(void);
    void (*_timer_disarm)(void *timer);
    void (*_timer_done)(void *ptimer);
    void (*_timer_setfn)(void *ptimer, void *pfunction, void *parg);
    void (*_timer_arm_us)(void *ptimer, uint32_t us, bool repeat);
    int (*_debug_matrix_init)(int event, int signal, bool rev);
    int (*_xtal_freq_get)(void);
    int32_t _magic;
} coex_adapter_funcs_t;

typedef struct {
    uint8_t major;
    uint8_t minor;
    uint8_t patch;
} coex_version_t;

typedef enum {
    COEX_PREFER_WIFI = 0,
    COEX_PREFER_BT,
    COEX_PREFER_BALANCE,
    COEX_PREFER_NUM,
} coex_prefer_t;

typedef enum {
    ESP_COEX_ST_TYPE_WIFI = 0,
    ESP_COEX_ST_TYPE_BLE,
    ESP_COEX_ST_TYPE_BT,
} esp_coex_status_type_t;

typedef enum {
    COEX_SCHM_CALLBACK_TYPE_WIFI = 0,
    COEX_SCHM_CALLBACK_TYPE_BT,
    COEX_SCHM_CALLBACK_TYPE_I154,
} coex_schm_callback_type_t;

typedef enum {
    COEX_SCHM_ST_TYPE_WIFI = 0,
    COEX_SCHM_ST_TYPE_BLE,
    COEX_SCHM_ST_TYPE_BT,
    COEX_SCHM_ST_TYPE_EXTERNAL_COEX,
    COEX_SCHM_ST_TYPE_I154,
} coex_schm_st_type_t;

#define ESP_COEX_BLE_ST_MESH_CONFIG 0x08
#define ESP_COEX_BLE_ST_MESH_TRAFFIC 0x10
#define ESP_COEX_BLE_ST_MESH_STANDBY 0x20

#define ESP_COEX_BT_ST_A2DP_STREAMING 0x10
#define ESP_COEX_BT_ST_A2DP_PAUSED 0x20

#define COEX_SCHM_I154_ST_ENABLE 0x01

typedef enum {
    IEEE802154_HIGH = 1,
    IEEE802154_MIDDLE,
    IEEE802154_LOW,
    IEEE802154_IDLE,
    IEEE802154_EVENT_MAX,
} ieee802154_coex_event_t;

typedef esp_err_t (*coex_set_lpclk_source_callback_t)(void);

typedef enum {
    COEX_GPIO_DEBUG_SIG_POSE,
    COEX_GPIO_DEBUG_SIG_NEGA,
} coex_gpio_debug_sig_t;

typedef enum {
    EXTERN_COEX_WIRE_1 = 0,
    EXTERN_COEX_WIRE_2,
    EXTERN_COEX_WIRE_3,
    EXTERN_COEX_WIRE_4,
    EXTERN_COEX_WIRE_NUM,
} external_coex_wire_t;

typedef enum {
    EXTERN_COEX_PTI_MID = 0,
    EXTERN_COEX_PTI_HIGH,
    EXTERN_COEX_PTI_NUM,
} esp_coex_pti_level_t;

typedef enum {
    EXTERNAL_COEX_LEADER_ROLE = 0,
    EXTERNAL_COEX_FOLLOWER_ROLE = 2,
    EXTERNAL_COEX_UNKNOWN_ROLE,
} esp_extern_coex_work_mode_t;

typedef struct {
    esp_extern_coex_work_mode_t work_mode;
    uint8_t delay_us;
    bool is_high_valid;
} esp_external_coex_advance_t;

extern coex_adapter_funcs_t *g_coa_funcs_p;
