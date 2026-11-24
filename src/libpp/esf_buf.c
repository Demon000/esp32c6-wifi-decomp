#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "pp_api.h"
#include "pp_types.h"
#include "wdev_types.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"
#include "wifi_osi.h"

#define ESF_BUF_TYPE_NUM 11
#define ESF_BUF_TYPE_STATIC_TX_FG 5

/* What the default handlers return for a type they do not know: free the
 * buffer to the heap or return it to its pool. */
#define ESF_BUF_DYNAMIC 1
#define ESF_BUF_STATIC 2

#define ESF_BUF_LOGE(n, format, ...) \
    WIFI_LOGE(n, WIFI_LOG_MODULE_PP, WIFI_LOG_SUBMODULE(10), format, ##__VA_ARGS__)

/* The buffer pool of one esf_buf type in g_eb_list_desc. esf_buf_statis_dump()
 * prints type, max and alloc. */
struct esf_buf_list_desc {
    struct esf_buf *free;
    uint32_t txinfo_flags;
    uint8_t type;
    uint16_t static_num;
    uint8_t prefix_len;
    uint16_t alloc;
    uint16_t max;
};

/* The counters of one esf_buf type, the first member of g_lmac_cnt. */
struct esf_buf_cnt {
    uint32_t total_alloc;
    uint32_t total_free;
    uint16_t fail_oom;
    uint16_t fail_fc;
};

/* pp_debug.c defines g_lmac_cnt; only the leading esf_buf counters are
 * used here. */
struct lmac_cnt {
    struct esf_buf_cnt eb[ESF_BUF_TYPE_NUM];
};

extern struct lmac_cnt g_lmac_cnt;
extern void *g_wifi_global_lock;

struct esf_buf *esf_buf_alloc_dynamic(struct esf_buf_list_desc *desc, uint32_t len, void *data);

uint8_t eb_space[240];
struct esf_buf_list_desc g_eb_list_desc[ESF_BUF_TYPE_NUM] = {
    [1] = { .txinfo_flags = 0x2000, .type = 1, .prefix_len = 40, .max = 32 },
    [2] = { .type = 2, .prefix_len = 8, .max = 32 },
    [3] = { .type = 3, .prefix_len = 8, .max = 32 },
    [4] = { .type = 4, .prefix_len = 8, .max = 32 },
    [5] = { .txinfo_flags = 0x200000, .type = 5, .static_num = 4 },
    [6] = { .type = 6 },
    [7] = { .type = 7, .max = 64 },
    [8] = { .type = 8, .max = 10 },
    [9] = { .txinfo_flags = 0x2000, .type = 9, .prefix_len = 40 },
    [10] = { .txinfo_flags = 0x2000, .type = 10, .prefix_len = 40, .max = 2 },
};
DRAM_SECTION(2) uint8_t eb_txdesc_space[288];

void *esf_buf_alloc_dynamic_default_handler(uint8_t type)
{
    ESF_BUF_LOGE(3, "esf_buf_alloc_dynamic: invalid type=%d", type);

    return NULL;
}

void *esf_buf_alloc_default_handler(uint8_t type)
{
    ESF_BUF_LOGE(5, "esf_buf_alloc: invalid type=%d", type);

    return NULL;
}

int esf_buf_recycle_default_handler(uint8_t type)
{
    ESF_BUF_LOGE(7, "ebuf_free: invalid type=%d", type);

    return 0;
}

int esf_buf_setup_for_mesh(void)
{
    g_eb_list_desc[4].max = 64;
    g_eb_list_desc[3].max = 128;
    g_eb_list_desc[2].max = 64;

    return 0;
}

int esf_buf_setup_static(uint8_t type, int num, uint32_t len)
{
    struct esf_buf_list_desc *desc = &g_eb_list_desc[type];
    struct esf_buf *eb;

    desc->static_num = num;
    while (num) {
        num--;
        eb = esf_buf_alloc_dynamic(desc, len, NULL);
        if (!eb) {
            WIFI_LOGW(9, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10), "esf_buf_setup_static: alloc eb fail(%d)", type);
            return 257;
        }

        esf_buf_recycle(eb);
    }

    return 0;
}

void esf_buf_free_static(int type)
{
    struct esf_buf_list_desc *desc;
    struct esf_buf *eb;

    if (type > 10)
        return;

    desc = &g_eb_list_desc[type];
    desc->alloc = 0;
    while (1) {
        g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
        eb = desc->free;
        if (!eb) {
            g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
            return;
        }

        desc->free = eb->next;
        eb->next = NULL;
        g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);

        if (type == ESF_BUF_TYPE_STATIC_TX_FG) {
            memset(eb->txinfo, 0, sizeof(struct esf_tx_info));
            memset(eb, 0, 60);
        } else {
            g_osi_funcs_p->_free(eb);
        }
    }
}

void esf_buf_setdown(void)
{
    for (int type = 1; type < ESF_BUF_TYPE_NUM; type++)
        esf_buf_free_static(type);
}

void esf_buf_statis_dump(void)
{
    WIFI_LOGI(18, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10), " BUFFER:");
    WIFI_LOGI(19, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10), " %-2s %-3s %-5s %-11s %-10s %-8s %-8s", "t", "max",
              "alloc", "total_alloc", "total_free", "fail_fc", "fail_oom");
    for (int type = 1; type < ESF_BUF_TYPE_NUM; type++)
        WIFI_LOGI(20, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(10), " %-2d %-3u %-5u %-11u %-10u %-8u %-8u",
                  g_eb_list_desc[type].type, g_eb_list_desc[type].max, g_eb_list_desc[type].alloc,
                  g_lmac_cnt.eb[type].total_alloc, g_lmac_cnt.eb[type].total_free, g_lmac_cnt.eb[type].fail_fc,
                  g_lmac_cnt.eb[type].fail_oom);
}
