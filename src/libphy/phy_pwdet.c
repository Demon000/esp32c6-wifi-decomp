#include "rom/ets_sys.h"

#include "phy_api.h"
#include "wifi_phy_reg.h"

uint16_t read_sar2_code(void);

PHY_IRAM void pwdet_reg_init_new(void)
{
    WIFI_PHY_REG_0818 = 0x0f0f0fff;
    WIFI_PHY_REG_081C = 0x00ff0f64;
    WIFI_PHY_PWDET_CTRL_REG = (WIFI_PHY_PWDET_CTRL_REG & ~0xff0) | 0x500;
    WIFI_PHY_REG_0820 = 0xaaaa;
    WIFI_PHY_PWDET_CTRL_REG = (WIFI_PHY_PWDET_CTRL_REG & ~0x00700000) | 0x00200000;
    WIFI_PHY_PWDET_STATUS_REG = (WIFI_PHY_PWDET_STATUS_REG & ~0xff) | 8;
    WIFI_PHY_REG_E000 |= 0x20000000;
    WIFI_PHY_REG_B1054 = (WIFI_PHY_REG_B1054 & 0x1fffffff) | 0x80000000;
}

void ram_pwdet_tone_start(void)
{
    WIFI_PHY_REG_E000 |= 0x20000000;
    WIFI_PHY_TX_TONE0_REG |= 0x00040000;
    ets_delay_us(1);
    WIFI_PHY_PWDET_CTRL_REG &= ~1;
    WIFI_PHY_PWDET_CTRL_REG |= 1;
    ets_delay_us(2);
    while (((WIFI_PHY_PWDET_STATUS_REG >> WIFI_PHY_PWDET_STATE_S) & 7) != 7) {
    }
    if (phy_param.byte417)
        WIFI_PHY_TX_TONE0_REG &= ~0x00040000;
}

void ram_pwdet_wait_idle(void)
{
    while (((WIFI_PHY_PWDET_STATUS_REG >> WIFI_PHY_PWDET_STATE_S) & 7) != 7) {
    }
}

void ram_read_sar_dout(uint16_t *output)
{
    volatile uint32_t *data = &WIFI_PHY_PWDET_DATA_REG(0);

    for (uint32_t i = 0; i < 4; i++) {
        uint32_t value = data[i];

        output[i * 2] = (value >> 1) & 0x1fff;
        output[i * 2 + 1] = (value >> 17) & 0x1fff;
    }
}

uint16_t get_sar2_vol_new(uint8_t range)
{
    g_phyFuns->i2c_write_reg_mask(105, 0, 7, 6, 6, 1);
    WIFI_PHY_REG_E000 |= 0x20000000;

    uint8_t old_range = (WIFI_PHY_PWDET_STATUS_REG >> 12) & 3;

    WIFI_PHY_PWDET_STATUS_REG = (WIFI_PHY_PWDET_STATUS_REG & ~0x3000) | ((range & 3) << 12);

    uint16_t code = read_sar2_code();

    WIFI_PHY_PWDET_STATUS_REG = (old_range << 12) | (WIFI_PHY_PWDET_STATUS_REG & ~0x3000);
    WIFI_PHY_REG_E000 &= ~0x20000000;
    g_phyFuns->i2c_write_reg_mask(105, 0, 7, 6, 6, 0);
    return code;
}

