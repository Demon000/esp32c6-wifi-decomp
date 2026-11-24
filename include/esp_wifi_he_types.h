/*
 * SPDX-FileCopyrightText: 2022-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

/* Types of the HE test interface, copied from ESP-IDF v6.1
 * esp_wifi_he_types.h and esp_private/esp_wifi_he_types_private.h as
 * configured for the ESP32-C6. */

typedef enum {
    ESP_WIFI_ACI_VO,
    ESP_WIFI_ACI_VI,
    ESP_WIFI_ACI_BE,
    ESP_WIFI_ACI_BK,
    ESP_WIFI_ACI_MAX,
} esp_wifi_aci_t;

typedef enum {
    SIG_MODE_LEGACY = 0,
    SIG_MODE_HT = 1,
    SIG_MODE_HE = 2,
    SIG_MODE_VHT = 3,
} sig_mode_t;

typedef struct {
    uint32_t format : 1;
    uint32_t beam_change : 1;
    uint32_t ul_dl : 1;
    uint32_t he_mcs : 4;
    uint32_t dcm : 1;
    uint32_t bss_color : 6;
    uint32_t rsvd : 1;
    uint32_t spatial_reuse : 4;
    uint32_t bw : 2;
    uint32_t gi_and_he_ltf_size : 2;
    uint32_t nsts_and_midamble_periodicity : 3;
    uint32_t rsvd1 : 6;
} esp_wifi_su_siga1_t;

typedef struct {
    uint16_t txop : 7;
    uint16_t coding : 1;
    uint16_t ldpc_extra_symbol_segment : 1;
    uint16_t stbc : 1;
    uint16_t beamformed : 1;
    uint16_t pre_fec_padding_factor : 2;
    uint16_t pe_disambiguity : 1;
    uint16_t rsvd : 1;
    uint16_t doppler : 1;
} __attribute__((packed)) esp_wifi_su_siga2_t;

typedef struct {
    uint16_t txop : 7;
    uint16_t rsvd : 1;
    uint16_t nltf_and_midamble_periodicity : 3;
    uint16_t ldpc_extra_symbol_segment : 1;
    uint16_t stbc : 1;
    uint16_t pre_fec_padding_factor : 2;
    uint16_t pe_disambiguation : 1;
} __attribute__((packed)) esp_wifi_mu_siga2_t;

typedef struct {
    uint32_t ul_dl : 1;
    uint32_t sigb_mcs : 3;
    uint32_t sigb_dcm : 1;
    uint32_t bss_color : 6;
    uint32_t spatial_reuse : 4;
    uint32_t bw : 3;
    uint32_t sigb_sym_num_or_mu_mimo_users : 4;
    uint32_t sigb_compression : 1;
    uint32_t gi_and_he_ltf_size : 2;
    uint32_t doppler : 1;
    uint32_t rsvd : 6;
} esp_wifi_mu_siga1_t;

typedef struct {
    uint32_t ru_allocation : 8;
    uint32_t crc : 4;
    uint32_t tail : 6;
} esp_wifi_mu_sigb_common_t;

typedef struct {
    uint32_t sta_id : 11;
    uint32_t nsts : 3;
    uint32_t beamformed : 1;
    uint32_t he_mcs : 4;
    uint32_t dcm : 1;
    uint32_t coding : 1;
} esp_wifi_mu_sigb_user_non_mimo_t;

typedef struct {
    uint32_t sta_id : 11;
    uint32_t spatial_config : 4;
    uint32_t he_mcs : 4;
    uint32_t rsvd : 1;
    uint32_t coding : 1;
} esp_wifi_mu_sigb_user_mimo_t;

#define ESP_TEST_RX_MU_USER_NUM 9

typedef struct {
    uint16_t aid;
    uint32_t mimo_rx;
    uint32_t mimo_sigb_mcs[6];
    uint32_t mimo_user_num_occu[7];
    struct {
        uint16_t aid;
        uint32_t occu_mcs[12];
        uint32_t occu_ss[8];
    } mimo[ESP_TEST_RX_MU_USER_NUM];
    uint32_t nonmimo_rx;
    uint32_t nonmimo_sigb_mcs[6];
    uint32_t nonmimo_ru_alloc[256][9];
    uint32_t nonmimo_user_num_occu[9];
    struct {
        uint16_t aid;
        uint32_t occu_nsts[8];
        uint32_t occu_mcs[12];
        uint32_t txbf;
        uint32_t dcm;
    } nonmimo[ESP_TEST_RX_MU_USER_NUM];
    uint32_t ru_alloc_96_num_2046;
    uint32_t ru_alloc_112_num_2046;
} esp_test_rx_mu_statistics_t;

typedef struct {
    uint32_t legacy;
    uint32_t legacy_noeb;
    uint32_t ht;
    uint32_t ht_noeb;
    uint32_t ht_retry;
    uint32_t ersu;
    uint32_t ersu_noeb;
    uint32_t ersu_dcm;
    uint32_t su;
    uint32_t su_noeb;
    uint32_t su_stbc;
    uint32_t su_txbf;
    uint32_t su_retry;
    uint32_t mu;
    uint32_t mu_noeb;
    uint32_t mu_stbc;
    uint32_t mu_mimo;
    uint32_t mu_ofdma;
    uint32_t mu_txbf;
    uint32_t mu_retry;
    uint32_t rx_isr;
    uint32_t rx_nblks;
} esp_test_rx_statistics_t;

typedef enum {
    TEST_TX_SUCCESS,
    TEST_TX_FAIL_RTS,
    TEST_TX_WAIT_CTS,
    TEST_TX_FAIL_CTS,
    TEST_TX_FAIL_DATA,
    TEST_TX_WAIT_ACK,
    TEST_TX_FAIL_MAX,
} esp_test_tx_fail_state_t;

typedef enum {
    TEST_TX_WAIT_MATCH,
    TEST_TX_WAIT_NOT2SELF,
    TEST_TX_MISMATCH,
    TEST_TX_WAIT_TIMEOUT,
    TEST_TX_WAIT_MAX,
} esp_test_tx_fail_match_t;

typedef enum {
    TEST_TX_FAIL_ERROR_H00,
    TEST_TX_FAIL_ERROR_H53,
    TEST_TX_FAIL_ERROR_H63,
    TEST_TX_FAIL_ERROR_H75,
    TEST_TX_FAIL_ERROR_H41,
    TEST_TX_FAIL_ERROR_H42,
    TEST_TX_FAIL_ERROR_H47,
    TEST_TX_FAIL_ERROR_H80,
    TEST_TX_FAIL_ERROR_H5A,
    TEST_TX_FAIL_ERROR_HXX,
    TEST_TX_FAIL_ERROR_MAX,
} esp_test_tx_fail_error_t;

typedef struct {
    uint32_t match[TEST_TX_WAIT_MAX][TEST_TX_FAIL_ERROR_MAX];
    uint32_t count;
} esp_test_tx_fail_statistics_t;

typedef struct {
    uint32_t tb_last;
    uint32_t tb_times;
    uint32_t tb_rx_ba;
    uint32_t retry_edca;
    uint32_t retry_tb;
    uint32_t rx_ack;
    uint32_t rx_ba;
    uint32_t rx_dump_ba;
    uint8_t rx_max_bitmap;
    uint8_t rx_min_bitmap;
    uint32_t rx_tot_bitmap;
    uint32_t tx_enable;
    uint32_t tx_complete;
    uint32_t tx_succ;
    uint32_t tx_no_mem;
    uint32_t tx_max_rtt;
    uint32_t tx_min_rtt;
    uint32_t tx_tot_rtt;
    uint32_t tx_seq_max_rtt;
    uint32_t tx_seq_min_rtt;
    int64_t tx_start_time;
    int64_t tx_seqno_time;
    int64_t tx_muedca_time;
    uint32_t tx_max_muedca_time;
    uint32_t tx_min_muedca_time;
    uint32_t tx_tot_muedca_time;
    uint32_t muedca_times;
    uint32_t tx_muedca_enable;
    uint32_t collision;
    uint32_t timeout;
    uint32_t tx_error_a0;
} esp_test_tx_statistics_t;

typedef struct {
    uint32_t complete_suc_tb;
    uint32_t complete_ack_tb;
    uint32_t complete_err_tb;
    uint32_t complete_tb_suc_count;
    uint32_t complete_tb_ack_count;
    uint32_t complete_tb_err_count;
    uint32_t complete_tb_tot_count;
    uint32_t complete_tb_pack_sent;
} esp_test_tx_tb_statistics_t;

typedef struct {
    uint16_t rx_trig;
    uint16_t tb_times;
    uint16_t tb_qos_null;
    uint16_t tx_bfrpt;
    uint16_t tb_cca_cancel;
    uint16_t tb_sifs_abort;
    uint16_t tb_pwr_outof_range;
    uint16_t vht_bfrpt;
    uint16_t polled_vht_bfrpt;
} esp_test_hw_tb_statistics_t;

typedef struct {
    uint16_t rx_fcs_err;
    uint16_t rx_abort;
    uint16_t rx_abort_fcs_pass;
    uint16_t nrx_err_pwrdrop;
    uint16_t nrx_hesigb_err;
    uint16_t rx_samebm_errcnt;
    uint16_t rx_mpdu;
    uint16_t rx_end_cnt;
    uint16_t rx_datasuc;
    int16_t rx_cfo_hz;
    uint16_t rx_sf;
    uint16_t rx_other_ucast;
    uint16_t rx_buf_fullcnt;
    uint16_t rx_fifo_ovfcnt;
    uint16_t rx_tkip_errcnt;
    uint16_t rx_btblock_err;
    uint16_t rx_freqhop_err;
    uint16_t rx_lastunmatch_err;
    uint16_t rx_ack_int_cnt;
    uint16_t rx_rts_int_cnt;
    uint16_t brx_err_agc;
    uint16_t brx_err;
    uint16_t nrx_err;
    uint16_t nrx_err_abort;
    uint16_t nrx_err_agcexit;
    uint16_t nrx_err_bboff;
    uint16_t nrx_err_fdm_wdg;
    uint16_t nrx_err_restart;
    uint16_t nrx_err_serv;
    uint16_t nrx_err_txover;
    uint16_t nrx_err_unsupport;
    uint16_t nrx_err_heformat;
    uint16_t nrx_htsig_err;
    uint16_t nrx_heunsupport;
    uint16_t nrx_hesiga_crc;
    uint16_t rxhung_statis;
    uint16_t txhung_statis;
    uint32_t rxtxhung;
} esp_test_hw_rx_statistics_t;

typedef struct {
    uint32_t tot;
    uint32_t occurs[2];
} esp_test_rx_error_occurs_t;
