#include "rom/ets_sys.h"

#include "phy_api.h"
#include "wifi_phy_reg.h"

#include <string.h>

#include "phy_types.h"

void pbus_debugmode(void);
void pbus_set_dco(const uint16_t *dc);
uint32_t txbbgain_to_index(uint32_t gain);
void set_txclk_en(uint32_t enable);
void save_pbus_reg(void);

static const uint32_t phy_pbus_data[] __attribute__((section(".rodata"))) = {
    0x1000100, 0x1000100, 0x401ff, 0x801ff, 0x1401ff, 0x1801ff,
    0x4801ff, 0x501ff, 0x14f9ff, 0x4801ff, 0x4417ff, 0xf00000,
    0xf10000, 0xf20000, 0xf40000, 0x401ff, 0x4801ff, 0x1401ff,
    0x1801ff, 0x4401ff, 0x14f9ff, 0x5781ff, 0xf30000,
};

PHY_IRAM void pbus_clear_reg(void)
{
    pbus_debugmode();
    g_phyFuns->callback116(4, 1, 0);
    g_phyFuns->callback116(4, 2, 0);
    g_phyFuns->callback116(5, 1, 0);
    g_phyFuns->callback116(5, 2, 0);
    g_phyFuns->callback116(0, 1, 0);
    g_phyFuns->callback116(0, 2, 0);
    g_phyFuns->callback116(1, 1, 0);
    g_phyFuns->callback116(1, 2, 0);
    g_phyFuns->callback116(2, 1, 256);
    g_phyFuns->callback116(3, 1, 256);
    g_phyFuns->callback116(2, 2, 256);
    g_phyFuns->callback116(3, 2, 256);
    pbus_workmode();
}

void ram_pbus_force_mode(uint32_t force)
{
    if (force) {
        WIFI_PHY_PBUS_CTRL_REG &= ~0x08000000;
        WIFI_PHY_PBUS_FORCE_REG |= 1;
    } else {
        WIFI_PHY_PBUS_FORCE_REG &= ~1;
        WIFI_PHY_PBUS_CTRL_REG |= 0x08000000;
        if (WIFI_PHY_WIFI_ENABLE_REG & WIFI_PHY_WIFI_ENABLE_M) {
            ets_delay_us(1);
            WIFI_PHY_RX_GAIN_CTRL_REG = (WIFI_PHY_RX_GAIN_CTRL_REG & ~WIFI_PHY_RX_GAIN_M) | 0x32000000;
            WIFI_PHY_RX_GAIN_CTRL_REG |= WIFI_PHY_RX_GAIN_FORCE_M;
            ets_delay_us(2);
            WIFI_PHY_RX_GAIN_CTRL_REG &= ~WIFI_PHY_RX_GAIN_FORCE_M;
        }
    }
}

uint32_t ram_pbus_rd_addr(uint8_t block, uint8_t reg)
{
    switch (block) {
    case 0: return WIFI_PHY_PBUS_READ_ADDR(3);
    case 1: return WIFI_PHY_PBUS_READ_ADDR(0);
    case 2: return reg == 1 ? WIFI_PHY_PBUS_READ_ADDR(1) : WIFI_PHY_PBUS_READ_ADDR(2);
    case 3: return WIFI_PHY_PBUS_READ_ADDR(2);
    case 4: return reg == 1 ? WIFI_PHY_PBUS_READ_ADDR(3) : WIFI_PHY_PBUS_READ_ADDR(4);
    default: return WIFI_PHY_PBUS_READ_ADDR(4);
    }
}

uint32_t ram_pbus_rd_shift(uint8_t block, uint8_t reg)
{
    switch (block) {
    case 0: return reg == 1 ? 18 : 9;
    case 1:
    case 3: return reg == 1 ? 9 : 0;
    case 2:
    case 4: return reg == 1 ? 0 : 18;
    case 5: return 9;
    default: return 0;
    }
}

void ram_pbus_xpd_rx_on(uint16_t gain)
{
    g_phyFuns->callback116(4, 1, 0);
    g_phyFuns->callback116(4, 2, 1);
    g_phyFuns->callback116(5, 1, 0);
    g_phyFuns->callback116(0, 1, 64);
    g_phyFuns->callback116(0, 2, phy_param.byte2);
    g_phyFuns->callback116(1, 1, 393);
    g_phyFuns->callback116(1, 2, gain);
}

void ram_pbus_xpd_tx_on(uint16_t arg0, uint16_t arg1)
{
    uint16_t dc[4];

    memcpy(dc, phy_pbus_data, sizeof(dc));

    g_phyFuns->callback116(0, 1, 128);
    g_phyFuns->callback116(0, 2, 0);
    g_phyFuns->callback116(4, 2, 0);
    pbus_set_dco(dc);
    g_phyFuns->callback116(1, 1, 124);
    pbus_set_dco(dc);
    g_phyFuns->callback116(1, 2, arg1);
    g_phyFuns->callback116(4, 1, 11);
    g_phyFuns->callback116(5, 1, 448);
    ets_delay_us(20);
    g_phyFuns->callback116(5, 1, arg0 + 448);
    ets_delay_us(20);
}

void ram_set_loopback_gain(uint16_t tx_gain, uint16_t arg1, uint16_t rx_gain)
{
    g_phyFuns->callback116(4, 2, 1);
    g_phyFuns->callback116(4, 1, 131);
    g_phyFuns->callback116(5, 1, tx_gain + 448);
    g_phyFuns->callback116(0, 1, arg1);
    g_phyFuns->callback116(0, 2, phy_param.byte2);
    g_phyFuns->callback116(1, 1, 505);
    g_phyFuns->callback116(1, 2, rx_gain);
}

void ram_txcal_debuge_mode(void)
{
    uint8_t gain = phy_param.byte18;

    pbus_debugmode();
    g_phyFuns->callback140(gain, 0);
    pbus_set_dco(&phy_param.data168[txbbgain_to_index(0) * 4]);
    set_txclk_en(1);
    g_phyFuns->callback28();
}

void save_pbus_reg(void)
{
    phy_param.pbus_regs[0] = WIFI_PHY_PBUS_REG(0);
    phy_param.pbus_regs[1] = WIFI_PHY_PBUS_REG(1);
    phy_param.pbus_regs[2] = WIFI_PHY_PBUS_REG(2);
    phy_param.pbus_regs[3] = WIFI_PHY_PBUS_REG(3);
    phy_param.pbus_regs[4] = WIFI_PHY_PBUS_REG(4);
    phy_param.pbus_regs[5] = WIFI_PHY_PBUS_REG(5);
}

void write_pbus_mem(const uint32_t *mem0, const uint32_t *mem1, const uint32_t *mem2, const uint32_t *mem3,
                    const uint32_t *mem4, const uint32_t *mem5, const uint32_t *mem6, const uint32_t *mem7,
                    const uint32_t *mem8, const uint32_t *mem9, const uint32_t *mem10, const uint32_t *mem11)
{
    uint32_t i;
    uint32_t start = 0;

    for (i = 0; i < 12; i++) {
        const uint32_t *mem;
        volatile uint32_t *reg;
        uint32_t shift;
        uint32_t count;
        uint32_t end;

        switch (i) {
        case 0:
            mem = mem0;
            count = 8;
            reg = &WIFI_PHY_PBUS_REG(0);
            shift = 0;
            break;
        case 1:
            mem = mem1;
            count = 5;
            reg = &WIFI_PHY_PBUS_REG(0);
            shift = 16;
            break;
        case 2:
            mem = mem2;
            count = 8;
            reg = &WIFI_PHY_PBUS_REG(1);
            shift = 0;
            break;
        case 3:
            mem = mem3;
            count = 5;
            reg = &WIFI_PHY_PBUS_REG(1);
            shift = 16;
            break;
        case 4:
            mem = mem4;
            count = 3;
            reg = &WIFI_PHY_PBUS_REG(2);
            shift = 0;
            break;
        case 5:
            mem = mem5;
            count = 1;
            reg = &WIFI_PHY_PBUS_REG(2);
            shift = 16;
            break;
        case 6:
            mem = mem6;
            count = 8;
            reg = &WIFI_PHY_PBUS_REG(3);
            shift = 0;
            break;
        case 7:
            mem = mem7;
            count = 5;
            reg = &WIFI_PHY_PBUS_REG(3);
            shift = 16;
            break;
        case 8:
            mem = mem8;
            count = 8;
            reg = &WIFI_PHY_PBUS_REG(4);
            shift = 0;
            break;
        case 9:
            mem = mem9;
            count = 5;
            reg = &WIFI_PHY_PBUS_REG(4);
            shift = 16;
            break;
        case 10:
            mem = mem10;
            count = 3;
            reg = &WIFI_PHY_PBUS_REG(5);
            shift = 0;
            break;
        default:
            mem = mem11;
            count = 1;
            reg = &WIFI_PHY_PBUS_REG(5);
            shift = 16;
            break;
        }

        end = start + count;
        *reg = (*reg & ~(0xffff << shift)) | (((((end - 1) << 8) | start) & 0xffff) << shift);

        for (uint32_t j = 0; j < count; j++) {
            WIFI_PHY_GAIN_MEM_DATA_REG(0) = mem[j];
            WIFI_PHY_GAIN_MEM_CTRL_REG = (WIFI_PHY_GAIN_MEM_CTRL_REG & ~0x1ff800) |
                                         (((start + 0x200 + j) << 11) & 0x1ff800);
        }

        start = end;
    }
}






void rx_pbus_reset(uint32_t enable)
{
    g_phyFuns->callback116(1, 1, 0);
    g_phyFuns->callback116(1, 1, enable ? 459 : 457);
    g_phyFuns->callback116(1, 1, enable ? 395 : 393);
}
