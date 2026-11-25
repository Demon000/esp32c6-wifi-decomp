#pragma once

#include <stdbool.h>
#include <stdint.h>

/* The mesh hooks in ieee80211_mesh_quick.o, 176 bytes. */
struct esp_mesh_quick_funcs {
    union {
        uint8_t pad0[48];
        struct {
            uint8_t pad0_0[40];
            unsigned (*callback40)(void);
            uint8_t pad44[4];
        };
    };
    int (*is_roots_found)(int arg);
    uint8_t pad52[60];
    bool (*fn112)(void);
    uint8_t pad116[4];
    void (*fn120)(uint32_t beacon_interval, uint8_t dtim_period, uint32_t *arg);
    uint8_t pad124[12];
    void (*fn136)(int arg, bool *sending_sleep_null, bool *sending_wake_null);
    uint8_t pad140[12];
    int (*ps_duty_cycle_get)(void *duty, void *type);
    int (*ps_duty_cycle_set)(bool enable, bool fwd, bool dev_duty, void *duty, void *type);
    uint8_t pad160[4];
    int (*ps_duty_ext_get)(void *ext);
    uint8_t *(*awake_build)(uint8_t *frm, const uint8_t *sa, uint32_t arg1, uint32_t arg2, uint32_t arg3);
    void (*awake_recv)(const uint8_t *data, int len);
};

_Static_assert(sizeof(struct esp_mesh_quick_funcs) == 176, "esp_mesh_quick_funcs size");

extern struct esp_mesh_quick_funcs esp_mesh_quick_funcs;

/* The power save duty state of the mesh, 27 bytes. */
struct mesh_ps_duty {
    uint8_t type;
    uint8_t duty;
    uint8_t byte2;
    int8_t byte3;
    int8_t byte4;
    int8_t byte5;
    int8_t byte6;
    uint8_t pad7[7];
    uint8_t byte14;
    uint8_t pad15[12];
};

_Static_assert(sizeof(struct mesh_ps_duty) == 27, "mesh_ps_duty size");

extern struct mesh_ps_duty esp_mesh_ps_duty;
