#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_coex_api.h"

/* Functions and data that the objects of libcoexist share. */

#define COEX_EVENT_NUM 48

/* The coexistence state of the core: the lock, whether the scheduler runs,
 * and the callback that coex_core_enable() calls when it starts. */
struct coex_env {
    void *semphr;
    uint32_t status;
    uint8_t byte8;
    uint8_t byte9;
    int (*start_cb)(void);
};

/* Default durations in microseconds of the events that
 * coex_core_event_duration_get() reports: events 4, 7, 9, 45 and 46. */
struct coex_param {
    uint32_t event_duration[5];
};

/* The timer of the ESP32-C6 ROM, as ets_sys.h of ESP-IDF declares it. */
typedef void ETSTimerFunc(void *timer_arg);

typedef struct _ETSTIMER_ {
    struct _ETSTIMER_ *timer_next;
    uint32_t timer_expire;
    uint32_t timer_period;
    ETSTimerFunc *timer_func;
    void *timer_arg;
} ETSTimer;

/* One phase of a coexistence scheme: its share of the period in percent
 * and three flag bytes. A phase with wifi set calls the Wi-Fi callback of
 * the scheduler when it starts, a phase with byte2 or byte3 set the BT
 * callback. */
struct coex_schm_phase {
    uint8_t percent;
    uint8_t wifi;
    uint8_t byte2;
    uint8_t byte3;
};

struct coex_schm {
    uint8_t phase_num;
    uint8_t period;
    struct coex_schm_phase phases[];
};

/* The state of the scheduler. The status words hold the bits that
 * coex_schm_status_bit_set() sets for each coex_schm_st_type_t. */
struct coex_schm_env {
    const struct coex_schm *scheme;
    uint8_t phase_idx;
    uint16_t wifi_st;
    uint16_t ble_st;
    uint16_t bt_st;
    uint32_t interval;
    void *semphr;
    void (*bt_cb)(int arg);
    uint8_t wifi_channel_primary;
    uint8_t wifi_channel_secondary;
    void (*wifi_channel_change_cb)(uint8_t primary, uint8_t secondary);
    ETSTimer timer;
    void (*wifi_cb)(int arg);
    uint16_t external_coex_st;
    uint8_t flexible_period;
    uint16_t i154_st;
};

extern struct coex_env coex_env;
extern uint8_t coex_pti_tab[COEX_EVENT_NUM];
extern struct coex_param g_coex_param;
extern struct coex_schm_env coex_schm_env;

esp_err_t coex_schm_init(void);
int coex_schm_status_bit_set(uint32_t type, uint32_t status);
int coex_schm_status_bit_clear(uint32_t type, uint32_t status);
uint32_t coex_schm_status_bitmap_get(void);
int coex_schm_lock(void);
int coex_schm_unlock(void);

esp_err_t coex_rom_osi_funcs_init(void);

/* The coexistence code in the ESP32-C6 ROM, see esp32c6.rom.coexist.ld of
 * ESP-IDF. The ROM reads the state of libcoexist through the four data
 * pointers and calls back into it through coexist_funcs. The parameters of
 * coex_core_ble_conn_dyn_prio_get() are unknown. */
struct coex_rom_funcs {
    esp_err_t (*pti_get)(uint32_t event, uint8_t *pti);
    uint8_t (*timer_idx_get)(uint32_t event);
    esp_err_t (*request)(uint32_t module, uint32_t event, uint32_t latency, uint32_t duration);
    esp_err_t (*release)(uint32_t module, uint32_t event);
    void (*ble_conn_dyn_prio_get)(void);
    int (*event_duration_get)(uint32_t event, uint32_t *duration);
    uint32_t (*status_get)(void);
    void (*timer_set)(uint8_t timer, uint8_t bits28, uint8_t bits24, uint32_t time1_us, uint32_t time0_us);
    void (*timer_enable)(uint8_t timer);
    void (*timer_disable)(uint8_t timer);
    int (*schm_lock)(void);
    int (*schm_unlock)(void);
    bool (*timer_tick_get)(uint32_t us, uint32_t *ticks);
    uint32_t (*schm_status_bitmap_get)(void);
};

const char *esp_coex_rom_version_get(void);
void coex_core_ble_conn_dyn_prio_get(void);
extern struct coex_rom_funcs *coexist_funcs;
extern struct coex_env *coex_env_ptr;
extern struct coex_schm_env *coex_schm_env_ptr;
extern uint8_t *coex_pti_tab_ptr;
extern struct coex_param *g_coex_param_ptr;

int coex_core_event_duration_get(uint32_t event, uint32_t *duration);
esp_err_t coex_core_pti_set(uint32_t event, uint32_t pti);
esp_err_t coex_core_pti_get(uint32_t event, uint8_t *pti);
uint8_t coex_core_timer_idx_get(uint32_t event);
esp_err_t coex_core_request(uint32_t module, uint32_t event, uint32_t latency, uint32_t duration);
esp_err_t coex_core_release(uint32_t module, uint32_t event);
esp_err_t coex_core_pre_init(void);
esp_err_t coex_core_init(void);
esp_err_t coex_core_deinit(void);
esp_err_t coex_core_enable(void);
esp_err_t coex_core_disable(void);
uint32_t coex_core_status_get(void);
esp_err_t coex_core_register_start_cb(int (*cb)(void));

bool coex_hw_timer_tick_get(uint32_t us, uint32_t *ticks);
bool coex_hw_timer_freq_set(uint32_t sel, uint32_t div);
void coex_hw_timer_set(uint8_t timer, uint8_t bits28, uint8_t bits24, uint32_t time1_us, uint32_t time0_us);
void coex_hw_timer_enable(uint8_t timer);
void coex_hw_timer_disable(uint8_t timer);
void coex_hw_clear_reg(void);
esp_err_t coex_hw_debug_matrix_config(uint32_t event);
esp_err_t coex_hw_debug_matrix_init(void);
void hal_set_IEEE802154_TXRX_pti(uint8_t pti);
void hal_set_IEEE802154_ACK_pti(uint8_t pti);
void hal_set_IEEE802154_force_rx_enable(bool enable);
void hal_set_IEEE802154_coex_delay(uint8_t delay);
void hal_set_IEEE802154_pti_offset(uint8_t offset);
uint8_t hal_get_IEEE802154_pti_offset(void);
void hal_ieee802154_coex_break_notify(void);
extern uint8_t ieee802154_pti_offset_backup;

external_coex_wire_t esp_coex_external_get_wire_type(void);
void hal_set_extern_pti(uint8_t pti0, uint8_t pti1, uint8_t pti2, uint8_t pti3, uint8_t pti4, uint8_t pti5);
void hal_clr_extern_pti(void);
void hal_set_extern_pti_mode(esp_extern_coex_work_mode_t mode);
void hal_set_extern_coex_delay(uint8_t delay);
void hal_set_extern_coex_validity(bool high_valid);
void hal_enable_extern_coex(void);
void hal_disable_extern_coex(void);
