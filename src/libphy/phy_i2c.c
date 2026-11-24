#include "phy_api.h"
#include "wifi_phy_reg.h"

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

void dac_rate_set(uint32_t rate)
{
    WIFI_PHY_REG_046C = (WIFI_PHY_REG_046C & ~0x2000) | ((rate << 13) & 0x2000);
}

uint32_t phy_encode_i2c_master(uint8_t block, uint8_t reg, uint8_t value)
{
    return block | (reg << 8) | (value << 16);
}

void phy_i2c_master_mem_txcap(void)
{
    uint8_t value = g_phyFuns->i2c_read_reg(107, 1, 2);

    WIFI_PHY_I2C_MEM_REG(1) = phy_encode_i2c_master(107, 2, value);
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
