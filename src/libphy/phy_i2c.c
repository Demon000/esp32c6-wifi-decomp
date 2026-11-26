#include "phy_api.h"
#include "wifi_phy_reg.h"

#include "phy_types.h"

int16_t tsens_temp_read_new(void);

void i2c_paral_write_num(const uint8_t *block0, const uint8_t *reg0, const uint8_t *value0,
                        const uint8_t *block1, const uint8_t *reg1, const uint8_t *value1,
                        uint8_t count, uint8_t arg7);

PHY_IRAM void i2c_clk_sel(uint32_t clock)
{
    WIFI_PHY_REG_F824 = (WIFI_PHY_REG_F824 & ~0x7c0) | ((clock << 4) & 0x7c0);
    WIFI_PHY_REG_F824 = (WIFI_PHY_REG_F824 & ~0x3f) | ((clock >> 1) & 0x3f);
    WIFI_PHY_REG_F828 = (WIFI_PHY_REG_F828 & ~0x7c0) | ((clock << 4) & 0x7c0);
    WIFI_PHY_REG_F828 = (WIFI_PHY_REG_F828 & ~0x3f) | ((clock >> 1) & 0x3f);
    WIFI_PHY_REG_F82C = (WIFI_PHY_REG_F82C & ~0x7c0) | ((clock << 4) & 0x7c0);
    WIFI_PHY_REG_F82C = (WIFI_PHY_REG_F82C & ~0x3f) | ((clock >> 1) & 0x3f);
}

PHY_IRAM void filter_dcap_set(void)
{
    g_phyFuns->callback88(103, 1, 20, phy_param.data237[0]);
    g_phyFuns->callback88(103, 1, 21, phy_param.data237[0]);
    g_phyFuns->callback88(103, 1, 22, phy_param.data237[1]);
    g_phyFuns->callback88(103, 1, 23, phy_param.data237[1]);
    g_phyFuns->callback88(103, 1, 24, phy_param.data237[0]);
    g_phyFuns->callback88(103, 1, 25, phy_param.data237[0]);
    g_phyFuns->callback88(103, 1, 28, phy_param.data237[3]);
    g_phyFuns->callback88(103, 1, 29, phy_param.data237[3]);
    g_phyFuns->callback88(103, 1, 30, phy_param.data237[3] | 64);
    g_phyFuns->callback88(103, 1, 31, phy_param.data237[3]);
    g_phyFuns->callback88(103, 1, 4, phy_param.byte233);
    g_phyFuns->callback88(103, 1, 5, phy_param.byte233);
    g_phyFuns->callback88(103, 1, 6, phy_param.byte234);
    g_phyFuns->callback88(103, 1, 7, phy_param.byte234);
    g_phyFuns->callback88(103, 1, 12, phy_param.byte233);
    g_phyFuns->callback88(103, 1, 13, phy_param.byte233);
    g_phyFuns->callback88(103, 1, 14, phy_param.byte234);
    g_phyFuns->callback88(103, 1, 15, phy_param.byte234);
}

PHY_IRAM void phy_i2c_init1(void)
{
    g_phyFuns->callback88(107, 1, 2, 114);
    g_phyFuns->callback88(107, 1, 3, 59);
    g_phyFuns->callback88(107, 1, 4, 164);
    g_phyFuns->callback88(107, 1, 5, 2);
    g_phyFuns->callback88(107, 1, 6, 136);
    g_phyFuns->callback88(107, 1, 7, 184);
    g_phyFuns->callback88(107, 1, 8, 129);
    g_phyFuns->callback88(98, 1, 0, 104);
    g_phyFuns->callback88(98, 1, 4, 40);
    g_phyFuns->callback88(98, 1, 15, phy_param.byte406);
    g_phyFuns->callback88(98, 1, 11, 68);
    g_phyFuns->callback88(103, 1, 2, 38);
}

PHY_IRAM void phy_i2c_init2(void)
{
    uint8_t block0[7] = { 0 };
    uint8_t reg0[7] = { 0 };
    uint8_t value0[7] = { 0 };
    uint8_t block1[7] = { 0 };
    uint8_t reg1[7] = { 0 };
    uint8_t value1[7] = { 0 };
    uint16_t mask;

    g_phyFuns->i2c_enter_critical();

    block0[0] = 107;
    reg0[0] = 2;
    value0[0] = 0x72;
    block0[1] = 107;
    reg0[1] = 3;
    value0[1] = 0x3b;
    block0[2] = 107;
    reg0[2] = 4;
    value0[2] = 0xa4;
    block0[3] = 107;
    reg0[3] = 5;
    value0[3] = 0x02;
    block0[4] = 107;
    reg0[4] = 6;
    value0[4] = 0x88;
    block0[5] = 107;
    reg0[5] = 7;
    value0[5] = 0xb8;
    block0[6] = 107;
    reg0[6] = 8;
    value0[6] = 0x81;

    block1[0] = 98;
    reg1[0] = 0;
    value1[0] = 0x68;
    block1[1] = 98;
    reg1[1] = 4;
    value1[1] = 0x28;
    block1[2] = 98;
    reg1[2] = 15;
    value1[2] = phy_param.byte406;
    block1[3] = 98;
    reg1[3] = 11;
    value1[3] = 0x44;
    block1[4] = 103;
    reg1[4] = 2;
    value1[4] = 0x26;
    block1[5] = 103;
    reg1[5] = 2;
    value1[5] = 0x26;
    block1[6] = 103;
    reg1[6] = 2;
    value1[6] = 0x26;

    mask = g_phyFuns->get_i2c_mst0_mask(107) >> 4;
    WIFI_PHY_I2C_HOST_REG = (WIFI_PHY_I2C_HOST_REG & ~0x1fff0) | ((mask & 0x1fff) << 4);
    i2c_paral_write_num(block0, reg0, value0, block1, reg1, value1, 7, 0);
    WIFI_PHY_I2C_HOST_REG = (WIFI_PHY_I2C_HOST_REG & ~0x1fff0) | 0x1f00;

    g_phyFuns->i2c_exit_critical();
}

PHY_IRAM void i2c_bbpll_set(uint32_t enable)
{
    if (enable) {
        g_phyFuns->i2c_write_reg_mask(102, 0, 4, 3, 2, 2);
        phy_param.byte74 = g_phyFuns->i2c_read_reg(102, 0, 4);
    } else {
        g_phyFuns->callback88(102, 0, 4, phy_param.byte74);
    }
}

uint16_t ram_get_i2c_read_mask(uint8_t block)
{
    switch (block) {
    case 97: return 0x100;
    case 98: return 0x20;
    case 99: return 0x10;
    case 102: return 0x80;
    case 103: return 0x4;
    case 105: return 0x200;
    case 106: return 0x40;
    case 107: return 0x8;
    case 109: return 0x400;
    default: return 0;
    }
}

uint16_t ram_get_i2c_mst0_mask(uint8_t block)
{
    switch (block) {
    case 97: return 0x400;
    case 98: return 0x80;
    case 99: return 0x40;
    case 102: return 0x200;
    case 103: return 0x10;
    case 105: return 0x800;
    case 106: return 0x100;
    case 107: return 0x20;
    case 109: return 0x1000;
    default: return 0;
    }
}

uint8_t ram_get_i2c_hostid(uint8_t block)
{
    uint8_t host;

    switch (block) {
    case 98:
    case 99:
    case 103:
    case 107:
        host = 1;
        break;
    default:
        host = 0;
        break;
    }
    WIFI_PHY_I2C_HOST_REG = (WIFI_PHY_I2C_HOST_REG & ~0x1ff0) | 0x1f00;
    return host;
}

uint8_t ram_chip_i2c_readReg_org(uint8_t block, uint32_t mask, uint8_t host, uint8_t reg)
{
    WIFI_PHY_I2C_MASK_REG = ~mask;
    volatile uint32_t *command = &WIFI_PHY_I2C_COMMAND_REG(host);

    *command = (reg << 8) | block | WIFI_PHY_I2C_READ_M;
    while (*command & WIFI_PHY_I2C_BUSY_M) {
    }
    return *command >> 16;
}

void test_filter_band_set(uint32_t enable)
{
    if (enable) {
        g_phyFuns->callback88(103, 1, 28, phy_param.data237[2]);
        g_phyFuns->callback88(103, 1, 29, phy_param.data237[2]);
    } else {
        g_phyFuns->callback88(103, 1, 28, phy_param.data237[3]);
        g_phyFuns->callback88(103, 1, 29, phy_param.data237[3]);
    }
}

void phy_get_i2c_data(void)
{
}

void bias_reg_reset(void)
{
    g_phyFuns->i2c_write_reg_mask(106, 1, 0, 3, 0, 7);
    g_phyFuns->i2c_write_reg_mask(106, 1, 1, 3, 0, 7);
    g_phyFuns->i2c_write_reg_mask(106, 1, 0, 7, 4, 7);
}

void bias_reg_set(void)
{
    g_phyFuns->i2c_write_reg_mask(106, 1, 0, 3, 0, 15);
    g_phyFuns->i2c_write_reg_mask(106, 1, 1, 3, 0, 12);
    g_phyFuns->i2c_write_reg_mask(106, 1, 0, 7, 4, 12);
}

void i2c_rc_cal_set(uint8_t arg0, uint8_t arg1)
{
    g_phyFuns->i2c_write_reg_mask(107, 1, 11, 5, 4, arg0);
    g_phyFuns->i2c_write_reg_mask(107, 1, 8, 7, 3, arg1);
    g_phyFuns->i2c_write_reg_mask(107, 1, 13, 5, 2, 9);
}

void adc_rate_set(uint32_t rate)
{
    g_phyFuns->i2c_write_reg_mask(102, 0, 4, 3, 2, (rate == 0) << 1);
    WIFI_PHY_REG_046C = (WIFI_PHY_REG_046C & ~0x20000000) | ((rate << 29) & 0x20000000);
}

void dac_rate_set(uint32_t rate)
{
    WIFI_PHY_REG_046C = (WIFI_PHY_REG_046C & ~0x2000) | ((rate << 13) & 0x2000);
}

void i2c_rc_set_reg(uint8_t arg0, uint8_t arg1, uint8_t arg2)
{
    g_phyFuns->i2c_write_reg_mask(107, 1, 11, 5, 4, arg1);
    g_phyFuns->i2c_write_reg_mask(107, 1, 8, 7, 3, arg2);
    g_phyFuns->i2c_write_reg_mask(107, 1, 13, 5, 2, arg0);
}

uint32_t phy_encode_i2c_master(uint8_t block, uint8_t reg, uint8_t value)
{
    return block | (reg << 8) | (value << 16);
}

void phy_i2c_master_fill(uint32_t index, uint32_t data)
{
    WIFI_PHY_I2C_MEM[index] = data;
}

void phy_i2c_master_mem_txcap(void)
{
    uint8_t value = g_phyFuns->i2c_read_reg(107, 1, 2);

    WIFI_PHY_I2C_MEM_REG(1) = phy_encode_i2c_master(107, 2, value);
}

void phy_i2c_master_cmd_mem_init(void)
{
    WIFI_PHY_I2C_MEM_REG(0) = 0x60267;
    WIFI_PHY_I2C_MEM_REG(1) = 0x72026b;
    WIFI_PHY_I2C_MEM_REG(2) = 0x3b036b;
    WIFI_PHY_I2C_MEM_REG(3) = 0xa4046b;
    WIFI_PHY_I2C_MEM_REG(4) = 0x2056b;
    WIFI_PHY_I2C_MEM_REG(5) = 0x88066b;
    WIFI_PHY_I2C_MEM_REG(6) = 0xb8076b;
    WIFI_PHY_I2C_MEM_REG(7) = 0x81086b;
    WIFI_PHY_I2C_MEM_REG(8) = 0x680062;
    WIFI_PHY_I2C_MEM_REG(9) = 0x280462;
    WIFI_PHY_I2C_MEM_REG(10) = ((uint32_t)phy_param.byte406 << 16) | 0xf62;
    WIFI_PHY_I2C_MEM_REG(11) = 0x260267;
    WIFI_PHY_I2C_MEM_REG(12) = ((uint32_t)phy_param.byte233 << 16) | 0x467;
    WIFI_PHY_I2C_MEM_REG(13) = ((uint32_t)phy_param.byte233 << 16) | 0x567;
    WIFI_PHY_I2C_MEM_REG(14) = ((uint32_t)phy_param.byte234 << 16) | 0x667;
    WIFI_PHY_I2C_MEM_REG(15) = ((uint32_t)phy_param.byte234 << 16) | 0x767;
    WIFI_PHY_I2C_MEM_REG(16) = ((uint32_t)phy_param.byte233 << 16) | 0xc67;
    WIFI_PHY_I2C_MEM_REG(17) = ((uint32_t)phy_param.byte233 << 16) | 0xd67;
    WIFI_PHY_I2C_MEM_REG(18) = ((uint32_t)phy_param.byte234 << 16) | 0xe67;
    WIFI_PHY_I2C_MEM_REG(19) = ((uint32_t)phy_param.byte234 << 16) | 0xf67;
    WIFI_PHY_I2C_MEM_REG(20) = ((uint32_t)phy_param.data237[0] << 16) | 0x1467;
    WIFI_PHY_I2C_MEM_REG(21) = ((uint32_t)phy_param.data237[0] << 16) | 0x1567;
    WIFI_PHY_I2C_MEM_REG(22) = ((uint32_t)phy_param.data237[1] << 16) | 0x1667;
    WIFI_PHY_I2C_MEM_REG(23) = ((uint32_t)phy_param.data237[1] << 16) | 0x1767;
    WIFI_PHY_I2C_MEM_REG(24) = ((uint32_t)phy_param.data237[0] << 16) | 0x1867;
    WIFI_PHY_I2C_MEM_REG(25) = ((uint32_t)phy_param.data237[0] << 16) | 0x1967;
    WIFI_PHY_I2C_MEM_REG(26) = ((uint32_t)phy_param.data237[3] << 16) | 0x1c67;
    WIFI_PHY_I2C_MEM_REG(27) = ((uint32_t)phy_param.data237[3] << 16) | 0x1d67;
    WIFI_PHY_I2C_MEM_REG(28) = ((uint32_t)(phy_param.data237[3] | 64) << 16) | 0x1e67;
    WIFI_PHY_I2C_MEM_REG(29) = ((uint32_t)phy_param.data237[3] << 16) | 0x1f67;
}

void phy_i2c_master_mem_cfg(uint8_t *config)
{
    config[0] = 0;
    config[1] = 0;
    config[3] = 1;
    config[4] = 29;
    config[2] = 1;
    config[5] = 1;
}

void phy_i2c_master_command_mem_cfg(uint8_t *config, uint32_t *count)
{
    config[0] = 0;
    config[1] = 0;
    config[2] = 0;
    config[3] = 1;
    config[4] = 1;
    config[5] = 1;
    config[6] = 29;
    config[7] = 1;
    *count = 2;
}

void set_freq_i2c(uint16_t frequency)
{
    uint8_t value;

    tsens_temp_read_new();
    if (phy_param.half0 > 54)
        value = 7;
    else if (phy_param.half0 < 0)
        value = 5;
    else
        value = 8;

    g_phyFuns->i2c_write_reg_mask(107, 1, 7, 3, 0, frequency > 2470 ? 5 : value);
}


