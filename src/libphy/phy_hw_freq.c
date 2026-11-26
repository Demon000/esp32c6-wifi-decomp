#include "rom/ets_sys.h"
#include "phy_api.h"
#include "wifi_phy_reg.h"
#include "wifi_pwr_reg.h"

uint16_t chan_to_freq(uint16_t channel);
int8_t bt_chan_pwr_interp(const uint8_t *power, uint8_t channel);
void freq_get_i2c_data(uint8_t *blocks, uint8_t *registers, uint8_t *types,
                       uint32_t *data, uint8_t count);
void freq_i2c_write_set_new(const uint8_t *blocks, const uint8_t *registers,
                            const uint8_t *types, const uint32_t *data, uint8_t count);

PHY_IRAM void freq_reg_init(uint8_t arg0, uint8_t arg1)
{
    WIFI_PHY_FREQ_MEM_CTRL_REG &= 0x5bffbfff;
    WIFI_PHY_FREQ_MEM_CTRL_REG |= 0x02000000;
    if (phy_param.ble_chan_base) {
        arg0 = 0;
        arg1 = 2;
    }
    WIFI_PHY_FREQ_MEM_CTRL_REG = (WIFI_PHY_FREQ_MEM_CTRL_REG & ~0x01fe0000) |
                                ((((arg1 << 4) | arg0) << 17) & 0x01fe0000);
    WIFI_PHY_FREQ_MEM_BANK_REG = (WIFI_PHY_FREQ_MEM_BANK_REG & ~0x780) | 0x300;
    WIFI_PHY_FREQ_REG_C8 = 0x19800249;
    WIFI_PHY_FREQ_STATUS_REG = 0x25824e50;
}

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

PHY_IRAM bool phy_wait_freq_set_busy(void)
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

PHY_IRAM void phy_dis_hw_set_freq_1(void)
{
    phy_wait_freq_set_busy();
    phy_dis_hw_set_freq_reg();
}

PHY_IRAM void freq_i2c_data_write_new(void)
{
    uint8_t blocks[10];
    uint8_t registers[10];
    uint8_t types[10];
    uint32_t data[10];

    freq_get_i2c_data(blocks, registers, types, data, 10);
    freq_i2c_write_set_new(blocks, registers, types, data, 10);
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

void bt_txpwr_freq(const uint8_t *power)
{
    uint32_t parameters = get_freq_mem_param(2);

    for (uint8_t channel = 0; channel < 85; channel++) {
        int8_t value = power[1] - bt_chan_pwr_interp(power, channel);
        uint32_t address = get_freq_mem_addr(parameters >> 16, parameters >> 8, channel, 6);

        freq_i2c_mem_write_new(address, value, 1);
    }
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

void pll_dac_mem_update_new(uint32_t value)
{
    uint32_t parameters = get_freq_mem_param(2);

    for (uint16_t channel = 0; channel != 85; channel++) {
        uint32_t address = get_freq_mem_addr(parameters >> 16, parameters >> 8, channel, 1);

        freq_i2c_mem_write_new(address, value, 1);
    }
    uint16_t delta = chan_to_freq(phy_param.half284) - 2400;

    WIFI_PHY_FREQ_MEM_CTRL_REG = (WIFI_PHY_FREQ_MEM_CTRL_REG & ~0x3ff0u) |
                                (((delta << 3) & 0x3ff) << 4);
}

void set_chan_freq_hw_init(uint8_t arg0, uint8_t arg1)
{
    freq_reg_init(arg0, arg1);
    get_rf_freq_init_new(85, 0);
    freq_i2c_data_write_new();
}

void ram_set_chan_freq_sw_start(void)
{
    freq_chan_en_sw();
    ets_delay_us(10);
    while (!(WIFI_PHY_FREQ_STATUS_REG & WIFI_PHY_FREQ_READY_M)) {
    }
}
