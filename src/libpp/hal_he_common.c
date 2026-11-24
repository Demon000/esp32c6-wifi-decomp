#include <stdint.h>

#include "esp_private/esp_wifi_he_types_private.h"
#include "esp_wifi_he_types.h"

#include "pp_api.h"
#include "pp_types.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"

uint8_t wifi_he_get_hetb_tid_bitmap(void);

/* The index of an AC in the A-MPDU length bitmaps of the transmit queues:
 * BE, VO, VI, then BK. */
#define MPLEN_TXQ_BITMAP_IDX(ac, idx) \
    do {                              \
        switch (ac) {                 \
        case ESP_WIFI_ACI_VO:         \
            idx = 1;                  \
            break;                    \
        case ESP_WIFI_ACI_VI:         \
            idx = 2;                  \
            break;                    \
        case ESP_WIFI_ACI_BE:         \
            idx = 0;                  \
            break;                    \
        default:                      \
            idx = 3;                  \
            break;                    \
        }                             \
    } while (0)

WIFI_IRAM_SECTION(2) int hal_he_get_mplen_addr_start(uint32_t ac)
{
    if (wifi_he_get_hetb_tid_bitmap() == 1) {
        switch (ac) {
        case ESP_WIFI_ACI_VO:
            return 64;
        case ESP_WIFI_ACI_VI:
            return 82;
        case ESP_WIFI_ACI_BE:
            return 0;
        default:
            return 100;
        }
    }

    switch (ac) {
    case ESP_WIFI_ACI_VO:
        return 32;
    case ESP_WIFI_ACI_VI:
        return 64;
    case ESP_WIFI_ACI_BE:
        return 0;
    default:
        return 96;
    }
}

WIFI_IRAM_SECTION(3) int hal_he_get_mplen_addr_end(uint32_t ac, uint8_t winsize)
{
    if (wifi_he_get_hetb_tid_bitmap() == 1) {
        switch (ac) {
        case ESP_WIFI_ACI_VO:
            return 81;
        case ESP_WIFI_ACI_VI:
            return 99;
        case ESP_WIFI_ACI_BE:
            return 63;
        default:
            return 117;
        }
    }

    switch (ac) {
    case ESP_WIFI_ACI_VO:
        return 63;
    case ESP_WIFI_ACI_VI:
        return 95;
    case ESP_WIFI_ACI_BE:
        return 31;
    default:
        return 119;
    }
}

WIFI_IRAM_SECTION(4) void dbg_hal_check_clr_mplen_bitmap(struct esf_buf *eb, uint32_t ac, uint32_t *txq_bitmap,
                                                         uint32_t be_high_bitmap)
{
    uint8_t idx;
    int line = 0;

    MPLEN_TXQ_BITMAP_IDX(ac, idx);

    if (ac == ESP_WIFI_ACI_BE && wifi_he_get_hetb_tid_bitmap() == 1 && be_high_bitmap) {
        WIFI_IPENCIL(5, 112);
        line = 114;
    }

    if (txq_bitmap[idx])
        WIFI_IPENCIL(6, 117);
    if (txq_bitmap[idx])
        line = 119;

    if (line && eb) {
        WIFI_LOGW(7, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
                  "(clr)line:%d, ac:%d, txq_bitmap_idx:%d, high:0x%x(%d), be:0x%x(%d), vo:0x%x(%d), vi:0x%x(%d), "
                  "bk:0x%x(%d)",
                  line, ac, idx, be_high_bitmap, __builtin_popcount(be_high_bitmap), txq_bitmap[0],
                  __builtin_popcount(txq_bitmap[0]), txq_bitmap[1], __builtin_popcount(txq_bitmap[1]), txq_bitmap[2],
                  __builtin_popcount(txq_bitmap[2]), txq_bitmap[3], __builtin_popcount(txq_bitmap[3]));
        WIFI_LOGW(8, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
                  "first-eb:%p(ampdu_count:%d, seqno:%d, msdu_len:%d, sosf:%d, eof:%d)", eb, eb->ampdu_count,
                  eb->seqno, eb->msdu_len, eb->desc->sosf, eb->last_desc->eof);
    }
}

WIFI_IRAM_SECTION(9) void dbg_hal_check_set_mplen_bitmap(struct esf_buf *eb, uint32_t ac, uint32_t *txq_bitmap,
                                                         uint32_t be_high_bitmap)
{
    uint8_t idx;

    MPLEN_TXQ_BITMAP_IDX(ac, idx);
    int8_t start = hal_he_get_mplen_addr_start(ac);
    int8_t end = hal_he_get_mplen_addr_end(ac, eb->winsize);
    int count = __builtin_popcount(txq_bitmap[idx]);
    uint8_t vi_free = 0;
    uint8_t bk_free = 0;

    if ((wifi_he_get_hetb_tid_bitmap() & BIT(5)) && ac == ESP_WIFI_ACI_VI) {
        vi_free = 32 - __builtin_popcount(txq_bitmap[idx]);
        if (!vi_free)
            WIFI_IPENCIL(10, 148);
    }

    if ((wifi_he_get_hetb_tid_bitmap() & BIT(1)) && ac == ESP_WIFI_ACI_BK) {
        bk_free = 32 - __builtin_popcount(txq_bitmap[idx]);
        if (!bk_free)
            WIFI_IPENCIL(11, 153);
    }

    if (count != 32 && end < 32) {
        if (__builtin_popcount(txq_bitmap[idx]) == 32)
            WIFI_IPENCIL(12, 157);
    } else if (vi_free && start >= 64 && end < 96) {
        if (__builtin_popcount(txq_bitmap[idx]) == 32)
            WIFI_IPENCIL(13, 160);
    } else if (bk_free && (wifi_he_get_hetb_tid_bitmap() & BIT(1)) && start >= 96 && end < 120) {
        if (__builtin_popcount(txq_bitmap[idx]) == 32)
            WIFI_IPENCIL(14, 163);
    } else if (wifi_he_get_hetb_tid_bitmap() == 1 && __builtin_popcount(be_high_bitmap) == 32) {
        WIFI_LOGW(15, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(6),
                  "(set)unexpected, ac:%d mplen_be_high_bitmap:0x%x(%d), mplen_txq_bitmap[%d]:0x%x(%d), "
                  "eb->ampdu_count:%d",
                  ac, be_high_bitmap, 32, ac, txq_bitmap[idx], __builtin_popcount(txq_bitmap[idx]), eb->ampdu_count);
        WIFI_IPENCIL(16, 175);
    }
}

