#include "rom/ets_sys.h"

#include "phy_api.h"
#include "wifi_phy_reg.h"
#include "wifi_pwr_reg.h"

PHY_IRAM void phy_dis_hw_set_freq_reg(void)
{
    WIFI_PHY_FREQ_MEM_CTRL_REG |= WIFI_PHY_FREQ_DISABLE_M;
    ets_delay_us(2);
}

PHY_IRAM void phy_en_hw_set_freq_new(void)
{
    WIFI_PHY_FREQ_MEM_CTRL_REG &= ~WIFI_PHY_FREQ_CTRL_M;
}

PHY_IRAM bool phy_wait_freq_set_busy_new(void)
{
    uint32_t start = WIFI_PWR_NOW_REG;
    bool waited = false;

    while (!(WIFI_PHY_FREQ_STATUS_REG & WIFI_PHY_FREQ_READY_M)) {
        waited = true;
        if (WIFI_PWR_NOW_REG - start > 1000) {
            freq_module_resetn();
            phy_printf("phy wait timeout\n");
            break;
        }
    }
    return waited;
}

PHY_IRAM void phy_dis_hw_set_freq_new(void)
{
    WIFI_PHY_FREQ_MEM_CTRL_REG = (WIFI_PHY_FREQ_MEM_CTRL_REG &
                                 ~WIFI_PHY_FREQ_CTRL_M) |
                                 WIFI_PHY_FREQ_DISABLE_NEW_M;
    ets_delay_us(2);
    if (phy_wait_freq_set_busy_new())
        ets_delay_us(20);
}

uint32_t read_rf_freq_mem_new(uint16_t addr, uint8_t bank)
{
    WIFI_PHY_FREQ_MEM_CTRL_REG = (WIFI_PHY_FREQ_MEM_CTRL_REG & ~WIFI_PHY_FREQ_MEM_ADDR_M) |
                                ((addr << WIFI_PHY_FREQ_MEM_ADDR_S) & WIFI_PHY_FREQ_MEM_ADDR_M);
    WIFI_PHY_FREQ_MEM_BANK_REG = (WIFI_PHY_FREQ_MEM_BANK_REG & ~WIFI_PHY_FREQ_MEM_BANK_M) |
                                (bank & WIFI_PHY_FREQ_MEM_BANK_M);
    WIFI_PHY_FREQ_MEM_READ_REG |= WIFI_PHY_FREQ_MEM_READ_M;
    WIFI_PHY_FREQ_MEM_READ_REG &= ~WIFI_PHY_FREQ_MEM_READ_M;
    return WIFI_PHY_FREQ_MEM_DATA_REG;
}

void freq_i2c_mem_write_new(uint32_t addr, uint32_t data, uint8_t mask)
{
    WIFI_PHY_FREQ_MEM_CTRL_REG = (WIFI_PHY_FREQ_MEM_CTRL_REG & ~WIFI_PHY_FREQ_MEM_ADDR_M) |
                                ((addr << WIFI_PHY_FREQ_MEM_ADDR_S) & WIFI_PHY_FREQ_MEM_ADDR_M);
    WIFI_PHY_FREQ_MEM_WRITE_DATA_REG = (mask << 24) | data;
    WIFI_PHY_FREQ_MEM_CTRL_REG |= WIFI_PHY_FREQ_MEM_WRITE_M;
    WIFI_PHY_FREQ_MEM_CTRL_REG &= ~WIFI_PHY_FREQ_MEM_WRITE_M;
}

void wr_rf_freq_mem_new(uint8_t channel, const uint32_t *data)
{
    uint32_t param = get_freq_mem_param(2);
    uint8_t arg0 = param >> 16;
    uint8_t arg1 = param >> 8;
    uint32_t addr = get_freq_mem_addr(arg0, arg1, channel, 0);

    freq_i2c_mem_write_new(addr, data[0], 7);
    addr = get_freq_mem_addr(arg0, arg1, channel, 3);
    freq_i2c_mem_write_new(addr, data[1], 7);
}
