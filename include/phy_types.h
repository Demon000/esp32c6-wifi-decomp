#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct phy_params {
    union {
        struct {
            uint8_t pad0[6];
            int8_t byte6;
            uint8_t pad7[4];
            uint8_t byte11;
            uint8_t pad12[10];
            uint8_t byte22;
            uint8_t pad23[21];
            uint8_t current_level;
            uint8_t pad45[3];
            uint32_t pbus_regs[6];
            uint8_t pad72[6];
            uint8_t byte78;
            uint8_t pad79;
            uint8_t byte80;
            uint8_t pad81;
            int8_t data82[20];
            uint8_t byte102;
            int8_t data103[9];
            int8_t data112[52];
            uint32_t word164;
            uint8_t pad168[64];
            uint8_t byte232;
            uint8_t byte233;
            uint8_t byte234;
            uint8_t pad235[2];
            uint8_t data237[4];
            uint8_t pad241[43];
            uint16_t half284;
            uint8_t byte286;
            int8_t byte287;
            uint8_t pad288[2];
            int8_t byte290;
            uint8_t pad291[120];
            uint8_t ble_chan_base;
            uint8_t pad412;
            uint8_t byte413;
            uint8_t byte414;
            uint8_t pad415[6];
            uint8_t byte421;
            uint8_t byte422;
            uint8_t byte423;
        };
        uint32_t words[106];
    };
};

struct phy_functions {
    uint8_t pad0[80];
    uint8_t (*i2c_read_reg)(uint8_t block, uint8_t host, uint8_t reg);
    uint8_t pad84[12];
    void (*i2c_write_reg_mask)(uint8_t block, uint8_t host, uint8_t reg,
                             uint8_t msb, uint8_t lsb, uint8_t value);
};

extern struct phy_params phy_param;
extern struct phy_functions *g_phyFuns;

_Static_assert(sizeof(struct phy_params) == 424, "PHY parameters");
_Static_assert(offsetof(struct phy_params, byte22) == 22, "PHY temperature range");
_Static_assert(offsetof(struct phy_params, word164) == 164, "PHY calibration flags");
_Static_assert(offsetof(struct phy_params, half284) == 284, "PHY channel");
_Static_assert(offsetof(struct phy_functions, i2c_read_reg) == 80, "PHY I2C read");
_Static_assert(offsetof(struct phy_functions, i2c_write_reg_mask) == 96, "PHY I2C write");
