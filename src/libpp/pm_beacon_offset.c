#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "esp_wifi.h"

#include "pm_beacon_offset.h"
#include "pm_types.h"
#include "pp_api.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"
#include "wifi_osi.h"
#include "wifi_pwr_reg.h"

#define PM_LOG_SUBMODULE WIFI_LOG_SUBMODULE(12)

#define PM_TIMER_BEACON_OFFSET_RESAMPLE 13

struct pm_beacon_offset_params {
    float expect;
    float success_rate;
    float average;
    float ratio;
    uint8_t start;
    uint8_t length;
    uint16_t count;
    float float20;
    float float24;
    float float28;
};

/* The sampling state of the beacon offset module. */
struct pm_beacon_offset {
    uint16_t sampling;
    void *samples;
    uint32_t total_count;
    uint32_t loss_count;
    ETSTimer resample_timer;
    uint32_t flags;
    struct pm_beacon_offset_params params;
    uint8_t byte72;
    bool byte73;
};

void pp_timer_process(uint32_t event, void *arg);
int wifi_event_post(int32_t event_id, void *event_data, size_t event_data_size);
void pm_on_sample_beacon(void);
static void pm_beacon_offset_resample_timeout(void *arg);
void pm_beacon_offset_check(uint64_t *tsf, uint32_t now);
void pm_beacon_offset_get_average(uint8_t arg0, uint8_t arg1, uint16_t *arg2, float *arg3);
void pm_beacon_offset_get_expect(uint8_t arg0, uint8_t arg1, float arg2, float arg3, void *params);
void pm_beacon_offset_get_params(uint32_t arg);
void pm_beacon_offset_configure(const wifi_beacon_offset_config_t *config);
void pm_beacon_offset_set_rx_beacon_standard(uint8_t standard);

struct pm_beacon_offset s_pm_beacon_offset;
wifi_beacon_offset_config_t s_pm_beacon_offset_config;
DRAM_SECTION(19) struct pm_beacon_offset_funcs *ptr_beacon_offset_funcs;

WIFI_SLP_IRAM_SECTION(2) void pm_beacon_offset_get_average(uint8_t start, uint8_t end, uint16_t *count,
                                                        float *average)
{
    float duration = (float)g_pm.beacon_duration / 1000.0f;
    float interval = (float)(g_pm.beacon_interval >> 10) * 1.024;
    float sum = 0;
    uint16_t *samples = s_pm_beacon_offset.samples;

    for (uint8_t i = start; i < end; i++) {
        int n = samples[i];

        if (n) {
            float offset;

            *count += n;
            offset = (i + 0.5) * 1.024 + duration;
            if (interval < offset)
                offset = interval;
            sum += n * offset;
        }
    }

    if (*count)
        *average = sum / *count - start * 1.024;
}

WIFI_SLP_IRAM_SECTION(3) void pm_beacon_offset_get_expect(uint8_t start, uint8_t end, float arg2, float ratio,
                                                      void *arg)
{
    struct pm_beacon_offset_params *params = arg;
    float interval = params->float20;
    uint16_t count = 0;
    float average = 0;
    float result = 0;

    pm_beacon_offset_get_average(start, end, &count, &average);
    if (count) {
        uint32_t sample_period = s_pm_beacon_offset_config.sample_period;
        float success_rate = (float)count / sample_period * ratio;
        uint8_t length = end - start;
        float expect = average;

        if (success_rate < 1.0f) {
            float duration = (float)g_pm.beacon_duration / 1000.0f + (float)(uint32_t)length * 1.024;
            float remaining = (interval - start) * 1.024;
            float miss = 1.0f;

            if (duration > remaining)
                duration = remaining;
            for (int i = 0; i < g_pm_cfg.beacon_loss_threshold; i++)
                miss *= 1.0f - success_rate;
            expect = (params->float24 - average) * miss + (average - duration) +
                     (1.0f - (1.0f - success_rate) * miss) * duration / success_rate;
        }

        params->expect = expect;
        params->success_rate = success_rate;
        params->average = average;
        params->start = start;
        params->length = length;
        params->count = count;
        result = expect / success_rate;
    }

    params->float28 = result;
}

WIFI_SLP_IRAM_SECTION(11) bool pm_beacon_offset_is_sampling(void)
{
    return s_pm_beacon_offset.sampling != 0;
}

WIFI_SLP_IRAM_SECTION(12) bool pm_beacon_offset_is_enabled(void)
{
    return s_pm_beacon_offset_config.sample_period != 0;
}

float pm_beacon_offset_get_rx_beacon_success_rate(void)
{
    uint32_t total = s_pm_beacon_offset.total_count;

    return (float)(total - s_pm_beacon_offset.loss_count) / (float)total;
}

void pm_beacon_offset_add_total_counter(void)
{
    s_pm_beacon_offset.total_count++;
}

void pm_beacon_offset_add_loss_counter(void)
{
    s_pm_beacon_offset.loss_count++;
}

void empty_func_p_void_r_void(void)
{
}

void empty_func_p_u32_r_void(uint32_t arg)
{
}

bool empty_func_p_void_r_bool(void)
{
    return false;
}

void empty_func_p_pconfg_r_void(const wifi_beacon_offset_config_t *config)
{
}

void empty_func_p_u8_r_void(uint8_t arg)
{
}

float empty_func_p_void_r_float(void)
{
    return 0;
}

void empty_func_p_ptsf_u32_r_void(uint64_t *tsf, uint32_t now)
{
}

void empty_func_p_u8_u8_pu16_pfloat_r_void(uint8_t arg0, uint8_t arg1, uint16_t *arg2, float *arg3)
{
}

void empty_func_p_u8_u8_float_float_pparams_r_void(uint8_t arg0, uint8_t arg1, float arg2, float arg3, void *params)
{
}

WIFI_SLP_IRAM_SECTION(4) void pm_beacon_offset_get_params(uint32_t total)
{
    float average = 0;
    uint32_t slots = g_pm.beacon_interval >> 10;
    uint8_t num = slots;
    uint16_t count = 0;
    struct pm_beacon_offset_params params;
    struct pm_beacon_offset_params best;
    float ratio;
    bool found = false;

    pm_beacon_offset_get_average(0, num, &count, &average);
    if (count != s_pm_beacon_offset_config.sample_period || total < s_pm_beacon_offset_config.sample_period) {
        WIFI_LOGE(5, WIFI_LOG_MODULE_6, PM_LOG_SUBMODULE, "calculate count error, %u, %u, %u",
                  s_pm_beacon_offset_config.sample_period, count, total);
        return;
    }

    memset(&params, 0, sizeof(params));
    ratio = (float)s_pm_beacon_offset_config.sample_period / (float)total;
    params.float20 = slots * 1.024;
    params.float24 = (average - params.float20) + params.float20 / ratio;
    memcpy(&best, &params, sizeof(best));

    uint8_t start = num - 1;

    do {
        for (uint8_t len = 0; len < num - start; len++) {
            if ((num - len - start) << 10 >= 0x10000)
                continue;

            pm_beacon_offset_get_expect(start, num - len, average, ratio, &params);
            if (params.float28 != 0 && (params.float28 <= best.float28 || best.float28 == 0)) {
                memcpy(&best, &params, sizeof(best));
                found = true;
            }
        }
    } while (start--);

    if (found) {
        uint32_t timeout;
        uint8_t success;

        g_pm.beacon_offset = best.start << 10;
        timeout = g_pm.word44 + g_pm.beacon_duration + 1024 + (best.length << 10);
        if (timeout > UINT16_MAX)
            timeout = UINT16_MAX;
        g_pm.beacon_miss_timeout = timeout;
        s_pm_beacon_offset.byte73 = true;
        success = best.success_rate * 100.0f;
        if (success < s_pm_beacon_offset_config.standard) {
            g_pm.byte1128 = true;
            if (s_pm_beacon_offset_config.resample_period && g_pm_cfg.beacon_drop == WIFI_BEACON_DROP_AUTO)
                g_osi_funcs_p->_timer_arm(&s_pm_beacon_offset.resample_timer,
                                          s_pm_beacon_offset_config.resample_period * 3600000, false);
        }
    } else {
        s_pm_beacon_offset.byte73 = false;
    }

    s_pm_beacon_offset.flags |= 2;
    memcpy(&s_pm_beacon_offset.params, &best, sizeof(best));
    s_pm_beacon_offset.params.ratio = ratio;
}

WIFI_SLP_IRAM_SECTION(9) void pm_beacon_offset_sample(uint32_t offset)
{
    static uint32_t prev_last_tbtt_time;
    static uint32_t total_tbtt_count;
    uint16_t *samples;

    if (!s_pm_beacon_offset.sampling)
        return;
    if (!g_pm.last_tbtt_time || g_pm.last_tbtt_time == prev_last_tbtt_time)
        return;

    prev_last_tbtt_time = g_pm.last_tbtt_time;
    s_pm_beacon_offset.flags |= 1;
    total_tbtt_count += (WIFI_PWR_NOW_REG - (uint32_t)g_pm.last_tbtt_time) / g_pm.beacon_interval + 1;

    samples = s_pm_beacon_offset.samples;
    samples[offset >> 10]++;
    if (--s_pm_beacon_offset.sampling == 0) {
        pm_beacon_offset_get_params(total_tbtt_count);
        total_tbtt_count = 0;
        g_osi_funcs_p->_free(s_pm_beacon_offset.samples);
        s_pm_beacon_offset.samples = NULL;
    }
}

void pm_beacon_offset_configure(const wifi_beacon_offset_config_t *config)
{
    s_pm_beacon_offset_config.sample_period = config->sample_period;
    if (s_pm_beacon_offset_config.sample_period) {
        s_pm_beacon_offset_config.resample_period = config->resample_period;
        s_pm_beacon_offset_config.standard = config->standard;
        s_pm_beacon_offset_config.difference = config->difference;
        WIFI_LOGI(13, WIFI_LOG_MODULE_6, PM_LOG_SUBMODULE,
                  "beacon offset period: %lu, resample period: %u, standard: %.2f, difference: %.2f",
                  s_pm_beacon_offset_config.sample_period, s_pm_beacon_offset_config.resample_period,
                  (float)(uint32_t)s_pm_beacon_offset_config.standard / 100.0f,
                  (float)(uint32_t)s_pm_beacon_offset_config.difference / 100.0f);
    }
}

void pm_beacon_offset_set_rx_beacon_standard(uint8_t standard)
{
    WIFI_LOGI(14, WIFI_LOG_MODULE_6, PM_LOG_SUBMODULE, "std change: %.2f -> %.2f",
              (float)(uint32_t)s_pm_beacon_offset_config.standard / 100.0f, (float)(uint32_t)standard / 100.0f);
    s_pm_beacon_offset_config.standard = standard;
}

WIFI_SLP_RX_IRAM_SECTION(10) void pm_beacon_offset_reset(void)
{
    s_pm_beacon_offset.sampling = 0;
    g_pm.beacon_offset = 0;
    g_pm.beacon_miss_timeout = g_pm_cfg.beacon_loss_timeout * 1024;

    if (s_pm_beacon_offset.samples) {
        g_osi_funcs_p->_free(s_pm_beacon_offset.samples);
        s_pm_beacon_offset.samples = NULL;
    }

    s_pm_beacon_offset.total_count = 0;
    s_pm_beacon_offset.loss_count = 0;
    memset(&s_pm_beacon_offset.params, 0, sizeof(s_pm_beacon_offset.params));
    s_pm_beacon_offset.byte72 = 0;
    s_pm_beacon_offset.byte73 = false;
    g_pm.byte1128 = false;
}

void pm_beacon_offset_init(void)
{
    pm_beacon_offset_reset();
    g_osi_funcs_p->_timer_setfn(&s_pm_beacon_offset.resample_timer, pm_beacon_offset_resample_timeout, NULL);
}

void pm_beacon_offset_deinit(void)
{
    g_osi_funcs_p->_timer_disarm(&s_pm_beacon_offset.resample_timer);
    g_osi_funcs_p->_timer_done(&s_pm_beacon_offset.resample_timer);
    pm_beacon_offset_reset();
}

WIFI_SLP_RX_IRAM_SECTION(6) void pm_beacon_offset_sample_start(void)
{
    uint32_t count;
    size_t len;

    if (s_pm_beacon_offset.sampling || !s_pm_beacon_offset_config.sample_period)
        return;

    pm_beacon_offset_reset();
    count = g_pm.beacon_interval >> 10;
    if (count > 255) {
        WIFI_LOGI(7, WIFI_LOG_MODULE_6, PM_LOG_SUBMODULE, "bcn sample terminated due to too large beacon interval");
        return;
    }

    len = count * sizeof(uint16_t);
    s_pm_beacon_offset.samples = g_osi_funcs_p->_malloc(len);
    if (!s_pm_beacon_offset.samples) {
        WIFI_LOGE(8, WIFI_LOG_MODULE_6, PM_LOG_SUBMODULE, "m f bcn sample");
        return;
    }

    memset(s_pm_beacon_offset.samples, 0, len);
    s_pm_beacon_offset.sampling = s_pm_beacon_offset_config.sample_period;
    g_osi_funcs_p->_timer_disarm(&s_pm_beacon_offset.resample_timer);
}

void pm_beacon_offset_resample_timeout_process(void *arg)
{
    pm_on_sample_beacon();
}

void pm_beacon_offset_check(uint64_t *tsf, uint32_t now)
{
    if (!s_pm_beacon_offset_config.sample_period)
        return;

    if (s_pm_beacon_offset.byte73 &&
        s_pm_beacon_offset.total_count >=
            g_pm.beacon_monitor.loss_threshold * s_pm_beacon_offset_config.sample_period) {
        wifi_event_sta_beacon_offset_unstable_t event;
        float rate = pm_beacon_offset_get_rx_beacon_success_rate();
        float expected = s_pm_beacon_offset.params.success_rate;

        if (!(expected * 0.5f < rate)) {
unstable:
            s_pm_beacon_offset.byte72 = 0;
            event.beacon_success_rate = rate;
            wifi_event_post(WIFI_EVENT_STA_BEACON_OFFSET_UNSTABLE, &event, sizeof(event));
        } else if (!(expected - (float)(uint32_t)s_pm_beacon_offset_config.difference / 100.0f < rate)) {
            if (s_pm_beacon_offset.byte72)
                goto unstable;

            WIFI_LOGD(15, WIFI_LOG_MODULE_6, PM_LOG_SUBMODULE, "first beacon unstable period: %.4f", rate);
            s_pm_beacon_offset.byte72 = 1;
        } else {
            s_pm_beacon_offset.byte72 = 0;
        }

        s_pm_beacon_offset.loss_count = 0;
        s_pm_beacon_offset.total_count = 0;
    }

    if (s_pm_beacon_offset.flags & 1)
        WIFI_LOGD(16, WIFI_LOG_MODULE_6, PM_LOG_SUBMODULE, "%llu:%lu", tsf ? *tsf : 0, now - g_pm.last_tbtt_time);

    if (s_pm_beacon_offset.flags & 2) {
        WIFI_LOGI(17, WIFI_LOG_MODULE_6, PM_LOG_SUBMODULE,
                  "[calculation %s] offset: %lu, timeout: %lu, x: %.4f, p: %.4f, bl: %lu",
                  s_pm_beacon_offset.byte73 ? "finished" : "failed", g_pm.beacon_offset, g_pm.beacon_miss_timeout,
                  s_pm_beacon_offset.params.ratio, s_pm_beacon_offset.params.success_rate, g_pm.beacon_duration);
        WIFI_LOGD(18, WIFI_LOG_MODULE_6, PM_LOG_SUBMODULE, "e: %.4f, edp: %.4f, a: %.4f, s: %u, d: %u, c: %u\n",
                  s_pm_beacon_offset.params.expect, s_pm_beacon_offset.params.float28,
                  s_pm_beacon_offset.params.average, s_pm_beacon_offset.params.start,
                  s_pm_beacon_offset.params.length, s_pm_beacon_offset.params.count);
    }

    s_pm_beacon_offset.flags = 0;
}

static void pm_beacon_offset_resample_timeout(void *arg)
{
    pp_timer_process(PM_TIMER_BEACON_OFFSET_RESAMPLE, NULL);
}

void empty_func_p_pvoid_r_void(void *arg)
{
}

__attribute__((weak)) void pm_beacon_offset_funcs_init(void)
{
    ptr_beacon_offset_funcs->sample_start = pm_beacon_offset_sample_start;
    ptr_beacon_offset_funcs->sample = pm_beacon_offset_sample;
    ptr_beacon_offset_funcs->reset = pm_beacon_offset_reset;
    ptr_beacon_offset_funcs->is_sampling = pm_beacon_offset_is_sampling;
    ptr_beacon_offset_funcs->is_enabled = pm_beacon_offset_is_enabled;
    ptr_beacon_offset_funcs->configure = pm_beacon_offset_configure;
    ptr_beacon_offset_funcs->resample_timeout_process = pm_beacon_offset_resample_timeout_process;
    ptr_beacon_offset_funcs->set_rx_beacon_standard = pm_beacon_offset_set_rx_beacon_standard;
    ptr_beacon_offset_funcs->get_rx_beacon_success_rate = pm_beacon_offset_get_rx_beacon_success_rate;
    ptr_beacon_offset_funcs->add_total_counter = pm_beacon_offset_add_total_counter;
    ptr_beacon_offset_funcs->add_loss_counter = pm_beacon_offset_add_loss_counter;
    ptr_beacon_offset_funcs->check = pm_beacon_offset_check;
    ptr_beacon_offset_funcs->init = pm_beacon_offset_init;
    ptr_beacon_offset_funcs->deinit = pm_beacon_offset_deinit;
    ptr_beacon_offset_funcs->get_average = pm_beacon_offset_get_average;
    ptr_beacon_offset_funcs->get_expect = pm_beacon_offset_get_expect;
    ptr_beacon_offset_funcs->get_params = pm_beacon_offset_get_params;
}

void pm_beacon_offset_funcs_empty_init(void)
{
    ptr_beacon_offset_funcs->sample_start = empty_func_p_void_r_void;
    ptr_beacon_offset_funcs->sample = empty_func_p_u32_r_void;
    ptr_beacon_offset_funcs->reset = empty_func_p_void_r_void;
    ptr_beacon_offset_funcs->is_sampling = empty_func_p_void_r_bool;
    ptr_beacon_offset_funcs->is_enabled = empty_func_p_void_r_bool;
    ptr_beacon_offset_funcs->configure = empty_func_p_pconfg_r_void;
    ptr_beacon_offset_funcs->resample_timeout_process = empty_func_p_pvoid_r_void;
    ptr_beacon_offset_funcs->set_rx_beacon_standard = empty_func_p_u8_r_void;
    ptr_beacon_offset_funcs->get_rx_beacon_success_rate = empty_func_p_void_r_float;
    ptr_beacon_offset_funcs->add_total_counter = empty_func_p_void_r_void;
    ptr_beacon_offset_funcs->add_loss_counter = empty_func_p_void_r_void;
    ptr_beacon_offset_funcs->check = empty_func_p_ptsf_u32_r_void;
    ptr_beacon_offset_funcs->init = empty_func_p_void_r_void;
    ptr_beacon_offset_funcs->deinit = empty_func_p_void_r_void;
    ptr_beacon_offset_funcs->get_average = empty_func_p_u8_u8_pu16_pfloat_r_void;
    ptr_beacon_offset_funcs->get_expect = empty_func_p_u8_u8_float_float_pparams_r_void;
    ptr_beacon_offset_funcs->get_params = empty_func_p_u32_r_void;
}

int pm_funcs_init(void)
{
    ptr_beacon_offset_funcs = g_osi_funcs_p->_calloc_internal(1, sizeof(*ptr_beacon_offset_funcs));
    if (!ptr_beacon_offset_funcs) {
        WIFI_LOGE(20, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(0), "alloc pm_beacon_offset fail\n");
        return ESP_ERR_NO_MEM;
    }

    pm_beacon_offset_funcs_init();

    return 0;
}

int pm_funcs_deinit(void)
{
    if (ptr_beacon_offset_funcs) {
        g_osi_funcs_p->_free(ptr_beacon_offset_funcs);
        ptr_beacon_offset_funcs = NULL;
    }

    return 0;
}
