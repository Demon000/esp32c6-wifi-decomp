#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct phy_params {
    union {
        struct {
            int16_t half0;
            uint8_t byte2;
            uint8_t byte3;
            int16_t half4;
            int8_t byte6;
            uint8_t byte7;
            uint8_t byte8;
            uint8_t byte9;
            uint8_t byte10;
            uint8_t byte11;
            union {
                uint8_t pad12[10];
                struct {
                    uint8_t pad12_14[2];
                    uint16_t half14;
                    uint16_t half16;
                    uint8_t byte18;
                    uint8_t byte19;
                    uint8_t byte20;
                    uint8_t pad21;
                };
            };
            uint8_t byte22;
            uint8_t byte23;
            union {
                uint8_t pad24[2];
                struct {
                    int8_t byte24;
                    uint8_t pad25;
                };
            };
            uint16_t half26;
            uint16_t half28;
            uint8_t pad30[2];
            int16_t half32;
            uint8_t pad34[2];
            int8_t byte36;
            uint8_t byte37;
            uint8_t byte38;
            uint8_t pad39;
            uint8_t byte40;
            uint8_t byte41;
            uint8_t pad42;
            uint8_t byte43;
            uint8_t current_level;
            uint8_t pad45[3];
            uint32_t pbus_regs[6];
            int16_t half72;
            uint8_t byte74;
            uint8_t pad75[2];
            uint8_t byte77;
            uint8_t byte78;
            uint8_t pad79;
            uint8_t byte80;
            uint8_t byte81;
            int8_t data82[20];
            uint8_t byte102;
            int8_t data103[9];
            union {
                int8_t data112[52];
                struct {
                    uint8_t pad112[49];
                    uint8_t byte161;
                    int8_t byte162;
                    uint8_t pad163;
                };
            };
            uint32_t word164;
            union {
                uint8_t pad168[40];
                uint16_t data168[20];
            };
            uint16_t half208;
            uint16_t half210;
            uint16_t data212[4];
            uint8_t data220[9];
            uint8_t pad229;
            uint16_t half230;
            uint8_t byte232;
            uint8_t byte233;
            uint8_t byte234;
            uint8_t byte235;
            uint8_t byte236;
            uint8_t data237[4];
            int8_t data241[3];
            int8_t data244[3];
            int8_t byte247;
            int8_t data248[3];
            int8_t data251[3];
            int8_t byte254;
            uint8_t pad255;
            uint16_t half256;
            uint16_t half258;
            uint16_t data260[12];
            union {
                uint16_t half284;
                struct {
                    uint8_t byte284;
                    uint8_t byte285;
                };
            };
            uint8_t byte286;
            int8_t byte287;
            union {
                uint16_t half288;
                struct {
                    uint8_t byte288;
                    uint8_t byte289;
                };
            };
            int8_t byte290;
            int8_t byte291;
            int8_t byte292;
            uint8_t pad293[9];
            int16_t half302;
            int16_t half304;
            int16_t data306[14];
            int16_t data334[16];
            int16_t data366[2];
            int16_t data370[14];
            uint16_t data398[4];
            uint8_t byte406;
            uint8_t pad407;
            int16_t half408;
            uint8_t byte410;
            uint8_t ble_chan_base;
            uint8_t byte412;
            uint8_t byte413;
            uint8_t byte414;
            uint8_t pad415;
            uint8_t byte416;
            uint8_t byte417;
            union {
                struct {
                    uint8_t pad418[3];
                    uint8_t byte421;
                };
                struct {
                    uint16_t half418;
                    uint8_t byte420;
                    uint8_t pad421;
                };
            };
            uint8_t byte422;
            uint8_t byte423;
        };
        uint32_t words[106];
    };
};

struct phy_rx_dc {
    int16_t i;
    int16_t q;
};

struct phy_functions {
    union {
        struct {
            uint32_t (*callback0)(void);
            void (*callback4)(uint32_t value);
            int8_t (*set_chan_cal_interp)(const int8_t *values, uint16_t channel);
            void (*callback12)(uint8_t value);
            void (*bb_bss_cbw40)(uint32_t offset);
            uint8_t pad20[8];
            void (*callback28)(void);
            uint8_t pad32[16];
            void (*rfpll_set_freq)(uint32_t frequency, uint8_t xtal, int32_t offset, uint8_t *output);
            void (*i2c_enter_critical)(void);
            void (*i2c_exit_critical)(void);
            uint16_t (*get_i2c_read_mask)(uint8_t block);
            uint16_t (*get_i2c_mst0_mask)(uint8_t block);
            uint8_t pad68[12];
            uint8_t (*i2c_read_reg)(uint8_t block, uint8_t host, uint8_t reg);
            uint8_t pad84[4];
            void (*callback88)(uint8_t block, uint8_t host, uint8_t reg, uint8_t value);
            union {
                uint8_t pad92[4];
                uint8_t (*callback92)(uint8_t block, uint8_t host, uint8_t reg, uint8_t msb, uint8_t lsb);
            };
            void (*i2c_write_reg_mask)(uint8_t block, uint8_t host, uint8_t reg,
                                     uint8_t msb, uint8_t lsb, uint8_t value);
            void (*callback100)(const uint8_t *data, uint8_t channel);
            uint8_t pad104[4];
            uint32_t (*callback108)(uint8_t block, uint8_t reg);
            uint32_t (*callback112)(uint8_t block, uint8_t reg);
            void (*callback116)(uint8_t block, uint8_t reg, uint16_t value);
            union {
                uint16_t (*callback120)(uint8_t block, uint8_t reg);
                uint32_t (*callback120_word)(uint8_t block, uint8_t reg);
            };
            void (*callback124)(uint32_t value);
            void (*callback128)(void);
            void (*pbus_xpd_rx_on)(uint8_t value);
            void (*callback136)(void);
            void (*callback140)(uint8_t value, uint8_t mode);
            void (*set_loopback_gain)(uint16_t tx_gain, uint16_t arg1, uint16_t rx_gain);
            void (*callback148)(void);
            void (*callback152)(uint32_t enable0, int32_t step0, uint8_t attenuation0,
                                uint32_t enable1, int32_t step1, uint8_t attenuation1);
            void (*callback156)(uint8_t value);
            void (*callback160)(uint32_t mode, uint32_t samples);
            void (*callback164)(void);
        };
        void (*address_slots[43])(void);
    };
};

struct phy_cal_data {
    uint8_t pad0[38];
    uint16_t half38;
    uint16_t half40;
    uint8_t pad42[134];
    uint8_t data176[244];
    uint8_t pad420[16];
    uint8_t checksum[4];
};

struct phy_cal_check {
    uint16_t txdc[20];
    uint16_t bt_txdc[12];
    uint16_t txiq[2];
    uint16_t rxiq[4];
    uint16_t bt_txiq;
    int8_t atten[3];
    int8_t bt_atten[3];
    uint8_t dcap[9];
    uint8_t pad93;
    uint16_t pwdet[4];
};

extern struct phy_params phy_param;
extern struct phy_functions *g_phyFuns;

_Static_assert(sizeof(struct phy_params) == 424, "PHY parameters");
_Static_assert(offsetof(struct phy_params, byte22) == 22, "PHY temperature range");
_Static_assert(offsetof(struct phy_params, word164) == 164, "PHY calibration flags");
_Static_assert(offsetof(struct phy_params, half284) == 284, "PHY channel");
_Static_assert(offsetof(struct phy_functions, rfpll_set_freq) == 48, "PHY RF PLL frequency");
_Static_assert(offsetof(struct phy_functions, get_i2c_mst0_mask) == 64, "PHY I2C master mask");
_Static_assert(offsetof(struct phy_functions, i2c_read_reg) == 80, "PHY I2C read");
_Static_assert(offsetof(struct phy_functions, i2c_write_reg_mask) == 96, "PHY I2C write");
_Static_assert(offsetof(struct phy_functions, callback116) == 116, "PHY callback 116");
_Static_assert(sizeof(struct phy_cal_data) == 440, "PHY calibration data");
_Static_assert(offsetof(struct phy_cal_data, data176) == 176, "PHY calibration payload");
_Static_assert(sizeof(struct phy_cal_check) == 102, "PHY calibration check");

_Static_assert(offsetof(struct phy_params, byte40) == 40, "PHY byte40");
_Static_assert(offsetof(struct phy_params, byte41) == 41, "PHY byte41");
_Static_assert(offsetof(struct phy_params, byte74) == 74, "PHY byte74");
_Static_assert(offsetof(struct phy_params, byte406) == 406, "PHY byte406");
_Static_assert(offsetof(struct phy_params, byte410) == 410, "PHY byte410");
_Static_assert(offsetof(struct phy_functions, callback88) == 88, "PHY callback88");
_Static_assert(offsetof(struct phy_functions, callback108) == 108, "PHY callback108");
_Static_assert(offsetof(struct phy_functions, callback112) == 112, "PHY callback112");
_Static_assert(offsetof(struct phy_functions, callback128) == 128, "PHY callback128");
