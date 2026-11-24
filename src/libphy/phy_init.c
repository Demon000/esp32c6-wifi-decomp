#include "phy_api.h"
#include "wifi_phy_reg.h"

struct phy_params phy_param = {
    .words = {
        [0] = 0x20bf0000,
        [1] = 0x00540000,
        [2] = 0x01010000,
        [3] = 0x016a0000,
        [4] = 0x17160000,
        [5] = 0x00024001,
        [6] = 0x00000050,
        [9] = 0x00000030,
        [104] = 1,
    },
};

PHY_IRAM void reg_set_new(void)
{
    WIFI_PHY_REG_08F8 = (WIFI_PHY_REG_08F8 & ~0xff) | 4;
    WIFI_PHY_REG_044C |= 0x08000000;
    WIFI_PHY_REG_046C &= ~0x20000000;
    WIFI_PHY_REG_0450 |= 0x80008000;
    WIFI_PHY_REG_7428 = (WIFI_PHY_REG_7428 & ~0x3f00) | 0x1500;
}
