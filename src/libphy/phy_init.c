#include <stdio.h>
#include <string.h>
#include "phy_types.h"
#include "wifi_phy_reg.h"
#include "wifi_pwr_reg.h"

void ets_delay_us(uint32_t delay);
void phy_get_mac_addr(uint8_t *output);
int abs_temp(int value);
void get_iq_value(int8_t *iq, uint32_t word);
void phy_rfcal_data_sub(struct phy_cal_data *data, uint8_t backup);
void rc_cal_new(const uint8_t *reference, const uint8_t *divisors, const uint8_t *filter_divisors);
uint32_t rtc_clk_xtal_freq_get(void);
void iq_corr_enable(void);
void agc_reg_init_new(uint8_t arg0, uint8_t arg1);
void wifi_agc_sat_gain(uint32_t value);
void bb_reg_init_new(void);
void bb_wdg_cfg(void);
void tx_paon_set_new(void);
void rx_11b_opt(uint8_t enable);
void tx_pwctrl_bg_init(void);
void noise_floor_auto_set_new(void);
void phy_ant_init(void);
void bt_filter_reg_new(void);
void mac_enable_bb(uint8_t enable);
void phy_bbpll_cal(uint8_t enable);
void bias_reg_set(uint8_t enable);
void phy_set_tsens_power(uint8_t enable) __attribute__((weak));
void open_i2c_xpd_new(uint8_t enable);
void force_txrx_off(uint8_t enable);
void pbus_clear_reg(void);
void i2c_clk_sel(uint8_t value);
void fe_txrx_reset(void);
void i2c_master_reset(void);
void i2c_bbpll_set(uint8_t enable);
void i2cmst_reg_init(void);
void freq_reg_init(uint8_t arg0, uint8_t arg1);
void fe_reg_init(void);
void pwdet_reg_init_new(void);
void phy_i2c_init2(void);
void freq_i2c_data_write_new(void);
void filter_dcap_set(void);
void write_chan_freq(uint8_t channel);
void set_pbus_reg(void);
void set_chan_reg(uint8_t enable);
void set_rx_comp_new(void);
void enable_agc(void);
void disable_agc(void);
void phy_wait_freq_set_busy(void);
void phy_en_hw_set_freq(void);
void phy_wifi_enable_set(uint8_t enable);
void tsens_read_init_new(uint8_t enable, uint8_t range);
int16_t tsens_temp_read_new(void);
void i2c_rc_cal_set(uint8_t arg0, uint8_t arg1);
void phy_i2c_init1(void);
void rfpll_chgp_cal(void);
void phy_i2c_master_cmd_mem_init(void);
void i2c_sar2_init_code(uint16_t code);
void set_chan_freq_hw_init(uint8_t arg0, uint8_t arg1);
void txdc_cal_init_new(uint16_t *data, uint8_t arg1, uint8_t arg2, uint8_t bt);
void pwdet_code_cal(void);
void tx_cap_init_loop(void);
void tx_pwctrl_init_new(uint8_t arg0);
void txdc_cal_pwdet_init(uint8_t arg0, uint8_t retain);
void txiq_cal_init_new(void);
void bt_tx_gain_init(void);
void set_pbus_mem(void);
void rxiq_cal_init(uint8_t arg0, uint32_t *flags, uint8_t arg2);
void phy_rx_table_init(void);
void rfrx_sat_rst(uint8_t enable);
void phy_check_rx_sat(void);
void set_rx_gain_table(uint16_t value, uint8_t mode);
void chip_v7_set_chan(uint16_t channel, int8_t bandwidth);
void phy_param_addr(struct phy_params *data);
struct phy_functions *phy_get_romfuncs(void);
void ram_chip_i2c_readReg_org(void);
void ram_get_i2c_hostid(void);
void ram_get_i2c_read_mask(void);
void ram_get_i2c_mst0_mask(void);
void ram_set_chan_freq_sw_start(void);
void ram_pbus_rd_addr(void);
void ram_pbus_rd_shift(void);
void ram_start_tx_tone_step(void);
void ram_pbus_xpd_tx_on(void);
void ram_pwdet_tone_start(void);
void ram_read_sar_dout(void);
void ram_pwdet_wait_idle(void);
void ram_stop_tx_tone(void);
void ram_bb_gain_index(void);
void ram_set_chan_cal_interp(void);
void ram_bb_bss_cbw40(void);
void ram_txcal_debuge_mode(void);
void ram_set_loopback_gain(void);
void ram_pbus_xpd_rx_on(void);
void phy_i2c_enter_critical(void) __attribute__((weak));
void phy_i2c_exit_critical(void) __attribute__((weak));
void ram_pbus_force_mode(void);
void ram_rfpll_set_freq(void);
void phy_dis_hw_set_freq_1(void);
void bias_reg_reset(void);
void phy_xpd_rf(void);
uint32_t phy_byte_to_word(const uint8_t *data);
uint32_t phy_rfcal_data_check(uint32_t check, struct phy_cal_data *data, const uint8_t *init_data, uint32_t version);
uint16_t phy_rfcal_data_check_value(struct phy_cal_data *data, struct phy_cal_check *check, uint8_t compare);
void phy_set_23dbm(uint8_t *power);
uint32_t phy_get_rf_cal_version(void);
void freq_module_resetn(void);
void phy_dis_hw_set_freq_reg(void);
void get_temp_init_new(bool track, bool init);
void chip_v7_set_chan_offset(uint8_t offset);

void esp_phy_efuse_get_mac(uint32_t *output) __attribute__((weak));

struct phy_functions *g_phyFuns = 0;

struct phy_params phy_param = {
    .byte2 = 191,
    .byte3 = 32,
    .byte6 = 84,
    .byte10 = 1,
    .byte11 = 1,
    .half14 = 362,
    .byte18 = 22,
    .byte19 = 23,
    .byte20 = 1,
    .byte21 = 64,
    .byte22 = 2,
    .byte24 = 80,
    .byte36 = 48,
    .byte416 = 1,
};

PHY_IRAM void reg_set_new(void)
{
    WIFI_PHY_REG_08F8 = (WIFI_PHY_REG_08F8 & ~0xff) | 4;
    WIFI_PHY_REG_044C |= 0x08000000;
    WIFI_PHY_REG_046C &= ~0x20000000;
    WIFI_PHY_REG_0450 |= 0x80008000;
    WIFI_PHY_REG_7428 = (WIFI_PHY_REG_7428 & ~0x3f00) | 0x1500;
}

PHY_IRAM void wait_i2c_sdm_stable(void)
{
    uint32_t start = WIFI_PWR_NOW_REG;

    while (WIFI_PWR_NOW_REG - start < 10000) {
        if (g_phyFuns->i2c_read_reg(99, 1, 0) == 91)
            break;
    }
}

PHY_IRAM void phy_get_xtal_freq(void)
{
    uint32_t frequency = rtc_clk_xtal_freq_get();
    uint8_t code = 2;

    if (frequency != 32)
        code = frequency == 26;
    phy_param.byte81 = code;
    WIFI_PHY_REG_96130 = (WIFI_PHY_REG_96130 & ~0xff) | ((frequency - 1) & 0xff);
}

PHY_IRAM void phy_reg_init(void)
{
    reg_set_new();
    iq_corr_enable();
    agc_reg_init_new(phy_param.byte289, phy_param.byte288);
    wifi_agc_sat_gain(0x81825);
    bb_reg_init_new();
    bb_wdg_cfg();
    tx_paon_set_new();
    rx_11b_opt(1);
    tx_pwctrl_bg_init();
    noise_floor_auto_set_new();
    phy_ant_init();
    bt_filter_reg_new();
    mac_enable_bb(1);
}

PHY_IRAM void phy_wakeup_init_(void)
{
    phy_bbpll_cal(1);
    bias_reg_set(1);
    uint32_t saved = g_phyFuns->callback0();
    uint32_t clock = WIFI_PHY_REG_9814;
    WIFI_PHY_REG_9814 |= 0x404;
    WIFI_PHY_FREQ_MEM_CTRL_REG = (WIFI_PHY_FREQ_MEM_CTRL_REG & ~0x18000000) | 0x10000000;
    phy_set_tsens_power(1);
    phy_get_xtal_freq();
    open_i2c_xpd_new(0);
    force_txrx_off(1);
    pbus_clear_reg();
    i2c_clk_sel(8);
    fe_txrx_reset();
    i2c_master_reset();
    i2c_bbpll_set(0);
    i2cmst_reg_init();
    freq_reg_init(2, 4);
    fe_reg_init();
    pwdet_reg_init_new();
    phy_i2c_init2();
    freq_i2c_data_write_new();
    filter_dcap_set();
    write_chan_freq(phy_param.half284);
    set_pbus_reg();
    phy_reg_init();
    set_chan_reg(1);
    set_rx_comp_new();
    enable_agc();
    phy_wait_freq_set_busy();
    phy_en_hw_set_freq();
    phy_bbpll_cal(0);
    force_txrx_off(0);
    phy_param.byte23 = 0;
    phy_param.byte413 = 0;
    WIFI_PHY_FREQ_MEM_CTRL_REG &= ~0x18000000;
    WIFI_PHY_REG_9814 = clock;
    if (phy_param.byte414)
        phy_wifi_enable_set(0);
    g_phyFuns->callback4(saved);
}

void phy_get_romfunc_addr(void)
{
    phy_param_addr(&phy_param);
    struct phy_functions *functions = phy_get_romfuncs();
    g_phyFuns = functions;
    functions->address_slots[18] = ram_chip_i2c_readReg_org;
    functions->address_slots[17] = ram_get_i2c_hostid;
    functions->address_slots[15] = ram_get_i2c_read_mask;
    functions->address_slots[16] = ram_get_i2c_mst0_mask;
    functions->address_slots[5] = ram_set_chan_freq_sw_start;
    functions->address_slots[27] = ram_pbus_rd_addr;
    functions->address_slots[28] = ram_pbus_rd_shift;
    functions->address_slots[38] = ram_start_tx_tone_step;
    functions->address_slots[35] = ram_pbus_xpd_tx_on;
    functions->address_slots[9] = ram_pwdet_tone_start;
    functions->address_slots[11] = ram_read_sar_dout;
    functions->address_slots[10] = ram_pwdet_wait_idle;
    functions->address_slots[39] = ram_stop_tx_tone;
    functions->address_slots[42] = ram_bb_gain_index;
    functions->address_slots[2] = ram_set_chan_cal_interp;
    functions->address_slots[4] = ram_bb_bss_cbw40;
    functions->address_slots[37] = ram_txcal_debuge_mode;
    functions->address_slots[36] = ram_set_loopback_gain;
    functions->address_slots[33] = ram_pbus_xpd_rx_on;
    functions->address_slots[13] = phy_i2c_enter_critical;
    functions->address_slots[14] = phy_i2c_exit_critical;
    functions->address_slots[26] = ram_pbus_force_mode;
    functions->address_slots[12] = ram_rfpll_set_freq;
}

void rc_cal_init(void)
{
    uint8_t reference[4];
    uint8_t divisors[2];
    uint8_t filter_divisors[4];

    reference[0] = 40;
    reference[1] = 20;
    reference[2] = 30;
    reference[3] = 20;
    divisors[0] = 20;
    divisors[1] = 40;
    filter_divisors[0] = 36;
    filter_divisors[1] = 50;
    filter_divisors[2] = 22;
    filter_divisors[3] = 32;
    rc_cal_new(reference, divisors, filter_divisors);
}

void rf_init(void)
{
    phy_bbpll_cal(1);
    bias_reg_set(1);
    open_i2c_xpd_new(1);
    pbus_clear_reg();
    i2c_clk_sel(8);
    i2c_bbpll_set(1);
    i2cmst_reg_init();
    pwdet_reg_init_new();
    fe_reg_init();
    reg_set_new();
    tsens_read_init_new(1, phy_param.byte22);
    tx_pwctrl_bg_init();
    i2c_rc_cal_set(3, 1);
    rc_cal_init();
    filter_dcap_set();
    phy_param.byte406 = g_phyFuns->i2c_read_reg(0x62, 1, 15);
    phy_i2c_init1();
    rfpll_chgp_cal();
    phy_i2c_master_cmd_mem_init();
    if (!g_phyFuns->callback92(0x69, 0, 4, 3, 0))
        i2c_sar2_init_code(1400);
    set_chan_freq_hw_init(2, 4);
}

void bb_init(void)
{
    WIFI_PHY_REG_E000 |= 0x20000000;
    WIFI_PHY_FREQ_MEM_CTRL_REG = (WIFI_PHY_FREQ_MEM_CTRL_REG & ~0x18000000) | 0x10000000;
    if (!(phy_param.word164 & 8)) {
        txdc_cal_init_new(phy_param.data168, 15, 0, 0);
        pwdet_code_cal();
        tx_cap_init_loop();
        tsens_temp_read_new();
        tx_pwctrl_init_new(0);
        txdc_cal_pwdet_init(1, 0);
        txiq_cal_init_new();
        phy_param.word164 |= 8;
    }
    bt_tx_gain_init();
    set_pbus_mem();
    tsens_temp_read_new();
    rxiq_cal_init(0, &phy_param.word164, 0);
    phy_rx_table_init();
    rfrx_sat_rst(0);
    phy_check_rx_sat();
    set_rx_gain_table(0x985, 0);
    rfrx_sat_rst(1);
    phy_reg_init();
    chip_v7_set_chan(11, 0);
    WIFI_PHY_FREQ_MEM_CTRL_REG &= ~0x18000000;
    WIFI_PHY_REG_E000 &= ~0x20000000;
    if (phy_param.byte414)
        phy_wifi_enable_set(0);
}

void register_chipv7_phy_init_param(const uint8_t *data)
{
    phy_param.byte80 = data[0];
    for (uint32_t i = 0; i < 18; i++)
        phy_param.data82[i] = data[i + 2];
    phy_param.byte102 = data[24];
    for (uint32_t i = 0; i < 14; i++)
        phy_param.data112[i] = data[i + 25];
    for (uint32_t i = 0; i < 14; i++)
        phy_param.data112[i + 14] = data[i + 39];
    for (uint32_t i = 0; i < 14; i++)
        phy_param.data112[i + 28] = data[i + 53];
    for (uint32_t i = 0; i < 9; i++)
        phy_param.data103[i] = data[i + 67];
}

void phy_xpd_rf(void)
{
    disable_agc();
    WIFI_PHY_WIFI_ENABLE_REG &= ~2;
    ets_delay_us(1);
    g_phyFuns->callback88(0x67, 1, 2, 6);
    WIFI_PHY_REG_B0154 &= 0x0fffffff;
}

void phy_close_rf_(void)
{
    if (!phy_param.byte413)
        tsens_temp_read_new();

    if (!phy_param.byte37)
        return;

    uint32_t state = g_phyFuns->callback0();

    phy_dis_hw_set_freq_1();
    force_txrx_off(1);
    phy_xpd_rf();
    phy_bbpll_cal(1);
    bias_reg_reset();
    phy_param.byte23 = 1;
    g_phyFuns->callback4(state);
}

void esp_phy_efuse_get_mac(uint32_t *output)
{
    output[0] = WIFI_PHY_REG_B0844;
    output[1] = WIFI_PHY_REG_B0848;
}

void phy_get_mac_addr(uint8_t *output)
{
    uint32_t words[2];
    uint8_t *bytes = (uint8_t *)words;

    memset(bytes, 0, 6);
    esp_phy_efuse_get_mac(words);
    output[0] = bytes[5];
    output[1] = bytes[4];
    output[2] = bytes[3];
    output[3] = bytes[2];
    output[4] = bytes[1];
    output[5] = bytes[0];
}

void phy_set_mac_data(uint8_t *output, uint32_t data)
{
    uint8_t mac[8] = {0};

    output[0] = data;
    output[1] = data >> 8;
    output[2] = data >> 16;
    output[3] = data >> 24;
    phy_get_mac_addr(mac);
    for (uint32_t i = 0; i < sizeof(mac); i++)
        output[i + 4] = mac[i];
}

void phy_rfcal_data_sub(struct phy_cal_data *data, uint8_t backup)
{
    uint8_t *bytes = (uint8_t *)data;
    uint32_t offset;
    uint32_t *word = (uint32_t *)&phy_param;

    for (offset = 12; offset < 436; offset += 4, word++) {
        uint8_t *out = bytes + offset;

        if (backup) {
            for (uint32_t shift = 0; shift < 32; shift += 8, out++)
                *out = *word >> shift;
        } else {
            *word = phy_byte_to_word(out);
        }
    }
}

void rf_cal_data_recovery(const struct phy_cal_data *data)
{
    memcpy(&phy_param.word164, data->data176, sizeof(data->data176));
    phy_param.half26 = data->half38;
    phy_param.half28 = data->half40;
}

uint16_t phy_rfcal_data_check_value(struct phy_cal_data *data, struct phy_cal_check *check, uint8_t compare)
{
    uint16_t errors = 0;
    int i;
    uint8_t j;

    if (!compare) {
        rf_cal_data_recovery(data);
        for (i = 0; i < 20; i++)
            check->txdc[i] = phy_param.data168[i];
        for (i = 0; i < 12; i++)
            check->bt_txdc[i] = phy_param.data260[i];
        for (i = 0; i < 2; i++)
            check->txiq[i] = phy_param.txiq[i];
        for (i = 0; i < 4; i++)
            check->rxiq[i] = phy_param.data212[i];
        check->bt_txiq = phy_param.half258;
        for (i = 0; i < 3; i++)
            check->atten[i] = phy_param.data244[i];
        for (i = 0; i < 3; i++)
            check->bt_atten[i] = phy_param.data248[i];
        for (i = 0; i < 9; i++)
            check->dcap[i] = phy_param.data220[i];
        for (i = 0; i < 4; i++)
            check->pwdet[i] = phy_param.data398[i];
        return 0;
    }

    for (i = 0; i < 20; i += 4) {
        for (j = 0; j < 2; j++) {
            if (abs_temp(check->txdc[i + j] - phy_param.data168[i + j]) > 4)
                errors++;
        }
    }
    for (i = 0; i < 4; i++) {
        if (abs_temp(check->pwdet[i] - phy_param.data398[i]) > 4)
            errors++;
    }
    for (i = 0; i < 12; i += 4) {
        for (j = 0; j < 2; j++) {
            if (abs_temp(check->bt_txdc[i + j] - phy_param.data260[i + j]) > 4)
                errors++;
        }
    }
    for (i = 0; i < 2; i++) {
        int8_t saved_iq[2];
        int8_t current_iq[2];

        get_iq_value(saved_iq, check->txiq[i]);
        get_iq_value(current_iq, phy_param.txiq[i]);
        for (j = 0; j < 2; j++) {
            if (abs_temp(saved_iq[j] - current_iq[j]) > 4)
                errors++;
        }
    }
    for (i = 0; i < 4; i++) {
        int8_t saved_iq[2];
        int8_t current_iq[2];

        get_iq_value(saved_iq, check->rxiq[i]);
        get_iq_value(current_iq, phy_param.data212[i]);
        for (j = 0; j < 2; j++) {
            if (abs_temp(saved_iq[j] - current_iq[j]) > 4)
                errors++;
        }
    }
    {
        int8_t saved_iq[2];
        int8_t current_iq[2];

        get_iq_value(saved_iq, check->bt_txiq);
        get_iq_value(current_iq, phy_param.half258);
        for (j = 0; j < 2; j++) {
            if (abs_temp(saved_iq[j] - current_iq[j]) > 4)
                errors++;
        }
    }
    for (i = 0; i < 3; i++) {
        if (abs_temp(check->atten[i] - phy_param.data244[i]) > 4)
            errors++;
    }
    for (i = 0; i < 3; i++) {
        if (abs_temp(check->bt_atten[i] - phy_param.data248[i]) > 4)
            errors++;
    }
    for (i = 0; i < 9; i++) {
        if (abs_temp(check->dcap[i] - phy_param.data220[i]) > 4)
            errors++;
    }
    return errors;
}

int rf_cal_data_backup(struct phy_cal_data *data)
{
    phy_rfcal_data_sub(data, 1);
    return 0;
}

uint32_t phy_rfcal_data_check(uint32_t check, struct phy_cal_data *data, const uint8_t *init_data, uint32_t version)
{
    uint8_t *bytes = (uint8_t *)data;
    uint32_t checksum = 0;

    phy_set_mac_data(bytes, version);
    for (int i = 0; i < offsetof(struct phy_cal_data, checksum) / 4; i++)
        checksum += phy_byte_to_word(&bytes[i * 4]);
    checksum = ~checksum;

    uint32_t stored = phy_byte_to_word(&bytes[436]);

    if (!check) {
        bytes[436] = checksum;
        bytes[437] = checksum >> 8;
        bytes[438] = checksum >> 16;
        bytes[439] = checksum >> 24;
        return check;
    }

    return checksum != stored;
}

uint32_t register_chipv7_phy(const uint8_t *init_data, struct phy_cal_data *cal_data, uint32_t cal_mode)
{
    struct phy_cal_check saved_data;
    uint8_t default_data[128] = {
        10, 0, 0x54, 0x54, 0x50, 0x50, 0x50, 0x4c, 0x4c, 0x4c, 0x4c, 0x48, 0x44, 0x3c, 0x3c, 0x3c,
        0x4c, 0x4c, 0x4c, 0x48,
    };
    uint32_t result = 0;

    phy_get_romfunc_addr();

    uint32_t clock = WIFI_PHY_REG_9814;

    WIFI_PHY_REG_9814 |= 0x404;
    WIFI_PHY_WIFI_ENABLE_REG &= ~2;
    force_txrx_off(1);
    freq_module_resetn();
    phy_dis_hw_set_freq_reg();
    i2c_master_reset();
    if (phy_param.byte78)
        phy_set_23dbm(default_data);
    if (!phy_param.byte37) {
        if (init_data)
            register_chipv7_phy_init_param(init_data);
        else
            register_chipv7_phy_init_param(default_data);
    }
    phy_get_xtal_freq();

    uint32_t version = phy_get_rf_cal_version();

    if (!phy_param.byte37) {
        result = phy_rfcal_data_check(1, cal_data, init_data, version);
        if (cal_mode == 1 && result)
            cal_mode = 2;
        if (cal_mode == 1) {
            rf_cal_data_recovery(cal_data);
            phy_param.word164 &= ~0x102a0;
        } else {
            if (!result)
                phy_rfcal_data_check_value(cal_data, &saved_data, 0);
            phy_param.word164 = 0;
        }
    }

    uint32_t flags = phy_param.word164;

    rf_init();
    bb_init();
    get_temp_init_new(!(flags & BIT(5)), !(flags & BIT(20)));
    if (!phy_param.byte37 && cal_mode != 1) {
        if (!result)
            result = phy_rfcal_data_check_value(cal_data, &saved_data, 1) != 0;
        rf_cal_data_backup(cal_data);
        phy_rfcal_data_check(0, cal_data, init_data, phy_get_rf_cal_version());
    }
    if (!phy_param.byte37 && phy_param.byte161)
        chip_v7_set_chan_offset(0);
    phy_bbpll_cal(0);
    g_phyFuns->i2c_read_reg(99, 1, 0);
    phy_param.byte37 = 1;
    phy_en_hw_set_freq();
    force_txrx_off(0);
    WIFI_PHY_REG_9814 = clock;
    return result;
}
