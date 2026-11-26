#pragma once

#include <stdint.h>

#include "esp_err.h"

/* Declarations copied from ESP-IDF's esp_mesh.h, which cannot be included
 * because the pinned checkout lacks the lwip component it needs. Replace
 * this header with #include "esp_mesh.h" once lwip is available. */

typedef enum {
    MESH_TOPO_TREE,
    MESH_TOPO_CHAIN,
} esp_mesh_topology_t;

typedef struct {
    uint8_t channel;
} mesh_event_channel_switch_t;

esp_err_t esp_mesh_set_active_duty_cycle(int dev_duty, int dev_duty_type);
int esp_mesh_get_running_active_duty_cycle(void);
int64_t esp_mesh_get_tsf_time(void);
