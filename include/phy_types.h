#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct phy_params {
    union {
        struct {
            int16_t half0;
            uint8_t byte2;
            uint8_t pad3;
            int16_t half4;
            int8_t byte6;
            uint8_t pad7[4];
            uint8_t byte11;
            uint8_t pad12[10];
            uint8_t byte22;
            uint8_t pad23[3];
            uint16_t half26;
            uint16_t half28;
            uint8_t pad30[2];
            int16_t half32;
            uint8_t pad34[2];
            int8_t byte36;
            uint8_t pad37;
            uint8_t byte38;
            uint8_t pad39[5];
            uint8_t current_level;
            uint8_t pad45[3];
            uint32_t pbus_regs[6];
            int16_t half72;
            uint8_t pad74[4];
            uint8_t byte78;
            uint8_t pad79;
            uint8_t byte80;
            uint8_t byte81;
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
            uint16_t half288;
            int8_t byte290;
            uint8_t pad291[11];
            int16_t half302;
            int16_t half304;
            uint8_t pad306[105];
            uint8_t ble_chan_base;
            uint8_t pad412;
            uint8_t byte413;
            uint8_t byte414;
            uint8_t pad415[2];
            uint8_t byte417;
            uint8_t pad418[3];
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
    uint8_t pad100[16];
    void (*callback116)(uint8_t block, uint8_t reg, uint16_t value);
};

struct phy_cal_data {
    uint8_t pad0[38];
    uint16_t half38;
    uint16_t half40;
    uint8_t pad42[134];
    uint8_t data176[244];
    uint8_t pad420[20];
};

extern struct phy_params phy_param;
extern struct phy_functions *g_phyFuns;

_Static_assert(sizeof(struct phy_params) == 424, "PHY parameters");
_Static_assert(offsetof(struct phy_params, byte22) == 22, "PHY temperature range");
_Static_assert(offsetof(struct phy_params, word164) == 164, "PHY calibration flags");
_Static_assert(offsetof(struct phy_params, half284) == 284, "PHY channel");
_Static_assert(offsetof(struct phy_functions, i2c_read_reg) == 80, "PHY I2C read");
_Static_assert(offsetof(struct phy_functions, i2c_write_reg_mask) == 96, "PHY I2C write");
_Static_assert(offsetof(struct phy_functions, callback116) == 116, "PHY callback 116");
_Static_assert(sizeof(struct phy_cal_data) == 440, "PHY calibration data");
_Static_assert(offsetof(struct phy_cal_data, data176) == 176, "PHY calibration payload");
