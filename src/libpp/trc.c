#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "lmac_types.h"
#include "net80211_types.h"
#include "pp_api.h"
#include "pp_types.h"
#include "trc_types.h"
#include "wdev_types.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"
#include "wifi_osi.h"
#include "wifi_phy_rate.h"
#include "wifi_pwr_reg.h"

#define TRC_IF_NUM 2
#define HE_RU_NUM 4
#define HE_GI_LTF_NUM 3
#define HE_MCS_NUM 10
#define TRC_CONN_NUM 19
#define TRC_DEFAULT_INDEX(ifidx) (17 + (ifidx))

#define HE_MCS(rate) \
    ((rate) > WIFI_PHY_RATE_MCS9_LGI ? (rate) - WIFI_PHY_RATE_MCS0_SGI : (rate) - WIFI_PHY_RATE_MCS0_LGI)

/* The rate control state shared by all records. */
struct trc_ctl {
    uint32_t word0;
    uint32_t ifx_mask[TRC_IF_NUM];
    uint32_t word12;
    uint32_t word16;
    uint32_t mask;
    uint8_t byte24;
    uint8_t byte25;
};

extern struct trc *g_per_conn_trc[TRC_CONN_NUM];
/* The vendor code loads these on every access, twice within one expression
 * in he_get_min_subframe_len(). */
extern volatile uint8_t s_ht_ampdu_density_us;
extern volatile uint8_t s_ht_ampdu_density;
extern volatile uint8_t s_running_phy_type;
extern uint8_t g_mesh_is_started;
extern uint16_t s_he_min_len_bytes[3][10];
extern uint16_t s_he_dcm_min_len_bytes[3][5];
extern const int he_max_apep_length[HE_GI_LTF_NUM * HE_MCS_NUM];
extern const float he_preamble_ersu[];
extern const float he_time_per_sym[HE_GI_LTF_NUM];
extern const int he_data_bits_per_sym[][HE_MCS_NUM];

int read_hw_noisefloor(void);
uint32_t roundup2(uint32_t x, uint32_t y);
void hal_he_set_bf_report_rate(uint32_t he, uint32_t rate, uint32_t arg2, uint32_t arg3);
void hal_he_set_ersu_ack_rate(uint32_t rate);
uint8_t rssi_margin(uint8_t snr, uint8_t rate);
void rcUpdateRate(struct trc *trc);
void rcTxUpdatePer(struct trc *trc, uint8_t tries);
extern void wifi_assert(bool expr, const char *file, const char *func, int line) __attribute__((weak));

uint32_t s_fix_rate_mask;
uint32_t s_fix_rate[TRC_IF_NUM];
uint32_t g_he_max_apep_length_tab[HE_RU_NUM * HE_GI_LTF_NUM * HE_MCS_NUM];
static wifi_tx_rate_config_t g_80211_tx_rate_config[TRC_IF_NUM];
static uint32_t g_80211_tx_rate[TRC_IF_NUM];

struct rc_sched BAROFDMSched = { { { WIFI_PHY_RATE_6M, 2 }, { WIFI_PHY_RATE_6M, 2 },
                                    { WIFI_PHY_RATE_6M, 3 }, { WIFI_PHY_RATE_6M, 25 } }, 32, 0 };

struct rc_sched BasicOFDMSched = { { { WIFI_PHY_RATE_6M, 2 }, { WIFI_PHY_RATE_6M, 2 },
                                      { WIFI_PHY_RATE_6M, 3 }, { WIFI_PHY_RATE_1M_L, 25 } }, 32, 0 };

struct rc_sched rc11AXSchedTbl[16] = {
    { { { WIFI_PHY_RATE_MCS9_SGI, 2 }, { WIFI_PHY_RATE_MCS8_SGI, 2 },
        { WIFI_PHY_RATE_6M, 3 }, { WIFI_PHY_RATE_5M_S, 25 } }, 32, 114 },
    { { { WIFI_PHY_RATE_MCS9_LGI, 2 }, { WIFI_PHY_RATE_MCS7_LGI, 2 },
        { WIFI_PHY_RATE_6M, 3 }, { WIFI_PHY_RATE_5M_S, 25 } }, 32, 114 },
    { { { WIFI_PHY_RATE_MCS8_LGI, 2 }, { WIFI_PHY_RATE_MCS6_LGI, 2 },
        { WIFI_PHY_RATE_6M, 3 }, { WIFI_PHY_RATE_5M_S, 25 } }, 32, 114 },
    { { { WIFI_PHY_RATE_MCS7_LGI, 2 }, { WIFI_PHY_RATE_MCS5_LGI, 2 },
        { WIFI_PHY_RATE_6M, 3 }, { WIFI_PHY_RATE_5M_S, 25 } }, 32, 114 },
    { { { WIFI_PHY_RATE_MCS6_LGI, 2 }, { WIFI_PHY_RATE_MCS4_LGI, 2 },
        { WIFI_PHY_RATE_6M, 3 }, { WIFI_PHY_RATE_5M_S, 25 } }, 32, 114 },
    { { { WIFI_PHY_RATE_MCS5_LGI, 2 }, { WIFI_PHY_RATE_MCS3_LGI, 2 },
        { WIFI_PHY_RATE_6M, 3 }, { WIFI_PHY_RATE_5M_S, 25 } }, 32, 96 },
    { { { WIFI_PHY_RATE_MCS4_LGI, 2 }, { WIFI_PHY_RATE_MCS2_LGI, 2 },
        { WIFI_PHY_RATE_6M, 3 }, { WIFI_PHY_RATE_5M_S, 25 } }, 32, 85 },
    { { { WIFI_PHY_RATE_MCS3_LGI, 2 }, { WIFI_PHY_RATE_MCS2_LGI, 2 },
        { WIFI_PHY_RATE_6M, 3 }, { WIFI_PHY_RATE_5M_S, 25 } }, 32, 75 },
    { { { WIFI_PHY_RATE_MCS2_LGI, 2 }, { WIFI_PHY_RATE_MCS1_LGI, 2 },
        { WIFI_PHY_RATE_6M, 3 }, { WIFI_PHY_RATE_5M_S, 25 } }, 32, 64 },
    { { { WIFI_PHY_RATE_MCS1_LGI, 2 }, { WIFI_PHY_RATE_6M, 2 },
        { WIFI_PHY_RATE_5M_S, 3 }, { WIFI_PHY_RATE_5M_S, 25 } }, 32, 59 },
    { { { WIFI_PHY_RATE_MCS0_LGI, 2 }, { WIFI_PHY_RATE_6M, 2 },
        { WIFI_PHY_RATE_5M_S, 3 }, { WIFI_PHY_RATE_5M_S, 25 } }, 32, 50 },
    { { { WIFI_PHY_RATE_5M_S, 2 }, { WIFI_PHY_RATE_5M_S, 2 },
        { WIFI_PHY_RATE_5M_S, 3 }, { WIFI_PHY_RATE_5M_S, 25 } }, 32, 57 },
    { { { WIFI_PHY_RATE_2M_S, 2 }, { WIFI_PHY_RATE_1M_L, 2 },
        { WIFI_PHY_RATE_1M_L, 3 }, { WIFI_PHY_RATE_1M_L, 25 } }, 32, 57 },
    { { { WIFI_PHY_RATE_1M_L, 2 }, { WIFI_PHY_RATE_1M_L, 2 },
        { WIFI_PHY_RATE_1M_L, 3 }, { WIFI_PHY_RATE_1M_L, 25 } }, 32, 30 },
    { { { WIFI_PHY_RATE_LORA_500K, 8 }, { WIFI_PHY_RATE_LORA_500K, 8 },
        { WIFI_PHY_RATE_LORA_500K, 2 }, { WIFI_PHY_RATE_LORA_250K, 14 } }, 32, 20 },
    { { { WIFI_PHY_RATE_LORA_250K, 2 }, { WIFI_PHY_RATE_LORA_250K, 2 },
        { WIFI_PHY_RATE_LORA_250K, 3 }, { WIFI_PHY_RATE_LORA_250K, 25 } }, 32, 0 },
};

struct rc_sched rc11BSchedTbl[6] = {
    { { { WIFI_PHY_RATE_11M_S, 2 }, { WIFI_PHY_RATE_5M_S, 2 },
        { WIFI_PHY_RATE_5M_S, 3 }, { WIFI_PHY_RATE_5M_S, 25 } }, 32, 64 },
    { { { WIFI_PHY_RATE_5M_S, 2 }, { WIFI_PHY_RATE_5M_S, 2 },
        { WIFI_PHY_RATE_5M_S, 3 }, { WIFI_PHY_RATE_5M_S, 25 } }, 32, 57 },
    { { { WIFI_PHY_RATE_2M_S, 2 }, { WIFI_PHY_RATE_1M_L, 2 },
        { WIFI_PHY_RATE_1M_L, 3 }, { WIFI_PHY_RATE_1M_L, 25 } }, 32, 57 },
    { { { WIFI_PHY_RATE_1M_L, 2 }, { WIFI_PHY_RATE_1M_L, 2 },
        { WIFI_PHY_RATE_1M_L, 3 }, { WIFI_PHY_RATE_1M_L, 25 } }, 32, 30 },
    { { { WIFI_PHY_RATE_LORA_500K, 8 }, { WIFI_PHY_RATE_LORA_500K, 8 },
        { WIFI_PHY_RATE_LORA_500K, 2 }, { WIFI_PHY_RATE_LORA_250K, 14 } }, 32, 20 },
    { { { WIFI_PHY_RATE_LORA_250K, 2 }, { WIFI_PHY_RATE_LORA_250K, 2 },
        { WIFI_PHY_RATE_LORA_250K, 3 }, { WIFI_PHY_RATE_LORA_250K, 25 } }, 32, 0 },
};

struct rc_sched rc11GSchedTbl[13] = {
    { { { WIFI_PHY_RATE_54M, 2 }, { WIFI_PHY_RATE_48M, 2 },
        { WIFI_PHY_RATE_6M, 3 }, { WIFI_PHY_RATE_5M_S, 25 } }, 32, 114 },
    { { { WIFI_PHY_RATE_48M, 2 }, { WIFI_PHY_RATE_36M, 2 },
        { WIFI_PHY_RATE_6M, 3 }, { WIFI_PHY_RATE_5M_S, 25 } }, 32, 101 },
    { { { WIFI_PHY_RATE_36M, 2 }, { WIFI_PHY_RATE_24M, 2 },
        { WIFI_PHY_RATE_6M, 3 }, { WIFI_PHY_RATE_5M_S, 25 } }, 32, 92 },
    { { { WIFI_PHY_RATE_24M, 2 }, { WIFI_PHY_RATE_18M, 2 },
        { WIFI_PHY_RATE_6M, 3 }, { WIFI_PHY_RATE_5M_S, 25 } }, 32, 88 },
    { { { WIFI_PHY_RATE_18M, 2 }, { WIFI_PHY_RATE_12M, 2 },
        { WIFI_PHY_RATE_6M, 3 }, { WIFI_PHY_RATE_5M_S, 25 } }, 32, 82 },
    { { { WIFI_PHY_RATE_12M, 2 }, { WIFI_PHY_RATE_6M, 2 },
        { WIFI_PHY_RATE_5M_S, 3 }, { WIFI_PHY_RATE_5M_S, 25 } }, 32, 75 },
    { { { WIFI_PHY_RATE_9M, 2 }, { WIFI_PHY_RATE_6M, 2 },
        { WIFI_PHY_RATE_5M_S, 3 }, { WIFI_PHY_RATE_5M_S, 25 } }, 32, 56 },
    { { { WIFI_PHY_RATE_6M, 2 }, { WIFI_PHY_RATE_5M_S, 2 },
        { WIFI_PHY_RATE_5M_S, 3 }, { WIFI_PHY_RATE_5M_S, 25 } }, 32, 64 },
    { { { WIFI_PHY_RATE_5M_S, 2 }, { WIFI_PHY_RATE_5M_S, 2 },
        { WIFI_PHY_RATE_5M_S, 3 }, { WIFI_PHY_RATE_5M_S, 25 } }, 32, 57 },
    { { { WIFI_PHY_RATE_2M_S, 2 }, { WIFI_PHY_RATE_1M_L, 2 },
        { WIFI_PHY_RATE_1M_L, 3 }, { WIFI_PHY_RATE_1M_L, 25 } }, 32, 57 },
    { { { WIFI_PHY_RATE_1M_L, 2 }, { WIFI_PHY_RATE_1M_L, 2 },
        { WIFI_PHY_RATE_1M_L, 3 }, { WIFI_PHY_RATE_1M_L, 25 } }, 32, 30 },
    { { { WIFI_PHY_RATE_LORA_500K, 8 }, { WIFI_PHY_RATE_LORA_500K, 8 },
        { WIFI_PHY_RATE_LORA_500K, 2 }, { WIFI_PHY_RATE_LORA_250K, 14 } }, 32, 20 },
    { { { WIFI_PHY_RATE_LORA_250K, 2 }, { WIFI_PHY_RATE_LORA_250K, 2 },
        { WIFI_PHY_RATE_LORA_250K, 3 }, { WIFI_PHY_RATE_LORA_250K, 25 } }, 32, 0 },
};

struct rc_sched rc11NSchedTbl[14] = {
    { { { WIFI_PHY_RATE_MCS7_SGI, 2 }, { WIFI_PHY_RATE_MCS6_LGI, 2 },
        { WIFI_PHY_RATE_6M, 3 }, { WIFI_PHY_RATE_5M_S, 25 } }, 32, 114 },
    { { { WIFI_PHY_RATE_MCS7_LGI, 2 }, { WIFI_PHY_RATE_MCS5_LGI, 2 },
        { WIFI_PHY_RATE_6M, 3 }, { WIFI_PHY_RATE_5M_S, 25 } }, 32, 114 },
    { { { WIFI_PHY_RATE_MCS6_LGI, 2 }, { WIFI_PHY_RATE_MCS4_LGI, 2 },
        { WIFI_PHY_RATE_6M, 3 }, { WIFI_PHY_RATE_5M_S, 25 } }, 32, 114 },
    { { { WIFI_PHY_RATE_MCS5_LGI, 2 }, { WIFI_PHY_RATE_MCS3_LGI, 2 },
        { WIFI_PHY_RATE_6M, 3 }, { WIFI_PHY_RATE_5M_S, 25 } }, 32, 96 },
    { { { WIFI_PHY_RATE_MCS4_LGI, 2 }, { WIFI_PHY_RATE_MCS2_LGI, 2 },
        { WIFI_PHY_RATE_6M, 3 }, { WIFI_PHY_RATE_5M_S, 25 } }, 32, 85 },
    { { { WIFI_PHY_RATE_MCS3_LGI, 2 }, { WIFI_PHY_RATE_MCS2_LGI, 2 },
        { WIFI_PHY_RATE_6M, 3 }, { WIFI_PHY_RATE_5M_S, 25 } }, 32, 75 },
    { { { WIFI_PHY_RATE_MCS2_LGI, 2 }, { WIFI_PHY_RATE_MCS1_LGI, 2 },
        { WIFI_PHY_RATE_6M, 3 }, { WIFI_PHY_RATE_5M_S, 25 } }, 32, 64 },
    { { { WIFI_PHY_RATE_MCS1_LGI, 2 }, { WIFI_PHY_RATE_6M, 2 },
        { WIFI_PHY_RATE_5M_S, 3 }, { WIFI_PHY_RATE_5M_S, 25 } }, 32, 59 },
    { { { WIFI_PHY_RATE_MCS0_LGI, 2 }, { WIFI_PHY_RATE_6M, 2 },
        { WIFI_PHY_RATE_5M_S, 3 }, { WIFI_PHY_RATE_5M_S, 25 } }, 32, 50 },
    { { { WIFI_PHY_RATE_5M_S, 2 }, { WIFI_PHY_RATE_5M_S, 2 },
        { WIFI_PHY_RATE_5M_S, 3 }, { WIFI_PHY_RATE_5M_S, 25 } }, 32, 57 },
    { { { WIFI_PHY_RATE_2M_S, 2 }, { WIFI_PHY_RATE_1M_L, 2 },
        { WIFI_PHY_RATE_1M_L, 3 }, { WIFI_PHY_RATE_1M_L, 25 } }, 32, 57 },
    { { { WIFI_PHY_RATE_1M_L, 2 }, { WIFI_PHY_RATE_1M_L, 2 },
        { WIFI_PHY_RATE_1M_L, 3 }, { WIFI_PHY_RATE_1M_L, 25 } }, 32, 30 },
    { { { WIFI_PHY_RATE_LORA_500K, 8 }, { WIFI_PHY_RATE_LORA_500K, 8 },
        { WIFI_PHY_RATE_LORA_500K, 2 }, { WIFI_PHY_RATE_LORA_250K, 14 } }, 32, 20 },
    { { { WIFI_PHY_RATE_LORA_250K, 2 }, { WIFI_PHY_RATE_LORA_250K, 2 },
        { WIFI_PHY_RATE_LORA_250K, 3 }, { WIFI_PHY_RATE_LORA_250K, 25 } }, 32, 0 },
};

struct rc_sched rcLoRaSchedTbl[2] = {
    { { { WIFI_PHY_RATE_LORA_500K, 8 }, { WIFI_PHY_RATE_LORA_500K, 8 },
        { WIFI_PHY_RATE_LORA_500K, 2 }, { WIFI_PHY_RATE_LORA_250K, 14 } }, 32, 20 },
    { { { WIFI_PHY_RATE_LORA_250K, 2 }, { WIFI_PHY_RATE_LORA_250K, 2 },
        { WIFI_PHY_RATE_LORA_250K, 3 }, { WIFI_PHY_RATE_LORA_250K, 25 } }, 32, 0 },
};

struct rc_sched rcP2P11GSchedTbl[8] = {
    { { { WIFI_PHY_RATE_54M, 2 }, { WIFI_PHY_RATE_48M, 2 },
        { WIFI_PHY_RATE_36M, 3 }, { WIFI_PHY_RATE_6M, 25 } }, 32, 114 },
    { { { WIFI_PHY_RATE_48M, 2 }, { WIFI_PHY_RATE_36M, 2 },
        { WIFI_PHY_RATE_24M, 3 }, { WIFI_PHY_RATE_6M, 25 } }, 32, 101 },
    { { { WIFI_PHY_RATE_36M, 2 }, { WIFI_PHY_RATE_24M, 2 },
        { WIFI_PHY_RATE_18M, 3 }, { WIFI_PHY_RATE_6M, 25 } }, 32, 92 },
    { { { WIFI_PHY_RATE_24M, 2 }, { WIFI_PHY_RATE_18M, 2 },
        { WIFI_PHY_RATE_12M, 3 }, { WIFI_PHY_RATE_6M, 25 } }, 32, 88 },
    { { { WIFI_PHY_RATE_18M, 2 }, { WIFI_PHY_RATE_12M, 2 },
        { WIFI_PHY_RATE_9M, 3 }, { WIFI_PHY_RATE_6M, 25 } }, 32, 82 },
    { { { WIFI_PHY_RATE_12M, 2 }, { WIFI_PHY_RATE_9M, 2 },
        { WIFI_PHY_RATE_6M, 3 }, { WIFI_PHY_RATE_6M, 25 } }, 32, 75 },
    { { { WIFI_PHY_RATE_9M, 2 }, { WIFI_PHY_RATE_6M, 2 }, { WIFI_PHY_RATE_6M, 3 }, { WIFI_PHY_RATE_6M, 25 } }, 32, 56 },
    { { { WIFI_PHY_RATE_6M, 2 }, { WIFI_PHY_RATE_6M, 2 }, { WIFI_PHY_RATE_6M, 3 }, { WIFI_PHY_RATE_6M, 25 } }, 32, 64 },
};

struct rc_sched rcP2P11NSchedTbl[10] = {
    { { { WIFI_PHY_RATE_MCS7_SGI, 2 }, { WIFI_PHY_RATE_MCS6_LGI, 2 },
        { WIFI_PHY_RATE_MCS5_LGI, 3 }, { WIFI_PHY_RATE_6M, 25 } }, 32, 114 },
    { { { WIFI_PHY_RATE_MCS7_LGI, 2 }, { WIFI_PHY_RATE_MCS5_LGI, 2 },
        { WIFI_PHY_RATE_MCS4_LGI, 3 }, { WIFI_PHY_RATE_6M, 25 } }, 32, 114 },
    { { { WIFI_PHY_RATE_MCS6_LGI, 2 }, { WIFI_PHY_RATE_MCS4_LGI, 2 },
        { WIFI_PHY_RATE_MCS3_LGI, 3 }, { WIFI_PHY_RATE_6M, 25 } }, 32, 114 },
    { { { WIFI_PHY_RATE_MCS5_LGI, 2 }, { WIFI_PHY_RATE_MCS3_LGI, 2 },
        { WIFI_PHY_RATE_MCS2_LGI, 3 }, { WIFI_PHY_RATE_6M, 25 } }, 32, 96 },
    { { { WIFI_PHY_RATE_MCS4_LGI, 2 }, { WIFI_PHY_RATE_MCS2_LGI, 2 },
        { WIFI_PHY_RATE_MCS1_LGI, 3 }, { WIFI_PHY_RATE_6M, 25 } }, 32, 85 },
    { { { WIFI_PHY_RATE_MCS3_LGI, 2 }, { WIFI_PHY_RATE_MCS2_LGI, 2 },
        { WIFI_PHY_RATE_MCS1_LGI, 3 }, { WIFI_PHY_RATE_6M, 25 } }, 32, 75 },
    { { { WIFI_PHY_RATE_MCS2_LGI, 2 }, { WIFI_PHY_RATE_MCS1_LGI, 2 },
        { WIFI_PHY_RATE_MCS0_LGI, 3 }, { WIFI_PHY_RATE_6M, 25 } }, 32, 64 },
    { { { WIFI_PHY_RATE_MCS1_LGI, 2 }, { WIFI_PHY_RATE_MCS0_LGI, 2 },
        { WIFI_PHY_RATE_6M, 3 }, { WIFI_PHY_RATE_6M, 25 } }, 32, 59 },
    { { { WIFI_PHY_RATE_MCS0_LGI, 2 }, { WIFI_PHY_RATE_6M, 2 },
        { WIFI_PHY_RATE_6M, 3 }, { WIFI_PHY_RATE_6M, 25 } }, 32, 50 },
    { { { WIFI_PHY_RATE_6M, 2 }, { WIFI_PHY_RATE_6M, 2 }, { WIFI_PHY_RATE_6M, 3 }, { WIFI_PHY_RATE_6M, 25 } }, 32, 64 },
};

struct trc_ctl trc_ctl = {
    .byte24 = 8,
    .byte25 = 8,
};

uint16_t txop_max_list[4] = { 0xffff, 0xffff, 0xffff, 0xffff };

int vht_rates[54] = {
    65, 130, 195, 260, 390, 520, 585, 650, 780,
    72, 144, 216, 289, 433, 578, 650, 722, 867,
    135, 270, 405, 540, 810, 1080, 1215, 1350, 1620,
    150, 300, 450, 600, 900, 1200, 1350, 1500, 1800,
    293, 585, 878, 1170, 1755, 2340, 2633, 2925, 3510,
    325, 650, 975, 1300, 1950, 2600, 2925, 3250, 3900,
};

static const uint32_t g_espnow_rate[TRC_IF_NUM] = { WIFI_PHY_RATE_1M_L, WIFI_PHY_RATE_1M_L };

const int he_rates_ru_26[3][10] = {
    { 9, 18, 26, 35, 53, 71, 79, 88, 106, 118 },
    { 8, 17, 25, 33, 50, 67, 75, 83, 100, 111 },
    { 8, 15, 23, 30, 45, 60, 68, 75, 90, 100 },
};

const int he_rates_ru_52[3][10] = {
    { 18, 35, 53, 71, 106, 141, 159, 176, 212, 235 },
    { 17, 33, 50, 67, 100, 133, 150, 167, 200, 222 },
    { 15, 30, 45, 60, 90, 120, 135, 150, 180, 200 },
};

const int he_rates_ru_106[3][10] = {
    { 38, 75, 113, 150, 225, 300, 338, 375, 450, 500 },
    { 35, 71, 106, 142, 213, 283, 319, 354, 425, 472 },
    { 32, 64, 96, 128, 191, 255, 287, 319, 383, 425 },
};

const int he_rates_ru_242[3][10] = {
    { 86, 172, 258, 344, 516, 688, 774, 860, 1032, 1147 },
    { 81, 163, 244, 325, 488, 650, 731, 813, 975, 1083 },
    { 73, 146, 219, 293, 439, 585, 658, 731, 878, 975 },
};

const int he_rates_dcm_ru_26[3][5] = {
    { 4, 9, 0, 18, 26 },
    { 4, 8, 0, 17, 25 },
    { 4, 8, 0, 15, 23 },
};

const int he_rates_dcm_ru_52[3][5] = {
    { 9, 18, 0, 35, 53 },
    { 8, 17, 0, 33, 50 },
    { 8, 15, 0, 30, 45 },
};

const int he_rates_dcm_ru_106[3][5] = {
    { 18, 38, 113, 75, 113 },
    { 17, 35, 106, 71, 106 },
    { 16, 32, 96, 64, 96 },
};

const int he_rates_dcm_ru_242[3][5] = {
    { 43, 86, 0, 172, 258 },
    { 40, 81, 0, 163, 244 },
    { 36, 73, 0, 146, 219 },
};

static uint8_t rc11AXRate2SchedIdx(uint8_t rate)
{
    switch (rate) {
    case WIFI_PHY_RATE_MCS9_SGI:
        return 0;
    case WIFI_PHY_RATE_MCS9_LGI:
        return 1;
    case WIFI_PHY_RATE_MCS8_SGI:
        return 2;
    case WIFI_PHY_RATE_MCS7_LGI:
        return 3;
    case WIFI_PHY_RATE_5M_L:
    case WIFI_PHY_RATE_5M_S:
        return 11;
    case WIFI_PHY_RATE_2M_L:
    case WIFI_PHY_RATE_2M_S:
        return 12;
    case WIFI_PHY_RATE_1M_L:
        return 13;
    case WIFI_PHY_RATE_LORA_500K:
        return 14;
    case WIFI_PHY_RATE_LORA_250K:
        return 15;
    default:
        return WIFI_PHY_RATE_MCS9_LGI + 1 - rate;
    }
}

static uint8_t rc11NRate2SchedIdx(uint8_t rate)
{
    switch (rate) {
    case WIFI_PHY_RATE_MCS7_SGI:
        return 0;
    case WIFI_PHY_RATE_5M_L:
    case WIFI_PHY_RATE_5M_S:
        return 9;
    case WIFI_PHY_RATE_2M_L:
    case WIFI_PHY_RATE_2M_S:
        return 10;
    case WIFI_PHY_RATE_1M_L:
        return 11;
    case WIFI_PHY_RATE_LORA_500K:
        return 12;
    case WIFI_PHY_RATE_LORA_250K:
        return 13;
    default:
        return WIFI_PHY_RATE_MCS7_LGI + 1 - rate;
    }
}

static uint8_t rc11GRate2SchedIdx(uint8_t rate)
{
    switch (rate) {
    case WIFI_PHY_RATE_54M:
        return 0;
    case WIFI_PHY_RATE_48M:
        return 1;
    case WIFI_PHY_RATE_36M:
        return 2;
    case WIFI_PHY_RATE_24M:
        return 3;
    case WIFI_PHY_RATE_18M:
        return 4;
    case WIFI_PHY_RATE_12M:
        return 5;
    case WIFI_PHY_RATE_9M:
        return 6;
    case WIFI_PHY_RATE_6M:
        return 7;
    case WIFI_PHY_RATE_5M_L:
    case WIFI_PHY_RATE_5M_S:
        return 8;
    case WIFI_PHY_RATE_2M_L:
    case WIFI_PHY_RATE_2M_S:
        return 9;
    case WIFI_PHY_RATE_1M_L:
        return 10;
    case WIFI_PHY_RATE_LORA_500K:
        return 11;
    case WIFI_PHY_RATE_LORA_250K:
        return 12;
    default:
        return 0xff;
    }
}

static uint8_t rc11BRate2SchedIdx(uint8_t rate)
{
    switch (rate) {
    case WIFI_PHY_RATE_11M_L:
    case WIFI_PHY_RATE_11M_S:
        return 0;
    case WIFI_PHY_RATE_5M_L:
    case WIFI_PHY_RATE_5M_S:
        return 1;
    case WIFI_PHY_RATE_2M_L:
    case WIFI_PHY_RATE_2M_S:
        return 2;
    case WIFI_PHY_RATE_1M_L:
        return 3;
    case WIFI_PHY_RATE_LORA_500K:
        return 4;
    case WIFI_PHY_RATE_LORA_250K:
        return 5;
    default:
        return 0xff;
    }
}

uint8_t rcLoRaRate2SchedIdx(uint8_t rate)
{
    switch (rate) {
    case WIFI_PHY_RATE_LORA_500K:
        return 0;
    case WIFI_PHY_RATE_LORA_250K:
        return 1;
    default:
        return 0xff;
    }
}

static void rcBuildIndex(struct rc_sched *tbl, uint8_t num)
{
    uint8_t i;

    for (i = 0; i < num; i++) {
        tbl->index = i;
        tbl++;
    }
}

void rcAttach(void)
{
    trc_ctl.ifx_mask[0] = 0;
    trc_ctl.ifx_mask[1] = 0;
    trc_ctl.mask = 0;

    rcBuildIndex(rc11AXSchedTbl, 16);
    rcBuildIndex(rc11NSchedTbl, 14);
    rcBuildIndex(rcP2P11NSchedTbl, 10);
    rcBuildIndex(rc11GSchedTbl, 13);
    rcBuildIndex(rcP2P11GSchedTbl, 8);
    rcBuildIndex(rc11BSchedTbl, 6);
    rcBuildIndex(rcLoRaSchedTbl, 2);
}

uint32_t trc_calc_duration(uint32_t now, uint32_t start)
{
    if (now < start)
        return 0xffffffff - start + now;

    return now - start;
}

uint16_t rx11NRate2AMPDULimit(uint8_t rate)
{
    switch (rate) {
    case WIFI_PHY_RATE_MCS0_LGI:
    case WIFI_PHY_RATE_MCS0_SGI:
        return 6490;
    case WIFI_PHY_RATE_MCS1_LGI:
    case WIFI_PHY_RATE_MCS1_SGI:
        return 9600;
    case WIFI_PHY_RATE_MCS2_LGI:
    case WIFI_PHY_RATE_MCS2_SGI:
        return 19200;
    case WIFI_PHY_RATE_MCS3_LGI:
    case WIFI_PHY_RATE_MCS3_SGI:
        return 25600;
    case WIFI_PHY_RATE_MCS4_LGI:
    case WIFI_PHY_RATE_MCS4_SGI:
        return 43200;
    case WIFI_PHY_RATE_MCS5_LGI:
    case WIFI_PHY_RATE_MCS5_SGI:
        return 50000;
    case WIFI_PHY_RATE_MCS6_LGI:
    case WIFI_PHY_RATE_MCS6_SGI:
        return 57600;
    case WIFI_PHY_RATE_MCS7_LGI:
    case WIFI_PHY_RATE_MCS7_SGI:
        return 65535;
    default:
        return 0;
    }
}

void rx11AXRate2AMPDULimit_update(uint32_t ac, uint32_t txop)
{
    int limits[HE_GI_LTF_NUM * HE_MCS_NUM];

    if (ac > 3 || txop_max_list[ac] == txop)
        return;

    if (txop == 0) {
        memcpy(&g_he_max_apep_length_tab[ac * HE_GI_LTF_NUM * HE_MCS_NUM], he_max_apep_length, sizeof(limits));
    } else {
        memset(limits, 0, sizeof(limits));
        for (int gi = 0; gi < HE_GI_LTF_NUM; gi++) {
            for (int mcs = 0; mcs < HE_MCS_NUM; mcs++) {
                int time = txop * 32 - 36 - get_estimated_batime(mcs);
                float symbols = (time - he_preamble_ersu[gi + 1]) / he_time_per_sym[gi];

                limits[gi * HE_MCS_NUM + mcs] = (int)(symbols * he_data_bits_per_sym[3][mcs] - 22) / 8;
            }
        }
        memcpy(&g_he_max_apep_length_tab[ac * HE_GI_LTF_NUM * HE_MCS_NUM], limits, sizeof(limits));
    }

    txop_max_list[ac] = txop;
}

WIFI_EXTRA_IRAM_SECTION(3) uint32_t rx11AXRate2AMPDULimit(uint8_t format, uint8_t rate, uint8_t gi_ltf, uint8_t ru)
{
    int index = gi_ltf * HE_MCS_NUM + HE_MCS(rate);

    return g_he_max_apep_length_tab[ru * HE_GI_LTF_NUM * HE_MCS_NUM + index];
}

void trcAmpduSetState(struct trc *trc, uint8_t state)
{
    uint8_t bitmap = trc->ampdu_tid_bitmap;

    for (int tid = 0; tid < TRC_TID_NUM; tid++) {
        if ((unsigned)bitmap >> tid & 1)
            trc->tid_ampdu_state[tid] = state;
    }
}

void rcSetTxAmpduLimit(struct trc *trc, uint16_t limit)
{
    trc->half128 = limit < trc->max_ampdu_len ? limit : trc->max_ampdu_len;
    trc->half126 = trc->max_ampdu_len < limit / 2 ? trc->max_ampdu_len : limit / 2;
}

int vht_get_min_subframe_len(uint8_t cbw, uint8_t rate)
{
    uint8_t mcs;

    if (rate > WIFI_PHY_RATE_MCS9_LGI)
        mcs = rate - WIFI_PHY_RATE_MCS0_SGI;
    else
        mcs = rate - WIFI_PHY_RATE_MCS0_LGI;

    return (s_ht_ampdu_density_us * vht_rates[(cbw << 4) + mcs] >> 3) / 10;
}

int he_get_min_subframe_len_static(uint8_t gi_ltf, uint8_t mcs, bool dcm)
{
    if (dcm)
        return s_he_dcm_min_len_bytes[gi_ltf][mcs];

    return s_he_min_len_bytes[gi_ltf][mcs];
}

int he_get_min_subframe_len_dcm(uint8_t ru, uint8_t gi_ltf, uint8_t rate)
{
    uint8_t mcs;
    int bits;
    int len;

    if (rate > WIFI_PHY_RATE_MCS9_LGI)
        mcs = rate - WIFI_PHY_RATE_MCS0_SGI;
    else
        mcs = rate - WIFI_PHY_RATE_MCS0_LGI;

    switch (ru) {
    case 0:
        bits = he_rates_dcm_ru_26[gi_ltf][mcs];
        break;
    case 1:
        bits = he_rates_dcm_ru_52[gi_ltf][mcs];
        break;
    case 2:
        bits = he_rates_dcm_ru_106[gi_ltf][mcs];
        break;
    case 3:
        bits = he_rates_dcm_ru_242[gi_ltf][mcs];
        break;
    default:
        bits = 0;
        break;
    }

    len = (s_ht_ampdu_density_us * bits >> 3) / 10;
    len += (s_ht_ampdu_density_us * bits >> 3) % 10 != 0;
    s_he_dcm_min_len_bytes[gi_ltf][mcs] = len;

    return len;
}

int he_get_min_subframe_len(uint8_t ru, uint8_t gi_ltf, uint8_t rate, uint8_t dcm)
{
    uint8_t mcs;
    int bits;
    int len;

    if (dcm)
        return he_get_min_subframe_len_dcm(ru, gi_ltf, rate);

    mcs = HE_MCS(rate);

    switch (ru) {
    case 0:
        bits = he_rates_ru_26[gi_ltf][mcs];
        break;
    case 1:
        bits = he_rates_ru_52[gi_ltf][mcs];
        break;
    case 2:
        bits = he_rates_ru_106[gi_ltf][mcs];
        break;
    case 3:
        bits = he_rates_ru_242[gi_ltf][mcs];
        break;
    default:
        bits = 0;
        break;
    }

    len = (s_ht_ampdu_density_us * bits >> 3) / 10;
    len += (s_ht_ampdu_density_us * bits >> 3) % 10 != 0;
    s_he_min_len_bytes[gi_ltf][mcs] = len;

    return len;
}

int ht_get_min_subframe_len(void)
{
    int bits;

    switch (s_running_phy_type) {
    case 2:
    case 3:
        bits = 73;
        break;
    case 4:
    case 5:
        bits = 150;
        break;
    default:
        bits = 0;
        break;
    }

    switch (s_ht_ampdu_density) {
    case 0:
        return 0;
    case 1:
    case 2:
        return 20;
    case 3:
        return roundup2((bits >> 3) + 1, 4);
    case 4:
        return roundup2((bits >> 2) + 1, 4);
    case 5:
        return roundup2((bits >> 1) + 1, 4);
    case 6:
        return roundup2(bits, 4);
    default:
        return roundup2(bits << 1, 4);
    }
}

void rcUpdateAMPDUParam(struct trc *trc, uint8_t phy_type, uint8_t factor, uint8_t density)
{
    uint8_t density_us[8] = { 0, 1, 1, 1, 2, 4, 8, 16 };

    trc->byte134 = phy_type;
    s_ht_ampdu_density_us = density_us[density];
    s_ht_ampdu_density = density;
    s_running_phy_type = phy_type;

    switch (phy_type) {
    case 2:
    case 3:
        switch (factor) {
        case 2:
            trc->max_ampdu_len = 0x7fff;
            break;
        case 3:
            trc->max_ampdu_len = 0xffff;
            break;
        case 1:
            trc->max_ampdu_len = 0x3fff;
            break;
        default:
            trc->max_ampdu_len = 0x1fff;
            break;
        }

        switch (density) {
        case 0:
        case 1:
        case 2:
        case 3:
        case 4:
            trc->half130 = 20;
            break;
        case 5:
            trc->half130 = 40;
            break;
        case 6:
            trc->half130 = 76;
            break;
        default:
            trc->half130 = 148;
            break;
        }
        break;
    case 4:
    case 5:
        switch (factor) {
        case 2:
            trc->max_ampdu_len = 0x7fff;
            break;
        case 3:
            trc->max_ampdu_len = 0xffff;
            break;
        case 1:
            trc->max_ampdu_len = 0x3fff;
            break;
        default:
            trc->max_ampdu_len = 0x1fff;
            break;
        }

        switch (density) {
        case 0:
        case 1:
        case 2:
        case 3:
        case 4:
            trc->half130 = 20;
            break;
        case 5:
            trc->half130 = 76;
            break;
        case 6:
            trc->half130 = 152;
            break;
        default:
            trc->half130 = 300;
            break;
        }
        break;
    }
}

uint8_t rcGet11AXHighestRateIdx(uint8_t max_rate)
{
    switch (max_rate) {
    case 229:
        return 0;
    case 206:
        return 1;
    case 172:
        return 2;
    case 154:
        return 3;
    case 137:
        return 4;
    case 104:
        return 5;
    case 68:
        return 6;
    case 51:
        return 7;
    case 34:
        return 8;
    case 17:
        return 9;
    default:
        WIFI_LOGE(4, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(9),
                  "rcGet11AXHighestRateIdx: invalid max rate=%d", max_rate);
        return 0;
    }
}

uint8_t rcGet11NHighestRateIdx(uint8_t max_rate)
{
    switch (max_rate) {
    case 144:
        return 0;
    case 130:
        return 1;
    case 117:
        return 2;
    case 104:
        return 3;
    case 78:
        return 4;
    case 52:
        return 5;
    case 39:
        return 6;
    case 26:
        return 7;
    case 13:
        return 8;
    default:
        WIFI_LOGE(5, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(9),
                  "rcGet11NHighestRateIdx: invalid max rate=%d", max_rate);
        return 0;
    }
}

uint8_t rcGet11GHighestRateIdx(uint8_t max_rate)
{
    switch (max_rate) {
    case 108:
        return 0;
    case 96:
        return 1;
    case 72:
        return 2;
    case 48:
        return 3;
    case 36:
        return 4;
    case 24:
        return 5;
    case 18:
        return 6;
    case 12:
        return 7;
    default:
        WIFI_LOGE(6, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(9),
                  "rcGet11GHighestRateIdx: invalid max rate=%d", max_rate);
        return 0;
    }
}

uint8_t rcGet11BHighestRateIdx(uint8_t max_rate)
{
    switch (max_rate) {
    case 22:
        return 0;
    case 11:
        return 1;
    case 4:
        return 2;
    case 2:
        return 3;
    default:
        WIFI_LOGE(7, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(9),
                  "rcGet11BHighestRateIdx: invalid max rate=%d", max_rate);
        return 0;
    }
}

bool rcGetDefaultHigestRateIdx(struct trc *trc)
{
    return trc->byte134 == 2 || trc->byte134 == 4;
}

uint8_t rcGetHighestRateIdx(struct trc *trc, uint8_t max_rate, uint8_t use_max_rate)
{
    if (!use_max_rate)
        return rcGetDefaultHigestRateIdx(trc);

    switch (trc->byte134) {
    case 2:
    case 3:
    case 4:
    case 5:
        if (trc->byte142 == 7)
            return rcGet11AXHighestRateIdx(max_rate);

        return rcGet11NHighestRateIdx(max_rate);
    case 1:
        return rcGet11GHighestRateIdx(max_rate);
    case 0:
        return rcGet11BHighestRateIdx(max_rate);
    default:
        return rcGetDefaultHigestRateIdx(trc);
    }
}

void trc_set_bf_report_rate(struct trc *trc, int8_t snr)
{
    if (snr <= 13) {
        hal_he_set_bf_report_rate(0, WIFI_PHY_RATE_6M, 0, 0);
    } else {
        hal_he_set_bf_report_rate(1, WIFI_PHY_RATE_MCS0_LGI, 0, 0);
        hal_he_set_ersu_ack_rate(0);
    }
}

void rcClearCurStat(struct trc *trc)
{
    trc->tx_count = 0;
    trc->tx_tries = 0;
    trc->tx_done_count = 0;
}

void rcClearCurSched(struct trc *trc)
{
    trc->sched->flags = 0;
    trc->word96 = 500000;
    rcClearCurStat(trc);
    trc->byte29 = 0;
    trc->byte30 = 0;
    trc->byte7 = 0;
}

void rcClearCurAMPDUSched(struct trc *trc)
{
    trc->sched->flags = 0;
    trc->word96 = 500000;
    trc->word72 = 0;
    trc->word68 = 0;
    trc->word76 = 0;
    trc->byte31 = 0;
    trc->byte32 = 0;
    trc->byte17 = 0;
    trc->word92 = 0;
}

void rcUpdatePhyMode(struct trc *trc, int8_t snr, uint8_t p2p, uint8_t max_rate, uint8_t use_max_rate)
{
    uint8_t lr = trc->byte139;

    if (g_mesh_is_started && p2p)
        WIFI_LOGW(8, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(9),
                  "rcUpdatePhyMode: phytype:%d, rs_nrate:%d, rssi:%d", trc->byte134, lr, snr);

    uint8_t highest = rcGetHighestRateIdx(trc, max_rate, use_max_rate);

    WIFI_LOGI(9, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(9),
              "(trc)phytype:%s, snr:%d, maxRate:%d, highestRateIdx:%d",
              phytype2str(trc->byte134), snr, max_rate, highest);

    uint8_t index = highest;

    trc->byte28 = snr;

    switch (trc->byte134) {
    case 2:
    case 3:
    case 4:
    case 5: {
        int offset;

        trc_ctl.byte24 = 8;
        trc_ctl.byte25 = 8;
        if (trc->byte142 == 7) {
            trc->sched_tbl = rc11AXSchedTbl;
            trc->sched_table_size = 16;
            trc->rate2sched_idx = rc11AXRate2SchedIdx;
            trc->lowest_rate_idx = lr ? 15 : 13;
            offset = 2;
        } else {
            trc->sched_tbl = rc11NSchedTbl;
            trc->sched_table_size = 14;
            trc->rate2sched_idx = rc11NRate2SchedIdx;
            trc->lowest_rate_idx = lr ? 13 : 11;
            offset = 0;
        }
        WIFI_LOGW(10, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(11),
                  "(trc)band:%s, phymode:%d, highestRateIdx:%d, lowestRateIdx:%d, dataSchedTableSize:%d",
                  "2G", trc->byte142, highest, trc->lowest_rate_idx, trc->sched_table_size);
        trc->highest_rate_idx = highest;

        uint8_t snr_index = highest;

        if (snr < 9)
            snr_index = 11;
        else if (snr < 12)
            snr_index = 8;
        else if (snr < 14)
            snr_index = 7;
        else if (snr < 17)
            snr_index = 6;
        else if (snr < 22)
            snr_index = 5;
        else if (snr < 27)
            snr_index = 4;
        else if (snr < 30)
            snr_index = 3;
        else if (snr < 34)
            snr_index = 2;
        else if (snr < 37)
            snr_index = 1;
        else if (snr < 42)
            snr_index = 0;

        if (snr_index < highest)
            index = highest;
        else if (snr_index == highest)
            index = snr_index;
        else
            index = snr_index + offset;

        if (p2p)
            index = index < 7 ? index : 7;
        if (use_max_rate)
            index = highest;

        uint8_t ampdu_index = index < trc_ctl.byte24 ? index : trc_ctl.byte24;

        trc->sched = &trc->sched_tbl[index];
        trc->ampdu_rate = trc->sched_tbl[ampdu_index].series[0].rate;
        rcSetTxAmpduLimit(trc, rx11NRate2AMPDULimit(trc->ampdu_rate));
        trcAmpduSetState(trc, 4);
        trc->ampdu_state = 4;
        rcClearCurAMPDUSched(trc);
        trc_set_bf_report_rate(trc, snr);

        const char *rate = rate2str(trc->sched_tbl[index].series[0].rate);
        const char *ampdu_rate = rate2str(trc->ampdu_rate);
        uint8_t stop = trc_ctl.byte24;
        uint8_t initial_snr = trc->byte28;
        const char *ampdu_state = ampduTidState2str(4);

        WIFI_LOGI(11, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(9),
                  "(trc)band:%s, rate(%s, rateIdx:%d), ampdu(rate:%s, schedIdx(%d, stop:%d)), snr:%d, ampduState:%s",
                  "2G", rate, index, ampdu_rate, ampdu_index, stop, initial_snr, ampdu_state);
        trc->sched104 = p2p ? &rcP2P11GSchedTbl[7] : &BasicOFDMSched;
        break;
    }

    case 1:
        trc->sched_tbl = p2p ? rcP2P11GSchedTbl : rc11GSchedTbl;
        trc->highest_rate_idx = highest;
        trc->lowest_rate_idx = p2p ? 7 : lr ? 12 : 10;
        trc->rate2sched_idx = rc11GRate2SchedIdx;
        trc->sched_table_size = p2p ? 8 : 13;
        if (snr < 12)
            index = p2p ? 7 : 10;
        else if (snr < 17)
            index = 5;
        else if (snr < 22)
            index = 3;
        else if (snr < 30)
            index = 2;
        else
            index = 0;

        if (use_max_rate)
            index = highest;

        trc->sched = &trc->sched_tbl[index];
        trc->sched104 = p2p ? &rcP2P11GSchedTbl[7] : &BasicOFDMSched;
        break;

    case 0:
        trc->sched_tbl = rc11BSchedTbl;
        trc->sched = use_max_rate ? &rc11BSchedTbl[highest] : &rc11BSchedTbl[3];
        trc->highest_rate_idx = highest;
        trc->lowest_rate_idx = lr ? 5 : 3;
        trc->rate2sched_idx = rc11BRate2SchedIdx;
        trc->sched_table_size = 6;
        trc->sched104 = &rc11BSchedTbl[3];
        index = 0;
        break;

    case 6:
        trc->sched_tbl = rcLoRaSchedTbl;
        trc->sched = rcLoRaSchedTbl;
        trc->rate2sched_idx = rcLoRaRate2SchedIdx;
        trc->highest_rate_idx = 0;
        trc->lowest_rate_idx = 1;
        trc->sched_table_size = 2;
        trc->sched104 = rcLoRaSchedTbl;
        index = 0;
        break;

    default:
        trc->sched_tbl = rc11BSchedTbl;
        trc->sched = &rc11BSchedTbl[3];
        trc->highest_rate_idx = 0;
        trc->lowest_rate_idx = lr ? 5 : 3;
        trc->rate2sched_idx = rc11BRate2SchedIdx;
        trc->sched_table_size = 6;
        trc->sched104 = &rc11BSchedTbl[3];
        index = 0;
        break;
    }

    if (g_mesh_is_started && p2p)
        WIFI_LOGW(12, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(9),
                  "rcUpdatePhyMode: lowestRateIdx:%d, rateIdx:%d", trc->lowest_rate_idx, index);

    rcClearCurSched(trc);
    trc->ack_snr = TRC_SNR_UNKNOWN;
    trc->ack_snr_avg = TRC_SNR_UNKNOWN;
    trc->rx_rssi = TRC_SNR_UNKNOWN;
    trc->rssi = TRC_SNR_UNKNOWN;
    trc->sched108 = lr ? &rcLoRaSchedTbl[1] : trc->sched104;
}

void rcLowerSched(struct trc *trc, uint8_t steps)
{
    rcClearCurSched(trc);

    if (trc->sched->index + steps <= trc->lowest_rate_idx)
        trc->sched += steps;
    else
        trc->sched = &trc->sched_tbl[trc->lowest_rate_idx];

    trc->lower_time = WIFI_PWR_NOW_REG;
    trc_set_bf_report_rate(trc, trc->ack_snr_avg - ((read_hw_noisefloor() + 2) >> 2));
}

void rcUpSched(struct trc *trc)
{
    rcClearCurSched(trc);

    if (trc->sched->index > trc->highest_rate_idx) {
        trc->sched--;
        trc->sched->flags |= RC_SCHED_FLAG_BIT0;
        trc->up_time = WIFI_PWR_NOW_REG;
    }

    trc_set_bf_report_rate(trc, trc->ack_snr_avg - ((read_hw_noisefloor() + 2) >> 2));
}

void rcUpdateAckSnr(struct trc *trc, int8_t snr)
{
    int8_t avg;

    if (snr == TRC_SNR_UNKNOWN)
        return;

    if (trc->ack_snr == TRC_SNR_UNKNOWN)
        avg = 0;
    else
        avg = (trc->ack_snr + snr) >> 1;

    trc->ack_snr = snr;
    if (trc->ack_snr_avg != TRC_SNR_UNKNOWN)
        trc->ack_snr_avg = (trc->ack_snr_avg * 3 + avg) / 4;
    else
        trc->ack_snr_avg = avg;
}

void trc_set_per_pkt_rate(struct esf_buf *eb)
{
    eb->txinfo->flags |= 0x02000000;
}

void rcSetBarRate(struct esf_tx_info *txinfo, bool ofdm)
{
    struct rc_sched *sched;

    if (ofdm)
        sched = &BAROFDMSched;
    else
        sched = &rc11BSchedTbl[3];

    txinfo->sched = sched;
    txinfo->rate = sched->series[0].rate;
}

struct rc_sched *rc_get_default_sched(void)
{
    return &rc11BSchedTbl[3];
}

struct rc_sched *rc_get_G6M_sched(void)
{
    return &rc11GSchedTbl[7];
}

bool TRC_PER_IS_GOOD(struct trc *trc, uint32_t per)
{
    struct rc_sched *sched = trc->sched;
    uint8_t margin = rssi_margin(trc->ack_snr_avg, sched->series[0].rate);

    if (!sched->byte9)
        return 90 - margin < per;

    if (sched->byte9 <= 64)
        return 100 - margin < per;

    return 100 - margin < per && sched->byte9 + 2 - margin < per;
}

uint32_t TRC_AMPDU_PER_DOWN_THRESHOLD(struct trc *trc)
{
    uint8_t rate = trc->ampdu_rate;

    switch (rate) {
    case WIFI_PHY_RATE_MCS8_LGI:
    case WIFI_PHY_RATE_MCS9_LGI:
    case WIFI_PHY_RATE_MCS7_SGI:
    case WIFI_PHY_RATE_MCS8_SGI:
    case WIFI_PHY_RATE_MCS9_SGI:
        return 114 - rssi_margin(trc->ack_snr_avg, rate);
    case WIFI_PHY_RATE_MCS7_LGI:
        return 115 - rssi_margin(trc->ack_snr_avg, rate);
    case WIFI_PHY_RATE_MCS6_LGI:
        return 114 - rssi_margin(trc->ack_snr_avg, rate);
    case WIFI_PHY_RATE_MCS5_LGI:
        return 115 - rssi_margin(trc->ack_snr_avg, rate);
    case WIFI_PHY_RATE_MCS4_LGI:
        return 109 - rssi_margin(trc->ack_snr_avg, rate);
    case WIFI_PHY_RATE_MCS3_LGI:
        return 108 - rssi_margin(trc->ack_snr_avg, rate);
    case WIFI_PHY_RATE_MCS2_LGI:
        return 107 - rssi_margin(trc->ack_snr_avg, rate);
    case WIFI_PHY_RATE_MCS1_LGI:
        return 106 - rssi_margin(trc->ack_snr_avg, rate);
    case WIFI_PHY_RATE_MCS0_LGI:
        return 105 - rssi_margin(trc->ack_snr_avg, rate);
    case WIFI_PHY_RATE_MCS0_SGI:
    case WIFI_PHY_RATE_MCS1_SGI:
    case WIFI_PHY_RATE_MCS2_SGI:
    case WIFI_PHY_RATE_MCS3_SGI:
    case WIFI_PHY_RATE_MCS4_SGI:
    case WIFI_PHY_RATE_MCS5_SGI:
    case WIFI_PHY_RATE_MCS6_SGI:
        return 114;
    default:
        return 114;
    }
}

void rcAmpduLowerRate(struct trc *trc, uint8_t sched_idx, uint8_t tid)
{
    uint8_t max = trc_ctl.byte24;

    if (max == sched_idx) {
        if (TRC_AMPDU_PER_DOWN_THRESHOLD(trc) > trc->byte32 + 20) {
            trcAmpduSetState(trc, 3);
            trc->ampdu_state = 3;
            trc->sched = &trc->sched_tbl[(uint8_t)(max - 1)];
            rcClearCurSched(trc);
            uint8_t bitmap = trc->ampdu_tid_bitmap;

            if ((unsigned)bitmap >> tid & 1)
                trc_onAmpduOp(trc, 3, tid);

            return;
        }
    } else {
        trc->ampdu_sched_offset = 0;
        trc->ampdu_lower_time = WIFI_PWR_NOW_REG;
        trc->ampdu_rate = trc->sched_tbl[(uint8_t)(sched_idx + 1)].series[0].rate;
        rcSetTxAmpduLimit(trc, rx11NRate2AMPDULimit(trc->ampdu_rate));
    }

    rcClearCurAMPDUSched(trc);
}

uint32_t TRC_AMPDU_PER_UP_THRESHOLD(struct trc *trc)
{
    uint8_t rate = trc->ampdu_rate;

    switch (rate) {
    case WIFI_PHY_RATE_MCS8_LGI:
    case WIFI_PHY_RATE_MCS9_LGI:
    case WIFI_PHY_RATE_MCS7_SGI:
    case WIFI_PHY_RATE_MCS8_SGI:
    case WIFI_PHY_RATE_MCS9_SGI:
        return 121 - rssi_margin(trc->ack_snr_avg, rate);
    case WIFI_PHY_RATE_MCS7_LGI:
        return 121 - rssi_margin(trc->ack_snr_avg, rate);
    case WIFI_PHY_RATE_MCS6_LGI:
        return 121 - rssi_margin(trc->ack_snr_avg, rate);
    case WIFI_PHY_RATE_MCS5_LGI:
        return 121 - rssi_margin(trc->ack_snr_avg, rate);
    case WIFI_PHY_RATE_MCS4_LGI:
        return 121 - rssi_margin(trc->ack_snr_avg, rate);
    case WIFI_PHY_RATE_MCS3_LGI:
        return 116 - rssi_margin(trc->ack_snr_avg, rate);
    case WIFI_PHY_RATE_MCS2_LGI:
        return 111 - rssi_margin(trc->ack_snr_avg, rate);
    case WIFI_PHY_RATE_MCS1_LGI:
        return 111 - rssi_margin(trc->ack_snr_avg, rate);
    case WIFI_PHY_RATE_MCS0_LGI:
        return 111 - rssi_margin(trc->ack_snr_avg, rate);
    case WIFI_PHY_RATE_MCS0_SGI:
    case WIFI_PHY_RATE_MCS1_SGI:
    case WIFI_PHY_RATE_MCS2_SGI:
    case WIFI_PHY_RATE_MCS3_SGI:
    case WIFI_PHY_RATE_MCS4_SGI:
    case WIFI_PHY_RATE_MCS5_SGI:
    case WIFI_PHY_RATE_MCS6_SGI:
        return 121;
    default:
        return 121;
    }
}

WIFI_IRAM_SECTION(15) void rcUpdateTxDoneAmpdu2(struct trc *trc, struct esf_tx_info *txinfo, uint16_t len)
{
    uint16_t total = txinfo->byte7;
    uint16_t failed = txinfo->byte6;
    uint8_t tid = txinfo->tid;
    uint16_t units;
    uint16_t count;
    uint8_t sched_idx;
    uint8_t idx;
    uint8_t limit;
    uint8_t per;
    int ratio;
    uint32_t sum;
    uint8_t cur;
    uint32_t thr;
    uint32_t up;
    uint32_t now;
    uint32_t last;
    uint8_t old;
    uint8_t avg;

    if (!total || !trc->sched || trc->ampdu_state != 2 || (trc->half12 & TRC_FLAG_BIT2))
        return;

    units = (len + 2047) >> 11;
    if (txinfo->byte19 == 1) {
        count = units * txinfo->tries + total;
        if (!trc->scan_bit2)
            rcUpdateAckSnr(trc, txinfo->ack_rssi + wDevCtrl.byte46);
        if (count < failed)
            return;
    } else if (failed) {
        count = units * (txinfo->tries - 1) + total;
        if (count < failed)
            return;
    } else {
        count = units * txinfo->tries;
    }

    if (trc->word72 + failed >= 0x2000000) {
        trc->word72 >>= 1;
        trc->word68 >>= 1;
    }
    trc->word72 += failed;
    trc->word68 += count;

    sched_idx = trc->rate2sched_idx(trc->ampdu_rate);
    if (!failed) {
        trc->byte17 += count;
        trc->ampdu_sched_offset++;
        limit = 8;
        if (trc->byte142 == 7)
            limit = 10;
        if ((sched_idx + trc->ampdu_sched_offset > trc->rate2sched_idx(WIFI_PHY_RATE_MCS0_LGI)
             && sched_idx < trc_ctl.byte24)
            || trc->ampdu_sched_offset > limit) {
            rcAmpduLowerRate(trc, sched_idx, tid);
            return;
        }
        if (trc->byte17 > 64) {
            rcAmpduLowerRate(trc, sched_idx, tid);
            return;
        }
    } else if (trc->ampdu_sched_offset) {
        trc->ampdu_sched_offset = 0;
        return;
    }

    ratio = (failed << 7) / count;
    thr = TRC_AMPDU_PER_DOWN_THRESHOLD(trc);
    if (thr < ratio)
        trc->byte17 = 0;

    sum = trc->word68;
    now = WIFI_PWR_NOW_REG;
    last = trc->word80;
    if (!sum)
        return;
    if (sum < 500 && trc_calc_duration(now, last) < 100000)
        return;

    trc->word80 = now;
    trc->word92++;
    old = trc->byte32;
    per = (trc->word72 << 7) / sum;
    trc->byte31 = per;
    if (old) {
        cur = (old * 3 + per) >> 2;
        trc->byte32 = cur;
    } else {
        avg = (thr * 3 + 128) >> 2;
        trc->byte32 = avg;
        if (avg < per)
            trc->byte32 = (avg + per) >> 1;
    }

    if (old) {
        if (cur < thr && old < thr) {
            if (trc->byte41 && trc->word96 < 4000000)
                trc->word96 <<= 1;
            if (trc_calc_duration(now, trc->ampdu_lower_time) > 100000) {
                rcAmpduLowerRate(trc, sched_idx, tid);
                return;
            }
        } else {
            if (trc->byte41) {
                trc->byte41 = 0;
                trc->word96 = 500000;
            } else if (trc->highest_rate_idx != sched_idx) {
                up = TRC_AMPDU_PER_UP_THRESHOLD(trc);
                if (up < cur && up < old && trc_calc_duration(now, trc->word88) > trc->word96) {
                    idx = sched_idx - 1;
                    trc->word88 = WIFI_PWR_NOW_REG;
                    trc->ampdu_sched_offset = 0;
                    trc->ampdu_rate = trc->sched_tbl[idx].series[0].rate;
                    trc->byte41 = 1;
                    rcSetTxAmpduLimit(trc, rx11NRate2AMPDULimit(trc->ampdu_rate));
                    rcClearCurAMPDUSched(trc);
                    return;
                }
            }
        }
    }

    trc->word72 = 0;
    trc->word68 = 0;
    trc->word76 = 0;
}

void rcUpdateRate(struct trc *trc)
{
    uint32_t now = WIFI_PWR_NOW_REG;
    uint32_t tries = trc->tx_tries;
    uint32_t previous = trc->word60;
    uint8_t old;
    int avg;

    if (!tries || trc->tx_done_count < 100 || trc_calc_duration(now, previous) < 125000) {
        if (trc->ampdu_state != 2)
            return;

        uint32_t ampdu_time = trc->word80;

        if (trc_calc_duration(ampdu_time, previous) < 125000)
            return;

        uint8_t index = trc->sched->index;

        trc->word60 = ampdu_time;
        trc->word96 = 500000;
        rcClearCurSched(trc);
        trc->sched = &trc->sched_tbl[trc->rate2sched_idx(trc->ampdu_rate)];
        if (index < trc->sched->index)
            trc->lower_time = trc->word80;
        else if (index > trc->sched->index)
            trc->up_time = trc->word80;
    } else {
        uint32_t count = ++trc_ctl.word0;
        uint8_t per = (trc->tx_count << 7) / tries;
        struct rc_sched *sched;

        trc->word60 = now;
        sched = trc->sched;
        trc->byte29 = per;
        old = trc->byte30;
        if (old) {
            avg = (per + old) >> 1;
            trc->byte30 = avg;
        } else {
            int threshold = (sched->byte9 * 3 + 128) >> 2;

            trc->byte30 = threshold;
            if (trc->byte30 < per)
                trc->byte30 = (per + threshold) >> 1;
        }

        if (old) {
            uint32_t since_up = trc_calc_duration(now, trc->up_time);

            if (TRC_PER_IS_GOOD(trc, avg) && trc->word96 < since_up) {
                if (sched->series[0].rate == WIFI_PHY_RATE_1M_L && trc->byte135 == 1)
                    trc->byte135 = 0;
                rcUpSched(trc);
            } else if ((sched->flags & RC_SCHED_FLAG_BIT0) || !(count & 3)) {
                uint8_t flags = sched->flags;
                uint8_t rate = sched->series[0].rate;
                uint8_t margin = rssi_margin(trc->ack_snr_avg, rate) >> 1;

                if (avg < sched->byte9 - margin) {
                    if ((flags & RC_SCHED_FLAG_BIT0) && trc->word96 < 4000000)
                        trc->word96 <<= 1;
                    if (trc_calc_duration(now, trc->lower_time) > 125000 && since_up > 125000) {
                        if (rate == WIFI_PHY_RATE_1M_L || rate == WIFI_PHY_RATE_LORA_250K ||
                            rate == WIFI_PHY_RATE_LORA_500K)
                            trc->byte135 = 1;
                        rcLowerSched(trc, 1);
                    }
                } else {
                    if ((rate == WIFI_PHY_RATE_1M_L && trc->rssi < 11) || rate == WIFI_PHY_RATE_LORA_250K ||
                        rate == WIFI_PHY_RATE_LORA_500K)
                        trc->byte135 = 1;
                    if (flags & RC_SCHED_FLAG_BIT0) {
                        sched->flags = flags & ~RC_SCHED_FLAG_BIT0;
                        trc->word96 = 500000;
                    }
                }
            }
        }
    }

    rcClearCurStat(trc);
}

void rcGetAmpduSched(struct trc *trc, struct esf_tx_info *txinfo)
{
    uint8_t idx;

    wifi_assert(true, "trc.c", __FUNCTION__, 2253);
    txinfo->sched = trc->sched;
    if (trc->half12 & TRC_FLAG_BIT2) {
        txinfo->rate = trc->byte10;
        return;
    }
    if (trc->state_bit3)
        return;
    idx = trc->rate2sched_idx(trc->ampdu_rate) + trc->ampdu_sched_offset;
    if (idx > trc->rate2sched_idx(WIFI_PHY_RATE_MCS0_LGI))
        idx = trc->rate2sched_idx(WIFI_PHY_RATE_MCS0_LGI);
    txinfo->rate = trc->sched_tbl[idx].series[0].rate;
    rcSetTxAmpduLimit(trc, rx11NRate2AMPDULimit(txinfo->rate));
}

WIFI_IRAM_SECTION(16) void rcGetSched(struct trc *trc, struct esf_tx_info *txinfo)
{
    if (!trc)
        return;

    if ((txinfo->flags & 0x02000008) == 8) {
        txinfo->sched = trc->sched;
        if (trc->half12 & TRC_FLAG_FIX_RATE_BIT0) {
            txinfo->rate = trc->byte8;
            return;
        }
        if (txinfo->flags & PP_TXINFO_FLAG_BIT1) {
            txinfo->sched = trc->sched108;
        } else if (!(trc->half12 & TRC_FLAG_BIT7)) {
            rcUpdateRate(trc);
        }
    } else {
        txinfo->sched = trc->sched104;
        if (trc->half12 & TRC_FLAG_FIX_RATE_BIT1) {
            txinfo->rate = trc->byte9;
            return;
        }
        if (trc->half12 & TRC_FLAG_BIT7) {
            if (!txinfo->ifidx) {
                if (txinfo->word16_bit16) {
                    txinfo->sched = &rcLoRaSchedTbl[1];
                } else if (!txinfo->word16_bit17 || wl_is_ap_no_lr()) {
                    txinfo->sched = &rc11BSchedTbl[3];
                } else if (g_wifi_nvs->sta_lowrate) {
                    txinfo->sched = &rcLoRaSchedTbl[1];
                }
            } else if (g_wifi_nvs->ap_lowrate) {
                txinfo->sched = &rcLoRaSchedTbl[1];
            }
        } else if ((txinfo->flags & 0x00200800) && trc->byte134) {
            txinfo->sched = &BasicOFDMSched;
            if (trc->byte139)
                txinfo->sched = rcLoRaSchedTbl;
        }
    }

    txinfo->rate = txinfo->sched->series[0].rate;
    if (txinfo->rate < 8)
        txinfo->byte47 &= 0x87;
    else if (txinfo->rate < 16)
        txinfo->byte47 = (txinfo->byte47 & 0x87) | 8;
    else if (txinfo->rate >= WIFI_PHY_RATE_LORA_250K)
        txinfo->byte47 = (txinfo->byte47 & 0x87) | 0x50;
}

bool rcReachRetryLimit(struct esf_tx_info *txinfo)
{
    struct rc_sched *sched;
    uint8_t limit;

    if (!txinfo) {
        WIFI_LOGE(20, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(9), "desc is null");
        wifi_assert(false, "trc.c", __FUNCTION__, 2754);
    } else {
        if (txinfo->tries > 4 && (txinfo->flags & 0x08000000))
            return true;

        sched = txinfo->sched;
    }
    if (!sched) {
        WIFI_LOGE(21, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(9), "sched is null, if=%d tid=%d flags=%x", txinfo->ifidx,
                  txinfo->tid, txinfo->flags);
        wifi_assert(false, "trc.c", __FUNCTION__, 2765);
    }

    if (g_mesh_is_started) {
        limit = sched->max_tries > 11 ? 11 : sched->max_tries;
        return txinfo->tries >= limit;
    }

    return txinfo->tries >= sched->max_tries;
}

bool trc_NeedRTS(struct esf_buf *eb)
{
    uint8_t rate = eb->txinfo->rate;
    int len = eb->prefix_len + eb->payload_len;

    switch (rate) {
    case WIFI_PHY_RATE_1M_L:
        return len > 625;
    case WIFI_PHY_RATE_2M_L:
    case WIFI_PHY_RATE_2M_S:
        return len > 1000;
    case WIFI_PHY_RATE_5M_L:
    case WIFI_PHY_RATE_5M_S:
    case WIFI_PHY_RATE_6M:
    case WIFI_PHY_RATE_MCS0_LGI:
    case WIFI_PHY_RATE_MCS0_SGI:
        return len > 700;
    case WIFI_PHY_RATE_11M_L:
    case WIFI_PHY_RATE_11M_S:
    case WIFI_PHY_RATE_12M:
    case WIFI_PHY_RATE_MCS1_LGI:
    case WIFI_PHY_RATE_MCS1_SGI:
        return len > 1120;
    case WIFI_PHY_RATE_9M:
        return len > 1050;
    default:
        return len > lmacConfMib.rts_threshold;
    }
}

void trc_onDisconnect(struct trc *trc)
{
}

void trc_onScanStart(struct trc *trc)
{
    trc->scan = 1;
    trc->scan_bit2 = 1;
}

void trc_onScanDone(struct trc *trc)
{
    trc->scan = 0;
    trc->scan_bit2 = 0;
}

bool trc_isAmpduOn(struct trc *trc)
{
    return trc->state >> 7;
}

void trc_SetTxAmpduState(struct trc *trc, uint8_t state)
{
    trc->ampdu_state = state;
}

WIFI_IRAM_SECTION(23) bool trc_isTxAmpduOperational(struct trc *trc)
{
    return trc->ampdu_state == 2;
}

WIFI_IRAM_SECTION(24) bool trc_tid_isTxAmpduOperational(struct trc *trc, uint8_t tid)
{
    return trc->tid_ampdu_state[tid] == 2;
}

uint32_t rc_get_mask(void)
{
    return trc_ctl.mask;
}

void rc_disable_trc(uint8_t ifidx, const uint8_t *addr, uint8_t index)
{
    uint32_t *ifx_mask = &trc_ctl.ifx_mask[ifidx];

    if ((*ifx_mask >> index & 1) && !memcmp(g_per_conn_trc[index]->addr, addr, 6)) {
        *ifx_mask &= ~(1 << index);
        trc_ctl.mask &= ~(1 << index);
        return;
    }

    WIFI_LOGW(26, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(11), "rm mis");
}

void rc_disable_trc_by_interface(uint8_t ifidx)
{
    trc_ctl.mask ^= trc_ctl.ifx_mask[ifidx];
    trc_ctl.ifx_mask[ifidx] = 0;
}

struct trc *rc_get_sta_trc(uint8_t ifidx)
{
    uint32_t mask = trc_ctl.ifx_mask[ifidx];

    if (!mask)
        return NULL;

    if (mask & (mask - 1))
        return NULL;

    return g_per_conn_trc[__builtin_ctz(mask)];
}

WIFI_RX_IRAM_SECTION(27) struct trc *rc_get_trc(uint8_t ifidx, const uint8_t *addr)
{
    uint32_t mask = trc_ctl.ifx_mask[ifidx];

    while (mask) {
        int index = __builtin_ctz(mask);
        struct trc *trc = g_per_conn_trc[index];

        if (!memcmp(trc->addr, addr, 6))
            return trc;

        mask &= ~(1 << index);
    }

    return NULL;
}

struct trc *rc_get_trc_by_index(uint8_t ifidx, uint8_t index)
{
    if (ifidx == 0) {
        if (trc_ctl.mask >> index & 1)
            return g_per_conn_trc[index];

        return g_per_conn_trc[TRC_DEFAULT_INDEX(0)];
    }

    if (ifidx == 1) {
        if (index && (trc_ctl.mask >> index & 1))
            return g_per_conn_trc[index];

        return g_per_conn_trc[TRC_DEFAULT_INDEX(1)];
    }

    return NULL;
}

struct trc *rc_get_trc_default(uint8_t ifidx)
{
    if (ifidx == 0)
        return g_per_conn_trc[TRC_DEFAULT_INDEX(0)];

    if (ifidx == 1)
        return g_per_conn_trc[TRC_DEFAULT_INDEX(1)];

    return NULL;
}

int rc_only_sta_trc(void)
{
    uint32_t mask = trc_ctl.mask;

    if ((mask & (mask - 1)) || !mask)
        return -1;

    return !trc_ctl.ifx_mask[0];
}

int trc_init(uint32_t arg0)
{
    struct trc *sta;
    struct trc *ap;

    g_per_conn_trc[TRC_DEFAULT_INDEX(0)] = g_osi_funcs_p->_wifi_zalloc(sizeof(struct trc));
    g_per_conn_trc[TRC_DEFAULT_INDEX(1)] = g_osi_funcs_p->_wifi_zalloc(sizeof(struct trc));
    if (!g_per_conn_trc[TRC_DEFAULT_INDEX(0)] || !g_per_conn_trc[TRC_DEFAULT_INDEX(1)]) {
        WIFI_LOGE(28, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(9), "trc init fail, no mem");
        return 257;
    }

    sta = g_per_conn_trc[TRC_DEFAULT_INDEX(0)];
    sta->sched = &rc11BSchedTbl[3];
    sta->sched_tbl = rc11BSchedTbl;
    sta->sched104 = &rc11BSchedTbl[3];
    sta->sched108 = &rc11BSchedTbl[3];
    sta->sched112 = &rcP2P11GSchedTbl[7];
    sta->half12 = TRC_FLAG_BIT7;
    sta->byte40 = 0;
    sta->byte135 = 0;
    sta->ifidx = 0;

    ap = g_per_conn_trc[TRC_DEFAULT_INDEX(1)];
    ap->sched = &rc11BSchedTbl[3];
    ap->sched_tbl = rc11BSchedTbl;
    ap->sched104 = &rc11BSchedTbl[3];
    ap->sched108 = &rc11BSchedTbl[3];
    ap->sched112 = &rcP2P11GSchedTbl[7];
    ap->half12 = TRC_FLAG_BIT7;
    ap->byte40 = 0;
    ap->byte135 = 0;
    ap->ifidx = 1;

    return 0;
}

static inline void trc_set_default_sched(struct trc *trc, bool p2p)
{
    if (p2p) {
        trc->sched = &rcP2P11GSchedTbl[7];
        trc->sched104 = &rcP2P11GSchedTbl[7];
        trc->sched108 = &rcP2P11GSchedTbl[7];
        trc->sched_tbl = rcP2P11GSchedTbl;
        trc->half12 = TRC_FLAG_BIT6;
        trc->byte134 = 1;
    } else {
        trc->sched = &rc11BSchedTbl[3];
        trc->sched104 = &rc11BSchedTbl[3];
        trc->sched108 = &rc11BSchedTbl[3];
        trc->sched_tbl = rc11BSchedTbl;
        trc->half12 = TRC_FLAG_BIT7;
        trc->byte134 = 0;
    }
}

void trc_update_def_rate(uint8_t rate, wifi_interface_t ifidx, bool p2p)
{
    struct trc *sta = g_per_conn_trc[TRC_DEFAULT_INDEX(0)];
    struct trc *ap = g_per_conn_trc[TRC_DEFAULT_INDEX(1)];

    if (ifidx == 0)
        trc_set_default_sched(sta, p2p);
    else if (ifidx == 1)
        trc_set_default_sched(ap, p2p);
    else
        WIFI_LOGW(29, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(9), "invalid interface!");
}

int trc_update_ifx_phy_mode(uint8_t ifidx, uint8_t phymode)
{
    struct trc *trc;
    uint8_t p2p;
    int flags;

    if (ifidx == 0) {
        trc = g_per_conn_trc[TRC_DEFAULT_INDEX(0)];
        flags = g_ic.byte476;
        p2p = flags >> 4 & 1;
    } else if (ifidx == 1) {
        trc = g_per_conn_trc[TRC_DEFAULT_INDEX(1)];
        flags = g_ic.byte476;
        p2p = flags >> 5 & 1;
    } else {
        WIFI_LOGE(30, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(9), "update default trc: invalid ifx");
        return 258;
    }

    if (phymode == 6) {
        trc->sched = &rcLoRaSchedTbl[1];
        trc->sched_tbl = rcLoRaSchedTbl;
        trc->sched104 = rcLoRaSchedTbl;
        trc->sched108 = &rcLoRaSchedTbl[1];
    } else {
        struct rc_sched *sched = p2p ? &rcP2P11GSchedTbl[7] : &rc11BSchedTbl[3];

        trc->sched = sched;
        trc->sched_tbl = sched;
        trc->sched104 = sched;
        trc->sched108 = sched;
    }

    return 0;
}

int trc_deinit(void)
{
    for (int i = 0; i < TRC_CONN_NUM; i++) {
        if (g_per_conn_trc[i]) {
            g_osi_funcs_p->_free(g_per_conn_trc[i]);
            g_per_conn_trc[i] = NULL;
        }
    }

    return 0;
}

int rc_set_per_conn_fix_rate(uint8_t index)
{
    struct trc *trc;
    uint8_t ifidx;

    if (index >= TRC_CONN_NUM)
        return 258;

    trc = g_per_conn_trc[index];
    if (!trc)
        return 258;

    ifidx = index != TRC_DEFAULT_INDEX(0) && index != 0;
    if (s_fix_rate_mask >> ifidx & 1) {
        trc->byte8 = s_fix_rate[ifidx];
        trc->byte9 = s_fix_rate[ifidx];
        trc->half12 |= TRC_FLAG_FIX_RATE;
    } else {
        trc->half12 &= ~TRC_FLAG_FIX_RATE;
    }

    return 0;
}

struct trc *rc_enable_trc(uint8_t ifidx, const uint8_t *addr, uint8_t index, uint8_t arg3)
{
    struct trc *trc = g_per_conn_trc[index];

    if (!trc) {
        trc = g_per_conn_trc[index] = g_osi_funcs_p->_wifi_zalloc(sizeof(struct trc));
        if (!trc) {
            WIFI_LOGE(25, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(9), "rc_enable_trc fail, no mem");
            return NULL;
        }
    } else {
        if (trc_ctl.mask >> index & 1) {
            if (!(trc_ctl.ifx_mask[ifidx] >> index & 1) || memcmp(trc->addr, addr, 6))
                return NULL;
        }

        memset(trc, 0, sizeof(struct trc));
    }

    trc_ctl.mask |= 1 << index;
    trc_ctl.ifx_mask[ifidx] |= 1 << index;
    trc->index = index;
    trc->ifidx = ifidx;
    trc->byte39 = arg3;
    trc->byte40 = 0;
    memcpy(trc->addr, addr, 6);
    rc_set_per_conn_fix_rate(index);

    return trc;
}

int rc_get_fix_rate(wifi_interface_t ifidx, uint8_t *enable, uint32_t *rate)
{
    *rate = s_fix_rate[ifidx];
    *enable = s_fix_rate_mask >> ifidx & 1;

    return 0;
}

int rc_set_fix_rate(uint32_t ifidx, bool enable, uint32_t rate)
{
    if (enable)
        s_fix_rate_mask |= 1 << ifidx;
    else
        s_fix_rate_mask &= ~(1 << ifidx);

    s_fix_rate[ifidx] = rate;

    if (ifidx == 0) {
        rc_set_per_conn_fix_rate(ifidx);
        rc_set_per_conn_fix_rate(TRC_DEFAULT_INDEX(0));
    } else if (ifidx == 1) {
        for (uint8_t index = 1; index < TRC_DEFAULT_INDEX(0); index++)
            rc_set_per_conn_fix_rate(index);

        rc_set_per_conn_fix_rate(TRC_DEFAULT_INDEX(1));
    }

    return 0;
}

uint32_t trc_get_espnow_rate(uint8_t ifidx)
{
    return g_espnow_rate[ifidx];
}

uint32_t trc_get_80211_tx_rate(uint8_t ifidx)
{
    return g_80211_tx_rate[ifidx];
}

void trc_get_80211_tx_rate_config(uint8_t ifidx, wifi_tx_rate_config_t *config)
{
    memcpy(config, &g_80211_tx_rate_config[ifidx], sizeof(*config));
}

void trc_set_80211_tx_rate(uint8_t ifidx, uint32_t rate)
{
    g_80211_tx_rate[ifidx] = rate;
}

void trc_set_80211_tx_rate_config(uint8_t ifidx, const wifi_tx_rate_config_t *config)
{
    memcpy(&g_80211_tx_rate_config[ifidx], config, sizeof(*config));
}

WIFI_IRAM_SECTION(13) void rcUpdateTxDone(struct trc *trc, struct esf_tx_info *txinfo)
{
    uint8_t tries;

    if (!trc)
        return;
    if (trc->half12 & TRC_FLAG_BIT7)
        return;
    if (txinfo->sched != trc->sched)
        return;
    if (trc->half12 & TRC_FLAG_BIT2)
        return;
    trc->tx_done_count++;
    if (txinfo->byte19 == 1) {
        if (!trc->scan_bit2)
            rcUpdateAckSnr(trc, txinfo->ack_rssi + wDevCtrl.byte46);
        rcTxUpdatePer(trc, txinfo->tries);
    } else if (txinfo->byte19 == 2 || txinfo->byte19 == 3) {
        tries = trc->sched->max_tries;
        if (g_mesh_is_started)
            rcTxUpdatePer(trc, tries > 11 ? 11 : tries);
        else
            rcTxUpdatePer(trc, tries);
    }
}

WIFI_IRAM_SECTION(17) void rcGetDCMMaxRate(struct esf_tx_info *txinfo)
{
    if (!txinfo->is_qosnull)
        return;
    switch (txinfo->bits0) {
    default:
        txinfo->he_dcm.dcm = 0;
        return;
    case 1:
        txinfo->he_dcm.dcm = 1;
        txinfo->rate = WIFI_PHY_RATE_MCS0_LGI;
        break;
    case 2:
        txinfo->he_dcm.dcm = 1;
        txinfo->rate = WIFI_PHY_RATE_MCS1_LGI;
        break;
    case 3:
        txinfo->he_dcm.dcm = 1;
        txinfo->rate = WIFI_PHY_RATE_MCS3_LGI;
        break;
    }
}

WIFI_IRAM_SECTION(18) void rcGetSMPDURate(struct esf_tx_info *txinfo)
{
    if ((int32_t)txinfo->flags >= 0 || (txinfo->flags & 0x40004000) != 0x40000000)
        return;
    if (txinfo->bit16)
        return;
    rcGetDCMMaxRate(txinfo);
    if (txinfo->dcm && txinfo->rate > WIFI_PHY_RATE_MCS0_LGI)
        txinfo->rate = WIFI_PHY_RATE_MCS1_LGI;
    uint8_t rate = txinfo->rate;
    uint8_t control = txinfo->byte47;

    if (rate >= WIFI_PHY_RATE_MCS0_LGI) {
        txinfo->gi_ltf = 3;
        if (rate >= WIFI_PHY_RATE_MCS0_SGI) {
            if (rate > WIFI_PHY_RATE_MCS2_SGI)
                return;
        } else if (rate > WIFI_PHY_RATE_MCS2_LGI) {
            return;
        }
        txinfo->tx_format = ((txinfo->byte47 & 4) != 0) + 6;
    } else if (rate > 7) {
        txinfo->byte47 = ((int8_t)control & ~0x78) | 8;
    } else {
        txinfo->byte47 = (int8_t)control & ~0x78;
    }
}

WIFI_EXTRA_IRAM_SECTION(19) void rcGetRate(struct trc *trc, struct esf_tx_info *txinfo)
{
    uint8_t limit = txinfo->tries;
    struct rc_sched *sched;
    uint8_t tries = 0;

    if (limit < txinfo->byte6)
        limit = txinfo->byte6;

    if ((txinfo->flags & (PP_TXINFO_FLAG_AMPDU | PP_TXINFO_FLAG_BIT30)) == PP_TXINFO_FLAG_AMPDU)
        return;

    if (!trc)
        return;

    if (trc->half12 & TRC_FLAG_FIX_RATE) {
        if (txinfo->flags & 0x8)
            txinfo->rate = trc->byte8;
        else
            txinfo->rate = trc->byte9;

        return;
    }

    sched = txinfo->sched;
    wifi_assert(sched != NULL, "trc.c", __FUNCTION__, 2400);

    for (int i = 0; i < RC_SCHED_SERIES_NUM; i++) {
        tries += sched->series[i].tries;
        if (tries > limit) {
            txinfo->rate = sched->series[i].rate;
            rcGetSMPDURate(txinfo);
            if (txinfo->bit16 && (uint8_t)(txinfo->rate - WIFI_PHY_RATE_MCS0_LGI) > 19)
                txinfo->rate = WIFI_PHY_RATE_MCS0_LGI;

            return;
        }
    }
}

uint8_t rssi_margin(uint8_t snr, uint8_t rate)
{
    uint8_t margin = 0;

    switch (rate) {
    case WIFI_PHY_RATE_MCS9_LGI:
    case WIFI_PHY_RATE_MCS9_SGI:
        if (snr > 41 && snr != TRC_SNR_UNKNOWN)
            margin = ((snr - 41) >> 1) * 3;
        break;
    case WIFI_PHY_RATE_MCS8_LGI:
    case WIFI_PHY_RATE_MCS8_SGI:
        if (snr > 36 && snr != TRC_SNR_UNKNOWN)
            margin = ((snr - 36) >> 1) * 3;
        break;
    case WIFI_PHY_RATE_MCS7_LGI:
    case WIFI_PHY_RATE_MCS7_SGI:
        if (snr > 33 && snr != TRC_SNR_UNKNOWN)
            margin = ((snr - 33) >> 1) * 3;
        break;
    case WIFI_PHY_RATE_54M:
    case WIFI_PHY_RATE_MCS6_LGI:
    case WIFI_PHY_RATE_MCS6_SGI:
        if (snr > 29 && snr != TRC_SNR_UNKNOWN)
            margin = ((snr - 29) >> 1) * 3;
        break;
    case WIFI_PHY_RATE_48M:
    case WIFI_PHY_RATE_MCS5_LGI:
    case WIFI_PHY_RATE_MCS5_SGI:
        if (snr > 26 && snr != TRC_SNR_UNKNOWN)
            margin = ((snr - 26) >> 1) * 3;
        break;
    case WIFI_PHY_RATE_36M:
    case WIFI_PHY_RATE_MCS4_LGI:
    case WIFI_PHY_RATE_MCS4_SGI:
        if (snr > 21 && snr != TRC_SNR_UNKNOWN)
            margin = ((snr - 21) >> 1) * 3;
        break;
    case WIFI_PHY_RATE_24M:
    case WIFI_PHY_RATE_MCS3_LGI:
    case WIFI_PHY_RATE_MCS3_SGI:
        if (snr > 16 && snr != TRC_SNR_UNKNOWN)
            margin = ((snr - 16) >> 1) * 3;
        break;
    case WIFI_PHY_RATE_18M:
    case WIFI_PHY_RATE_MCS2_LGI:
    case WIFI_PHY_RATE_MCS2_SGI:
        if (snr > 13 && snr != TRC_SNR_UNKNOWN)
            margin = ((snr - 13) >> 1) * 3;
        break;
    case WIFI_PHY_RATE_12M:
    case WIFI_PHY_RATE_MCS1_LGI:
    case WIFI_PHY_RATE_MCS1_SGI:
        if (snr > 11 && snr != TRC_SNR_UNKNOWN)
            margin = ((snr - 11) >> 1) * 3;
        break;
    case WIFI_PHY_RATE_6M:
    case WIFI_PHY_RATE_MCS0_LGI:
    case WIFI_PHY_RATE_MCS0_SGI:
        if (snr > 8 && snr != TRC_SNR_UNKNOWN)
            margin = ((snr - 8) >> 1) * 3;
        break;
    case WIFI_PHY_RATE_9M:
        if (snr > 9 && snr != TRC_SNR_UNKNOWN)
            margin = ((snr - 9) >> 1) * 3;
        break;
    case WIFI_PHY_RATE_11M_L:
    case WIFI_PHY_RATE_11M_S:
        if (snr > 14 && snr != TRC_SNR_UNKNOWN)
            margin = ((snr - 14) >> 1) * 3;
        break;
    case WIFI_PHY_RATE_5M_L:
    case WIFI_PHY_RATE_5M_S:
        if (snr > 11 && snr != TRC_SNR_UNKNOWN)
            margin = ((snr - 11) >> 1) * 3;
        break;
    case WIFI_PHY_RATE_2M_L:
    case WIFI_PHY_RATE_2M_S:
        if (snr > 10 && snr != TRC_SNR_UNKNOWN)
            margin = ((snr - 10) >> 1) * 3;
        break;
    case WIFI_PHY_RATE_1M_L:
        if (snr > 10 && snr != TRC_SNR_UNKNOWN)
            margin = ((snr - 10) >> 1) * 3;
        break;
    }

    if (margin > 32)
        margin = 32;

    return margin;
}

void rcTxUpdatePer(struct trc *trc, uint8_t tries)
{
    uint8_t weight = trc->sched->series[0].tries;

    if (tries <= weight)
        weight = tries + 1;
    else
        weight += 2;
    if (trc->tx_count + 1 >= 0x02000000) {
        trc->tx_tries >>= 1;
        trc->tx_count >>= 1;
    }
    trc->tx_count++;
    trc->tx_tries += weight;
    if (tries > 7) {
        trc->byte7 += 2;
    } else if (tries > 4) {
        trc->byte7++;
    } else if (tries <= 2) {
        trc->byte7 = 0;
        return;
    }
    if (trc->byte7 > 6)
        rcLowerSched(trc, 1);
}

WIFI_RX_IRAM_SECTION(14) void rcUpdateRxDone(struct trc *trc, struct wdev_rx_ctrl *rxctrl)
{
    int8_t sample;
    int8_t average;
    int8_t initial;

    if (trc->half12 & TRC_FLAG_BIT7)
        return;
    if (trc->scan)
        return;
    sample = rxctrl->rssi + wDevCtrl.byte46;
    if (trc->rx_rssi == TRC_SNR_UNKNOWN) {
        average = 0;
        initial = sample;
    } else {
        average = (trc->rx_rssi + sample) >> 1;
        initial = average;
    }
    trc->rx_rssi = sample;
    if (trc->rssi != TRC_SNR_UNKNOWN)
        trc->rssi = (trc->rssi * 3 + average) / 4;
    else
        trc->rssi = initial;
}

void trc_onAmpduOp(struct trc *trc, uint8_t op, uint8_t tid)
{
    if (trc->byte134 <= 1)
        return;

    if (op == 2) {
        trc->ampdu_on = 1;
        trc->ampdu_tid_bitmap |= BIT(tid);
        if (trc->ampdu_state == 2 || trc->ampdu_state == 4) {
            trc->tid_ampdu_state[tid] = op;
            trc->ampdu_state = op;
            trc->byte40 |= BIT(tid);
        }

        if (trc->byte28 <= 8 && !(trc->ack_snr_avg > 8 && trc->ack_snr_avg < TRC_SNR_UNKNOWN)) {
            trcAmpduSetState(trc, 3);
            trc->ampdu_state = 3;
            trc->byte28 = 33;
        } else {
            trc->byte28 = 33;
            return;
        }
    } else if (op != 1) {
        if (op != 3)
            return;
    } else {
        trc->ampdu_tid_bitmap &= ~(op << tid);
    }

    trc->tid_ampdu_state[tid] = 1;
    if (trc->ampdu_state == 3 || trc->ampdu_state == 4)
        trc->ampdu_state = 1;
}

WIFI_EXTRA_IRAM_SECTION(22) void trc_onPPTxDone(struct trc *trc, struct esf_buf *eb)
{
    uint8_t max;

    if (!trc)
        return;
    if (trc->half12 & (TRC_FLAG_FIX_RATE_BIT0 | TRC_FLAG_BIT7))
        return;
    if (!trc->ampdu_on)
        return;
    if (trc->tid_ampdu_state[eb->txinfo->tid] != 1)
        return;
    max = trc_ctl.byte25;
    if (trc->sched->index >= max - 1)
        return;
    trc->ampdu_rate = trc->sched_tbl[(uint8_t)(max - 2)].series[0].rate;
    trcAmpduSetState(trc, 4);
    trc->ampdu_state = 4;
    rcClearCurAMPDUSched(trc);
    for (uint8_t tid = 0; tid < TRC_TID_NUM; tid++) {
        uint8_t bitmap = trc->ampdu_tid_bitmap;

        if ((unsigned)bitmap >> tid & 1)
            trc_onAmpduOp(trc, 2, tid);
    }
}
