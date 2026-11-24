/*
 * SPDX-FileCopyrightText: 2015-2026 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* The TWT types of the ESP-IDF v6.1 Wi-Fi interface, copied from
 * components/esp_wifi/include/esp_wifi_he_types.h. */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_wifi_api.h"

#define FLOW_ID_ALL (8)
#define BTWT_ID_ALL (32)
#define BSS_MAX_COLOR (63)

typedef enum {
    TWT_REQUEST,
    TWT_SUGGEST,
    TWT_DEMAND,
    TWT_GROUPING,
    TWT_ACCEPT,
    TWT_ALTERNATE,
    TWT_DICTATE,
    TWT_REJECT,
} wifi_twt_setup_cmds_t;

typedef struct {
    wifi_twt_setup_cmds_t setup_cmd;
    uint8_t btwt_id;
    uint16_t timeout_time_ms;
} wifi_btwt_setup_config_t;

typedef struct {
    wifi_twt_setup_cmds_t setup_cmd;
    uint16_t trigger : 1;
    uint16_t flow_type : 1;
    uint16_t flow_id : 3;
    uint16_t wake_invl_expn : 5;
    uint16_t wake_duration_unit : 1;
    uint16_t reserved : 5;
    uint8_t min_wake_dura;
    uint16_t wake_invl_mant;
    uint16_t twt_id;
    uint16_t timeout_time_ms;
} wifi_twt_setup_config_t;

typedef wifi_twt_setup_config_t wifi_itwt_setup_config_t;

typedef enum {
    BTWT_SETUP_TXFAIL,
    BTWT_SETUP_SUCCESS,
    BTWT_SETUP_TIMEOUT,
    BTWT_SETUP_FULL,
    BTWT_SETUP_INVALID_ARG,
    BTWT_SETUP_INTERNAL_ERR,
} wifi_btwt_setup_status_t;

typedef struct {
    wifi_itwt_setup_config_t config;
    esp_err_t status;
    uint8_t reason;
    uint64_t target_wake_time;
} wifi_event_sta_itwt_setup_t;

typedef enum {
    ITWT_TEARDOWN_FAIL,
    ITWT_TEARDOWN_SUCCESS,
} wifi_itwt_teardown_status_t;

typedef struct {
    uint8_t flow_id;
    wifi_itwt_teardown_status_t status;
} wifi_event_sta_itwt_teardown_t;

typedef struct {
    wifi_btwt_setup_status_t status;
    wifi_twt_setup_cmds_t setup_cmd;
    uint8_t btwt_id;
    uint8_t min_wake_dura;
    uint8_t wake_invl_expn;
    uint16_t wake_invl_mant;
    bool trigger;
    uint8_t flow_type;
    uint8_t reason;
    uint64_t target_wake_time;
} wifi_event_sta_btwt_setup_t;

typedef enum {
    BTWT_TEARDOWN_FAIL,
    BTWT_TEARDOWN_SUCCESS,
} wifi_btwt_teardown_status_t;

typedef struct {
    uint8_t btwt_id;
    wifi_btwt_teardown_status_t status;
} wifi_event_sta_btwt_teardown_t;

typedef enum {
    ITWT_PROBE_FAIL,
    ITWT_PROBE_SUCCESS,
    ITWT_PROBE_TIMEOUT,
    ITWT_PROBE_STA_DISCONNECTED,
} wifi_itwt_probe_status_t;

typedef struct {
    wifi_itwt_probe_status_t status;
    uint8_t reason;
} wifi_event_sta_itwt_probe_t;

typedef struct {
    esp_err_t status;
    uint8_t flow_id_bitmap;
    uint32_t actual_suspend_time_ms[8];
} wifi_event_sta_itwt_suspend_t;

typedef enum {
    TWT_TYPE_INDIVIDUAL,
    TWT_TYPE_BROADCAST,
    TWT_TYPE_MAX,
} wifi_twt_type_t;

typedef struct {
    bool post_wakeup_event;
    bool twt_enable_keep_alive;
} wifi_twt_config_t;

typedef struct {
    wifi_twt_type_t twt_type;
    uint8_t flow_id;
} wifi_event_sta_twt_wakeup_t;

typedef struct {
    bool btwt_id_in_use;
    uint16_t btwt_trigger : 1;
    uint16_t btwt_flow_type : 1;
    uint16_t btwt_recommendation : 3;
    uint16_t btwt_wake_interval_exponent : 5;
    uint16_t btwt_rsvd : 6;
    uint8_t btwt_wake_duration;
    uint16_t btwt_wake_interval_mantissa;
    uint16_t btwt_info_id : 5;
    uint16_t btwt_info_persistence : 8;
    uint16_t btwt_info_rsvd : 3;
} esp_wifi_btwt_info_t;

/* Event IDs of esp_wifi_types_generic.h wifi_event_t that the TWT code posts. */
#define WIFI_EVENT_ITWT_SETUP 28
#define WIFI_EVENT_ITWT_TEARDOWN 29
#define WIFI_EVENT_ITWT_PROBE 30
#define WIFI_EVENT_ITWT_SUSPEND 31
#define WIFI_EVENT_TWT_WAKEUP 32
#define WIFI_EVENT_BTWT_SETUP 33
#define WIFI_EVENT_BTWT_TEARDOWN 34
