#pragma once

#include <stdbool.h>
#include <stdint.h>

struct esp_mesh_ie_pair {
    const uint8_t *association;
    const uint8_t *config;
};

struct esp_mesh_ies {
    const uint8_t *group;
    const uint8_t *network;
    const uint8_t *crypto;
    const uint8_t *id;
};

struct esp_mesh_mgmt_flags {
    uint32_t word;
    uint8_t *byte757;
    uint8_t *byte758;
};

/* The mesh hooks in ieee80211_mesh_quick.o, 176 bytes. */
struct esp_mesh_quick_funcs {
    union {
        uint8_t pad0[48];
        struct {
            uint8_t pad0_0[40];
            unsigned (*callback40)(void);
            uint8_t pad44[4];
        };
        struct {
            void (*callback0)(bool connected, const uint8_t *bssid, const uint8_t *parent, int rssi,
                              const struct esp_mesh_ie_pair *pair, const struct esp_mesh_ies *ies);
            void (*callback4)(int subtype, const uint8_t *sender, const uint8_t *ie, int rssi);
            int (*callback8)(const uint8_t *ie, const uint8_t *sender);
            void (*callback12)(uint16_t beacon_interval);
            int (*callback16)(void);
            void (*callback20)(const uint8_t *sender, const uint8_t *ie);
            void (*callback24)(int subtype, const uint8_t *sender, const uint8_t *ie,
                               struct esp_mesh_mgmt_flags *flags);
            int (*callback28)(const uint8_t *bssid, int arg, int rssi);
            int (*callback32)(const uint8_t *ie, const uint8_t *sender);
            int (*callback36)(const uint8_t *ie, const uint8_t *sender);
            uint8_t pad40_0[8];
        };
    };
    int (*is_roots_found)(int arg);
    union {
        uint8_t pad52[60];
        struct {
            uint8_t pad52_0[24];
            int (*callback76)(const uint8_t *ie);
            int (*callback80)(const uint8_t *ie);
            union {
                uint8_t pad84[20];
                struct {
                    int (*callback84)(const uint8_t *ie);
                    int (*callback88)(const uint8_t *ie);
                    int (*callback92)(const uint8_t *ie);
                    int (*callback96)(const uint8_t *ie);
                    int (*callback100)(const uint8_t *ie);
                };
            };
            int (*callback104)(const uint8_t *ie);
            uint8_t pad108[4];
        };
        struct {
            uint8_t pad52_1[8];
            uint8_t *(*callback60)(uint8_t *frm, const uint8_t *source);
            uint8_t *(*callback64)(uint8_t *frm, const uint8_t *source);
            uint8_t pad68[4];
            uint8_t *(*callback72)(uint32_t type, uint8_t *frm, const uint8_t *source);
        };
    };
    bool (*fn112)(void);
    void (*fn116)(uint16_t beacon_interval, uint8_t connected, bool changed, int arg);
    void (*fn120)(uint32_t beacon_interval, uint8_t dtim_period, uint32_t *arg);
    uint8_t pad124[4];
    void (*fn128)(bool *allow);
    void (*fn132)(uint8_t sleep, uint8_t status, uint8_t retries);
    void (*fn136)(int arg, bool *sending_sleep_null, bool *sending_wake_null);
    void (*fn140)(int arg, bool *sending_sleep_null, bool *sending_wake_null);
    bool (*fn144)(void);
    void (*fn148)(void);
    int (*ps_duty_cycle_get)(void *duty, void *type);
    int (*ps_duty_cycle_set)(bool enable, bool fwd, bool dev_duty, void *duty, void *type);
    uint8_t pad160[4];
    int (*ps_duty_ext_get)(void *ext);
    uint8_t *(*awake_build)(uint8_t *frm, const uint8_t *sa, uint32_t arg1, uint32_t arg2, uint32_t arg3);
    int (*awake_recv)(const uint8_t *data, int len);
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
