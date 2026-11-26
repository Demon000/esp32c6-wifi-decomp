#pragma once

#include <stdint.h>

struct he_trs_control {
    uint32_t vht_he : 2;
    uint32_t control_id : 4;
    uint32_t ul_data_symbols : 5;
    uint32_t ru_allocation_region : 1;
    uint32_t ru_allocation : 7;
    uint32_t ap_tx_power : 5;
    uint32_t ul_target_rssi : 5;
    uint32_t mcs : 2;
    uint32_t reserved : 1;
};

/* The BSR Control subfield of an HE variant HT Control field. */
struct he_bsr_control {
    uint32_t vht_he : 2;
    uint32_t control_id : 4;
    uint32_t aci_bitmap : 4;
    uint32_t delta_tid : 2;
    uint32_t aci_high : 2;
    uint32_t scaling_factor : 2;
    uint32_t queue_size_high : 8;
    uint32_t queue_size_all : 8;
};

struct he_trig_user {
    union {
        struct {
            uint32_t aid12 : 12;
            uint32_t ru_allocation_region : 1;
            uint32_t ru_allocation : 7;
            uint32_t coding : 1;
            uint32_t mcs : 4;
            uint32_t dcm : 1;
            uint32_t : 6;
        } __attribute__((packed));
        struct {
            uint32_t : 26;
            uint32_t number_ra_ru : 5;
            uint32_t more_ra_ru : 1;
        } __attribute__((packed));
        struct {
            uint32_t : 26;
            uint32_t starting_spatial_stream : 3;
            uint32_t nsts : 3;
        } __attribute__((packed));
    };
    uint8_t target_rssi : 7;
    uint8_t reserved : 1;
} __attribute__((packed));

struct he_trig_common_info {
    uint32_t trigger_type : 4;
    uint32_t ul_length : 12;
    uint32_t more_tf : 1;
    uint32_t cs_required : 1;
    uint32_t ul_bw : 2;
    uint32_t gi_and_ltf_type : 2;
    uint32_t mu_mimo_ltf_mode : 1;
    uint32_t num_he_ltf_symbols : 3;
    uint32_t ul_stbc : 1;
    uint32_t ldpc_extra_symbol_segment : 1;
    uint32_t ap_tx_power : 6;
    uint32_t pre_fec_padding_factor : 2;
    uint32_t pe_disambiguity : 1;
    uint32_t ul_spatial_reuse : 16;
    uint32_t doppler : 1;
    uint32_t ul_he_siga2_reserved : 9;
    uint32_t reserved : 1;
} __attribute__((packed, aligned(4)));

struct he_mubar_dependent {
    union {
        struct {
            uint8_t ack_policy : 1;
            uint8_t type : 4;
            uint8_t reserved : 3;
            uint8_t reserved1 : 4;
            uint8_t tid : 4;
        };
        uint16_t control;
    };
    uint16_t starting_sequence_control;
} __attribute__((packed));
