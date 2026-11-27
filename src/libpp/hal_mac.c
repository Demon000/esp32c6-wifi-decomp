#include <stdbool.h>
#include <stdint.h>

#include "ieee80211.h"
#include "pm_types.h"
#include "pp_api.h"
#include "pp_types.h"
#include "wdev_types.h"
#include "wifi_mac_reg.h"
#include "wifi_osi.h"
#include "wifi_pwr_reg.h"

/* Ethertypes and IPv4 values the receive filters of mac_last_rxbuf_init()
 * compare, as the bytes appear in the frame. */
#define RXBUF_FILTER_ETHERTYPE_ARP 0x0608
#define RXBUF_FILTER_ETHERTYPE_0808 0x0808
#define RXBUF_FILTER_ETHERTYPE_EAPOL 0x8e88
#define RXBUF_FILTER_DHCP_SERVER_TO_CLIENT 0x44004300
#define RXBUF_FILTER_DHCP_CLIENT_TO_SERVER 0x43004400
#define RXBUF_FILTER_IP_PROTO_ICMP 1

#define LLC_SNAP_ETHERTYPE_OFFSET 6
#define LLC_SNAP_IP_PROTO_OFFSET 17
#define LLC_SNAP_UDP_PORTS_OFFSET 28

extern void hal_set_tx_pti(uint8_t queue, uint8_t pti, uint8_t pti1, uint8_t pti2, uint8_t pti3, uint8_t pti4,
                           uint16_t arg);
extern void phy_disable_low_rate(void);
extern void phy_enable_low_rate(void);
extern bool phy_is_low_rate_enabled(void);
extern void hal_he_set_bbrxhung_time(int low_rate);
extern void hal_he_set_mac_delay(void);
extern void hal_he_set_ack_rate(int rate);
extern void hal_he_init(void);
extern void hal_set_rx_active_pti(uint8_t pti);
extern void hal_set_rx_ack_pti(uint8_t pti);
extern void hal_set_wifi_default_pti(uint8_t pti);
extern void hal_set_ofdma_sequence_pti(void);
extern void hal_coex_pti_init(void);
extern void hal_disable_sta_tsf(void);
extern void hal_timer_update_by_rtc(bool enable, uint32_t cycle_time);
extern void wDev_reset_bcnSendTick(void);
extern uint32_t pm_get_tx_blocks_retention_mask(void);
extern bool pm_is_waked(void);
extern void lmacDisableTransmit(uint8_t queue);
extern void ets_delay_us(uint32_t us);
extern void hal_mac_rate_autoack_init(void);
extern void hal_crypto_init(void);
extern void hal_attenna_init(void);

uint32_t g_mac_deinit_count;
uint8_t g_mac_deinit_rxing;
uint8_t g_mac_deinit_txing;

int mac_tx_set_duration(struct lmac_txq *txq)
{
    struct esf_buf *eb = txq->eb;
    struct ieee80211_frame *wh = (struct ieee80211_frame *)eb->desc->buf;

    if (eb->bit13)
        wh = (struct ieee80211_frame *)((uint8_t *)wh + 8);

    uint32_t duration = wh->i_dur << WIFI_TXQ_DURATION_HI_S | wh->i_dur;

    WIFI_TXQ_DURATION_REG(txq->queue) = duration;

    return 0;
}

WIFI_EXTRA_IRAM_SECTION(2) int mac_tx_set_pti(struct lmac_txq *txq)
{
    struct esf_buf *eb = txq->eb;
    uint8_t pti = eb->txinfo->pti;
    uint8_t coex_pti = pti;

    g_osi_funcs_p->_coex_pti_get(1, &coex_pti);

    uint8_t frame_pti = eb->txinfo->pti;

    hal_set_tx_pti(txq->queue, coex_pti < pti ? coex_pti : pti, frame_pti, frame_pti, frame_pti, frame_pti,
                   eb->txinfo->half34);

    return 0;
}

void hal_mac_set_txq_invalid(uint8_t queue)
{
    WIFI_TXQ_PLCP0_REG(queue) &= ~WIFI_TXQ_PLCP0_VALID_M;
}

bool hal_mac_is_txq_valid(uint8_t queue)
{
    return (WIFI_TXQ_PLCP0_REG(queue) >> 30) & 1;
}

bool hal_mac_is_txq_enabled(uint8_t queue)
{
    return WIFI_TXQ_PLCP0_REG(queue) >> 31;
}

WIFI_IRAM_SECTION(3) uint32_t hal_random(void)
{
    return g_osi_funcs_p->_rand();
}

uint32_t hal_now(void)
{
    return WIFI_PWR_NOW_REG;
}

int hal_mac_tx_set_cca(uint32_t cca)
{
    WIFI_REG_SET_FIELD(WIFI_MAC_TX_CCA_REG, WIFI_MAC_TX_CCA, cca);

    return 0;
}

void hal_mac_disable_low_rate(void)
{
    phy_disable_low_rate();
    WIFI_MAC_REG_044C = 0x00090a0b;
    WIFI_MAC_REG_0450 = 0x00050100;
    WIFI_MAC_REG_0440 = 0x00090a0b;
    WIFI_MAC_REG_0444 = 0x00050100;
    hal_he_set_bbrxhung_time(0);
}

void hal_mac_enable_low_rate(void)
{
    phy_enable_low_rate();
    WIFI_MAC_REG_044C = 0x0b0b0b0b;
    WIFI_MAC_REG_0450 = 0x0b0b0b0b;
    WIFI_MAC_REG_0440 = 0x0b0b0b0b;
    WIFI_MAC_REG_0444 = 0x0b0b0b0b;
    hal_he_set_bbrxhung_time(1);
}

WIFI_IRAM_SECTION(4) bool hal_mac_is_low_rate_enabled(void)
{
    return phy_is_low_rate_enabled();
}

void mac_rxbuf_init(void)
{
    WIFI_MAC_REG_007C &= ~WIFI_MAC_REG_007C_BITS0_M;
    WIFI_MAC_RX_BASE_DSCR_REG = (uint32_t)wDevCtrl.rx_base;
}

uint32_t hal_disable_mac(void)
{
    WIFI_MAC_CTRL_REG |= WIFI_MAC_DISABLE_M;

    uint32_t int_ena = WIFI_MAC_INT_ENA_REG;

    WIFI_MAC_INT_ENA_REG = 0;
    WIFI_MAC_REG_0C44 = 0;
    WIFI_MAC_REG_0C30 = 0;

    return int_ena;
}

void hal_enable_mac(uint32_t int_ena)
{
    WIFI_MAC_CTRL_REG &= ~WIFI_MAC_DISABLE_M;
    WIFI_MAC_INT_ENA_REG = int_ena;
}

WIFI_SLP_IRAM_SECTION(5) uint32_t hal_mac_rx_read_rxdscrlast(void)
{
    return WIFI_MAC_RX_LAST_DSCR_REG;
}

WIFI_SLP_RX_IRAM_SECTION(6) uint32_t hal_mac_rx_read_rxdscrnext(void)
{
    return WIFI_MAC_RX_NEXT_DSCR_REG;
}

WIFI_SLP_RX_IRAM_SECTION(7) void hal_mac_rx_set_base(uint32_t base)
{
    WIFI_MAC_RX_BASE_DSCR_REG = base;
}

void mac_txrx_init(void)
{
    WIFI_MAC_REG_0C8C |= 0x8080a000;
    WIFI_MAC_REG_0C8C |= 0x00001000;
    WIFI_MAC_REG_0C8C |= 0x10000000;
    WIFI_MAC_REG_0C98 &= ~0x00000008;
    WIFI_MAC_REG_00F8 &= ~0xffff0000;
    WIFI_MAC_REG_00FC &= ~0xffff0000;
    WIFI_MAC_REG_0100 &= ~0xffff0000;
    WIFI_MAC_REG_0104 &= ~0xffff0000;
    WIFI_MAC_REG_00F8 |= 0x01000000;
    WIFI_MAC_REG_00FC |= 0x01000000;
    WIFI_MAC_REG_00F8 |= 0x04000000;
    WIFI_MAC_REG_00FC |= 0x04000000;
    WIFI_MAC_REG_0C8C |= 0x00000200;
    WIFI_MAC_REG_0110 |= 0x00000001;
    WIFI_MAC_REG_0110 |= 0x00000010;
    WIFI_MAC_REG_0114 |= 0x80000000;
    WIFI_MAC_REG_0114 = (WIFI_MAC_REG_0114 & ~0x0ff00000) | 0x01b00000;
    WIFI_MAC_REG_0C9C |= 0x00000003;
    hal_he_set_mac_delay();
    hal_he_set_ack_rate(0);
    hal_he_set_bbrxhung_time(0);
    WIFI_MAC_REG_0C1C |= 0x80000000;
    WIFI_MAC_REG_0C1C |= 0x40000000;
    WIFI_MAC_REG_0C20 = (WIFI_MAC_REG_0C20 & ~0x00000fff) | 0x000000f0;
    WIFI_MAC_REG_0C24 = (WIFI_MAC_REG_0C24 & ~0x00000fff) | 0x000000f0;
    WIFI_MAC_REG_0CA4 = (WIFI_MAC_REG_0CA4 & ~0x000000f0) | 0x00000040;
    WIFI_MAC_REG_0C60 |= 0x7fff0000;
    WIFI_MAC_REG_0C60 |= 0x80000000;
    WIFI_MAC_REG_0308 |= 0x00000002;
    WIFI_MAC_RX_CTRL_REG &= ~WIFI_MAC_RX_EN_M;
}

int hal_mac_rx_set_policy(uint8_t ifidx, uint8_t type, uint8_t bssid_mode, int bit16)
{
    if (ifidx >= WIFI_MAC_RX_POLICY_NUM)
        return -1;

    volatile uint32_t *policy = &WIFI_MAC_RX_POLICY_REG(ifidx);

    if (type < 2)
        *policy &= ~(BIT(10) | BIT(4));
    else
        *policy |= BIT(10) | BIT(4);

    if (ifidx == 1)
        WIFI_MAC_BSSID_HI_REG(1) |= WIFI_MAC_BSSID_BIT30_M;
    else
        WIFI_MAC_BSSID_HI_REG(ifidx) &= ~WIFI_MAC_BSSID_BIT30_M;

    if (bssid_mode == 0) {
        *policy &= ~BIT(6);
        WIFI_MAC_BSSID_HI_REG(ifidx) &= ~WIFI_MAC_BSSID_VALID_M;
    } else if (bssid_mode == 1) {
        *policy &= ~BIT(6);
        WIFI_MAC_BSSID_HI_REG(ifidx) |= WIFI_MAC_BSSID_VALID_M;
    } else {
        *policy |= BIT(6);
    }

    if (!bit16) {
        WIFI_MAC_ADDR_HI_REG(ifidx) &= ~WIFI_MAC_ADDR_VALID_M;
        return 0;
    }

    WIFI_MAC_ADDR_HI_REG(ifidx) |= WIFI_MAC_ADDR_VALID_M;

    return 0;
}

void hal_mac_set_rxq_policy(uint32_t ifidx, bool enable)
{
    volatile uint32_t *policy = &WIFI_MAC_RX_POLICY_REG(ifidx);

    if (enable) {
        *policy |= BIT(8);
        *policy |= WIFI_MAC_RX_POLICY_BSSID_CHECK_M;
    } else {
        *policy &= ~BIT(8);
        *policy &= ~WIFI_MAC_RX_POLICY_BSSID_CHECK_M;
    }
}

void mac_last_rxbuf_init(void)
{
    WIFI_MAC_RXBUF_FILTER_CONF_REG(0) = WIFI_MAC_RXBUF_FILTER_BITS12 | LLC_SNAP_ETHERTYPE_OFFSET;
    WIFI_MAC_RXBUF_FILTER_VALUE_REG(0) = RXBUF_FILTER_ETHERTYPE_ARP;
    WIFI_MAC_RXBUF_FILTER_MASK_REG(0) = 0xffff;
    WIFI_MAC_RXBUF_FILTER_CONF_REG(1) = WIFI_MAC_RXBUF_FILTER_BITS12 | LLC_SNAP_ETHERTYPE_OFFSET;
    WIFI_MAC_RXBUF_FILTER_VALUE_REG(1) = RXBUF_FILTER_ETHERTYPE_0808;
    WIFI_MAC_RXBUF_FILTER_MASK_REG(1) = 0xffff;
    WIFI_MAC_RXBUF_FILTER_CONF_REG(2) = WIFI_MAC_RXBUF_FILTER_BITS12 | LLC_SNAP_ETHERTYPE_OFFSET;
    WIFI_MAC_RXBUF_FILTER_VALUE_REG(2) = RXBUF_FILTER_ETHERTYPE_EAPOL;
    WIFI_MAC_RXBUF_FILTER_MASK_REG(2) = 0xffff;
    WIFI_MAC_RXBUF_FILTER_CONF_REG(3) = WIFI_MAC_RXBUF_FILTER_BITS12 | LLC_SNAP_UDP_PORTS_OFFSET;
    WIFI_MAC_RXBUF_FILTER_VALUE_REG(3) = RXBUF_FILTER_DHCP_SERVER_TO_CLIENT;
    WIFI_MAC_RXBUF_FILTER_MASK_REG(3) = 0xffffffff;
    WIFI_MAC_RXBUF_FILTER_CONF_REG(4) = WIFI_MAC_RXBUF_FILTER_BITS12 | LLC_SNAP_UDP_PORTS_OFFSET;
    WIFI_MAC_RXBUF_FILTER_VALUE_REG(4) = RXBUF_FILTER_DHCP_CLIENT_TO_SERVER;
    WIFI_MAC_RXBUF_FILTER_MASK_REG(4) = 0xffffffff;
    WIFI_MAC_RXBUF_FILTER_CONF_REG(5) = WIFI_MAC_RXBUF_FILTER_BITS12 | LLC_SNAP_IP_PROTO_OFFSET;
    WIFI_MAC_RXBUF_FILTER_VALUE_REG(5) = RXBUF_FILTER_IP_PROTO_ICMP;
    WIFI_MAC_RXBUF_FILTER_MASK_REG(5) = 0xff;
    WIFI_MAC_REG_011C |= 0x00003f00;
    WIFI_MAC_REG_011C |= 0x0000007e;
    WIFI_MAC_REG_0098 |= 0x08000000;
}

void mac_rxbuf_disable(void)
{
}

void hal_deinit(void)
{
    hal_set_rx_active_pti(0);
    hal_set_rx_ack_pti(0);
    hal_set_wifi_default_pti(0);
    WIFI_MAC_REG_0308 |= 0x00000001;
    WIFI_MAC_INT_ENA_REG &= 0xe657861f;
    WIFI_MAC_INT_ENA_REG = 0;
    WIFI_MAC_INT_CLR_REG = 0xffffffff;
    WIFI_MAC_RESET_REG |= WIFI_MAC_RESET_M;

    while (!(WIFI_MAC_RESET_REG & WIFI_MAC_RESET_DONE_M))
        ;
}

IRAM_SECTION(8) bool hal_mac_is_dma_enable(void)
{
    return false;
}

IRAM_SECTION(9) uint32_t hal_mac_interrupt_get_event(void)
{
    return WIFI_MAC_INT_ST_REG;
}

IRAM_SECTION(10) void hal_mac_interrupt_clr_event(uint32_t events)
{
    WIFI_MAC_INT_CLR_REG = events;
}

IRAM_SECTION(11) void hal_mac_interrupt_clr_watchdog(void)
{
    WIFI_MAC_INT_CLR_REG |= WIFI_MAC_WATCHDOG_INT_M;
}

void hal_mac_set_addr(uint32_t ifidx, const uint8_t *addr)
{
    WIFI_MAC_ADDR_LO_REG(ifidx) = addr[0] | addr[1] << 8 | addr[2] << 16 | addr[3] << 24;

    uint32_t hi = addr[4] | addr[5] << 8;

    WIFI_MAC_ADDR_HI_REG(ifidx) = hi;
    WIFI_MAC_ADDR_HI_REG(ifidx) |= WIFI_MAC_ADDR_VALID_M;
}

void hal_mac_set_bssid(uint32_t n, const uint8_t *bssid)
{
    uint32_t lo = bssid[0] | bssid[1] << 8 | bssid[2] << 16 | bssid[3] << 24;

    WIFI_MAC_BSSID_HI_REG(n) &= ~WIFI_MAC_BSSID_VALID_M;
    WIFI_MAC_BSSID_LO_REG(n) = lo;
    WIFI_REG_SET_FIELD(WIFI_MAC_BSSID_HI_REG(n), WIFI_MAC_BSSID_HI, bssid[4] | bssid[5] << 8);
    WIFI_MAC_BSSID_HI_REG(n) |= WIFI_MAC_BSSID_VALID_M;
}

void hal_mac_clr_bssid(uint32_t n)
{
    WIFI_MAC_BSSID_HI_REG(n) &= ~WIFI_MAC_BSSID_VALID_M;
}

uint64_t hal_mac_tsf_get_time(uint32_t n)
{
    uint64_t time;

    switch (n) {
    case 0:
        WIFI_PWR_TSF_CTRL_REG |= WIFI_PWR_TSF_READ_M(1);
        time = WIFI_PWR_TSF_LO_REG;
        WIFI_PWR_TSF_CTRL_REG &= ~WIFI_PWR_TSF_READ_M(1);
        break;
    case 1:
        WIFI_PWR_TSF_CTRL_REG |= WIFI_PWR_TSF_READ_M(2);
        time = (uint64_t)WIFI_PWR_TSF_HI_REG << 32;
        time |= WIFI_PWR_TSF_LO_REG;
        WIFI_PWR_TSF_CTRL_REG &= ~WIFI_PWR_TSF_READ_M(2);
        break;
    default:
        return 0;
    }

    return time;
}

void wDev_Mesh_Disable_Tsf(void)
{
    hal_disable_sta_tsf();
}

IRAM_SECTION(12) uint64_t hal_get_tsf_time(uint32_t n)
{
    uint32_t lo, hi;

    if (n == 0) {
        WIFI_PWR_TSF_CTRL_REG |= WIFI_PWR_TSF_READ_M(0);
        hi = WIFI_PWR_TSF_HI_REG;
        lo = WIFI_PWR_TSF_LO_REG;
        WIFI_PWR_TSF_CTRL_REG &= ~WIFI_PWR_TSF_READ_M(0);
    } else {
        WIFI_PWR_TSF_CTRL_REG |= WIFI_PWR_TSF_READ_M(1);
        hi = WIFI_PWR_TSF_HI_REG;
        lo = WIFI_PWR_TSF_LO_REG;
        WIFI_PWR_TSF_CTRL_REG &= ~WIFI_PWR_TSF_READ_M(1);
    }

    return (uint64_t)hi << 32 | lo;
}

void hal_mac_tsf_set_time(uint32_t n, uint64_t tsf)
{
    switch (n) {
    case 1:
        WIFI_PWR_TSF_LOAD_LO_REG = tsf;
        WIFI_PWR_TSF_LOAD_HI_REG = tsf >> 32;
        WIFI_PWR_TSF_CTRL_REG |= WIFI_PWR_TSF_LOAD_M(1);
        /* fall through */
    case 2:
        WIFI_PWR_TSF_LOAD_LO_REG = tsf;
        WIFI_PWR_TSF_LOAD_HI_REG = tsf >> 32;
        WIFI_PWR_TSF_CTRL_REG |= WIFI_PWR_TSF_LOAD_M(3);
        break;
    }
}

void hal_enable_sta_btwt_tsf(bool enable)
{
    if (enable) {
        WIFI_PWR_TSF_CONF0_REG(3) |= WIFI_PWR_TSF_EN_M | WIFI_PWR_TSF_BIT27_M;
        WIFI_REG_SET_FIELD(WIFI_PWR_TSF_CONF0_REG(3), WIFI_PWR_TSF_BITS19, 1);
    } else {
        WIFI_PWR_TSF_CONF0_REG(3) &= ~(WIFI_PWR_TSF_EN_M | WIFI_PWR_TSF_BIT27_M);
        WIFI_PWR_TSF_CONF0_REG(3) &= ~WIFI_PWR_TSF_BITS19_M;
    }
}

void hal_mac_tsf_reset(uint32_t n)
{
    switch (n) {
    case 0:
        WIFI_PWR_TSF_CONF0_REG(1) &= ~(WIFI_PWR_TSF_EN_M | WIFI_PWR_TSF_BIT30_M);
        wDev_reset_bcnSendTick();
        WIFI_PWR_TSF_LOAD_LO_REG = 0;
        WIFI_PWR_TSF_LOAD_HI_REG = 0;
        WIFI_PWR_TSF_CTRL_REG |= WIFI_PWR_TSF_LOAD_M(1);
        WIFI_PWR_TSF_CONF0_REG(1) |= WIFI_PWR_TSF_EN_M | WIFI_PWR_TSF_BIT30_M;
        break;
    case 1:
        WIFI_PWR_TSF_CONF0_REG(0) &= ~WIFI_PWR_TSF_EN_M;
        WIFI_PWR_TSF_LOAD_LO_REG = 0;
        WIFI_PWR_TSF_LOAD_HI_REG = 0;
        WIFI_PWR_TSF_CTRL_REG |= WIFI_PWR_TSF_LOAD_M(0);
        WIFI_PWR_TSF_CONF0_REG(0) |= WIFI_PWR_TSF_EN_M;
        WIFI_PWR_TSF_CONF0_REG(1) &= ~WIFI_PWR_TSF_EN_M;
        WIFI_PWR_TSF_LOAD_LO_REG = 0;
        WIFI_PWR_TSF_LOAD_HI_REG = 0;
        WIFI_PWR_TSF_CTRL_REG |= WIFI_PWR_TSF_LOAD_M(1);
        WIFI_PWR_TSF_CONF0_REG(1) |= WIFI_PWR_TSF_EN_M;
        break;
    }
}

int hal_mac_set_csi(bool enable)
{
    if (!g_wifi_menuconfig.csi_enable)
        return -1;

    if (enable)
        WIFI_MAC_REG_0098 |= WIFI_MAC_CSI_EN_M;
    else
        WIFI_MAC_REG_0098 &= ~WIFI_MAC_CSI_EN_M;

    return 0;
}

WIFI_SLP_RX_IRAM_SECTION(13) int hal_mac_init(void)
{
    uint32_t mask = pm_get_tx_blocks_retention_mask();

    WIFI_MAC_TX_BLOCKS_REG &= ~((mask & WIFI_MAC_TX_BLOCKS_STOP_M) | WIFI_MAC_TX_BLOCKS_BIT12_M);

    return 0;
}

WIFI_IRAM_SECTION(14) void hal_mac_deinit_twt_tx(void)
{
    if (!pm_is_waked()) {
        for (uint8_t queue = 0; queue < 4; queue++) {
            if (hal_mac_is_txq_enabled(queue))
                lmacDisableTransmit(queue);
        }
    }
}

WIFI_IRAM_SECTION(15) void hal_mac_deinit_twt_rx(void)
{
}

WIFI_IRAM_SECTION(16) int hal_mac_deinit(void)
{
    g_mac_deinit_count++;
    g_mac_deinit_rxing = (WIFI_MAC_TX_BLOCKS_REG >> WIFI_MAC_RXING_S) & 1;
    g_mac_deinit_txing = (WIFI_MAC_TX_BLOCKS_REG >> WIFI_MAC_TXING_S) & 1;

    if (pm_is_twt_start()) {
        while (WIFI_MAC_TX_BLOCKS_REG & (WIFI_MAC_RXING_M | WIFI_MAC_TXING_M))
            ;
    }

    WIFI_MAC_TX_BLOCKS_REG |= WIFI_MAC_TX_BLOCKS_STOP_M | WIFI_MAC_TX_BLOCKS_BIT12_M;
    ets_delay_us(20);

    while (WIFI_MAC_TX_BLOCKS_REG & (WIFI_MAC_RXING_M | WIFI_MAC_TXING_M))
        ;

    ets_delay_us(5);

    if (pm_is_twt_start())
        hal_mac_deinit_twt_tx();

    return 0;
}

void hal_mac_rx_enable(void)
{
    WIFI_MAC_RX_CTRL_REG |= WIFI_MAC_RX_EN_M;
}

void hal_mac_rx_disable(void)
{
    WIFI_MAC_RX_CTRL_REG &= ~WIFI_MAC_RX_EN_M;
}

void hal_enable_sta_beacon_filter(void)
{
    WIFI_MAC_INT_ENA_REG &= ~WIFI_MAC_BEACON_FILTER_INT_M;
    WIFI_MAC_INT_ENA_REG |= WIFI_MAC_BEACON_FILTER_INT_M;
    WIFI_MAC_REG_02D0 |= WIFI_MAC_BEACON_FILTER_EN_M | WIFI_MAC_BEACON_FILTER_BROADCAST_WAKEUP_EN_M |
                         WIFI_MAC_BEACON_FILTER_UNICAST_WAKEUP_EN_M;

    if (g_pm.byte448) {
        WIFI_REG_SET_FIELD(WIFI_MAC_BSSID_HI_REG(2), WIFI_MAC_BSSID_AID, g_pm.byte448);
        WIFI_MAC_REG_02D0 &= ~WIFI_MAC_BEACON_FILTER_BROADCAST_WAKEUP_EN_M;
    }
}

void hal_disable_sta_beacon_filter(void)
{
    WIFI_MAC_REG_02D0 &= ~(WIFI_MAC_BEACON_FILTER_EN_M | WIFI_MAC_BEACON_FILTER_BROADCAST_WAKEUP_EN_M |
                           WIFI_MAC_BEACON_FILTER_UNICAST_WAKEUP_EN_M);
    WIFI_MAC_INT_ENA_REG &= ~WIFI_MAC_BEACON_FILTER_INT_M;

    if (g_pm.byte448)
        WIFI_MAC_BSSID_HI_REG(2) &= ~WIFI_MAC_BSSID_AID_M;
}

void hal_set_sta_beacon_filter(uint32_t value)
{
    WIFI_REG_SET_FIELD(WIFI_MAC_BSSID_HI_REG(0), WIFI_MAC_BSSID_AID, value);
}

void hal_enable_sta_dump_beacon(void)
{
}

void hal_beacon_ie_crc_get(uint32_t *crc)
{
    *crc = WIFI_MAC_BEACON_IE_CRC_REG;
}

void hal_beacon_ie_crc_set(void)
{
}

void hal_rx_disable_bssid_check(uint32_t ifidx)
{
    WIFI_MAC_RX_POLICY_REG(ifidx) &= ~WIFI_MAC_RX_POLICY_BSSID_CHECK_M;
}

void hal_rx_enable_bssid_check(uint32_t ifidx)
{
    WIFI_MAC_RX_POLICY_REG(ifidx) |= WIFI_MAC_RX_POLICY_BSSID_CHECK_M;
}

uint64_t hal_mac_ftm_get_t3(const struct wdev_rx_ctrl *rx_ctrl)
{
    uint64_t t3 = (uint64_t)rx_ctrl->word76 * 80 + rx_ctrl->bits80 - 640;

    return t3 << 3;
}

void hal_mac_set_rxbuf_reload_use_hw_beacon_enable(void)
{
    WIFI_MAC_RX_CTRL_REG |= WIFI_MAC_RXBUF_RELOAD_USE_HW_BEACON_EN_M;
}

void hal_init(void)
{
    WIFI_MAC_RESET_REG |= WIFI_MAC_RESET_M;

    while (!(WIFI_MAC_RESET_REG & WIFI_MAC_RESET_DONE_M))
        ;

    WIFI_MAC_INT_ENA_REG = 0;
    WIFI_MAC_INT_CLR_REG = 0xffffffff;
    mac_txrx_init();

    for (uint32_t ifidx = 0; ifidx < 4; ifidx++) {
        WIFI_MAC_REG(0x600a40d8 + ifidx * 4) |= 0x00000280;
        WIFI_MAC_REG(0x600a40d8 + ifidx * 4) &= ~0x00000400;
        WIFI_MAC_REG(0x600a40d8 + ifidx * 4) |= 0x00000005;
        WIFI_MAC_REG(0x600a40d8 + ifidx * 4) &= ~0x00002040;
        hal_mac_rx_set_policy(ifidx, 0, 0, 0);
    }

    mac_rxbuf_init();
    hal_he_init();
    mac_last_rxbuf_init();
    hal_mac_rate_autoack_init();
    hal_mac_disable_low_rate();
    hal_crypto_init();
    hal_attenna_init();
    WIFI_MAC_INT_ENA_REG = WIFI_MAC_INT_ENA_DEFAULT;
    WIFI_MAC_REG_0C8C |= 0x10000000;
    WIFI_REG_SET_FIELD(WIFI_MAC_REG_0098, WIFI_MAC_REG_0098_BITS0, 1);
    WIFI_REG_SET_FIELD(WIFI_MAC_REG_0098, WIFI_MAC_REG_0098_BITS8, 1);
    hal_mac_set_rxbuf_reload_use_hw_beacon_enable();
    hal_timer_update_by_rtc(true, g_osi_funcs_p->_slowclk_cal_get());
    hal_coex_pti_init();

    uint8_t ack_pti = 0;
    uint8_t default_pti = 1;

    g_osi_funcs_p->_coex_pti_get(3, &ack_pti);
    g_osi_funcs_p->_coex_pti_get(15, &default_pti);
    hal_set_rx_active_pti(0);
    hal_set_rx_ack_pti(ack_pti);
    hal_set_wifi_default_pti(default_pti);
    hal_set_ofdma_sequence_pti();
}

void hal_mac_set_rx_beacon_memory_addr_map(uint32_t addr)
{
    WIFI_REG_SET_FIELD(WIFI_MAC_RX_CTRL_REG, WIFI_MAC_RX_BEACON_MEMORY_ADDR_MAP, addr);
}
