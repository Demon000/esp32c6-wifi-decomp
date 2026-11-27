#pragma once

#include "phy_types.h"

struct phy_max_pwr;

uint8_t wifi_11g_rate_chg_new(uint8_t rate);
void get_target_pwr(uint8_t rate, struct phy_max_pwr *power);
int16_t phy_get_noise_floor(void);
void mac_tx_chan_offset_new(uint8_t offset);
void bb_bss_cbw40_dig(uint8_t enable);
void wifi_fbw_sel(uint8_t enable);
void cbw2040_cfg(uint8_t enable);
void freq_module_resetn(void);
int phy_printf(const char *format, ...);
uint32_t get_freq_mem_param(uint8_t type);
uint16_t get_freq_mem_addr(uint8_t arg0, uint8_t arg1, uint8_t channel, uint8_t word);
void freq_i2c_mem_write_new(uint16_t addr, uint32_t data, uint8_t mask);
uint8_t get_rc_dout(void);
void phy_set_tsens_power(uint8_t power) __attribute__((weak));
void ant_dft_cfg_rom(bool ant1);
void ant_wifitx_cfg_rom(uint8_t ant0, uint8_t ant1);
void ant_wifirx_cfg_rom(bool enable_auto, uint8_t ant0, uint8_t ant1);
void ant_bttx_cfg_rom(uint8_t antenna);
void ant_btrx_cfg_rom(bool enable_auto, uint8_t ant0, uint8_t ant1);
int8_t ram_temp_to_power(int16_t temperature, int16_t reference, bool bt);
void bt_set_tx_gain(uint8_t arg0);
void wifi_set_tx_gain(uint16_t channel, uint8_t arg1);
void wifi_get_target_power_new(uint16_t channel, int8_t *output);
void pbus_debugmode(void);
void pbus_workmode(void);
void phy_set_most_tpw(int8_t power);
void phy_reg_init(void);
void enable_agc(void);
int16_t tsens_temp_read_new(void);
uint32_t phy_get_rf_cal_version(void);
uint16_t read_pll_cap(void);
void write_pll_cap(int16_t cap);
void pll_cap_mem_update_new(int16_t correction);
int16_t phy_rfpll_cap_init_cal_new(void);
void set_rf_freq_offset(uint8_t xtal, uint16_t frequency, int16_t offset);
uint32_t mhz2ieee(uint16_t frequency);
void chip_v7_set_chan(uint16_t channel, int8_t bandwidth);
void freq_chan_en_sw(void);
void get_rf_freq_init_new(uint8_t channel, uint8_t arg1);
void freq_i2c_data_write_new(void);
void rc_cal_new(const uint8_t *reference, const uint8_t *divisors, const uint8_t *filter_divisors);
void phy_get_mac_addr(uint8_t *output);
void phy_rfcal_data_sub(struct phy_cal_data *data, uint8_t backup);
uint16_t tsens_code_read(void);
int16_t code_to_temp(uint16_t code, int8_t offset);
uint8_t tsens_dac_cal_new(int16_t temperature, uint8_t index);
void get_chan_target_power_new(uint16_t channel, int8_t power, int8_t *output,
                              const int8_t *arg3, uint8_t arg4, const int8_t *arg5,
                              const int8_t *arg6);
