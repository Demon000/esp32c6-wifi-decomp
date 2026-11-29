#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "esp_private/esp_wifi_he_types_private.h"
#include "esp_private/sleep_retention.h"
#include "soc/regdma.h"

#include "ieee80211.h"
#include "lmac_types.h"
#include "net80211_api.h"
#include "pp_api.h"
#include "pp_types.h"
#include "pp_wdev_funcs.h"
#include "wdev_types.h"
#include "wifi_log.h"
#include "wifi_mac_reg.h"
#include "wifi_osi.h"

#define WIFI_DRAM_SECTION(n) __attribute__((section(".dram1." #n)))

#define WDEV_ASSERT(cond, line) wifi_assert((cond), "wdev.c", __FUNCTION__, (line))

#define WDEV_RX_BUF_MAGIC 0xdeadbeef

/* Interrupt events of hal_mac_interrupt_get_event(), named after the
 * handlers wDev_ProcessFiq() calls for them. */
#define WDEV_MAC_INT_TX_COMPLETE 0x00000080
#define WDEV_MAC_INT_COLLISION 0x00000100
#define WDEV_MAC_INT_RX 0x00004000
#define WDEV_MAC_INT_TX_TIMEOUT 0x00080000
#define WDEV_MAC_INT_BIT21 0x00200000
#define WDEV_MAC_INT_SLEEP 0x18000000

/* Events of hal_pwr_interrupt_get_event() and pwr_hal_get_intr_raw_signal(). */
#define WDEV_PWR_INT_TBTT 0x0000000f
#define WDEV_PWR_INT_TIMER 0x000000f0
#define WDEV_PWR_INT_BEACON_MISS 0x00080000
#define WDEV_PWR_RAW_MODEM_BEACON 0x00060000

/* The pp_post() signal that carries a frame to the promiscuous callback. */
#define PP_SIG_PROMIS_RX 13

/* The beacon memory: one receive descriptor at the start of a 1 KB block,
 * with the MAC filling the buffer that follows it. The CPU reaches the
 * block through a second mapping, where the descriptor links to itself. */
#define WDEV_BEACON_MEMORY 0x600a6000
#define WDEV_BEACON_MEMORY_SIZE 1024
#define WDEV_BEACON_MEMORY_DESC ((struct esf_dma_desc *)WDEV_BEACON_MEMORY)
#define WDEV_BEACON_MEMORY_BUF (WDEV_BEACON_MEMORY + 16)
#define WDEV_BEACON_MEMORY_DMA 0x408f0000

/* What wdev_mac_sleep() keeps across a MAC power down. */
struct wdev_mac_sleep {
    bool rx_pending;
    bool rx_stopped;
    uint8_t pad2[14];
    uint32_t beacon_ie_crc;
    uint32_t ba_session0[8];
    uint32_t ba_session1[8];
    uint32_t ba_session2[8];
    void *retention_link;
};

/* The receive DMA state that wdev_record_rx_linked_list() takes. */
struct wdev_rx_record {
    uint32_t time;
    uint32_t base_dscr;
    uint32_t last_dscr;
    uint32_t next_dscr;
    uint32_t reg_0094;
    uint32_t reg_0090;
    struct esf_dma_desc *rx_base;
    struct esf_dma_desc *rx_last;
    struct esf_dma_desc *rx_last_next;
    uint32_t end_info4;
    uint32_t diag7;
};

/* The key entry that hal_crypto_set_key_entry() writes to a key slot. */
struct wdev_key_entry {
    uint8_t ifidx;
    uint8_t alg;
    uint8_t keyidx;
    uint8_t addr[6];
};

/* What a PP_SIG_PROMIS_RX signal points to. */
struct wdev_promis_pkt {
    uint32_t type;
    void *buf;
};

/* The frame control field as libpp reads it in one halfword. */
struct wdev_frame_control {
    uint16_t protocol : 2;
    uint16_t type : 2;
    uint16_t subtype : 4;
    uint16_t flags : 8;
};

/* The start of a VHT or HE NDP Announcement frame, after the header of
 * 16 bytes. */
struct wdev_ndpa {
    uint8_t pad0[16];
    uint32_t : 1;
    uint32_t he : 1;
    uint32_t dialog_token : 6;
    uint32_t : 24;
};

extern void wifi_assert(bool expr, const char *file, const char *func, int line) __attribute__((weak));
extern void ets_delay_us(uint32_t us);
extern void hal_beacon_ie_crc_set(uint32_t crc);
extern void hal_beacon_ie_crc_get(uint32_t *crc);
extern void hal_ba_session_restore(uint32_t *session0, uint32_t *session1, uint32_t *session2);
extern void hal_ba_session_store(uint32_t *session0, uint32_t *session1, uint32_t *session2);
extern struct esf_dma_desc *hal_mac_rx_get_last_dscr(void);
extern uint64_t hal_get_tsf_time(uint32_t n);
extern void hal_mac_tsf_reset(uint32_t n);
extern void hal_mac_tsf_set_time(uint32_t n, uint64_t tsf);
extern void hal_sniffer_enable(void);
extern void hal_sniffer_disable(void);
extern void hal_sniffer_set_promis_misc_pkt(uint32_t enable, uint32_t filter);
extern void hal_sniffer_rx_set_promis(uint32_t type, uint32_t enable, uint32_t filter);
extern int read_hw_noisefloor(void);
extern uint64_t hal_mac_ftm_get_t3(const struct wdev_rx_ctrl *rx_ctrl);
extern uint32_t hal_he_get_aid(void);
extern void hal_mac_disable_low_rate(void);
extern void hal_mac_enable_low_rate(void);
extern bool hal_mac_is_low_rate_enabled(void);
extern void hal_crypto_set_key_entry(uint32_t keyslot, const uint8_t *key, uint8_t keylen,
                                     const struct wdev_key_entry *entry);
extern void hal_crypto_enable(uint8_t ifidx, uint8_t alg, uint32_t arg2, uint8_t arg3);
extern void hal_crypto_disable(uint32_t ifidx, uint32_t keys);
extern void hal_crypto_clr_key_entry(uint32_t keyslot);
extern bool hal_crypto_mgmt_rx_enabled(uint8_t ifidx);
extern void hal_mac_rx_set_base(struct esf_dma_desc *desc);
extern void hal_mac_rx_set_dscr_reload(void);
extern uint32_t hal_mac_rx_is_dscr_reload(void);
extern uint32_t hal_mac_rx_read_rxdscrnext(void);
extern void hal_mac_set_rx_beacon_memory_addr_map(uint32_t addr);
extern void pwr_hal_set_modem_state_rxend_exit_code(uint32_t value);
extern bool hal_mac_is_dma_enable(void);
extern uint32_t hal_mac_interrupt_get_event(void);
extern void hal_mac_interrupt_clr_event(uint32_t events);
extern uint32_t hal_mac_interrupt_get_bsscolor(void);
extern void hal_mac_interrupt_clr_bsscolor(void);
extern uint32_t hal_pwr_interrupt_get_event(void);
extern void hal_pwr_interrupt_clr_event(uint32_t events);
extern uint32_t pwr_hal_get_intr_raw_signal(void);
extern int pm_on_isr_sleep(uint32_t events);
extern int pm_on_isr(uint32_t events);
extern void lmacProcessModemStateRxBeacon(uint32_t raw);
extern void lmacProcessRxSucData(void);
extern void lmacPostTxComplete(void);
extern void lmacProcessAllTxTimeout(void);
extern void lmacProcessCollisions(void);

extern struct pp_wdev_funcs *pp_wdev_funcs;
extern struct tx_rx_cxt *pTxRx;
extern void *g_intr_lock_mux;
extern uint8_t *g_wdev_last_desc_reset_ptr;
extern struct wifi_menuconfig g_wifi_menuconfig;

/* The receive test statistics of the esp_test module. */
struct esp_test_rx_statistics {
    uint32_t word0;
    uint32_t *counts;
};

extern struct esp_test_rx_statistics esp_test_rx_statistics;
extern uint32_t g_dbg_interp_tsf;
extern uint32_t g_dbg_interp_tsf_end;

/* Data that the ROM code reaches through the _ptr pointers. */
extern struct tx_rx_cxt TxRxCxt;
extern volatile uint8_t pp_sig_cnt[];
extern uint8_t g_eb_list_desc[];
extern uint8_t s_fragment[];
extern uint8_t if_ctrl[];
extern uint8_t ap_no_lr[];
extern uint8_t rcLoRaSchedTbl[];
extern uint8_t rc11NSchedTbl[];
extern uint8_t rc11BSchedTbl[];
extern uint8_t BasicOFDMSched[];
extern uint8_t trc_ctl[];
extern bool g_txop_queue_status[];
extern uint8_t g_pm_cnt[];
extern void *lmacConfMib_ptr;
extern void *wDevCtrl_ptr;
extern void *wDevMacSleep_ptr;
extern void *g_lmac_cnt_ptr;
extern volatile void *pp_sig_cnt_ptr;
extern void *g_wifi_menuconfig_ptr;
extern void *g_eb_list_desc_ptr;
extern void *s_fragment_ptr;
extern void *if_ctrl_ptr;
extern void *ap_no_lr_ptr;
extern void *rcLoRaSchedTbl_ptr;
extern void *rc11NSchedTbl_ptr;
extern void *rc11BSchedTbl_ptr;
extern void *BasicOFDMSched_ptr;
extern void *trc_ctl_ptr;
extern void *g_pm_cfg_ptr;
extern void *g_pm_ptr;
extern void *g_txop_queue_status_ptr;
extern void *g_pm_cnt_ptr;

void wDev_ProcessBeaconMemoryRxSuc(struct esf_dma_desc *last, uint8_t nblocks);
void wDev_IndicateBeaconMemoryFrame(bool single, uint16_t fc, struct esf_dma_desc *last, uint32_t nblocks,
                                    uint32_t timestamp);
void wDev_SnifferRxData(struct esf_dma_desc *last, uint8_t nblocks, uint8_t rx_state);
void lmacRxDone(struct esf_buf *eb);
uint32_t roundup2(uint32_t x, uint32_t y);
void wDev_ProcessRxSucData(struct esf_dma_desc *last, uint16_t nblocks);
void wDev_IndicateFrame(bool mgmt, bool ampdu, struct esf_dma_desc *last, uint32_t nblocks, uint32_t timestamp);
void dbg_dump_rx_ppdu(const struct esf_dma_desc *desc, const struct wdev_rx_ctrl *rx_ctrl);
uint8_t hal_ifc_get_bb_err_bitmap(void);
uint32_t hal_get_dump_ctrl_frame_cfg(uint32_t ifidx);
int esp_test_rx_parse_mu(void *arg, const struct wdev_rx_ctrl *rx_ctrl);
extern void (*wifi_sta_rx_probe_req)(const uint8_t *frame, uint32_t len, int rssi);

static uint32_t s_promis_ctrl_filter WIFI_DRAM_SECTION(2);

uint32_t BcnSendTick;
wifi_csi_cb_t g_wdev_csi_rx;
void *g_wdev_csi_rx_ctx;
uint32_t g_wdev_dbg_rx[4];
wdev_ftm_t1t4_cb_t g_wdev_record_t1t4_cb;
wdev_ftm_t2t3_cb_t g_wdev_record_t2t3_cb;
wdev_ftm_set_t1t4_cb_t g_wdev_set_t1t4_cb;
struct wdev_mac_sleep wDevMacSleep;
uint32_t BcnInterval = 102400;

struct wdev_ctrl wDevCtrl = {
    .byte46 = 0x60,
    .noise_floor = 0x17,
    .promis_filter = 5,
};

struct wdev_rx_record s_record_list[3] WIFI_DRAM_SECTION(45);

int wdev_set_promis_misc_pkt(bool enable);
int wdev_set_promis_ctrl_pkt(bool enable);
void wDev_DiscardFrame(struct esf_dma_desc *last, uint32_t nblocks);
uint32_t get_sublen_offset(const struct wdev_rx_ctrl *rx_ctrl, uint16_t *sublen);
void wDev_AppendRxBlocks(struct esf_dma_desc *first, struct esf_dma_desc *last,
                                                       uint32_t nblocks);

WIFI_IRAM_SECTION(3) void wdev_bank_store(void)
{
}

WIFI_IRAM_SECTION(4) void wdev_bank_load(void)
{
}

WIFI_IRAM_SECTION(5) void wdev_mac_reg_load(void)
{
}

WIFI_IRAM_SECTION(6) void wdev_mac_reg_store(void)
{
}

WIFI_IRAM_SECTION(7) void wdev_mac_special_reg_load(void)
{
    hal_beacon_ie_crc_set(wDevMacSleep.beacon_ie_crc);
    hal_ba_session_restore(wDevMacSleep.ba_session0, wDevMacSleep.ba_session1, wDevMacSleep.ba_session2);
}

WIFI_IRAM_SECTION(8) void wdev_mac_special_reg_store(void)
{
    hal_beacon_ie_crc_get(&wDevMacSleep.beacon_ie_crc);
    hal_ba_session_store(wDevMacSleep.ba_session0, wDevMacSleep.ba_session1, wDevMacSleep.ba_session2);
}

WIFI_IRAM_SECTION(9) void wdev_mac_wakeup(void)
{
    if (wDevMacSleep.rx_pending) {
        wDevMacSleep.rx_pending = false;
        return;
    }

    if (wDevMacSleep.rx_stopped) {
        wDevMacSleep.rx_stopped = false;
        if (wDevMacSleep.retention_link)
            WIFI_MAC_RX_CTRL_REG |= WIFI_MAC_RX_EN_M;
    }
}

IRAM_SECTION(10) bool wdev_is_data_in_rxlist(void)
{
    struct esf_dma_desc *desc = wDevCtrl.rx_base;
    struct esf_dma_desc *last = hal_mac_rx_get_last_dscr();

    while (desc) {
        struct esf_dma_desc *next = desc->next;

        if (desc->eof == 1)
            return true;

        if (desc == last)
            return false;

        desc = next;
    }

    return false;
}

WIFI_IRAM_SECTION(11) void wdev_mac_sleep(void)
{
    if (wDevMacSleep.retention_link) {
        WIFI_MAC_RX_CTRL_REG &= ~WIFI_MAC_RX_EN_M;
        wDevMacSleep.rx_pending = wdev_is_data_in_rxlist();
        if (wDevMacSleep.rx_pending) {
            WIFI_MAC_RX_CTRL_REG |= WIFI_MAC_RX_EN_M;
        } else {
            wDevMacSleep.rx_stopped = true;
            g_osi_funcs_p->_regdma_link_set_write_wait_content(wDevMacSleep.retention_link,
                                                                (uint32_t)wDevCtrl.rx_base, 0xffffffff);
        }
    }
}

WIFI_SLP_IRAM_SECTION(12) uint32_t wdev_csi_len_align(const struct wdev_rx_ctrl *rx_ctrl)
{
    return rx_ctrl->rx_channel_estimate_len;
}

bool wdev_csi_hw_bug_check(void)
{
    return false;
}

void wDev_ftm_set_t1t4(void *arg)
{
    if (g_wdev_set_t1t4_cb)
        g_wdev_set_t1t4_cb(arg);
}

void wdev_csi_rx_process(int8_t *csi, uint16_t csi_len, struct wdev_rx_ctrl *rx_ctrl, uint8_t *hdr,
                         uint16_t payload_len, int type)
{
    struct ieee80211_frame *wh = (struct ieee80211_frame *)hdr;
    wifi_csi_info_t *info;

    if (type == 3 || !g_wdev_csi_rx)
        return;

    info = g_osi_funcs_p->_wifi_malloc(sizeof(*info));
    if (!info)
        return;

    if (payload_len >= 16)
        memcpy(info->mac, wh->i_addr2, sizeof(info->mac));
    else
        memset(info->mac, 0, sizeof(info->mac));
    memcpy(info->dmac, wh->i_addr1, sizeof(info->dmac));
    rx_ctrl->channel = wDevCtrl.channel;
    rx_ctrl->second = wDevCtrl.second_channel;
    memcpy(&info->rx_ctrl, rx_ctrl, sizeof(info->rx_ctrl));
    info->first_word_invalid = type == 1;
    info->buf = csi;
    info->len = csi_len;
    info->hdr = hdr;
    info->payload = hdr + sizeof(*wh);
    info->payload_len = payload_len;
    if ((wh->i_fc[0] & IEEE80211_FC0_TYPE_MASK) == IEEE80211_FC0_TYPE_CTL)
        info->rx_seq = 0xffff;
    else if (rx_ctrl->rx_state == 0 || rx_ctrl->rx_state == 198 || rx_ctrl->rx_state == 245)
        info->rx_seq = wh->i_seq >> 4;

    g_wdev_csi_rx(g_wdev_csi_rx_ctx, info);
    g_osi_funcs_p->_free(info);
}

int wdev_set_promis(bool enable)
{
    if (enable) {
        WIFI_LOGI(13, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(11), "ic_enable_sniffer");
        wDevCtrl.sniffer_mode = 1;
        hal_sniffer_enable();
        wdev_set_promis_misc_pkt(true);
        wdev_set_promis_ctrl_pkt(true);
    } else {
        WIFI_LOGI(14, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(11), "ic_disable_sniffer");
        wDevCtrl.sniffer_mode = 0;
        hal_sniffer_disable();
        wdev_set_promis_misc_pkt(false);
        wdev_set_promis_ctrl_pkt(false);
    }

    return 0;
}

void wDev_SnifferRxAmpdu(struct esf_buf *eb)
{
    struct wdev_rx_ctrl *rx_ctrl;
    struct wdev_promis_pkt *pkt;
    uint32_t len;
    void *buf;

    if (!(wDevCtrl.promis_filter & (WIFI_PROMIS_FILTER_MASK_DATA | WIFI_PROMIS_FILTER_MASK_DATA_AMPDU)))
        return;

    rx_ctrl = eb->desc->rx_ctrl;
    pkt = g_osi_funcs_p->_wifi_malloc(sizeof(*pkt));
    len = rx_ctrl->sig_len + WDEV_RX_CTRL_LEN;
    if (!pkt)
        return;

    buf = g_osi_funcs_p->_wifi_malloc(len);
    if (!buf) {
        g_osi_funcs_p->_free(pkt);
        return;
    }

    memcpy(buf, rx_ctrl, len);
    pkt->type = WIFI_PKT_DATA;
    pkt->buf = buf;
    if (pp_post(PP_SIG_PROMIS_RX, (uint32_t)pkt) != 1)
        return;

    g_osi_funcs_p->_free(buf);
    g_osi_funcs_p->_free(pkt);
}

void wDev_SetCurChannel(const uint8_t *channel)
{
    wDevCtrl.channel = channel[0];
    wDevCtrl.second_channel = channel[1];
}

void wDev_Set_Beacon_Int(uint32_t interval)
{
    BcnInterval = interval;
}

void wDev_Reset_TBTT(void)
{
    hal_mac_tsf_reset(0);
}

void wDev_reset_bcnSendTick(void)
{
    BcnSendTick = 0;
}

void wDev_Mesh_Enable_Tsf(void)
{
    hal_mac_tsf_reset(1);
}

void wDev_Mesh_Set_TBTT(uint64_t tbtt)
{
    hal_mac_tsf_set_time(1, tbtt);
}

uint32_t wDev_Get_Next_TBTT(void)
{
    uint32_t offset;

    do {
        BcnSendTick += BcnInterval;
        offset = BcnSendTick - hal_get_tsf_time(1);
    } while (offset > BcnInterval);

    return offset / 1000 + 1;
}

uint32_t wDev_Get_Next_BcnOffset(void)
{
    uint32_t tick = BcnSendTick;
    uint32_t offset;

    do {
        tick += BcnInterval;
        offset = tick - hal_get_tsf_time(1);
    } while (offset > BcnInterval);

    return offset / 1000 + 1;
}

/* The REG DMA link identifiers of the MAC registers that the sleep
 * retention driver saves; wdev_mac_sleep() rewrites link 10. */
#define WDEV_MAC_LINK(n) (0x0a00 | (n))

__attribute__((weak)) const void *wdev_mac_retention_context_get(int *count)
{
    static const sleep_retention_entries_config_t mac_regs_retention[] = {
        [0] = {.config = REGDMA_LINK_ADDR_MAP_INIT(WDEV_MAC_LINK(0), 0x600a4000, 0x600a4000, 87, 0, 0,
                                                   0xffffffff, 0x3fc003c1, 0xfffffff4, 0x781e0781),
               .owner = ENTRY(0) | ENTRY(1)},
        [1] = {.config = REGDMA_LINK_ADDR_MAP_INIT(WDEV_MAC_LINK(1), 0x600a4218, 0x600a4218, 16, 0, 0,
                                                   0xc0701c07, 0x0200e001, 0x00000000, 0x00000000),
               .owner = ENTRY(0) | ENTRY(1)},
        [2] = {.config = REGDMA_LINK_ADDR_MAP_INIT(WDEV_MAC_LINK(2), 0x600a4184, 0x600a4188, 29, 0, 0,
                                                   0x41505415, 0x50541505, 0x95400541, 0x00000000),
               .owner = ENTRY(0) | ENTRY(1)},
        [3] = {.config = REGDMA_LINK_WRITE_INIT(WDEV_MAC_LINK(3), 0x600a42b4, 0xffffffff, 0xffffffff, 1, 0),
               .owner = ENTRY(0) | ENTRY(1)},
        [4] = {.config = REGDMA_LINK_ADDR_MAP_INIT(WDEV_MAC_LINK(4), 0x600a4c10, 0x600a4c10, 58, 0, 0,
                                                   0xfc1f18ff, 0x00000c7f, 0x00ffff00, 0x0417bf00),
               .owner = ENTRY(0) | ENTRY(1)},
        [5] = {.config = REGDMA_LINK_ADDR_MAP_INIT(WDEV_MAC_LINK(5), 0x600a4e18, 0x600a4e18, 3, 0, 0,
                                                   0x20040001, 0x00000000, 0x00000000, 0x00000000),
               .owner = ENTRY(0) | ENTRY(1)},
        [6] = {.config = REGDMA_LINK_ADDR_MAP_INIT(WDEV_MAC_LINK(6), 0x600a4d70, 0x600a4d74, 4, 0, 0,
                                                   0x00000055, 0x00000000, 0x00000000, 0x00000000),
               .owner = ENTRY(0) | ENTRY(1)},
        [7] = {.config = REGDMA_LINK_CONTINUOUS_INIT(WDEV_MAC_LINK(7), 0x600a4800, 0x600a4800, 12, 0, 0),
               .owner = ENTRY(0) | ENTRY(1)},
        [8] = {.config = REGDMA_LINK_CONTINUOUS_INIT(WDEV_MAC_LINK(8), 0x600a5800, 0x600a5800, 256, 0, 0),
               .owner = ENTRY(0) | ENTRY(1)},
        [9] = {.config = REGDMA_LINK_ADDR_MAP_INIT(WDEV_MAC_LINK(9), 0x600a4400, 0x600a4400, 25, 0, 0,
                                                   0xa07fffff, 0x00000000, 0x00000000, 0x00000000),
               .owner = ENTRY(0) | ENTRY(1)},
        [10] = {.config = REGDMA_LINK_WRITE_INIT(WDEV_MAC_LINK(10), 0x600a4084, 0x0, 0xffffffff, 1, 0),
               .owner = ENTRY(0) | ENTRY(2)},
        [11] = {.config = REGDMA_LINK_WRITE_INIT(WDEV_MAC_LINK(11), 0x600a4080, 0x80000000, 0xf0000400, 1, 0),
               .owner = ENTRY(2)},
        [12] = {.config = REGDMA_LINK_ADDR_MAP_INIT(WDEV_MAC_LINK(12), 0x600a445c, 0x600a4468, 3, 0, 0,
                                                   0x00000007, 0x00000000, 0x00000000, 0x00000000),
               .owner = ENTRY(0)},
        [13] = {.config = REGDMA_LINK_WRITE_INIT(WDEV_MAC_LINK(13), 0x600a4478, 0xffffffff, 0xffffffff, 1, 0),
               .owner = ENTRY(0)},
        [14] = {.config = REGDMA_LINK_WRITE_INIT(WDEV_MAC_LINK(14), 0x600a4c00, 0x30000, 0x30000, 1, 0),
               .owner = ENTRY(0) | ENTRY(2)},
        [15] = {.config = REGDMA_LINK_WRITE_INIT(WDEV_MAC_LINK(15), 0x600a40d8, 0x0, 0x20020, 1, 0), .owner = ENTRY(2)},
        [16] = {.config = REGDMA_LINK_WRITE_INIT(WDEV_MAC_LINK(16), 0x600a4080, 0x18000400, 0xf8000400, 1, 0),
               .owner = ENTRY(1)},
        [17] = {.config = REGDMA_LINK_WRITE_INIT(WDEV_MAC_LINK(17), 0x600a4084, 0x408f0000, 0xffffffff, 1, 0),
               .owner = ENTRY(1)},
        [18] = {.config = REGDMA_LINK_WRITE_INIT(WDEV_MAC_LINK(18), 0x600a40d8, 0x20, 0x20020, 1, 0),
               .owner = ENTRY(1)},
        [19] = {.config = REGDMA_LINK_WRITE_INIT(WDEV_MAC_LINK(19), 0x600a4098, 0x0, 0x8000000, 1, 0),
               .owner = ENTRY(1)},
        [20] = {.config = REGDMA_LINK_CONTINUOUS_INIT(WDEV_MAC_LINK(20), 0x600a4098, 0x600a4098, 1, 0, 0),
               .owner = ENTRY(0) | ENTRY(2)},
        [21] = {.config = REGDMA_LINK_CONTINUOUS_INIT(WDEV_MAC_LINK(21), 0x600a532c, 0x600a532c, 161, 0, 0),
               .owner = ENTRY(0) | ENTRY(2)},
        [22] = {.config = REGDMA_LINK_CONTINUOUS_INIT(WDEV_MAC_LINK(22), 0x600a55f0, 0x600a55f0, 120, 0, 0),
               .owner = ENTRY(0) | ENTRY(2)},
        [23] = {.config = REGDMA_LINK_CONTINUOUS_INIT(WDEV_MAC_LINK(23), 0x600a5000, 0x600a5000, 87, 0, 0),
               .owner = ENTRY(0) | ENTRY(2)},
        [24] = {.config = REGDMA_LINK_WRITE_INIT(WDEV_MAC_LINK(24), 0x600a4c00, 0x0, 0x30000, 0, 1), .owner = ENTRY(0)},
    };

    *count = sizeof(mac_regs_retention) / sizeof(mac_regs_retention[0]);

    return mac_regs_retention;
}

int wdev_mac_sleep_init(void)
{
    if (wDevMacSleep.retention_link)
        return 0x103;

    wDevMacSleep.retention_link = g_osi_funcs_p->_sleep_retention_find_link_by_id(0xa0a);

    return 0;
}

void wdev_mac_sleep_deinit(void)
{
    if (wDevMacSleep.retention_link)
        wDevMacSleep.retention_link = NULL;
}

int wdev_set_promis_misc_pkt(bool enable)
{
    if (enable && wDevCtrl.sniffer_mode && (wDevCtrl.promis_filter & 8))
        hal_sniffer_set_promis_misc_pkt(1, wDevCtrl.promis_filter);
    else
        hal_sniffer_set_promis_misc_pkt(0, 0);

    return 0;
}

int wdev_set_promis_misc_buf(void)
{
    return 0;
}

int wdev_set_promis_ctrl_pkt(bool enable)
{
    if (enable && wDevCtrl.sniffer_mode && (wDevCtrl.promis_filter & 2))
        hal_sniffer_rx_set_promis(1, 1, s_promis_ctrl_filter);
    else
        hal_sniffer_rx_set_promis(1, 0, 0);

    return 0;
}

WIFI_SLP_RX_IRAM_SECTION(15) void wDev_IndicateFrame(bool mgmt, bool ampdu, struct esf_dma_desc *last,
                                                    uint32_t nblocks, uint32_t timestamp)
{
    struct esf_buf *eb;
    struct wdev_rx_ctrl *rx_ctrl;
    struct esf_dma_desc *desc;
    uint8_t *dst;
    uint32_t csi_len;
    uint16_t flags;
    uint16_t sublen = 0;

    if (mgmt) {
        if (wDevCtrl.rx_base->length > 500) {
            eb = esf_buf_alloc(NULL, 7, nblocks * pTxRx->word1024);
        } else {
            eb = esf_buf_alloc(NULL, 8, wDevCtrl.rx_base->length);
            if (!eb)
                eb = esf_buf_alloc(NULL, 7, nblocks * pTxRx->word1024);
        }
    } else {
        eb = esf_buf_alloc(NULL, 7, nblocks * pTxRx->word1024);
    }

    wifi_gpio_debug(11, mgmt + 2);
    if (!eb) {
        wifi_gpio_debug(12, mgmt + 2);
        esp_test_rx_process_complete(wDevCtrl.rx_base, mgmt, last, nblocks, 1);
        wDev_DiscardFrame(last, nblocks);
        return;
    }

    rx_ctrl = wDevCtrl.rx_base->rx_ctrl;
    csi_len = rx_ctrl->rx_channel_estimate_len;
    dst = (uint8_t *)eb->desc->buf;
    desc = wDevCtrl.rx_base;
    if (desc == last) {
        uint16_t offset;

        memcpy(dst, rx_ctrl, WDEV_RX_CTRL_HEAD_LEN);
        offset = get_sublen_offset(rx_ctrl, &sublen);
        memcpy(dst + WDEV_RX_CTRL_HEAD_LEN, (uint8_t *)last->buf + offset, last->length - offset);
        eb->desc->length = MIN(last->length, 0x4000) - csi_len;
    } else {
        bool first = true;

        do {
            uint32_t len;

            if (first) {
                uint16_t offset;

                memcpy(dst, desc->buf, WDEV_RX_CTRL_HEAD_LEN);
                rx_ctrl = desc->rx_ctrl;
                dst += WDEV_RX_CTRL_HEAD_LEN;
                offset = get_sublen_offset(rx_ctrl, &sublen);
                memcpy(dst, (uint8_t *)rx_ctrl + offset, pTxRx->word1024 - offset);
                len = pTxRx->word1024 - offset;
            } else {
                memcpy(dst, desc->buf, pTxRx->word1024);
                len = pTxRx->word1024;
            }
            dst += len;
            first = false;
            desc = desc->next;
        } while (desc != last);

        memcpy(dst, last->buf, last->length);
        eb->desc->length = last->length + pTxRx->word1024 * (nblocks - 1);
    }

    if (rx_ctrl->cur_bb_format && (wDevCtrl.sniffer_mode != 1 || !rx_ctrl->rxmatch3) && csi_len) {
        struct wdev_rx_ctrl *copied = eb->buf;

        wdev_csi_rx_process((int8_t *)wDevCtrl.rx_base->buf + WDEV_RX_CTRL_HEAD_LEN, csi_len, copied,
                           (uint8_t *)copied + WDEV_RX_CTRL_LEN, copied->sig_len, 0);
    }

    wDev_DiscardFrame(last, nblocks);
    eb->rxinfo->timestamp = timestamp;
    eb->rxinfo->channel = wDevCtrl.channel;
    eb->rxinfo->second_channel = wDevCtrl.second_channel;

    if (nblocks == 1)
        flags = eb->rxinfo->flags | ESF_RX_INFO_SINGLE_BLOCK;
    else
        flags = eb->rxinfo->flags | ESF_RX_INFO_MULTI_BLOCK;

    if (!ampdu) {
        eb->rxinfo->flags = flags;
        lmacRxDone(eb);
    } else {
        eb->rxinfo->flags = flags | ESF_RX_INFO_AMPDU;
        lmacRxDone(eb);
    }
}

int wdev_set_promis_filter(const void *filter)
{
    memcpy(&wDevCtrl.promis_filter, filter, sizeof(wDevCtrl.promis_filter));
    wdev_set_promis_misc_pkt(true);

    return 0;
}

int wdev_get_promis_filter(void *filter)
{
    memcpy(filter, &wDevCtrl.promis_filter, sizeof(wDevCtrl.promis_filter));

    return 0;
}

int wdev_set_promis_ctrl_filter(const void *filter)
{
    memcpy(&s_promis_ctrl_filter, filter, sizeof(s_promis_ctrl_filter));
    wdev_set_promis_ctrl_pkt(true);

    return 0;
}

int wdev_get_promis_ctrl_filter(void *filter)
{
    memcpy(filter, &s_promis_ctrl_filter, sizeof(s_promis_ctrl_filter));

    return 0;
}

bool wDev_RxSecError(uint8_t state)
{
    if (state >= 0xe1 && state <= 0xe6)
        return true;

    return state >= 0xf0 && state <= 0xfc;
}

__attribute__((section(".wifiorslpiram.19"))) int wDev_GetNoiseFloor(void)
{
    if (wDevCtrl.noise_floor > 0)
        wDevCtrl.noise_floor = (read_hw_noisefloor() + 2) >> 2;

    return wDevCtrl.noise_floor;
}

void wDev_ftm_record_t1t4(const uint8_t *addr, uint8_t dialog_token, uint64_t t1, uint64_t t4, int8_t rssi)
{
    if (g_wdev_record_t1t4_cb)
        g_wdev_record_t1t4_cb(addr, dialog_token, t1, t4, rssi, 0);
}

void wDev_ftm_record_t2t3(const uint8_t *addr, uint8_t dialog_token, uint64_t t2, uint64_t t3, int8_t rssi,
                          uint32_t arg7)
{
    if (g_wdev_record_t2t3_cb)
        g_wdev_record_t2t3_cb(addr, dialog_token, t2, t3, rssi, arg7);
}

int wdev_ftm_set_callbacks(wdev_ftm_t1t4_cb_t t1t4, wdev_ftm_t2t3_cb_t t2t3, wdev_ftm_set_t1t4_cb_t set_t1t4)
{
    g_wdev_record_t1t4_cb = t1t4;
    g_wdev_record_t2t3_cb = t2t3;
    g_wdev_set_t1t4_cb = set_t1t4;

    return 0;
}

void wDev_record_ftm_data_local(const struct wdev_rx_ctrl *rx_ctrl, const uint8_t *frame)
{
    const struct ieee80211_frame *wh = (const struct ieee80211_frame *)frame;
    uint64_t t3;
    uint32_t timestamp;
    uint32_t delay;
    uint32_t adjust;

    ets_delay_us(50);
    t3 = hal_mac_ftm_get_t3(rx_ctrl);
    if (wh->i_fc[1] & (IEEE80211_FC1_RETRY | IEEE80211_FC1_PROTECTED))
        return;

    if (frame[24] != 4 || frame[25] != 33)
        return;

    timestamp = rx_ctrl->timestamp;
    delay = rx_ctrl->bits88;
    adjust = rx_ctrl->bits276;
    if (adjust > 1023)
        adjust = 2048 - adjust;

    wDev_ftm_record_t2t3(wh->i_addr2, frame[26], (uint64_t)timestamp * 640 - 13312 + delay * 8 + adjust, t3,
                         rx_ctrl->rssi, 0);
}

int wDev_IndicateCtrlFrame(uint16_t fc, struct esf_dma_desc *last, uint16_t nblocks)
{
    struct esf_dma_desc *desc;
    struct wdev_rx_ctrl *rx_ctrl;
    struct wdev_rx_ctrl *copy;
    uint32_t csi_len;

    if (nblocks != 1) {
        WIFI_LOGW(16, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(5), "rx control blocks=%d", nblocks);
        return 1;
    }

    desc = wDevCtrl.rx_base;
    rx_ctrl = desc->rx_ctrl;
    if (!rx_ctrl->cur_bb_format)
        return 1;

    csi_len = rx_ctrl->rx_channel_estimate_len;
    if (!csi_len)
        return 1;

    if (wDevCtrl.sniffer_mode == 1 && rx_ctrl->rxmatch3)
        return 1;

    copy = g_osi_funcs_p->_wifi_malloc(desc->length);
    if (!copy)
        return 1;

    memcpy(copy, desc->buf, WDEV_RX_CTRL_HEAD_LEN);
    memcpy((uint8_t *)copy + WDEV_RX_CTRL_HEAD_LEN, (uint8_t *)desc->buf + csi_len + WDEV_RX_CTRL_HEAD_LEN,
           desc->length - WDEV_RX_CTRL_HEAD_LEN);
    wdev_csi_rx_process((int8_t *)desc->buf + WDEV_RX_CTRL_HEAD_LEN, csi_len, copy,
                        (uint8_t *)copy + WDEV_RX_CTRL_LEN, copy->sig_len, 0);
    g_osi_funcs_p->_free(copy);

    return 1;
}

WIFI_RX_IRAM_SECTION(17) void wDev_IndicateAmpdu(struct esf_dma_desc *last, uint32_t nblocks, uint32_t timestamp)
{
    struct esf_dma_desc *desc = wDevCtrl.rx_base;
    struct wdev_rx_ctrl *rx_ctrl = desc->rx_ctrl;
    uint32_t csi_len = rx_ctrl->rx_channel_estimate_len;
    bool eof = false;
    uint32_t len;
    uint32_t offset = csi_len + WDEV_RX_CTRL_HEAD_LEN;
    bool csi = true;

    while (!desc->eof || (desc->eof == 1 && offset + 24 < desc->length)) {
        struct wdev_rx_mpdu_head *head = (struct wdev_rx_mpdu_head *)((uint8_t *)desc->buf + offset);
        uint32_t frame;
        struct esf_buf *eb;
        uint16_t fc;

        len = head->sig_len;
        if (head->sig_len < 24 || head->sig_len > 1699)
            goto out;

        frame = offset + sizeof(*head);
        if (frame < desc->length)
            fc = ((const struct ieee80211_frame_fc *)(head + 1))->fc;
        else
            fc = ((const struct ieee80211_frame_fc *)desc->next->buf)->fc;
        if ((fc & 0x4000) && (rx_ctrl->rxmatch0 || rx_ctrl->rxmatch1))
            len -= 8;

        if (head->rx_state && !wDev_RxSecError(head->rx_state)) {
            offset += len;
            if (offset >= desc->length) {
                if (desc->eof == 1)
                    break;

                offset -= desc->length;
                desc = desc->next;
            }
            offset = roundup2(offset, 4);
            continue;
        }

        eb = esf_buf_alloc(NULL, 7, head->sig_len + WDEV_RX_CTRL_LEN);
        if (!eb)
            goto out;

        memcpy(eb->desc->buf, rx_ctrl, WDEV_RX_CTRL_HEAD_LEN);
        memcpy((uint8_t *)eb->desc->buf + WDEV_RX_CTRL_HEAD_LEN, head, sizeof(*head));
        if (offset + len >= desc->length) {
            uint32_t length = desc->length;
            uint32_t first = length - offset;

            offset = offset - length + len;
            memcpy((uint8_t *)eb->desc->buf + WDEV_RX_CTRL_LEN, (uint8_t *)desc->buf + frame, first - 8);
            if (desc->eof == 1) {
                if (offset) {
                    esf_buf_recycle(eb);
                    break;
                }
                eof = true;
            } else {
                desc = desc->next;
                if (offset) {
                    memcpy((uint8_t *)eb->desc->buf + WDEV_RX_CTRL_HEAD_LEN + first, desc->buf, offset);
                    offset = roundup2(offset, 4);
                }
            }
        } else {
            memcpy((uint8_t *)eb->desc->buf + WDEV_RX_CTRL_LEN, (uint8_t *)desc->buf + frame, len - 8);
            offset += roundup2(len, 4);
        }

        if (csi_len && csi) {
            struct wdev_rx_ctrl *copied = eb->buf;

            wdev_csi_rx_process((int8_t *)wDevCtrl.rx_base->buf + WDEV_RX_CTRL_HEAD_LEN, csi_len, copied,
                                (uint8_t *)copied + WDEV_RX_CTRL_LEN, len, 0);
            csi = false;
        }

        eb->rxinfo->timestamp = timestamp;
        eb->rxinfo->channel = wDevCtrl.channel;
        eb->rxinfo->second_channel = wDevCtrl.second_channel;
        eb->rxinfo->flags |= ESF_RX_INFO_AMPDU;
        if (wDevCtrl.sniffer_mode == 1 && rx_ctrl->rxmatch3)
            wDev_SnifferRxAmpdu(eb);

        if (rx_ctrl->rxmatch0 || rx_ctrl->rxmatch1)
            lmacRxDone(eb);
        else
            esf_buf_recycle(eb);

        if (eof)
            break;
    }

    eof = desc->eof;
out:
    wDev_DiscardFrame(last, nblocks);
}

void wDev_SnifferRxData(struct esf_dma_desc *last, uint8_t nblocks, uint8_t rx_state)
{
    struct wdev_rx_ctrl *rx_ctrl = wDevCtrl.rx_base->rx_ctrl;
    struct wdev_promis_pkt *pkt;
    struct esf_dma_desc *desc;
    uint8_t *buf;
    uint8_t *dst;
    uint32_t filter;
    uint32_t type;
    uint16_t length;
    uint16_t offset;
    uint32_t csi_len;
    const struct ieee80211_frame_fc *wh;
    uint16_t fc;
    uint16_t sublen = 0;

    if ((rx_state & 0xf8) == 0x78) {
        csi_len = 0;
        length = WDEV_RX_CTRL_LEN;
        type = 3;
        filter = 8;
    } else {
        csi_len = rx_ctrl->rx_channel_estimate_len;
        wh = (const struct ieee80211_frame_fc *)((uint8_t *)rx_ctrl + WDEV_RX_CTRL_LEN + csi_len);
        fc = wh->fc;
        length = 0;
        for (desc = wDevCtrl.rx_base; desc != last; desc = desc->next)
            length += desc->length;
        length += last->length;

        switch (fc & 0xf) {
        case 0:
            type = 0;
            filter = 1;
            break;
        case 4:
            type = 1;
            filter = 2;
            break;
        default:
            type = 2;
            filter = 0x14;
            break;
        }
    }

    if (!(filter & wDevCtrl.promis_filter))
        return;

    pkt = g_osi_funcs_p->_wifi_malloc(sizeof(*pkt));
    if (!pkt)
        return;

    buf = g_osi_funcs_p->_wifi_malloc(length);
    if (!buf) {
        g_osi_funcs_p->_free(pkt);
        return;
    }

    offset = get_sublen_offset(rx_ctrl, &sublen);
    if ((rx_state & 0xf8) == 0x78) {
        memcpy(buf, rx_ctrl, WDEV_RX_CTRL_HEAD_LEN);
        memcpy(buf + WDEV_RX_CTRL_HEAD_LEN, (uint8_t *)rx_ctrl + offset, 8);
    } else {
        if (nblocks < 2) {
            memcpy(buf, rx_ctrl, WDEV_RX_CTRL_HEAD_LEN);
            memcpy(buf + WDEV_RX_CTRL_HEAD_LEN, (uint8_t *)rx_ctrl + offset,
                   wDevCtrl.rx_base->length - offset);
        } else {
            bool first = true;

            dst = buf;
            for (desc = wDevCtrl.rx_base; desc != last; desc = desc->next) {
                if (first) {
                    memcpy(dst, desc->buf, WDEV_RX_CTRL_HEAD_LEN);
                    rx_ctrl = desc->rx_ctrl;
                    offset = get_sublen_offset(rx_ctrl, &sublen);
                    memcpy(dst + WDEV_RX_CTRL_HEAD_LEN, (uint8_t *)rx_ctrl + offset, desc->length - offset);
                    dst += desc->length;
                } else {
                    memcpy(dst, desc->buf, desc->length);
                    dst += desc->length;
                }
                first = false;
            }
            memcpy(dst, desc->buf, desc->length);
            dst += desc->length;
        }
        if (rx_ctrl->cur_bb_format && csi_len) {
            struct wdev_rx_ctrl *copied = (struct wdev_rx_ctrl *)buf;

            wdev_csi_rx_process((int8_t *)wDevCtrl.rx_base->buf + WDEV_RX_CTRL_HEAD_LEN,
                               csi_len, copied, buf + WDEV_RX_CTRL_LEN, copied->sig_len, 0);
        }
    }
    pkt->type = type;
    pkt->buf = buf;
    if (pp_post(PP_SIG_PROMIS_RX, (uint32_t)pkt) != 1)
        return;

    g_osi_funcs_p->_free(buf);
    g_osi_funcs_p->_free(pkt);
}

WIFI_SLP_IRAM_SECTION(18) void wDev_DiscardFrame(struct esf_dma_desc *last, uint32_t nblocks)
{
    struct esf_dma_desc *first = wDevCtrl.rx_base;

    wDevCtrl.rx_base = last->next;
    last->next = NULL;
    wDev_AppendRxBlocks(first, last, nblocks);
}

WIFI_SLP_RX_IRAM_SECTION(20) void wDev_record_ftm_data(const struct wdev_rx_ctrl *rx_ctrl, const uint8_t *frame)
{
    const struct wdev_frame_control *fc = (const struct wdev_frame_control *)frame;

    if (fc->subtype == 13 && !(frame[4] & 1))
        wDev_record_ftm_data_local(rx_ctrl, frame);
}

WIFI_SLP_RX_IRAM_SECTION(21) uint32_t get_sublen_offset(const struct wdev_rx_ctrl *rx_ctrl, uint16_t *sublen)
{
    uint32_t len = rx_ctrl->rx_channel_estimate_len;

    if (!rx_ctrl->rx_channel_estimate_info_vld && !len)
        return WDEV_RX_CTRL_HEAD_LEN;

    return ((len + 3) & 0x7fc) + WDEV_RX_CTRL_HEAD_LEN;
}

bool is_ndpa_to_dut(const uint8_t *ndpa, uint32_t sig_len)
{
    const struct wdev_ndpa *frame = (const struct wdev_ndpa *)ndpa;
    const uint32_t *sta_info;
    uint8_t count;

    if (!(ndpa[16] & 2))
        return false;

    count = (sig_len - 21) >> 2;
    sta_info = (const uint32_t *)(ndpa + 17);
    WIFI_LOGD(22, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0),
              "(NDPA)HE:%d, Dialog Token:%d, sig_len:%d, sta_list_count_he:%d", frame->he, frame->dialog_token,
              sig_len, count);
    do {
        if ((*sta_info & 0x7ff) == hal_he_get_aid())
            return true;

        count--;
        sta_info++;
    } while (count);

    return false;
}

WIFI_SLP_RX_IRAM_SECTION(23) void wDev_ProcessRxSucData(struct esf_dma_desc *last, uint16_t nblocks)
{
    struct wdev_rx_ctrl *rx_ctrl = wDevCtrl.rx_base->rx_ctrl;
    uint32_t csi_len;
    uint8_t rx_state;
    uint8_t rxend_state;
    uint8_t *frame;
    uint32_t timestamp;
    uint16_t fc;
    uint16_t duration;
    bool ampdu;
    bool sniffer;
    int discard;
    bool mgmt;
    uint8_t more_frag;

    rx_ctrl->channel = wDevCtrl.channel;
    rx_ctrl->second = wDevCtrl.second_channel;
    csi_len = rx_ctrl->rx_channel_estimate_len;
    if (csi_len)
        rx_state = *((uint8_t *)rx_ctrl + WDEV_RX_CTRL_HEAD_LEN + csi_len + 4);
    else
        rx_state = rx_ctrl->rx_state;
    frame = (uint8_t *)rx_ctrl + WDEV_RX_CTRL_LEN + csi_len;

    if (rx_state != 0 && rx_state != 0xf5 && rx_state != 0xc6) {
        rxend_state = rx_ctrl->rxend_state;
        if (!((rxend_state == 0x41 || (rxend_state & 0xf8) == 0x78) && wDevCtrl.sniffer_mode &&
            (wDevCtrl.promis_filter & 8))) {
            if (rxend_state < 0x42 || rxend_state > 0x7f) {
                WIFI_LOGW(24, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(5),
                          "(Discard)format:%d(%s), sig_mode:%d, complete_sigb_exsit:%d, rx_channel_estimate(len:%d, "
                          "vld:%d), rxend_state:0x%x, rx_state:0x%x/0x%x, sig_len:%d/%d, FILTER_MISC:%d, "
                          "g_sniffer_mode:%d, bb_err_ifc_bitmap:0x%x",
                          rx_ctrl->cur_bb_format, rxformat2str(rx_ctrl->cur_bb_format), rx_ctrl->sig_mode, 0,
                          rx_ctrl->rx_channel_estimate_len, rx_ctrl->rx_channel_estimate_info_vld, rx_ctrl->rxend_state,
                          rx_ctrl->rx_state, rx_state, rx_ctrl->sig_len, 0, (wDevCtrl.promis_filter >> 3) & 1,
                          wDevCtrl.sniffer_mode, hal_ifc_get_bb_err_bitmap());
                dbg_dump_rx_ppdu(wDevCtrl.rx_base, rx_ctrl);
            }
            wDev_DiscardFrame(last, nblocks);
            return;
        }
        if (rx_ctrl->sig_mode == SIG_MODE_HT)
            rx_ctrl->sig_len = ((esp_wifi_htsig_t *)&rx_ctrl->he_siga1)->ht_length;
        wDev_SnifferRxData(last, nblocks, rx_state);
        wDev_DiscardFrame(last, nblocks);
        return;
    }

    if (rx_ctrl->sig_mode == SIG_MODE_HE || rx_ctrl->sig_mode == SIG_MODE_VHT)
        ampdu = true;
    else if (rx_ctrl->sig_mode == SIG_MODE_HT)
        ampdu = ((esp_wifi_htsig_t *)&rx_ctrl->he_siga1)->aggregation;
    else
        ampdu = false;
    fc = *(uint16_t *)frame;
    timestamp = rx_ctrl->timestamp;
    if (wDevCtrl.sniffer_mode == 1 && rx_ctrl->rxmatch3)
        wDev_SnifferRxData(last, nblocks, rx_state);
    duration = frame[2] | frame[3] << 8;
    more_frag = frame[1] & IEEE80211_FC1_MORE_FRAG;

    sniffer = false;
    if (ampdu) {
        discard = !rx_ctrl->rxmatch0 && !rx_ctrl->rxmatch1;
        if (wDevCtrl.sniffer_mode == 1 && rx_ctrl->rxmatch3) {
            sniffer = true;
            discard = false;
        }
        g_lmac_cnt.rx_ampdu++;
    } else {
        discard = true;
    }

    mgmt = false;
    if (rx_ctrl->rxmatch0 || rx_ctrl->rxmatch1 || rx_ctrl->rxmatch2) {
        if (rx_ctrl->rxmatch0)
            hal_get_dump_ctrl_frame_cfg(0);
        else if (rx_ctrl->rxmatch1)
            hal_get_dump_ctrl_frame_cfg(1);

        switch (fc & 0xf) {
        case IEEE80211_FC0_TYPE_MGT: {
            uint32_t subtype = fc & IEEE80211_FC0_SUBTYPE_MASK;

            if (subtype == IEEE80211_FC0_SUBTYPE_PROBE_REQ) {
                rx_ctrl->rxmatch0 = 0;
                rx_ctrl->rxmatch1 = 1;
                if (ic_interface_enabled(0) && wifi_sta_rx_probe_req)
                    wifi_sta_rx_probe_req(frame, rx_ctrl->sig_len, rx_ctrl->rssi);
            } else if (subtype != IEEE80211_FC0_SUBTYPE_BEACON) {
                if (subtype == IEEE80211_FC0_SUBTYPE_ACTION &&
                    (g_wifi_menuconfig.feature_caps & CONFIG_FEATURE_FTM_INITIATOR_BIT))
                    wDev_record_ftm_data(rx_ctrl, frame);
            } else {
                rx_ctrl->rxmatch0 = 1;
                rx_ctrl->rxmatch1 = 0;
                g_wdev_dbg_rx[0]++;
            }
            g_lmac_cnt.rx_mgmt++;
indicate:
            mgmt = true;
            discard = false;
            break;
        }
        case IEEE80211_FC0_TYPE_CTL:
            g_lmac_cnt.rx_ctrl++;
            switch (fc & IEEE80211_FC0_SUBTYPE_MASK) {
            case IEEE80211_FC0_SUBTYPE_BAR:
                goto indicate;
            case IEEE80211_FC0_SUBTYPE_BA:
                goto indicate;
            case IEEE80211_FC0_SUBTYPE_PS_POLL:
                goto indicate;
            case 0x20:
            case 0x40:
            case IEEE80211_FC0_SUBTYPE_RTS:
            case IEEE80211_FC0_SUBTYPE_CTS:
            case IEEE80211_FC0_SUBTYPE_ACK:
                discard = false;
                break;
            case IEEE80211_FC0_SUBTYPE_NDPA: {
                bool to_dut = is_ndpa_to_dut(frame, 0);

                discard = !to_dut;
                WIFI_LOGD(25, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0),
                          "(NDPA)fc:0x%x, dur:%d, RA:%02x:%02x:%02x:%02x:%02x:%02x, "
                          "TA:%02x:%02x:%02x:%02x:%02x:%02x, sig_len:%d, is_ndpa_to_dut:%d, rxend_state:0x%x",
                          fc, duration, frame[4], frame[5], frame[6], frame[7], frame[8], frame[9], frame[10],
                          frame[11], frame[12], frame[13], frame[14], frame[15], 0, to_dut, rx_ctrl->rxend_state);
                break;
            }
            default:
                discard = wDev_IndicateCtrlFrame(fc, last, nblocks);
                break;
            }
            break;
        case IEEE80211_FC0_TYPE_DATA:
            mgmt = true;
            if ((fc & 0x70) != 0x40) {
                mgmt = false;
                if (!g_osi_funcs_p->_env_is_chip())
                    mgmt = frame[4] & 1;
            }
            g_lmac_cnt.rx_mpdu++;
            discard = false;
            break;
        }
    }

    if (more_frag)
        mgmt = false;

    if (!sniffer && !(ic_interface_enabled(1) && rx_ctrl->rxmatch1) &&
        !(ic_interface_enabled(0) && rx_ctrl->rxmatch0))
        discard = true;

    if (!discard) {
        WDEV_ASSERT(last->length != 0, 0x937);
        esp_test_rx_parse_mu(wDevCtrl.rx_base, wDevCtrl.rx_base->rx_ctrl);
        esp_test_rx_process_complete(wDevCtrl.rx_base, mgmt, last, nblocks, 0);
        wDev_IndicateFrame(mgmt, ampdu, last, nblocks, timestamp);
        return;
    }
    wDev_DiscardFrame(last, nblocks);
}

WIFI_SLP_RX_IRAM_SECTION(26) void wdevProcessRxSucDataAll(void)
{
    struct esf_dma_desc *desc;
    struct esf_dma_desc *last;
    uint16_t nblocks = 0;
    uint32_t irq;

    last = hal_mac_rx_get_last_dscr();
    desc = wDevCtrl.rx_base;
    if (*g_wdev_last_desc_reset_ptr) {
        if (last)
            *g_wdev_last_desc_reset_ptr = 0;
    } else {
        WDEV_ASSERT(last != NULL, 0x96a);
    }

    irq = g_osi_funcs_p->_wifi_int_disable(g_intr_lock_mux);
    while (desc) {
        struct esf_dma_desc *next;

        nblocks++;
        next = desc->next;
        if (desc->eof == 1) {
            g_osi_funcs_p->_wifi_int_restore(g_intr_lock_mux, irq);
            wDevCtrl.rx_suc_count++;
            if (esp_test_rx_statistics.counts)
                esp_test_rx_statistics.counts[21]++;

            wDev_ProcessRxSucData(desc, nblocks);
            nblocks = 0;
            irq = g_osi_funcs_p->_wifi_int_disable(g_intr_lock_mux);
        }
        if (desc == last)
            break;

        last = hal_mac_rx_get_last_dscr();
        if (!*g_wdev_last_desc_reset_ptr)
            WDEV_ASSERT(last != NULL, 0x98d);

        desc = next;
    }
    g_osi_funcs_p->_wifi_int_restore(g_intr_lock_mux, irq);
}

WIFI_SLP_RX_IRAM_SECTION(27) void wDev_IndicateBeaconMemoryFrame(bool single, uint16_t fc, struct esf_dma_desc *last,
                                                                  uint32_t nblocks, uint32_t timestamp)
{
    struct esf_rx_info *info;
    struct esf_buf *eb;
    uint32_t csi_len;
    uint8_t *dst;

    if (single) {
        if (nblocks != 1) {
            WIFI_LOGW(28, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(5), "rx mgmt blocks=%d", nblocks);
            return;
        }

        if (last->length > 500) {
            eb = esf_buf_alloc(NULL, 7, pTxRx->word1024);
        } else {
            eb = esf_buf_alloc(NULL, 8, last->length);
            if (!eb)
                eb = esf_buf_alloc(NULL, 7, pTxRx->word1024);
        }
    } else {
        eb = esf_buf_alloc(NULL, 7, nblocks * pTxRx->word1024);
    }
    if (!eb)
        return;

    csi_len = last->rx_ctrl->rx_channel_estimate_len;
    dst = (uint8_t *)eb->desc->buf;
    memcpy(dst, last->buf, 88);
    memcpy(dst + 88, (uint8_t *)last->buf + csi_len + 88,
           last->length - 88 - csi_len);
    eb->desc->length = MIN(last->length, 0x4000) - csi_len;
    info = eb->rxinfo;
    info->timestamp = timestamp;
    info->channel = wDevCtrl.channel;
    info->second_channel = wDevCtrl.second_channel;
    info->flags |= ESF_RX_INFO_SINGLE_BLOCK;
    lmacRxDone(eb);
}

WIFI_SLP_RX_IRAM_SECTION(29) void wDev_ProcessBeaconMemoryRxSuc(struct esf_dma_desc *last, uint8_t nblocks)
{
    struct wdev_rx_ctrl *rx_ctrl;
    uint16_t fc;
    uint32_t csi_len;
    uint8_t rx_state;

    if (nblocks != 1) {
        WIFI_LOGW(30, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(5), "rx beacon blocks=%d", nblocks);
        return;
    }

    rx_ctrl = last->rx_ctrl;
    csi_len = rx_ctrl->rx_channel_estimate_len;
    if (csi_len)
        rx_state = ((struct wdev_rx_ctrl *)((uint8_t *)rx_ctrl + csi_len))->rx_state;
    else
        rx_state = rx_ctrl->rx_state;
    if (rx_state != 0 && rx_state != 245)
        return;

    if (wDevCtrl.sniffer_mode == 1 && rx_ctrl->rxmatch3)
        wDev_SnifferRxData(last, 1, rx_state);

    fc = *(const uint16_t *)((uint8_t *)rx_ctrl + csi_len + WDEV_RX_CTRL_LEN);
    if (!rx_ctrl->rxmatch0 || (fc & 0xff) != 0x80)
        return;

    WDEV_ASSERT(last->length != 0, 0x9f3);
    wDev_IndicateBeaconMemoryFrame(true, 0, last, 1, rx_ctrl->timestamp);
}

__attribute__((weak)) WIFI_SLP_RX_IRAM_SECTION(31) void wdevProcessModemStateRxBeacon(uint32_t payload)
{
    struct esf_dma_desc desc;

    memcpy(&desc, WDEV_BEACON_MEMORY_DESC, sizeof(desc));
    desc.buf = (union esf_buf_head *)WDEV_BEACON_MEMORY_BUF;
    wDev_ProcessBeaconMemoryRxSuc(&desc, 1);
}

bool wDev_FetchFirstDesc(void)
{
    return false;
}

int wDev_Rxbuf_Init(uint32_t num)
{
    struct esf_dma_desc head;
    struct esf_dma_desc *prev;
    struct esf_dma_desc *desc;
    uint16_t space_size = num * sizeof(*desc);
    uint16_t count;
    uint16_t size;
    int i;

    wDevCtrl.rx_desc_space = g_osi_funcs_p->_zalloc_internal(space_size);
    if (!wDevCtrl.rx_desc_space) {
        WIFI_LOGE(34, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(0), "Failed to init rx desc space, buffer number=%d", num);
        return 0x101;
    }

    if (g_wifi_menuconfig.csi_enable)
        pTxRx->word1024 = 0x8a4;

    WIFI_LOGI(35, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(0), "Init static rx buffer size: %d (rxctrl:%d, csi:%d)",
              pTxRx->word1024, WDEV_RX_CTRL_LEN, 512);
    desc = wDevCtrl.rx_desc_space;
    size = pTxRx->word1024 + 4;
    count = num;
    prev = &head;
    for (i = 0; i < count; i++) {
        void *buf = g_osi_funcs_p->_malloc_internal(size);

        if (!buf) {
            WIFI_LOGW(33, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(0), "malloc buffer fail");
            goto out;
        }

        memset(buf, 0, size);
        desc->buf = buf;
        desc->size = size;
        desc->owner = 1;
        desc->length = desc->size;
        desc->eof = 0;
        desc->sosf = 0;
        prev->next = desc;
        prev = desc;
        desc++;
    }
    prev->next = NULL;
    wDevCtrl.rx_last = prev;
    wDevCtrl.rx_base = head.next;

out:
    WIFI_LOGI(36, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(0), "Init static rx buffer num: %d", i);
    WIFI_LOGI(37, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(0), "Init dynamic rx buffer num: %d",
              g_wifi_menuconfig.dynamic_rx_buf_num);
    if ((uint32_t)i < num) {
        WIFI_LOGE(38, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(0), "Expected to init %d rx buffer, actual is %d", num, i);
        wDev_Rxbuf_Deinit();
        return 0x101;
    }

    for (desc = wDevCtrl.rx_base; desc; desc = desc->next) {
        desc->size = desc->size - 4;
        desc->length = desc->size;
        *(uint32_t *)desc->buf = WDEV_RX_BUF_MAGIC;
        *(uint32_t *)((uint8_t *)desc->buf + desc->size) = WDEV_RX_BUF_MAGIC;
    }
    wDevCtrl.sniffer_mode = 0;

    return 0;
}

void wDev_Rxbuf_Deinit(void)
{
    struct esf_dma_desc *first = wDevCtrl.rx_base;
    struct esf_dma_desc *desc = first;
    uint32_t count = 0;

    while (desc) {
        struct esf_dma_desc *next = desc->next;

        if (desc->buf) {
            g_osi_funcs_p->_free(desc->buf);
            desc->buf = NULL;
        }
        count++;
        if (first == next)
            break;

        desc = next;
    }
    wDevCtrl.rx_base = NULL;
    WIFI_LOGI(39, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(0), "Deinit lldesc rx mblock:%d", count);
    if (wDevCtrl.rx_desc_space) {
        g_osi_funcs_p->_free(wDevCtrl.rx_desc_space);
        wDevCtrl.rx_desc_space = NULL;
    }
}

__attribute__((weak)) void wDev_BeaconMemory_Init(void)
{
    struct esf_dma_desc *desc = WDEV_BEACON_MEMORY_DESC;

    hal_mac_set_rx_beacon_memory_addr_map(0xf0);
    pwr_hal_set_modem_state_rxend_exit_code(2);
    memset((void *)WDEV_BEACON_MEMORY, 0, WDEV_BEACON_MEMORY_SIZE);
    desc->size = WDEV_BEACON_MEMORY_SIZE - 16;
    desc->length = desc->size;
    desc->owner = 1;
    desc->eof = 1;
    desc->sosf = 0;
    desc->buf = (union esf_buf_head *)(WDEV_BEACON_MEMORY_DMA + 16);
    desc->next = (struct esf_dma_desc *)WDEV_BEACON_MEMORY_DMA;
}

void wDev_disable_low_rate(void)
{
    hal_mac_disable_low_rate();
}

void wDev_enable_low_rate(void)
{
    hal_mac_enable_low_rate();
}

bool wDev_is_low_rate_enable(void)
{
    return hal_mac_is_low_rate_enabled();
}

IRAM_SECTION(40) void wdev_process_tbtt(uint32_t events)
{
    pp_post(26, events);
}

IRAM_SECTION(41) void wdev_process_tsf_timer(uint32_t events)
{
    pp_post(27, events);
}

IRAM_SECTION(42) void wdev_process_mac_modem_beacon_miss(uint32_t events)
{
    pp_post(31, events);
}

IRAM_SECTION(43) void wdev_process_beacon_filter(void)
{
    pp_post(29, 0);
}

IRAM_SECTION(44) void wDev_ProcessFiq(void *arg)
{
    uint32_t mac_events = 0;

    while (1) {
        uint32_t bsscolor;
        uint32_t pwr_events;
        uint32_t raw;
        uint32_t sleep;
        uint32_t timers;

        if (!hal_mac_is_dma_enable())
            mac_events = hal_mac_interrupt_get_event();
        bsscolor = hal_mac_interrupt_get_bsscolor();
        pwr_events = hal_pwr_interrupt_get_event();
        raw = pwr_hal_get_intr_raw_signal();
        if (!mac_events && !bsscolor && !pwr_events)
            break;

        hal_mac_interrupt_clr_event(mac_events);
        hal_mac_interrupt_clr_bsscolor();
        sleep = mac_events & WDEV_MAC_INT_SLEEP;
        if (sleep && !pm_on_isr_sleep(sleep))
            wdev_process_tsf_timer(sleep);

        hal_pwr_interrupt_clr_event(pwr_events);
        hal_pwr_interrupt_clr_event(raw);
        if (pwr_events & WDEV_PWR_INT_TBTT)
            wdev_process_tbtt(pwr_events & WDEV_PWR_INT_TBTT);

        timers = pwr_events & WDEV_PWR_INT_TIMER;
        if (timers) {
            int handled;

            g_dbg_interp_tsf = hal_get_tsf_time(0);
            handled = pm_on_isr(pwr_events);
            g_dbg_interp_tsf_end = hal_get_tsf_time(0);
            if (!handled)
                wdev_process_tsf_timer(timers);
        }

        if (pwr_events & WDEV_PWR_INT_BEACON_MISS)
            wdev_process_mac_modem_beacon_miss(pwr_events);

        if (mac_events & WIFI_MAC_BEACON_FILTER_INT_M)
            wdev_process_beacon_filter();

        if (esp_test_rx_statistics.counts && (mac_events & WDEV_MAC_INT_RX))
            esp_test_rx_statistics.counts[20]++;

        if (mac_events & WDEV_MAC_INT_BIT21)
            pp_post(14, 1);

        if (mac_events & WDEV_MAC_INT_RX) {
            if (raw & WDEV_PWR_RAW_MODEM_BEACON)
                lmacProcessModemStateRxBeacon(raw);
            else
                lmacProcessRxSucData();
        }

        if (mac_events & WDEV_MAC_INT_TX_COMPLETE)
            lmacPostTxComplete();

        if (mac_events & WDEV_MAC_INT_TX_TIMEOUT)
            lmacProcessAllTxTimeout();

        if (mac_events & WDEV_MAC_INT_COLLISION)
            lmacProcessCollisions();

        if (bsscolor)
            pp_post(30, 0);
    }
}

IRAM_SECTION(46) void wdev_record_rx_linked_list(uint32_t index)
{
    struct wdev_rx_record *record;

    if (index >= 3)
        return;

    record = &s_record_list[index];
    record->time = g_osi_funcs_p->_esp_timer_get_time();
    record->base_dscr = WIFI_MAC_RX_BASE_DSCR_REG;
    record->last_dscr = WIFI_MAC_RX_LAST_DSCR_REG;
    record->next_dscr = WIFI_MAC_RX_NEXT_DSCR_REG;
    record->reg_0094 = WIFI_MAC_REG_0094;
    record->reg_0090 = WIFI_MAC_REG_0090;
    record->rx_base = wDevCtrl.rx_base;
    record->rx_last = wDevCtrl.rx_last;
    record->rx_last_next = wDevCtrl.rx_last->next;
    record->end_info4 = WIFI_MAC_RX_END_INFO4_REG;
    record->diag7 = WIFI_MAC_DIAG7_REG;
}

IRAM_SECTION(47) void wdev_dump_rx_linked_list(struct esf_dma_desc *first, struct esf_dma_desc *last)
{
    uint32_t i;

    wdev_record_rx_linked_list(2);
    WIFI_LOGI(48, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5), "reload(%x, %x)", first, last);
    for (i = 0; i < 3; i++) {
        struct wdev_rx_record *record = &s_record_list[i];

        WIFI_LOGI(49, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5), "%u (%x, %x, %x, %x, %x)", record->time,
                  record->base_dscr, record->last_dscr, record->next_dscr, record->reg_0094, record->reg_0090);
        WIFI_LOGI(50, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5), "(%x, %x, %x, %x, %x)", record->rx_base,
                  record->rx_last, record->rx_last_next, record->end_info4, record->diag7);
    }
}

WIFI_SLP_RX_IRAM_SECTION(51) void wDev_AppendRxBlocks(struct esf_dma_desc *first, struct esf_dma_desc *last,
                                                       uint32_t nblocks)
{
    struct esf_dma_desc *desc;
    uint32_t timeout;
    uint32_t irq;

    WDEV_ASSERT(first != NULL, 0xd1a);
    for (desc = first; desc; desc = desc->next) {
        desc->owner = 1;
        desc->eof = 0;
        desc->sosf = 0;
        desc->length = desc->size;
        *(uint32_t *)desc->buf = WDEV_RX_BUF_MAGIC;
        *(uint32_t *)((uint8_t *)desc->buf + desc->size) = WDEV_RX_BUF_MAGIC;
    }

    if (wDevCtrl.rx_base) {
        irq = g_osi_funcs_p->_wifi_int_disable(g_intr_lock_mux);
        wdev_record_rx_linked_list(0);
        wDevCtrl.rx_last->next = first;
        hal_mac_rx_set_dscr_reload();
        wdev_record_rx_linked_list(1);
        g_osi_funcs_p->_wifi_int_restore(g_intr_lock_mux, irq);
        for (timeout = 100001; hal_mac_rx_is_dscr_reload(); ) {
            if (!--timeout) {
                wdev_dump_rx_linked_list(first, last);
                break;
            }
        }

        if (!hal_mac_rx_read_rxdscrnext()) {
            desc = hal_mac_rx_get_last_dscr();
            if (desc != last && desc->next)
                hal_mac_rx_set_base(desc->next);
        }
    } else {
        wDevCtrl.rx_base = first;
        hal_mac_rx_set_base(first);
    }
    wDevCtrl.rx_last = last;
}

static void wDevProcessDirtyBuf(struct esf_dma_desc *desc)
{
    uint32_t *buf = (uint32_t *)desc->buf;
    uint32_t *end = (uint32_t *)((uint8_t *)desc->buf + desc->size);

    if (*end != WDEV_RX_BUF_MAGIC && desc->size != 0xffc) {
        WIFI_LOGE(52, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(5), "dirty buf %08x: %08x, %08x: %08x\n", buf, *buf, end,
                  *end);
        WDEV_ASSERT(0, 0xdad);
    }
}

WIFI_SLP_RX_IRAM_SECTION(53) void wDevCheckBlockError(struct esf_buf *eb)
{
    struct esf_dma_desc *desc;

    if (!(eb->rxinfo->flags & ESF_RX_INFO_AMPDU))
        return;

    if (eb->type != 7)
        return;

    for (desc = eb->desc; desc; desc = desc->next) {
        wDevProcessDirtyBuf(desc);
        if (eb->last_desc == desc)
            break;
    }
}

void wDev_Insert_KeyEntry(uint8_t alg, uint8_t ifidx, uint8_t keyidx, const uint8_t *addr, int keyslot,
                          const uint8_t *key, uint8_t keylen, uint32_t arg7, uint8_t arg8)
{
    struct wdev_key_entry entry;

    entry.alg = alg;
    entry.ifidx = ifidx;
    entry.keyidx = keyidx;
    memcpy(entry.addr, addr, sizeof(entry.addr));
    hal_crypto_set_key_entry(keyslot, key, keylen, &entry);
    if (ifidx < 2 && keyslot > 1)
        wDevCtrl.key_bitmap[ifidx] |= 1 << keyslot;

    hal_crypto_enable(entry.ifidx, entry.alg, arg7, arg8);
}

void wDev_remove_KeyEntry(uint32_t keyslot)
{
    uint32_t mask = ~(1 << keyslot);

    wDevCtrl.key_bitmap[0] &= mask;
    wDevCtrl.key_bitmap[1] &= mask;
    wDevCtrl.key_bitmap[3] &= mask;
    hal_crypto_clr_key_entry(keyslot);
}

void wDev_remove_KeyEntry_all_cnx(uint32_t ifidx, uint32_t keep)
{
    uint32_t keys = wDevCtrl.key_bitmap[ifidx] & ~keep;
    uint32_t keyslot;

    for (keyslot = 0; keyslot < 25; keyslot++) {
        if ((1 << keyslot) & keys)
            wDev_remove_KeyEntry(keyslot);
    }
}

void wDev_Crypto_Disable(uint32_t ifidx)
{
    uint32_t keys = wDevCtrl.key_bitmap[ifidx];

    wDevCtrl.key_bitmap[ifidx] = 0;
    hal_crypto_disable(ifidx, keys);
}

int wdev_set_csi_rx_cb(wifi_csi_cb_t cb, void *ctx)
{
    g_wdev_csi_rx = cb;
    g_wdev_csi_rx_ctx = ctx;

    return 0;
}

bool wdev_is_mgmt_hwdecr_enabled(uint8_t ifidx)
{
    return hal_crypto_mgmt_rx_enabled(ifidx);
}

int wdev_data_init(void)
{
    pTxRx = &TxRxCxt;
    lmacConfMib_ptr = &lmacConfMib;
    wDevCtrl_ptr = &wDevCtrl;
    wDevMacSleep_ptr = &wDevMacSleep;
    g_lmac_cnt_ptr = &g_lmac_cnt;
    pp_sig_cnt_ptr = &pp_sig_cnt;
    g_wifi_menuconfig_ptr = &g_wifi_menuconfig;
    g_eb_list_desc_ptr = &g_eb_list_desc;
    s_fragment_ptr = &s_fragment;
    if_ctrl_ptr = &if_ctrl;
    ap_no_lr_ptr = &ap_no_lr;
    rcLoRaSchedTbl_ptr = &rcLoRaSchedTbl;
    rc11NSchedTbl_ptr = &rc11NSchedTbl;
    rc11BSchedTbl_ptr = &rc11BSchedTbl;
    BasicOFDMSched_ptr = &BasicOFDMSched;
    trc_ctl_ptr = &trc_ctl;
    g_pm_cfg_ptr = &g_pm_cfg;
    g_pm_ptr = &g_pm;
    g_txop_queue_status_ptr = &g_txop_queue_status;
    g_pm_cnt_ptr = &g_pm_cnt;

    return 0;
}

int wdev_funcs_init(uint32_t flags)
{
    struct pp_wdev_funcs *funcs;

    printf("pp rom version: %s\n", esp_pp_rom_version_get());
    wdev_data_init();
    funcs = g_osi_funcs_p->_calloc_internal(1, sizeof(*funcs));
    pp_wdev_funcs = funcs;
    if (!funcs) {
        WIFI_LOGE(54, WIFI_LOG_MODULE_6, WIFI_LOG_SUBMODULE(0), "alloc pp wdev funcs fail\n");
        return ESP_ERR_NO_MEM;
    }

    funcs->pp_post = pp_post;
    funcs->wDev_ProcessFiq = wDev_ProcessFiq;
    funcs->rcUpdateTxDone = rcUpdateTxDone;
    funcs->rcUpdateTxDoneAmpdu2 = rcUpdateTxDoneAmpdu2;
    funcs->rcGetSched = rcGetSched;
    funcs->trc_isTxAmpduOperational = trc_isTxAmpduOperational;
    funcs->trc_tid_isTxAmpduOperational = trc_tid_isTxAmpduOperational;
    funcs->rcUpdateAckSnr = rcUpdateAckSnr;
    funcs->rcTxUpdatePer = rcTxUpdatePer;
    funcs->rcLowerSched = rcLowerSched;
    funcs->rcClearCurSched = rcClearCurSched;
    funcs->rcClearCurStat = rcClearCurStat;
    funcs->rcAmpduLowerRate = rcAmpduLowerRate;
    funcs->TRC_AMPDU_PER_DOWN_THRESHOLD = TRC_AMPDU_PER_DOWN_THRESHOLD;
    funcs->rssi_margin = rssi_margin;
    funcs->trcAmpduSetState = trcAmpduSetState;
    funcs->trc_SetTxAmpduState = trc_SetTxAmpduState;
    funcs->trc_onAmpduOp = trc_onAmpduOp;
    funcs->rcClearCurAMPDUSched = rcClearCurAMPDUSched;
    funcs->rcSetTxAmpduLimit = rcSetTxAmpduLimit;
    funcs->rx11NRate2AMPDULimit = rx11NRate2AMPDULimit;
    funcs->trc_calc_duration = trc_calc_duration;
    funcs->TRC_AMPDU_PER_UP_THRESHOLD = TRC_AMPDU_PER_UP_THRESHOLD;
    funcs->rcUpdateRate = rcUpdateRate;
    funcs->hal_mac_is_low_rate_enabled = hal_mac_is_low_rate_enabled;
    funcs->TRC_PER_IS_GOOD = TRC_PER_IS_GOOD;
    funcs->rcUpSched = rcUpSched;
    funcs->GetAccess = GetAccess;
    funcs->lmacRecycleMPDU = lmacRecycleMPDU;
    funcs->lmacEndFrameExchangeSequence = lmacEndFrameExchangeSequence;
    funcs->lmacMSDUAged = lmacMSDUAged;
    funcs->lmacAdjustTimestamp = lmacAdjustTimestamp;
    funcs->lmacTxFrame = lmacTxFrame;
    funcs->lmacTxDone = lmacTxDone;
    funcs->is_lmac_idle = is_lmac_idle;
    funcs->pp_process_hmac_waiting_txq = pp_process_hmac_waiting_txq;
    funcs->ppTask = ppTask;
    funcs->ppCalFrameTimes = ppCalFrameTimes;
    funcs->ppTxFragmentProc = ppTxFragmentProc;
    funcs->ppAssembleMicHdr = ppAssembleMicHdr;
    funcs->ppCalTkipMic = ppCalTkipMic;
    funcs->ppCalTxopDur = ppCalTxopDur;
    funcs->ppTxProtoProc = ppTxProtoProc;
    funcs->ppTxPkt = ppTxPkt;
    funcs->ppProcessTxQ = ppProcessTxQ;
    funcs->ppResumeTxAMPDU = ppResumeTxAMPDU;
    funcs->ppCalSubFrameLength = ppCalSubFrameLength;
    funcs->ppEmptyDelimiterLength = ppEmptyDelimiterLength;
    funcs->ppSubFromAMPDU = ppSubFromAMPDU;
    funcs->ppCalTxAMPDULength = ppCalTxAMPDULength;
    funcs->ppResortTxAMPDU = ppResortTxAMPDU;
    funcs->ppSearchTxframe = ppSearchTxframe;
    funcs->ppSearchTxQueue = ppSearchTxQueue;
    funcs->ppMapTxQueue = ppMapTxQueue;
    funcs->ppProcTxSecFrame = ppProcTxSecFrame;
    funcs->lmacIsIdle = lmacIsIdle;
    funcs->ppEnqueueTxDone = ppEnqueueTxDone;
    funcs->lmacIsLongFrame = lmacIsLongFrame;
    funcs->lmacSetTxFrame = lmacSetTxFrame;
    funcs->hal_mac_tx_set_ppdu = hal_mac_tx_set_ppdu;
    funcs->ppRecordBarRRC = ppRecordBarRRC;
    funcs->lmacRequestTxopQueue = lmacRequestTxopQueue;
    funcs->lmacReleaseTxopQueue = lmacReleaseTxopQueue;
    funcs->ppRecycleAmpdu = ppRecycleAmpdu;
    funcs->lmacDiscardAgedMSDU = lmacDiscardAgedMSDU;
    funcs->lmacDiscardMSDU = lmacDiscardMSDU;
    funcs->ppDequeueTxQ = ppDequeueTxQ;
    funcs->hal_mac_tx_get_blockack = hal_mac_tx_get_blockack;
    funcs->lmacReachShortLimit = lmacReachShortLimit;
    funcs->lmacReachLongLimit = lmacReachLongLimit;
    funcs->ppTxqUpdateBitmap = ppTxqUpdateBitmap;
    funcs->ppReSendBar = ppReSendBar;
    funcs->ppRegressAmpdu = ppRegressAmpdu;
    funcs->lmacRetryTxFrame = lmacRetryTxFrame;
    funcs->lmacEndRetryAMPDUFail = lmacEndRetryAMPDUFail;
    funcs->RC_GetBlockAckTime = RC_GetBlockAckTime;
    funcs->esf_buf_recycle = esf_buf_recycle;
    funcs->esf_buf_recycle_default_handler = esf_buf_recycle_default_handler;
    funcs->ppGetTxframe = ppGetTxframe;
    funcs->ppSelectNextQueue = ppSelectNextQueue;
    funcs->ppDisableQueue = ppDisableQueue;
    funcs->ppProcessWaitingQueue = ppProcessWaitingQueue;
    funcs->pm_on_data_tx = pm_on_data_tx;
    funcs->ppAMPDU2Normal = ppAMPDU2Normal;
    funcs->pm_is_waked = pm_is_waked;
    funcs->ppCheckTxAMPDUlength = ppCheckTxAMPDUlength;
    funcs->ppAssembleAMPDU = ppAssembleAMPDU;
    funcs->rcGetAmpduSched = rcGetAmpduSched;
    funcs->ppFillAMPDUBar = ppFillAMPDUBar;
    funcs->pp_timer_do_process = pp_timer_do_process;
    funcs->ppRxPkt = ppRxPkt;
    funcs->ppProcTxCallback = ppProcTxCallback;
    funcs->ppProcTxDone = ppProcTxDone;
    funcs->ppProcessRxPktHdr = ppProcessRxPktHdr;
    funcs->lmacProcessTxTimeout = lmacProcessTxTimeout;
    funcs->lmacProcessTxComplete = lmacProcessTxComplete;
    funcs->lmacProcessCollisions_task = lmacProcessCollisions_task;
    funcs->wdevProcessRxSucDataAll = wdevProcessRxSucDataAll;
    funcs->rc_get_trc = rc_get_trc;
    funcs->esf_buf_alloc = esf_buf_alloc;
    funcs->esf_buf_alloc_dynamic = esf_buf_alloc_dynamic;
    funcs->esf_buf_alloc_default_handler = esf_buf_alloc_default_handler;
    funcs->esf_buf_alloc_dynamic_default_handler = esf_buf_alloc_dynamic_default_handler;
    funcs->ppRxProtoProc = ppRxProtoProc;
    funcs->pp_hdrsize = pp_hdrsize;
    funcs->rcUpdateRxDone = rcUpdateRxDone;
    funcs->pm_on_data_rx = pm_on_data_rx;
    funcs->pm_sleep_for = pm_sleep_for;
    funcs->pm_on_beacon_rx = pm_on_beacon_rx;
    funcs->ppRxFragmentProc = ppRxFragmentProc;
    funcs->ppRecycleRxPkt = ppRecycleRxPkt;
    funcs->wDev_AppendRxBlocks = wDev_AppendRxBlocks;
    funcs->ppEnqueueRxq = ppEnqueueRxq;
    funcs->ppDequeueRxq_Locked = ppDequeueRxq_Locked;
    funcs->wDevCheckBlockError = wDevCheckBlockError;
    funcs->wDev_IndicateCtrlFrame = wDev_IndicateCtrlFrame;
    funcs->wDev_IndicateFrame = wDev_IndicateFrame;
    funcs->wDev_DiscardFrame = wDev_DiscardFrame;
    funcs->wdev_csi_len_align = wdev_csi_len_align;
    funcs->wdev_csi_hw_bug_check = wdev_csi_hw_bug_check;
    funcs->wdev_csi_rx_process = wdev_csi_rx_process;
    funcs->lmacRxDone = lmacRxDone;
    funcs->fn480 = NULL;
    funcs->wDev_SnifferRxAmpdu = wDev_SnifferRxAmpdu;
    funcs->ic_interface_enabled = ic_interface_enabled;
    funcs->ic_obtain_key = ic_obtain_key;
    funcs->ic_get_key = ic_get_key;
    funcs->wDev_ProcessRxSucData = wDev_ProcessRxSucData;
    funcs->wDev_SnifferRxData = wDev_SnifferRxData;
    funcs->wdev_mac_sleep = wdev_mac_sleep;
    funcs->wdev_mac_wakeup = wdev_mac_wakeup;
    funcs->wdev_mac_reg_store = wdev_mac_reg_store;
    funcs->wdev_mac_reg_load = wdev_mac_reg_load;
    funcs->wdev_mac_special_reg_store = wdev_mac_special_reg_store;
    funcs->wdev_mac_special_reg_load = wdev_mac_special_reg_load;
    funcs->wdev_bank_store = wdev_bank_store;
    funcs->wdev_bank_load = wdev_bank_load;
    funcs->wdev_is_data_in_rxlist = wdev_is_data_in_rxlist;
    funcs->hal_mac_is_dma_enable = hal_mac_is_dma_enable;
    funcs->ic_get_trc = ic_get_trc;
    funcs->rc_get_trc_by_index = rc_get_trc_by_index;
    funcs->pp_coex_tx_request = pp_coex_tx_request;
    funcs->pm_on_tbtt = pm_on_tbtt;
    funcs->pm_enable_active_timer = pm_enable_active_timer;
    funcs->pm_send_nullfunc = pm_send_nullfunc;
    funcs->pm_dream = pm_dream;
    funcs->pm_disable_dream_timer = pm_disable_dream_timer;
    funcs->pm_enable_dream_timer = pm_enable_dream_timer;
    funcs->pm_pend_noise_check = pm_pend_noise_check;
    funcs->pm_mac_wakeup = pm_mac_wakeup;
    funcs->pm_mac_sleep = pm_mac_sleep;
    funcs->ic_mac_init = ic_mac_init;
    funcs->ic_mac_deinit = ic_mac_deinit;
    funcs->pm_disable_sleep_delay_timer = pm_disable_sleep_delay_timer;
    funcs->pm_sleep = pm_sleep;
    funcs->pm_check_state = pm_check_state;
    funcs->pm_update_params = pm_update_params;
    funcs->pm_set_next_tbtt = pm_set_next_tbtt;
    funcs->pm_mesh_set_next_tbtt = pm_mesh_set_next_tbtt;
    funcs->pm_coex_tbtt_process = pm_coex_tbtt_process;
    funcs->pm_tbtt_process = pm_tbtt_process;
    funcs->pm_go_to_wake = pm_go_to_wake;
    funcs->pm_rx_beacon_process = pm_rx_beacon_process;
    funcs->pm_beacon_misc_process = pm_beacon_misc_process;
    funcs->pm_local_tsf_process = pm_local_tsf_process;
    funcs->pm_set_beacon_filter = pm_set_beacon_filter;
    funcs->pm_is_in_wifi_slice_threshold = pm_is_in_wifi_slice_threshold;
    funcs->pm_parse_beacon = pm_parse_beacon;
    funcs->pm_update_next_tbtt = pm_update_next_tbtt;
    funcs->pm_process_tim = pm_process_tim;
    funcs->pm_rx_data_process = pm_rx_data_process;
    funcs->pm_hmac_rx_data_process = pm_hmac_rx_data_process;
    funcs->pm_enable_sleep_delay_timer = pm_enable_sleep_delay_timer;
    funcs->config_is_cache_tx_buf_enabled = config_is_cache_tx_buf_enabled;
    funcs->ppDequeueTxDone_Locked = ppDequeueTxDone_Locked;
    funcs->pp_coex_tx_release = pp_coex_tx_release;
    funcs->trc_onPPTxDone = trc_onPPTxDone;
    funcs->pm_tx_data_done_process = pm_tx_data_done_process;
    funcs->ppMapWaitTxq = ppMapWaitTxq;
    funcs->fn712 = NULL;
    funcs->pp_default_event_handler = pp_default_event_handler;
    funcs->phy_get_max_pwr = phy_get_max_pwr;
    funcs->mac_tx_set_hesig = mac_tx_set_hesig;
    funcs->mac_tx_set_plcp0 = mac_tx_set_plcp0;
    funcs->mac_tx_set_plcp1 = mac_tx_set_plcp1;
    funcs->fn756 = NULL;
    funcs->fn988 = NULL;
    funcs->mac_tx_set_tb = mac_tx_set_tb;
    funcs->mac_tx_set_mplen = mac_tx_set_mplen;
    funcs->pm_on_isr = pm_on_isr;
    funcs->pm_wake_up = pm_wake_up;
    funcs->pm_wake_done = pm_wake_done;
    funcs->he_get_min_subframe_len_dcm = he_get_min_subframe_len_dcm;
    funcs->ic_get_he_rts_threshold_bytes = ic_get_he_rts_threshold_bytes;
    funcs->fn792 = NULL;
    funcs->ppRemoveHTC = ppRemoveHTC;
    funcs->fn940 = NULL;
    funcs->phy_is_low_rate_enabled = phy_is_low_rate_enabled;
    funcs->ppCheckTxIdle = ppCheckTxIdle;
    funcs->pm_update_by_connectionless_status = pm_update_by_connectionless_status;
    funcs->pm_enable_disconnected_sleep_delay_timer = pm_enable_disconnected_sleep_delay_timer;
    funcs->lmac_update_tx_statistic = lmac_update_tx_statistic;
    funcs->pm_enable_beacon_monitor_timer = pm_enable_beacon_monitor_timer;
    funcs->pm_disable_beacon_monitor_timer = pm_disable_beacon_monitor_timer;
    funcs->esp_wifi_sta_report_bsscolor_collision = esp_wifi_sta_report_bsscolor_collision;
    funcs->fn972 = NULL;
    funcs->pm_on_data_tx_done = pm_on_data_tx_done;
    funcs->hal_get_tsf_time = hal_get_tsf_time;
    funcs->ppCheckTxQIdle = ppCheckTxQIdle;
    funcs->pm_tx_done_itwt_process = pm_tx_done_itwt_process;
    funcs->lmacProcessShortFrameSuccess = lmacProcessShortFrameSuccess;
    funcs->lmacProcessLongFrameSuccess = lmacProcessLongFrameSuccess;
    funcs->lmacProcessLongRetryFail = lmacProcessLongRetryFail;
    funcs->lmacProcessShortRetryFail = lmacProcessShortRetryFail;
    funcs->get_estimated_batime = get_estimated_batime;
    funcs->is_use_muedca = is_use_muedca;
    funcs->hal_mac_tx_clr_mplen = hal_mac_tx_clr_mplen;
    funcs->hal_mac_get_txq_state = hal_mac_get_txq_state;
    funcs->hal_mac_clr_txq_state = hal_mac_clr_txq_state;
    funcs->hal_mac_get_txq_complete = hal_mac_get_txq_complete;
    funcs->lmacProcessTxSuccess = lmacProcessTxSuccess;
    funcs->lmacProcessTxRtsError = lmacProcessTxRtsError;
    funcs->lmacProcessCtsTimeout = lmacProcessCtsTimeout;
    funcs->lmacProcessAckTimeout = lmacProcessAckTimeout;
    funcs->lmacProcessTxError = lmacProcessTxError;
    funcs->rutype2str = rutype2str;
    funcs->ht_get_min_subframe_len = ht_get_min_subframe_len;
    funcs->pm_mac_try_enable_modem_state = pm_mac_try_enable_modem_state;
    funcs->ppSelectTxFormat = ppSelectTxFormat;
    funcs->ppCertSetRate = ppCertSetRate;
    funcs->ppHEAMPDU2Normal = ppHEAMPDU2Normal;
    funcs->ppCalTxHEAMPDULength = ppCalTxHEAMPDULength;
    funcs->ppCalTxHESMPDULength = ppCalTxHESMPDULength;
    funcs->rcGetRate = rcGetRate;
    funcs->rcGetSMPDURate = rcGetSMPDURate;
    funcs->rcGetDCMMaxRate = rcGetDCMMaxRate;
    funcs->ppCheckTxHEAMPDUlength = ppCheckTxHEAMPDUlength;
    funcs->rx11AXRate2AMPDULimit = rx11AXRate2AMPDULimit;
    funcs->ppCalDeliNum = ppCalDeliNum;
    funcs->ppAdd2AMPDUTail = ppAdd2AMPDUTail;
    funcs->lmacProcessTxopQComplete = lmacProcessTxopQComplete;
    funcs->mac_tx_set_txop_q = mac_tx_set_txop_q;
    funcs->wdevProcessModemStateRxBeacon = wdevProcessModemStateRxBeacon;
    funcs->pm_on_mac_modem_beacon_miss = pm_on_mac_modem_beacon_miss;
    funcs->esp_test_tx_enab_statistics = esp_test_tx_enab_statistics;
    funcs->esp_test_tx_count_retry = esp_test_tx_count_retry;
    funcs->esp_test_tx_process_txq_state = esp_test_tx_process_txq_state;
    funcs->esp_test_tx_tb_complete = esp_test_tx_tb_complete;
    funcs->esp_test_rx_process_complete = esp_test_rx_process_complete;
    funcs->esp_test_set_rx_error_occurs = esp_test_set_rx_error_occurs;
    funcs->esp_test_rx_parse_mu = esp_test_rx_parse_mu;

    if (flags & 4)
        funcs->wDev_record_ftm_data = wDev_record_ftm_data;
    else
        funcs->wDev_record_ftm_data = NULL;
    if (flags & 8) {
        funcs->lmac_record_txtime = lmac_record_txtime;
        funcs->wDev_ftm_set_t1t4 = wDev_ftm_set_t1t4;
    } else {
        funcs->lmac_record_txtime = NULL;
        funcs->wDev_ftm_set_t1t4 = NULL;
    }

    return 0;
}

int wdev_funcs_deinit(void)
{
    if (pp_wdev_funcs) {
        g_osi_funcs_p->_free(pp_wdev_funcs);
        pp_wdev_funcs = NULL;
    }

    return 0;
}
