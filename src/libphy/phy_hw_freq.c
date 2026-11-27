#include "rom/ets_sys.h"
#include "phy_api.h"
#include "wifi_phy_reg.h"
#include "wifi_pwr_reg.h"

uint16_t chan_to_freq(uint16_t channel);
int8_t bt_chan_pwr_interp(const uint8_t *power, uint8_t channel);
int32_t get_data_sat(int16_t value, int16_t maximum, int16_t minimum);
void set_rfpll_freq(uint8_t xtal, uint16_t frequency, uint8_t offset, uint8_t *output);
void freq_i2c_write_set_new(const uint8_t *blocks, const uint8_t *registers,
                            const uint8_t *types, const uint32_t *data, uint8_t count);
void freq_i2c_num_addr(const uint8_t *addresses, uint8_t count);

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

PHY_IRAM void freq_get_i2c_data(uint8_t *blocks, uint8_t *registers, uint8_t *types, uint32_t *data, uint8_t count)
{
    uint8_t value98;
    uint8_t value99;
    uint8_t value103;
    uint8_t clear99;
    uint8_t set99;
    uint8_t clear103;
    uint8_t set103;
    uint8_t type0 = 0x00;
    uint8_t type1 = 0x10;
    uint8_t type2 = 0x20;

    g_phyFuns->i2c_write_reg_mask(98, 1, 11, 6, 6, 1);
    value98 = g_phyFuns->i2c_read_reg(98, 1, 11);
    value99 = g_phyFuns->i2c_read_reg(99, 1, 0);
    clear99 = value99 & ~8;
    set99 = value99 | 8;
    value103 = g_phyFuns->i2c_read_reg(103, 1, 3);
    clear103 = value103 & ~4;
    set103 = value103 | 4;

    for (uint8_t i = 0; i < count; i++) {
        switch (i) {
        case 0:
            blocks[i] = 98;
            registers[i] = 1;
            types[i] = type2++;
            break;
        case 1:
            blocks[i] = 98;
            registers[i] = 2;
            types[i] = type2++;
            break;
        case 2:
            blocks[i] = 99;
            registers[i] = 0;
            types[i] = type1++;
            data[i] = clear99;
            break;
        case 3:
            blocks[i] = 99;
            registers[i] = 6;
            types[i] = type2++;
            break;
        case 4:
            blocks[i] = 99;
            registers[i] = 5;
            types[i] = type2++;
            break;
        case 5:
            blocks[i] = 99;
            registers[i] = 4;
            types[i] = type2++;
            break;
        case 6:
            blocks[i] = 99;
            registers[i] = 3;
            types[i] = type2++;
            break;
        case 7:
            blocks[i] = 99;
            registers[i] = 0;
            types[i] = type1++;
            data[i] = set99;
            break;
        case 8:
            blocks[i] = 98;
            registers[i] = 11;
            types[i] = type1++;
            data[i] = value98;
            break;
        case 9:
            blocks[i] = 103;
            registers[i] = 3;
            types[i] = type0++;
            data[i] = (set103 << 16) | (clear103 << 8) | set103;
            break;
        default:
            blocks[i] = 0;
            registers[i] = 0;
            types[i] = 0;
            data[i] = 0;
            break;
        }
    }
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

PHY_IRAM void freq_i2c_write_set_new(const uint8_t *blocks, const uint8_t *registers,
                                    const uint8_t *types, const uint32_t *data, uint8_t count)
{
    uint8_t addresses[20] = {0};

    for (uint32_t i = 0; i != count; i++) {
        uint32_t header = (registers[i] << 8) | blocks[i];
        uint32_t first = ((data[i] << 16) & 0xff0000) | header;
        uint8_t index = types[i] & 15;
        uint8_t type = types[i] >> 4;
        uint8_t address = index;

        if (type)
            address = type == 1 ? index + 1 : index + 4;
        addresses[i] = address;

        uint32_t parameters = get_freq_mem_param(type);
        uint8_t base = parameters;

        if (type == 0) {
            uint8_t stride = parameters >> 8;
            uint16_t target = index * 3 + base;
            uint16_t next;

            freq_i2c_mem_write_new(target, first, 7);
            next = stride + index;
            freq_i2c_mem_write_new(next * 3 + base, ((data[i] << 8) & 0xff0000) | header, 7);
            freq_i2c_mem_write_new(target + stride * 6, (data[i] & 0xff0000) | header, 7);
        } else if (type == 1) {
            freq_i2c_mem_write_new(index * 3 + base, first, 7);
        } else {
            freq_i2c_mem_write_new(index * 2 + base, header, 3);
        }
    }

    freq_i2c_num_addr(addresses, count);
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

void freq_i2c_mem_write_new(uint16_t addr, uint32_t data, uint8_t mask)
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

void pll_cap_mem_update_new(int16_t correction)
{
    uint32_t parameters = get_freq_mem_param(2);

    for (uint16_t channel = 0; channel != 85; channel++) {
        uint32_t address = get_freq_mem_addr(parameters >> 16, parameters >> 8, channel, 0);
        uint32_t original = read_rf_freq_mem_new(address, 2);
        uint8_t low = original;
        int16_t value = ((original >> 4) & 0x100) | low;

        value += correction;
        low = value;
        freq_i2c_mem_write_new(address, (original & 0xef00) | low | ((value >> 8) << 12), 3);
    }

    int16_t delta = chan_to_freq(phy_param.half284) - 2400;

    WIFI_PHY_FREQ_MEM_CTRL_REG = (WIFI_PHY_FREQ_MEM_CTRL_REG & ~0x3ff0u) |
                                (((delta << 3) & 0x3ff) << 4);
}

void get_rf_freq_init_new(uint8_t count, uint8_t offset)
{
    uint8_t out[8];
    uint32_t data[3];
    uint8_t dac;
    int16_t cap_low;
    int16_t cap_high;
    int16_t cap;

    if (phy_param.word164 & 0x20)
        return;

    write_pll_cap(200);
    g_phyFuns->i2c_write_reg_mask(98, 1, 2, 7, 7, 0);
    set_rfpll_freq(phy_param.byte81, 2437, offset, out);
    dac = g_phyFuns->callback92(98, 1, 6, 3, 0);
    g_phyFuns->i2c_write_reg_mask(98, 1, 2, 3, 0, dac);
    g_phyFuns->i2c_write_reg_mask(98, 1, 2, 7, 7, 1);

    set_rfpll_freq(phy_param.byte81, 2400, offset, out);
    cap_low = read_pll_cap();
    set_rfpll_freq(phy_param.byte81, 2464, offset, out);
    cap_high = read_pll_cap();

    for (uint8_t i = 0; i != count; i++) {
        g_phyFuns->rfpll_set_freq(2400 + i, phy_param.byte81, offset, out);
        cap = get_data_sat(cap_low + i * (cap_high - cap_low) / 64, 511, 0);
        uint8_t high = ((cap >> 8) << 4) | dac | 0x80;
        uint8_t low = cap;

        data[0] = (out[0] << 16) | (high << 8) | low;
        data[1] = (out[3] << 16) | (out[2] << 8) | out[1];
        wr_rf_freq_mem_new(i, data);
    }

    phy_param.word164 |= 0x20;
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
