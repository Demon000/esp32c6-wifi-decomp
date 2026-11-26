#pragma once

#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

#include "soc/soc_caps.h"
#include "esp_private/wifi_types.h"
#include "esp_wifi_he_types.h"

#include "rom/ets_sys.h"

/* The beacon monitor of the station, set up from the beacon monitor fields
 * of g_pm_cfg by pm_beacon_monitor_init(). pm_beacon_monitor_tbtt_start()
 * counts the lost beacons in loss_count against loss_threshold. */
struct pm_beacon_monitor {
    bool enable;
    ETSTimer timer;
    uint8_t loss_timeout;
    uint8_t byte25;
    uint8_t delta_intr_early;
    uint8_t delta_loss_timeout;
    int16_t loss_count;
    int16_t loss_threshold;
    ETSTimer *tbtt_timer;
};

/* A TWT flow. pm_on_isr_set_twt_target() moves target_wake_time on by
 * wake_interval and sets wake_end to wake_duration after the old target. */
struct pm_twt_flow {
    uint8_t byte0;
    uint8_t byte1;
    uint8_t pad2[2];
    uint32_t wake_duration;
    uint32_t wake_interval;
    uint8_t pad12[4];
    union {
        struct {
            uint64_t target_wake_time;
            uint64_t wake_end;
        };
        uint64_t time[2];
    };
};

/* The TWT flow that pm_start_twt() starts or stops. */
struct pm_twt_start_flow {
    wifi_twt_type_t type;
    uint8_t flow_id;
    uint8_t trigger;
    uint8_t flow_type;
    uint8_t pad7;
};

_Static_assert(sizeof(struct pm_twt_start_flow) == 8, "TWT flow of pm_start_twt()");

/* The TWT state of one TSF timer, up to 32 flows. pm_on_isr_twt_wake()
 * sets the flows of flow_bitmap awake, pm_on_isr_sleep() clears those of
 * word0. */
struct pm_twt {
    uint32_t word0;
    uint32_t flow_bitmap;
    uint32_t awake_bitmap;
    uint32_t word12;
    struct pm_twt_flow *flows[32];
    uint8_t byte144;
    uint8_t pad145[3];
};

_Static_assert(offsetof(struct pm_twt, flows) == 16, "pm_twt layout");
_Static_assert(offsetof(struct pm_twt, byte144) == 144, "pm_twt layout");
_Static_assert(sizeof(struct pm_twt) == 148, "pm_twt layout");

/* The power management state in g_pm, 1168 bytes. byte448 is copied into
 * the AID field of BSSID 2 by hal_pwr and hal_mac. */
struct pm {
    uint8_t byte0;
    uint8_t state;
    uint8_t byte2;
    uint8_t bssid[6];
    uint8_t byte9;
    uint8_t byte10;
    uint8_t dtim_period;
    union {
        uint32_t word12;
        struct {
            uint8_t coex_period;
            uint8_t byte13;
            bool byte14;
            bool on_channel;
        };
    };
    bool sending_probe;
    uint8_t byte17;
    bool update_at_next_beacon;
    bool byte19;
    bool byte20;
    bool sending_wake_null;
    bool sending_sleep_null;
    bool noise_check_enable;
    uint8_t pad24[2];
    bool in_wifi_slice;
    bool byte27;
    uint16_t aid;
    uint16_t noise_check_count;
    uint16_t half32;
    uint16_t listen_interval;
    uint32_t sleep_type;
    uint32_t beacon_filter_time;
    uint32_t word44;
    uint32_t word48;
    uint32_t beacon_interval;
    uint32_t active_time;
    uint32_t word60;
    uint32_t sleep_delay_time;
    uint32_t slowclk_cal;
    uint32_t word72;
    uint32_t coex_active_cnt;
    uint32_t word80;
    uint32_t word84;
    union {
        uint64_t time88;
        struct {
            uint32_t word88;
            uint32_t word92;
        };
    };
    uint64_t last_tbtt_time;
    uint64_t time104;
    uint64_t wifi_slice_end;
    uint64_t wifi_slice_sleep_time;
    uint64_t sleep_start_time;
    uint64_t time136;
    uint64_t time144;
    uint64_t time152;
    uint8_t pad160[20];
    ETSTimer dream_timer;
    ETSTimer active_timer;
    uint8_t pad220[20];
    ETSTimer wifi_slice_timer;
    ETSTimer sleep_delay_timer;
    union {
        uint64_t time280;
        struct {
            uint32_t word280;
            uint32_t word284;
        };
    };
    bool send_wake_null_on_channel;
    uint8_t disconnected_state;
    uint8_t pad290[2];
    uint32_t wake_cnt;
    ETSTimer disconnected_sleep_delay_timer;
    ETSTimer connectionless_wake_window_timer;
    ETSTimer connectionless_wake_interval_timer;
    void *connectionless_wake_window;
    struct pm_beacon_monitor beacon_monitor;
    uint8_t byte396;
    uint8_t pad397;
    uint16_t connectionless_wake_interval;
    uint8_t byte400;
    uint8_t pad401[3];
    uint32_t word404;
    union {
        uint64_t time408;
        struct {
            uint32_t word408;
            uint32_t word412;
        };
    };
    union {
        uint64_t time416;
        struct {
            uint32_t word416;
            uint32_t word420;
        };
    };
    union {
        uint64_t time424;
        struct {
            uint32_t word424;
            uint32_t word428;
        };
    };
    uint64_t non_wifi_slice_time;
    bool sleep_delay_timer_armed;
    uint8_t addr441[6];
    uint8_t byte447;
    uint8_t byte448;
    bool byte449;
    bool byte450;
    uint8_t byte451;
    uint8_t pad452[9];
    bool itwt_pending[4];
    uint8_t pad465[3];
    int32_t itwt_seqno[4];
    int8_t itwt_count[4];
    uint8_t pad488[168];
    bool modem_state_force;
    uint8_t modem_state;
    uint8_t pad658[2];
    uint32_t tsf;
    bool broadcast_wakeup;
    bool beacon_abort;
    bool force_dump;
    bool tbtt_auto_period_enable;
    uint16_t rf_ctrl_wait_cycles;
    uint8_t pad670[2];
    uint16_t beacon_miss_timeout;
    uint16_t sleep_limit;
    uint8_t beacon_miss_limit;
    uint8_t pad677;
    uint16_t force_sync_limit;
    uint16_t force_dump_limit;
    uint16_t abort_length;
    uint8_t frame_crc_state;
    uint8_t pad685;
    uint16_t wakeup_protect_early_time;
    uint16_t tbtt_auto_period_interval;
    uint16_t tsf_time_deviation;
    bool byte692;
    bool byte693;
    bool byte694;
    uint8_t byte695;
    uint8_t byte696;
    uint8_t pad697[3];
    uint32_t rx_trigger_cnt;
    uint8_t pad704[4];
    ETSTimer twt_keep_alive_timer;
    uint32_t twt_active_cnt;
    uint32_t word732;
    uint8_t pad736[4];
    bool byte740;
    bool byte741;
    uint8_t pad742[2];
    struct pm_twt twt[2];
    uint8_t byte1040;
    bool sending_keep_alive;
    uint8_t pad1042[2];
    ETSTimer keep_alive_timer;
    uint32_t dream_time;
    uint8_t byte1068;
    bool byte1069;
    uint8_t pad1070[2];
    uint32_t beacon_offset;
    uint32_t beacon_duration;
    bool tbtt_quick_wake;
    bool coex_pwr;
    uint8_t tbtt_count;
    uint8_t tbtt_period;
    uint8_t pad1084[4];
    union {
        uint64_t time1088;
        struct {
            uint32_t word1088;
            uint32_t word1092;
        };
    };
    ETSTimer timer1096;
    bool force_soc_wakeup;
    bool beacon_filter_allowed;
    uint8_t pad1118[2];
    uint32_t beacon_total_count;
    uint32_t beacon_loss_count;
    bool byte1128;
    bool byte1129;
    uint8_t byte1130;
    uint8_t byte1131;
    uint8_t pad1132[20];
    uint64_t time1152;
    bool force_return_home_chan;
    uint8_t pad1161[7];
};

_Static_assert(sizeof(struct pm) == 1168, "struct pm");

extern struct pm g_pm;

_Static_assert(sizeof(wifi_beacon_monitor_config_t) == 16, "wifi_beacon_monitor_config_t");

/* The pm configuration in g_pm_cfg. The beacon monitor fields hold what
 * pm_beacon_monitor_configure() copies from ESP-IDF's
 * wifi_beacon_monitor_config_t. */
struct pm_cfg {
    uint8_t byte0;
    uint8_t byte1;
    bool beacon_filter_enable;
    uint8_t pad3;
    uint32_t word4;
    uint32_t word8;
    uint32_t word12;
    uint32_t light_sleep_wake_ahead_time;
    uint32_t word20;
    uint32_t word24;
    uint32_t keep_alive_time;
    uint32_t sleep_min_active_time;
    uint32_t word36;
    uint8_t byte40;
    uint8_t pad41[3];
    uint32_t word44;
    bool modem_state_enable;
    uint8_t beacon_abort : 1;
    uint8_t broadcast_wakeup : 1;
    uint8_t tsf_time_sync_deviation;
    uint8_t pad51[3];
    uint16_t rf_ctrl_wait_cycle;
    uint16_t modem_state_consecutive;
    bool bss_max_idle_enable;
    uint8_t pad59;
    uint32_t word60;
    bool beacon_monitor_enable;
    uint8_t beacon_loss_timeout;
    uint8_t beacon_loss_threshold;
    uint8_t beacon_delta_intr_early;
    uint8_t beacon_delta_loss_timeout;
    uint8_t pad69[3];
    uint32_t wait_broadcast_data_time;
    uint16_t bss_max_idle_period;
    bool light_sleep_enable;
    uint8_t pad79;
    uint32_t word80;
    bool twt_post_wakeup_event;
    bool twt_enable_keep_alive;
    bool coex_pwr_enable;
    uint8_t beacon_drop;
};

_Static_assert(sizeof(struct pm_cfg) == 88, "struct pm_cfg");

extern struct pm_cfg g_pm_cfg;

/* The power save counters in g_pm_cnt of pp_debug, which
 * dbg_lmac_ps_statis_dump() prints. pp_debug.c has its own copy of this
 * definition. */
struct pm_cnt {
    uint32_t tbtt;
    uint32_t beacon;
    uint32_t timset;
    uint32_t dtimset;
    uint32_t tbttdrm;
    uint32_t actto;
    uint32_t txwake;
    uint32_t null1;
    uint32_t null0;
    uint32_t bcndly;
    uint32_t sleep;
    uint32_t wake;
    uint64_t sleept;
    uint64_t waket;
    uint64_t totalt;
};

typedef bool (*pm_tx_null_cb_t)(bool sleep, bool mcs, uint32_t arg2);
