#include <stdbool.h>
#include <stdint.h>

#include "pp_api.h"

/* wifi_process_bsscolor_collision() reads both bytes. */
struct bss_color_collision_detection {
    bool enabled;
    uint8_t byte1;
};

/* The BSS color collisions counted since the detection period began. */
struct bss_color_collision_report {
    uint8_t count;
    uint64_t elapsed_us;
};

uint64_t hal_mac_color_get_hw_bitmap(void);
uint8_t hal_he_get_bss_color(uint32_t ifidx);
void hal_mac_color_clr_bitmap(void);

uint64_t g_bss_color_buffered_bitmap;
struct bss_color_collision_detection g_bss_color_collision_detection_enabled;
struct bss_color_collision_report g_color_collision_report;
uint8_t g_bss_color_collision_detection_duration_secs = 60;
uint8_t g_bss_color_collision_detection_threshold = 3;

void bss_color_check_collision_status(uint64_t elapsed_us)
{
    if (!g_bss_color_collision_detection_enabled.enabled)
        return;

    g_color_collision_report.elapsed_us += elapsed_us;
    g_bss_color_buffered_bitmap |= hal_mac_color_get_hw_bitmap();
    if ((hal_mac_color_get_hw_bitmap() >> hal_he_get_bss_color(0)) & 1)
        g_color_collision_report.count++;

    if (g_color_collision_report.elapsed_us > g_bss_color_collision_detection_duration_secs * 1000000) {
        if (g_color_collision_report.count >= g_bss_color_collision_detection_threshold)
            pp_post(30, 0);

        g_color_collision_report.count = 0;
        g_color_collision_report.elapsed_us = 0;
    }

    hal_mac_color_clr_bitmap();
}

void bss_color_clear_collision_detection(void)
{
    g_bss_color_buffered_bitmap = 0;
    g_color_collision_report.count = 0;
    g_color_collision_report.elapsed_us = 0;
}

void bss_color_set_collision_detection(uint8_t threshold, uint8_t duration_secs)
{
    g_bss_color_collision_detection_threshold = threshold;
    g_bss_color_collision_detection_duration_secs = duration_secs;
}
