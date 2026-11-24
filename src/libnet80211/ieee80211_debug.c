#include <stdarg.h>
#include <stdint.h>

#include "net80211_api.h"
#include "net80211_types.h"
#include "wifi_log.h"
#include "wifi_osi.h"

#define HMAC_LOGI(n, format, ...) \
    WIFI_LOGI(n, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(19), format, ##__VA_ARGS__)

#define HMAC_CNT_DUMP 0x2

extern uint32_t g_log_level;

struct hmac_cnt g_hmac_cnt;

void wifi_log(uint32_t module, uint32_t submodule, enum wifi_log_level level, const char *format, ...)
{
    char level_letters[8] = "NEWIDV";
    va_list args;

    if (!g_osi_funcs_p || !g_osi_funcs_p->_log_writev || level > g_log_level)
        return;

    g_osi_funcs_p->_log_write(level, "wifi", "%c (%d) %s:", level_letters[level], g_osi_funcs_p->_log_timestamp(),
                              "wifi", "");

    va_start(args, format);
    g_osi_funcs_p->_log_writev(level, "wifi", format, args);
    va_end(args);

    g_osi_funcs_p->_log_write(level, "wifi", "%s", "\n");
}

void dbg_hmac_rxtx_statis_dump(void)
{
    struct hmac_rx_cnt *sta = &g_hmac_cnt.rx[HMAC_CNT_STA];
    struct hmac_rx_cnt *ap = &g_hmac_cnt.rx[HMAC_CNT_AP];

    HMAC_LOGI(2, "");
    HMAC_LOGI(3, " HMAC RX:");
    HMAC_LOGI(4, " %-3s %-8s %-8s %-6s %-6s %-5s", "ifx", "all", "data", "ctl", "mgmt", "bcn/probe");
    HMAC_LOGI(5, " %-3s %-8u %-8u %-6u %-6u %-5u", "sta", sta->all, sta->data, sta->ctl, sta->mgmt, sta->bcn_probe);
    HMAC_LOGI(6, " %-3s %-8u %-8u %-6u %-6u %-5u", "ap", ap->all, ap->data, ap->ctl, ap->mgmt, ap->bcn_probe);
    HMAC_LOGI(7, "");
    HMAC_LOGI(8, " %-3s %-8s %-8s %-6s %-6s %-5s", "ifx", "auth", "assoc", "deauth", "action", "amsdu");
    HMAC_LOGI(9, " %-3s %-8u %-8u %-6u %-6u %-5u", "sta", sta->auth, sta->assoc, sta->deauth, sta->action,
              sta->amsdu);
    HMAC_LOGI(10, " %-3s %-8u %-8u %-6u %-6u %-5u", "ap", ap->assoc, ap->auth, ap->deauth, ap->action, ap->amsdu);
    HMAC_LOGI(11, "");
    HMAC_LOGI(12, " HMAC TX:");
    HMAC_LOGI(13, " %-8s %-8s %-6s %-6s %-6s %-6s %-7s %-5s %-5s", "sta_tx", "ap_tx", "psq_tx", "psq_mc", "psq_uc",
              "ps_uc1", "reorder", "oos", "amsdu");
    /* The vendor format has seven conversions for nine values. */
    HMAC_LOGI(14, " %-8u %-8u %-6u %-6u %-6u %-7u %-5u", g_hmac_cnt.sta_tx, g_hmac_cnt.ap_tx, g_hmac_cnt.psq_tx,
              g_hmac_cnt.psq_mc, g_hmac_cnt.psq_uc, g_hmac_cnt.ps_uc1, g_hmac_cnt.reorder, g_hmac_cnt.oos,
              g_hmac_cnt.amsdu_tx);
}

void dbg_hmac_statis_dump(uint32_t flags)
{
    if (flags & HMAC_CNT_DUMP)
        dbg_hmac_rxtx_statis_dump();
}
