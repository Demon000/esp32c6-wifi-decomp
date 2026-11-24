#include "phy_api.h"
#include "wifi_phy_reg.h"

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

void save_pbus_reg(void)
{
    phy_param.pbus_regs[0] = WIFI_PHY_PBUS_REG(0);
    phy_param.pbus_regs[1] = WIFI_PHY_PBUS_REG(1);
    phy_param.pbus_regs[2] = WIFI_PHY_PBUS_REG(2);
    phy_param.pbus_regs[3] = WIFI_PHY_PBUS_REG(3);
    phy_param.pbus_regs[4] = WIFI_PHY_PBUS_REG(4);
    phy_param.pbus_regs[5] = WIFI_PHY_PBUS_REG(5);
}
