#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "lmac_types.h"
#include "pp_api.h"
#include "pp_types.h"
#include "wdev_types.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"
#include "wifi_osi.h"

#define ESF_BUF_TYPE_STATIC_TX_FG 5

/* What the default handlers return for a type they do not know: free the
 * buffer to the heap or return it to its pool. */
#define ESF_BUF_DYNAMIC 1
#define ESF_BUF_STATIC 2

#define ESF_BUF_LOGE(n, format, ...) \
    WIFI_LOGE(n, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(10), format, ##__VA_ARGS__)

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

/* The word after the payload of a dynamic buffer, set to
 * ESF_BUF_GUARD_MAGIC when the buffer is allocated. */
struct esf_buf_guard {
    uint32_t magic;
};

#define ESF_BUF_GUARD_MAGIC 0xdeadbeef

extern void *g_wifi_global_lock;

struct esf_buf *esf_buf_alloc_dynamic(struct esf_buf_list_desc *desc, uint32_t len, void *data);

struct esf_buf eb_space[4];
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
DRAM_SECTION(2) struct esf_tx_info eb_txdesc_space[4];

void *esf_buf_alloc_dynamic_default_handler(uint8_t type)
{
    ESF_BUF_LOGE(3, "esf_buf_alloc_dynamic: invalid type=%d", type);

    return NULL;
}

WIFI_EXTRA_IRAM_SECTION(4) struct esf_buf *esf_buf_alloc_dynamic(struct esf_buf_list_desc *desc, uint32_t len, void *data)
{
    struct esf_dynamic_storage {
        struct esf_buf eb;
        struct esf_dma_desc dma;
        struct esf_tx_info txinfo;
        uint8_t payload[];
    } *storage;
    uint8_t type = desc->type;
    uint8_t prefix_len = desc->prefix_len;
    struct esf_buf *eb;
    struct esf_dma_desc *dma;
    struct esf_buf_guard *guard;
    uint8_t *buf;
    uint16_t size;

    if (desc->max) {
        g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
        if (desc->alloc >= desc->max) {
            g_lmac_cnt.eb[type].fail_fc++;
            g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
            return NULL;
        }
        desc->alloc++;
        g_lmac_cnt.eb[type].total_alloc++;
        g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
    }

    switch (type) {
    case 1:
    case 2:
    case 3:
    case 4:
    case 10:
        storage = g_osi_funcs_p->_malloc_internal(len + sizeof(*storage) + 4 + prefix_len);
        break;
    case 7:
    case 8:
    case 9:
        storage = g_osi_funcs_p->_wifi_malloc(len + sizeof(*storage) + 4 + prefix_len);
        break;
    default:
        storage = esf_buf_alloc_dynamic_default_handler(type);
        break;
    }

    if (storage) {
        memset(storage, 0, sizeof(*storage));
        eb = &storage->eb;
        dma = (struct esf_dma_desc *)(eb + 1);
        eb->txinfo = (struct esf_tx_info *)(dma + 1);
        buf = (uint8_t *)(eb->txinfo + 1);
        eb->buf = buf;
        eb->desc = dma;
        memset(buf, 0, prefix_len);
        eb->desc_count = 1;
        eb->txinfo->flags = desc->txinfo_flags;
        eb->last_desc = dma;
        eb->txinfo->tid = 15;
        dma->buf = (union esf_buf_head *)(buf + prefix_len);
        if (prefix_len + len >= 0xffc) {
            dma->size = 0xffc;
        } else {
            guard = (struct esf_buf_guard *)(buf + prefix_len + len);
            guard->magic = ESF_BUF_GUARD_MAGIC;
            size = prefix_len + len;
            dma->size = size;
        }
        eb->payload_len = len;
        eb->type = type;
        if (data)
            memcpy(dma->buf, data, len);
        return eb;
    }

    if (desc->max) {
        g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
        if (desc->alloc) {
            desc->alloc--;
            g_lmac_cnt.eb[type].total_alloc++;
        }
        g_lmac_cnt.eb[type].fail_oom++;
        g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
    }
    return NULL;
}

int esf_buf_alloc_default_handler(uint32_t type)
{
    ESF_BUF_LOGE(5, "esf_buf_alloc: invalid type=%d", type);

    return 0;
}

WIFI_SLP_RX_IRAM_SECTION(6) struct esf_buf *esf_buf_alloc(void *data, uint32_t type, uint32_t len)
{
    struct esf_buf_list_desc *desc;
    struct esf_buf *eb;
    int pool;

    switch (type) {
    case 1:
        if (g_wifi_menuconfig.tx_buf_type)
            goto dynamic;
        goto from_pool;
    case 8:
        if (g_wifi_menuconfig.rx_mgmt_buf_type)
            goto dynamic;
        goto from_pool;
    case 5:
    case 6:
    case 9:
    case 10:
from_pool:
        desc = &g_eb_list_desc[type];
        g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
        eb = desc->free;
        if (eb)
            goto found;

        g_lmac_cnt.eb[desc->type].fail_fc++;
        g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);

        return NULL;
found:
        desc->free = eb->next;
        eb->next = NULL;
        g_lmac_cnt.eb[type].total_alloc++;
        g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);

        eb->payload_len = len;
        if (eb->desc) {
            eb->desc->buf = (union esf_buf_head *)((uint8_t *)eb->buf + desc->prefix_len);
            eb->desc->size = desc->prefix_len + eb->payload_len;
        }
        if (data)
            memcpy(eb->desc->buf, data, len);
        eb->txinfo->flags |= g_eb_list_desc[type].txinfo_flags;
        eb->txinfo->tid = 15;

        return eb;
    case 2:
    case 3:
    case 4:
    case 7:
dynamic:
        return esf_buf_alloc_dynamic(&g_eb_list_desc[type], len, data);
    default:
        pool = esf_buf_alloc_default_handler(type);
        if (pool == ESF_BUF_DYNAMIC)
            goto dynamic;
        if (pool == ESF_BUF_STATIC)
            goto from_pool;
        return NULL;
    }
}

int esf_buf_recycle_default_handler(uint8_t type)
{
    ESF_BUF_LOGE(7, "ebuf_free: invalid type=%d", type);

    return 0;
}

WIFI_RX_IRAM_SECTION(8) void esf_buf_recycle(struct esf_buf *eb)
{
    struct esf_buf_list_desc *desc;
    uint8_t type;
    int pool;

    if (!eb)
        return;

    type = eb->type;
    switch (type) {
    case 1:
        if (g_wifi_menuconfig.tx_buf_type)
            goto dynamic;
        goto to_pool;
    case 8:
        if (g_wifi_menuconfig.rx_mgmt_buf_type)
            goto dynamic;
        goto to_pool;
    case 5:
    case 6:
    case 9:
    case 10:
to_pool:
        memset(eb->txinfo, 0, sizeof(struct esf_tx_info));
        eb->half36 = 0;
        eb->ampdu_count = 0;
        eb->byte39 = 0;
        eb->prefix_len = 0;
        eb->msdu_len = 0;
        eb->byte40 = 0;
        eb->half56 = 0;
        eb->byte58 = 0;
        g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
        eb->next = g_eb_list_desc[type].free;
        g_eb_list_desc[type].free = eb;
        g_lmac_cnt.eb[type].total_free++;
        g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
        break;
    case 2:
    case 3:
    case 4:
    case 7:
dynamic:
        g_osi_funcs_p->_free(eb);
        desc = &g_eb_list_desc[type];
        if (desc->max) {
            g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
            if (desc->alloc)
                desc->alloc--;
            g_lmac_cnt.eb[type].total_free++;
            g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
        }
        break;
    default:
        pool = esf_buf_recycle_default_handler(type);
        if (pool == ESF_BUF_DYNAMIC)
            goto dynamic;
        if (pool == ESF_BUF_STATIC)
            goto to_pool;
        break;
    }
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

int esf_buf_setup(uint32_t static_tx_num)
{
    struct esf_tx_info *txinfo;
    struct esf_buf *eb;
    int ret;

    memset(eb_txdesc_space, 0, sizeof(eb_txdesc_space));
    memset(eb_space, 0, sizeof(eb_space));
    g_eb_list_desc[7].max = g_wifi_menuconfig.dynamic_rx_buf_num;
    if (!g_eb_list_desc[7].max)
        g_eb_list_desc[7].max = 64;
    WIFI_LOGI(10, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(0), "Init data frame dynamic rx buffer num: %d",
              g_eb_list_desc[7].max);

    if (!g_wifi_menuconfig.rx_mgmt_buf_type) {
        g_eb_list_desc[8].max = g_wifi_menuconfig.rx_mgmt_buf_num;
        if (!g_eb_list_desc[8].max)
            g_eb_list_desc[8].max = 10;
        ret = esf_buf_setup_static(8, g_eb_list_desc[8].max, 500);
        if (ret)
            goto failed;
        WIFI_LOGI(11, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(0), "Init static rx mgmt buffer num: %d",
                  g_eb_list_desc[8].max);
    } else {
        g_eb_list_desc[8].max = g_wifi_menuconfig.rx_mgmt_buf_num;
        if (!g_eb_list_desc[8].max)
            g_eb_list_desc[8].max = 10;
        WIFI_LOGI(12, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(0), "Init dynamic rx mgmt buffer num: %d",
                  g_eb_list_desc[8].max);
    }

    g_eb_list_desc[3].max = g_wifi_menuconfig.mgmt_sbuf_num;
    if (!g_eb_list_desc[3].max)
        g_eb_list_desc[3].max = 32;
    WIFI_LOGI(13, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(0), "Init management short buffer num: %d",
              g_eb_list_desc[3].max);

    if (!g_wifi_menuconfig.tx_buf_type) {
        g_eb_list_desc[1].max = g_wifi_menuconfig.static_tx_buf_num;
        if (!g_eb_list_desc[1].max)
            g_eb_list_desc[1].max = 32;
        ret = esf_buf_setup_static(1, static_tx_num, 1600 - g_eb_list_desc[1].prefix_len);
        if (ret)
            goto failed;
        WIFI_LOGI(14, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(0), "Init static tx buffer num: %d", static_tx_num);
    } else {
        g_eb_list_desc[1].max = g_wifi_menuconfig.dynamic_tx_buf_num;
        if (!g_eb_list_desc[1].max)
            g_eb_list_desc[1].max = 32;
        WIFI_LOGI(15, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(0), "Init dynamic tx buffer num: %d",
                  g_eb_list_desc[1].max);
    }

    if (config_is_cache_tx_buf_enabled()) {
        ret = esf_buf_setup_static(9, g_wifi_menuconfig.cache_tx_buf_num, 1600 - g_eb_list_desc[9].prefix_len);
        if (ret)
            goto failed;
        WIFI_LOGI(16, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(0), "Init tx cache buffer num: %d",
                  g_wifi_menuconfig.cache_tx_buf_num);
    }
    g_eb_list_desc[10].max = 2;
    ret = esf_buf_setup_static(10, 2, 600);
    if (ret)
        goto failed;

    WIFI_LOGI(17, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(0), "Init static tx FG buffer num: %d", 2);
    txinfo = eb_txdesc_space;
    eb = eb_space;
    do {
        eb->txinfo = txinfo;
        eb->type = ESF_BUF_TYPE_STATIC_TX_FG;
        txinfo++;
        esf_buf_recycle(eb);
        eb++;
    } while (txinfo != eb_txdesc_space + 4);
    return 0;

failed:
    esf_buf_setdown();
    return ret;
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
