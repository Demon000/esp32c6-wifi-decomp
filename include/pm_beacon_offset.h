#pragma once

#include <stdbool.h>
#include <stdint.h>

/* From ESP-IDF esp_private/wifi_types.h. */
typedef struct {
    uint16_t sample_period;
    uint8_t resample_period;
    uint8_t standard;
    uint8_t difference;
} wifi_beacon_offset_config_t;

/* The callbacks of the beacon offset module that ptr_beacon_offset_funcs
 * points to, in the order pm_beacon_offset_funcs_init() fills them in.
 * pm_beacon_offset_funcs_empty_init() installs stubs that the vendor named
 * after their signatures. */
struct pm_beacon_offset_funcs {
    void (*sample_start)(void);
    void (*sample)(uint32_t arg);
    void (*reset)(void);
    bool (*is_sampling)(void);
    bool (*is_enabled)(void);
    void (*configure)(const wifi_beacon_offset_config_t *config);
    void (*resample_timeout_process)(void *arg);
    void (*set_rx_beacon_standard)(uint8_t standard);
    float (*get_rx_beacon_success_rate)(void);
    void (*add_total_counter)(void);
    void (*add_loss_counter)(void);
    void (*check)(void *tsf, uint32_t arg);
    void (*init)(void);
    void (*deinit)(void);
    void (*get_average)(uint8_t arg0, uint8_t arg1, uint16_t *arg2, float *arg3);
    void (*get_expect)(uint8_t arg0, uint8_t arg1, float arg2, float arg3, void *params);
    void (*get_params)(uint32_t arg);
};

extern struct pm_beacon_offset_funcs *ptr_beacon_offset_funcs;
