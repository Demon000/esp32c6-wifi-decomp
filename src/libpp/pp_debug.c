#include <stdint.h>
#include <string.h>

#include "wifi_log.h"
#include "wifi_mac_reg.h"
#include "wifi_pwr_reg.h"

#define WIFI_DRAM_SECTION(n) __attribute__((section(".dram1." #n)))

#define DBG_LOGI(n, format, ...) WIFI_LOGI(n, WIFI_LOG_MODULE_PP, WIFI_LOG_SUBMODULE(19), format, ##__VA_ARGS__)

#define WIFI_GPIO_DEBUG_MAX_EVENT 18
#define DBG_PERF_THROUGHPUT_PERIOD_US 8000000

/* The transmit counters of one row of the LMAC TX table. */
struct lmac_tx_cnt {
    uint32_t tx_all;
    uint8_t lrc;
    uint8_t src;
    uint8_t age;
    uint8_t to;
};

/* The counters that dbg_lmac_rxtx_statis_dump() prints. */
struct lmac_cnt {
    uint8_t pad0[132];
    struct lmac_tx_cnt tx[5];
    uint32_t rx_ampdu;
    uint32_t rx_mpdu;
    uint32_t rx_mgmt;
    uint32_t rx_ctrl;
    uint16_t rx_frag;
};

/* The power save counters that dbg_lmac_ps_statis_dump() prints. */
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

extern void esf_buf_statis_dump(void);

struct lmac_cnt g_lmac_cnt;
struct pm_cnt g_pm_cnt;
static uint32_t s_t_old;
static uint32_t s_total;
static void (*s_gpio_debug_cb)(void) WIFI_DRAM_SECTION(2);

IRAM_SECTION(3) void wifi_gpio_debug(void)
{
    if (s_gpio_debug_cb)
        s_gpio_debug_cb();
}

IRAM_SECTION(4) void wifi_set_gpio_debug_cb(void (*cb)(void))
{
    if (cb)
        s_gpio_debug_cb = cb;
}

int wifi_gpio_debug_max_event_get(void)
{
    return WIFI_GPIO_DEBUG_MAX_EVENT;
}

void dbg_lmac_rxtx_statis_dump(void)
{
    DBG_LOGI(5, "");
    DBG_LOGI(6, " LMAC TX:");
    DBG_LOGI(7, " %-8s %-3s %-3s %-3s %-3s", "tx_all", "lrc", "src", "age", "to");
    for (int i = 0; i < 5; i++)
        DBG_LOGI(8, " %-8u %-3u %-3u %-3u %-3u", g_lmac_cnt.tx[i].tx_all, g_lmac_cnt.tx[i].lrc, g_lmac_cnt.tx[i].src,
                 g_lmac_cnt.tx[i].age, g_lmac_cnt.tx[i].to);

    DBG_LOGI(9, "");
    DBG_LOGI(10, " LMAC RX:");
    DBG_LOGI(11, " %-8s %-8s %-8s %-8s %-4s", "ampdu", "mdpu", "mgmt", "ctrl", "frag");
    DBG_LOGI(12, " %-8u %-8u %-8u %-8u %-4u", g_lmac_cnt.rx_ampdu, g_lmac_cnt.rx_mpdu, g_lmac_cnt.rx_mgmt,
             g_lmac_cnt.rx_ctrl, g_lmac_cnt.rx_frag);

    DBG_LOGI(13, "");
    DBG_LOGI(14, " HW RX:");
    DBG_LOGI(15, " %-8s %-8s %-8s %-8s", "rx_suc", "rx_end", "full#1", "full#2");
    DBG_LOGI(16, " %-8x %-8x %-8x %-8x", WIFI_MAC_CNT_RX_SUC_REG, WIFI_MAC_CNT_RX_END_REG, WIFI_MAC_CNT_FULL1_REG,
             WIFI_MAC_CNT_FULL2_REG);
}

void dbg_lmac_hw_statis_dump(void)
{
    DBG_LOGI(17, "");
    DBG_LOGI(18, " Hardware:");
    DBG_LOGI(19, " %-8s %-8s %-8s %-8s %-8s %-8s %-8s %-8s", "rxbufbk", "rxcckerr", "ofdmerr", "rx_agc", "rxsf",
             "rx_abort", "rx_fcs", "fifofull");
    DBG_LOGI(20, " %-8x %-8x %-8x %-8x %-8x %-8x %-8x %-8x", 0, 0, 0, 0, WIFI_MAC_CNT_RXSF_REG,
             WIFI_MAC_CNT_RX_ABORT_REG, WIFI_MAC_CNT_RX_FCS_REG, WIFI_MAC_CNT_FIFOFULL_REG);
    DBG_LOGI(21, " %-8s %-8s %-8s %-8s %-8s %-8s %-8s %-8s", "afull", "rx_oth", "tkiperr", "samebm", "ack_int",
             "rts_int", "cts_int", "rifs_int");
    DBG_LOGI(22, " %-8x %-8x %-8x %-8x %-8x %-8x %-8x %-8x", 0, WIFI_MAC_CNT_RX_OTH_REG, WIFI_MAC_CNT_TKIPERR_REG,
             WIFI_MAC_CNT_SAMEBM_REG, WIFI_MAC_CNT_ACK_INT_REG, WIFI_MAC_CNT_RTS_INT_REG, WIFI_MAC_CNT_CTS_INT_REG, 0);
    DBG_LOGI(23, " %-8s %-8s %-8s %-8s %-8s %-8s %-8s %-8s %-8s", "blockerr", "hoperr", "txrts", "txcts", "track",
             "trcts", "trigger", "txhung", "panic");
    DBG_LOGI(24, " %-8x %-8x %-8x %-8x %-8x %-8x %-8x %-8x %-8x", 0, WIFI_MAC_CNT_HOPERR_REG, WIFI_MAC_CNT_TXRTS_REG,
             WIFI_MAC_CNT_TXCTS_REG, WIFI_MAC_CNT_TRACK_REG, WIFI_MAC_CNT_TRCTS_REG, WIFI_MAC_CNT_TRIGGER_REG,
             WIFI_MAC_CNT_TXHUNG_REG, WIFI_MAC_CNT_PANIC_REG);
}

void dbg_lmac_diag_statis_dump(void)
{
    DBG_LOGI(25, "");
    DBG_LOGI(26, " DIAG:");
    DBG_LOGI(27, " %-8s %-8s %-8s %-8s %-8s %-8s %-8s", "diag0", "diag1", "diag2", "diag3", "diag4", "diag5",
             "diag6");
    DBG_LOGI(28, " %-8x %-8x %-8x %-8x %-8x %-8x %-8x", WIFI_MAC_DIAG0_REG, WIFI_MAC_DIAG1_REG, WIFI_MAC_DIAG2_REG,
             WIFI_MAC_DIAG3_REG, WIFI_MAC_DIAG4_REG, WIFI_MAC_DIAG5_REG, WIFI_MAC_DIAG6_REG);
    DBG_LOGI(29, " %-8s %-8s %-8s %-8s %-8s %-8s", "diag7", "diag8", "diag9", "diag10", "diag12", "diagsel");
    DBG_LOGI(30, " %-8x %-8x %-8x %-8x %-8x %-8x", WIFI_MAC_DIAG7_REG, WIFI_MAC_DIAG8_REG, WIFI_MAC_DIAG9_REG,
             WIFI_MAC_DIAG10_REG, WIFI_MAC_DIAG12_REG, WIFI_MAC_DIAGSEL_REG);
}

void dbg_lmac_ps_statis_dump(void)
{
    DBG_LOGI(31, "");
    DBG_LOGI(32, " Power save:");
    DBG_LOGI(33, " %-8s %-8s %-8s %-8s %-8s %-8s %-8s %-8s %-8s %-8s %-8s %-8s %-8s %-8s %-8s %-8s", "tbtt",
             "beacon", "timset", "dtimset", "tbttdrm", "actto", "txwake", "null1", "null0", "bcndly", "sleep", "wake",
             "sleept", "waket", "totalt", "percent");
    DBG_LOGI(34, " %-8u %-8u %-8u %-8u %-8u %-8u %-8u %-8u %-8u %-8u %-8u %-8u %-8u %-8u %-8u %-6.2f%%",
             g_pm_cnt.tbtt, g_pm_cnt.beacon, g_pm_cnt.timset, g_pm_cnt.dtimset, g_pm_cnt.tbttdrm, g_pm_cnt.actto,
             g_pm_cnt.txwake, g_pm_cnt.null1, g_pm_cnt.null0, g_pm_cnt.bcndly, g_pm_cnt.sleep, g_pm_cnt.wake,
             (uint32_t)g_pm_cnt.sleept, (uint32_t)g_pm_cnt.waket, (uint32_t)g_pm_cnt.totalt,
             (double)((float)g_pm_cnt.sleept * 100.0f / (float)g_pm_cnt.totalt));
}

void dbg_lmac_ps_statis_reset(void)
{
    memset(&g_pm_cnt, 0, sizeof(g_pm_cnt));
}

void dbg_lmac_statis_dump(uint32_t mask)
{
    if (mask & BIT(0))
        esf_buf_statis_dump();
    if (mask & BIT(1))
        dbg_lmac_rxtx_statis_dump();
    if (mask & BIT(2))
        dbg_lmac_hw_statis_dump();
    if (mask & BIT(3))
        dbg_lmac_diag_statis_dump();
    if (mask & BIT(4))
        dbg_lmac_ps_statis_dump();
}

void dbg_his_lmac_eb_show(void)
{
}

void dbg_his_lmac_event_show(void)
{
}

void dbg_his_lmac_int_show(void)
{
}

void dbg_his_lmac_rx_show(void)
{
}

void dbg_his_lmac_tx_show(void)
{
}

void dbg_ebuf_loc_show(void)
{
}

void dbg_perf_path_show(void)
{
}

void dbg_perf_path_set(void)
{
}

void dbg_perf_throughput_cal(uint32_t len)
{
    uint32_t now = WIFI_PWR_NOW_REG;

    s_total += len;
    if (now - s_t_old >= DBG_PERF_THROUGHPUT_PERIOD_US) {
        s_t_old = now;
        WIFI_LOGI(35, WIFI_LOG_MODULE_PP, WIFI_LOG_SUBMODULE(0), "%d", s_total);
        s_total = 0;
    }
}

void dbg_lmac_init(void)
{
}
