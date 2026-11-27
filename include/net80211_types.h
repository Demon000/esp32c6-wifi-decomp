#pragma once

#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

#include "esp_wifi.h"
#include "esp_wifi_he_types.h"

#include "supplicant_types.h"

#include "esp_wifi_driver.h"

#include "esp_mesh_quick.h"
#include "chm_types.h"
#include "ieee80211.h"

struct ieee80211_wapi_ie {
    int proto;
    int pairwise_cipher;
    int group_cipher;
    int key_mgmt;
    int capabilities;
    uint8_t pad20[8];
};

struct ieee80211_wapi_callbacks {
    int (*callback0)(uint8_t *src_addr, uint8_t *buf, uint32_t len);
    int (*callback4)(const uint8_t *ie, uint8_t len, struct ieee80211_wapi_ie *parsed);
    int (*callback8)(uint8_t *frm);
    void (*callback12)(const uint8_t *ie, uint32_t len);
    void (*callback16)(const uint8_t *addr);
    void (*callback20)(void);
    void (*callback24)(const char *password, int arg);
};

_Static_assert(offsetof(struct ieee80211_wapi_callbacks, callback8) == 8, "ieee80211_wapi_callbacks layout");
_Static_assert(offsetof(struct ieee80211_wapi_callbacks, callback20) == 20, "ieee80211_wapi_callbacks layout");

/* Structures of libnet80211 shared between its objects. Fields that no
 * evidence names yet stay numbered by their offset. */

/* A rate set as the BSD net80211 keeps it, with the rates following the
 * count. */
struct ieee80211_rateset {
    uint8_t rs_nrates;
    uint8_t rs_rates[15];
};

/* Receive counters of one interface, named after the columns that
 * dbg_hmac_rxtx_statis_dump() prints. */
struct hmac_rx_cnt {
    uint32_t all;
    uint32_t data;
    uint16_t ctl;
    uint16_t mgmt;
    uint16_t bcn_probe;
    uint8_t assoc;
    uint8_t auth;
    uint8_t deauth;
    uint8_t action;
    uint16_t amsdu;
};

struct hmac_ap_rx_cnt {
    uint32_t all;
    uint32_t data;
    uint16_t ctl;
    uint16_t mgmt;
    uint16_t bcn_probe;
    uint8_t auth;
    uint8_t assoc;
    uint8_t deauth;
    uint8_t action;
    uint16_t amsdu;
};

enum {
    HMAC_CNT_STA = 0,
    HMAC_CNT_AP = 1,
};

/* g_hmac_cnt in ieee80211_debug.o, 64 bytes. */
struct hmac_cnt {
    struct hmac_rx_cnt sta_rx;
    struct hmac_ap_rx_cnt ap_rx;
    uint32_t ap_tx;
    uint32_t sta_tx;
    uint16_t psq_tx;
    uint16_t psq_mc;
    uint16_t psq_uc;
    uint16_t reorder;
    uint16_t oos;
    uint16_t ps_uc1;
    uint16_t amsdu_tx;
    uint16_t half62;
};

extern struct hmac_cnt g_hmac_cnt;

/* Interface indices of ESP-IDF's wifi_interface_t. */
#define NET80211_IF_STA 0
#define NET80211_IF_AP 1

/* txa_flags bits, as in BSD net80211. */
#define IEEE80211_AGGR_RUNNING 0x0004

/* The transmit A-MPDU state of one TID of a node. */
struct ieee80211_tx_ampdu {
    struct ieee80211_node *txa_ni;
    /* The timer of the ADDBA exchange. */
    ETSTimer txa_timer;
    uint8_t pad24[20];
    uint16_t txa_flags;
    uint8_t pad46;
    uint8_t txa_tid;
    uint8_t txa_token;
    uint8_t pad49[21];
    uint16_t txa_start;
    uint8_t pad72[2];
    uint16_t txa_wnd;
    uint8_t txa_attempts;
    uint8_t pad77[43];
};

_Static_assert(offsetof(struct ieee80211_tx_ampdu, txa_flags) == 44, "ieee80211_tx_ampdu layout");
_Static_assert(offsetof(struct ieee80211_tx_ampdu, txa_token) == 48, "ieee80211_tx_ampdu layout");
_Static_assert(offsetof(struct ieee80211_tx_ampdu, txa_start) == 70, "ieee80211_tx_ampdu layout");
_Static_assert(offsetof(struct ieee80211_tx_ampdu, txa_wnd) == 74, "ieee80211_tx_ampdu layout");
_Static_assert(offsetof(struct ieee80211_tx_ampdu, txa_attempts) == 76, "ieee80211_tx_ampdu layout");
_Static_assert(sizeof(struct ieee80211_tx_ampdu) == 120, "ieee80211_tx_ampdu layout");

struct esf_buf;
struct ieee80211_key;

/* The ctrl word of a transmit esf_dma_desc as libnet80211 fills it in: the
 * frame length, the EOF bit of ESF_DMA_DESC_EOF_S and the owner bit. Each
 * field is written by its own read-modify-write. */
union esf_dma_ctrl {
    struct {
        uint32_t size : 14;
        uint32_t length : 14;
        uint32_t bit28 : 1;
        uint32_t bit29 : 1;
        uint32_t eof : 1;
        uint32_t owner : 1;
    };
    uint32_t word;
};

/* A cipher module, as in BSD net80211. ic_header bytes precede the payload
 * and ic_trailer bytes follow it. The encap functions take the key ID
 * already shifted to the position of the IV byte. */
struct ieee80211_cipher {
    uint32_t ic_cipher;
    uint32_t ic_header;
    uint32_t ic_trailer;
    uint32_t ic_miclen;
    int (*ic_encap)(struct ieee80211_key *k, struct esf_buf *eb, uint8_t keyid);
    int (*ic_decap)(struct ieee80211_key *k, struct esf_buf *eb, int hdrlen);
};

/* The cipher modules, one per object. */
extern struct ieee80211_cipher wep;
extern struct ieee80211_cipher tkip;
extern struct ieee80211_cipher ccmp;
extern struct ieee80211_cipher sms4;
extern struct ieee80211_cipher gcmp;

/* The receive sequence counters are indexed by ieee80211_gettid(), which
 * returns 16 for non-QoS data and 17 for management frames. */
struct ieee80211_key {
    uint16_t wk_keyix;
    uint8_t pad2[6];
    uint64_t wk_keyrsc[18];
    uint64_t wk_keytsc;
    struct ieee80211_cipher *wk_cipher;
    uint32_t wk_keylen;
    uint8_t wk_key[16];
    uint8_t byte184;
    uint8_t wk_keyid;
};

struct ieee80211vap;
struct ieee80211_rx_ampdu;

/* A power save queue, as in BSD net80211 with a count of frames in flight.
 * Only psq_head[0] is used. */
struct ieee80211_psq_head {
    struct esf_buf *head;
    struct esf_buf *tail;
    int len;
};

struct ieee80211_psq {
    int psq_len;
    int psq_sent;
    int psq_maxlen;
    int psq_drops;
    struct ieee80211_psq_head psq_head[2];
};

/* The power save state of the softAP over all its stations. ieee80211_gpsq_init()
 * sets maxlen to half the transmit buffers. */
struct ieee80211_gpsq {
    int ps_sta;
    int maxlen;
    int len;
    int sent;
    int drops;
};

/* ni_flags bits, as in BSD net80211. */
#define IEEE80211_NODE_PWR_MGT 0x0010

struct ieee80211_htrateset {
    uint8_t rs_nrates;
    uint8_t rs_rates[127];
};

/* The Extended Capabilities bits of a peer that ieee80211_parse_extcap()
 * keeps. */
struct ieee80211_he_extcap {
    uint32_t mbssid : 1;
    uint32_t opmode_notif : 1;
    uint32_t twt_requester : 1;
    uint32_t twt_responder : 1;
    uint32_t obss_narrow_bw_ru : 1;
    uint32_t complete_nontx_bssid : 1;
    uint32_t ema : 1;
    uint32_t twt_parameters_range : 1;
} __attribute__((packed));

/* The Espressif long range rates of a node or of a vap. */
struct ieee80211_lr_rateset {
    uint8_t lr_only;
    uint8_t lr_nrates;
    uint8_t lr_rates[2];
};

/* One AC record of the WMM parameters a node keeps, as in the WMM Parameter
 * element. */
struct ieee80211_wme_ac_params {
    uint8_t byte0;
    uint8_t acm;
    uint8_t aifsn;
    uint8_t logcwmin;
    uint8_t logcwmax;
    uint8_t txop_limit;
    uint8_t byte6;
};

/* A node, 1296 bytes as wifi_create_sta() allocates it. */
struct ieee80211_node {
    struct ieee80211vap *ni_vap;
    uint8_t ni_macaddr[6];
    uint8_t byte10;
    uint8_t pad11;
    uint32_t ni_flags;
    uint8_t pad16[8];
    uint64_t ni_tstamp;
    uint32_t ni_tsf_rx_time;
    uint8_t byte36;
    uint8_t pad37;
    uint16_t ni_associd;
    uint16_t ni_intval;
    uint16_t ni_capinfo;
    uint16_t ni_erp;
    uint8_t ni_dtim_period;
    uint8_t ni_dtim_count;
    uint8_t ni_rsn_ie_len;
    uint8_t byte49;
    uint8_t ni_phymode;
    uint8_t ni_rsn_ie[64];
    /* The rate set that cnx_update_bss() takes from the beacon. */
    struct ieee80211_rateset ni_rates;
    union {
        struct {
            uint8_t ni_lr_only;
            uint8_t ni_lr_nrates;
            uint8_t ni_lr_rates[2];
        };
        struct ieee80211_lr_rateset ni_lr_rateset;
    };
    union {
        uint8_t pad135[29];
        uint8_t ni_wme_params[29];
        struct {
            uint8_t ni_wme_qosinfo;
            struct ieee80211_wme_ac_params ni_wme_ac[4];
        };
    };
    int8_t ni_rc_rssi;
    int8_t ni_rc_rssi_delta;
    int8_t ni_rssi;
    int8_t ni_rc_state_metric;
    uint8_t byte168;
    /* The age of this node as a roaming candidate, cnx_rc_update_age(). */
    uint8_t ni_rc_age;
    uint8_t byte170;
    struct chm_chan ni_channel;
    uint8_t pad173;
    /* The vendor code keeps the shared key authentication challenge,
     * IEEE80211_CHALLENGE_LEN bytes, over the sequence numbers. */
    union {
        uint16_t ni_txseqs[18];
        struct {
            uint8_t pad174[2];
            uint8_t *ni_challenge;
        } __attribute__((packed));
    };
    uint16_t ni_rxseqs[18];
    uint8_t ni_rxseq_reset[18];
    struct ieee80211_psq ni_psq;
    /* The supplicant state machine of a softAP station. */
    void *ni_wpa_sm;
    /* Indices into g_ic.ic_keys: the pairwise key, the group key, and the
     * group key of each key ID (0xff for none). */
    uint8_t ni_ucastkey_idx;
    uint8_t ni_gtk_idx;
    uint8_t byte310;
    uint8_t ni_gtk_idx_by_keyid[4];
    uint8_t byte315;
    uint8_t timer316[20];
    /* hal_now() when ieee80211_pwrsave_txcb() saw a frame of this node sent. */
    uint32_t word336;
    uint32_t ni_rc_rssi_time;
    uint8_t pad344[4];
    uint16_t ni_htcap;
    union {
        uint8_t ni_htparam;
        struct {
            uint8_t ni_ht_ampdu_factor : 2;
            uint8_t ni_ht_mpdu_density : 3;
        };
    };
    uint8_t ni_htctlchan;
    uint8_t ni_ht2ndchan;
    uint8_t ni_htopmode;
    uint8_t ni_htstbc;
    struct ieee80211_htrateset ni_htrates;
    uint8_t pad483[97];
    struct ieee80211_tx_ampdu *ni_tx_ampdu[8];
    uint8_t ni_tx_ampdu_bitmap;
    uint8_t pad613[3];
    struct ieee80211_rx_ampdu *ni_rx_ampdu[8];
    uint16_t ni_rx_ampdu_bitmap;
    /* Set when the peer supports the Espressif long range mode, which
     * ieee80211_phy_mode_show() prints as "lr". */
    bool ni_lr;
    uint8_t byte651;
    uint8_t pad652[16];
    /* The security that cnx_do_handoff() copies to g_ic.byte516 and the
     * following fields. */
    uint8_t ni_sta_dot11_authmode;
    uint8_t ni_sta_authmode;
    uint8_t ni_sta_pairwise_cipher;
    uint8_t pad671;
    uint8_t ni_sta_group_cipher;
    uint8_t pad673[3];
    uint16_t ni_sta_pmf_enabled;
    uint8_t ni_sta_mgmt_group_cipher;
    uint8_t pad679;
    uint32_t ni_last_rx_time;
    /* The country of the BSS, from its Country element. */
    wifi_country_t ni_country;
    uint8_t ni_ant;
    /* The last Overlapping BSS Scan Parameters element. */
    union {
        uint8_t ni_obss_scan_param[16];
        struct ieee80211_obss_scan_ie ni_obss_scan;
    };
    uint8_t pad713[3];
    /* The ETSTimer that cnx_stop_obss_scan() stops. */
    uint8_t ni_obss_scan_timer[20];
    uint32_t ni_nonht_chan_bitmap;
    uint32_t ni_ht_coex_flags;
    /* Set when the 20/40 BSS Coexistence Management Support bit of the
     * peer's Extended Capabilities is set and g_ic.word580 enables it. */
    uint32_t ni_ht2040_coex;
    uint8_t ni_max_rate_b;
    uint8_t ni_max_rate_g;
    uint8_t ni_max_rate_n;
    uint8_t ni_max_rate_he;
    uint8_t ni_max_rate;
    uint8_t ni_rate_sig_b;
    uint8_t ni_rate_sig_g;
    uint8_t ni_rate_sig_n;
    uint8_t ni_rate_sig;
    uint8_t byte757;
    uint8_t byte758;
    uint8_t byte759;
    uint8_t byte760;
    bool ni_ftm_responder;
    bool byte762;
    /* The number of non-mesh stations esp_wifi_set_non_mesh_connections()
     * allows, in the softAP's own node. */
    uint8_t ni_non_mesh_connections;
    bool byte764;
    /* The SA Query exchange of the softAP with this station, as
     * ieee80211_recv_sa_query_resp() checks a response against it. */
    bool ni_sa_query_pending;
    uint8_t byte766;
    uint8_t pad767;
    uint16_t ni_sa_query_trans_id;
    int ni_sa_query_count;
    uint8_t timer776[20];
    uint8_t timer796[20];
    /* The BSSID of the open BSS of an OWE transition pair. */
    uint8_t ni_owe_transition_bssid[6];
    /* The transmitted BSSID of the Multiple BSSID set the BSS belongs to,
     * or the BSSID itself. */
    uint8_t ni_mbssid_tx_bssid[6];
    /* The HE capabilities of the peer. The HE MAC Capabilities Information
     * starts at byte 3, so bits 12 and 22 of ni_hecap_word4 are MAC
     * capability bits B20 (broadcast TWT) and B30. */
    union {
        uint8_t ni_hecap[24];
        struct {
            uint8_t ni_hecap_bytes0[4];
            uint32_t ni_hecap_word4;
        };
        /* Bits 27 and 28 of the HE PHY Capabilities Information, DCM Max
         * Constellation Rx. */
        struct {
            uint8_t ni_hecap_bytes0_1[12];
            uint32_t : 3;
            uint32_t ni_he_dcm_max_const_rx : 2;
            uint32_t : 26;
            /* PPE Thresholds Present, bit 55 of the HE PHY Capabilities. */
            uint32_t ni_he_ppe_thresholds_present : 1;
            uint32_t : 22;
            /* Nominal Packet Padding, bits 78 and 79 of the HE PHY Capabilities. */
            uint32_t ni_he_nominal_packet_padding : 2;
        };
    };
    uint8_t byte852;
    /* The fields of the last HE Operation element. */
    struct {
        uint32_t ni_heopr_params : 24;
        uint32_t ni_heopr_bss_color : 8;
    } __attribute__((packed));
    uint8_t pad857;
    uint16_t ni_heopr_basic_mcs;
    uint16_t ni_txop_rts_threshold : 10;
    uint16_t ni_er_su_disable : 1;
    uint16_t : 5;
    /* The QoS Info and per AC records of the last MU EDCA Parameter Set. */
    uint8_t ni_muedca_qosinfo;
    uint8_t ni_muedca_ac[4][3];
    /* The fields of the last Spatial Reuse Parameter Set element, with the
     * OBSS PD offsets turned into levels in dBm. */
    uint8_t ni_spr_control;
    int8_t ni_spr_non_srg_obss_pd_max;
    int8_t ni_spr_srg_obss_pd_min;
    int8_t ni_spr_srg_obss_pd_max;
    uint8_t pad879;
    uint64_t ni_spr_srg_bss_color_bitmap;
    uint64_t ni_spr_srg_partial_bssid_bitmap;
    uint8_t ni_spr_value15_allowed;
    uint8_t ni_uora_ocw_range;
    uint8_t ni_mbssid_max_indicator;
    uint8_t ni_mbssid_index;
    struct ieee80211_he_extcap ni_he_extcap;
    bool ni_htc_uph;
    bool byte902;
    bool byte903;
    esp_wifi_htc_omc_t ni_htc_omc;
    /* Nonzero once an individual TWT agreement is set up. */
    uint8_t byte908;
    uint8_t pad909[3];
    uint64_t dword912;
    /* Per individual TWT flow ID, cleared when the flow is torn down. */
    bool byte920[8];
    /* Per individual TWT flow ID. */
    uint64_t dword928[8];
    uint8_t ni_itwt_probe_pending;
    bool byte993;
    uint8_t pad994[2];
    uint32_t ni_itwt_target_wake_time_offset;
    uint64_t dword1000[8];
    /* The wake duration, trigger and flow type of each individual TWT
     * flow ID, as pm_start_twt() takes them. */
    uint32_t ni_itwt_wake_duration[8];
    bool ni_itwt_trigger[8];
    uint8_t ni_itwt_flow_type[8];
    /* Set when the AP does not accept TWT Information frames. */
    uint8_t byte1112;
    /* Protected TWT Operations Support, bit 4 of the RSN Extension element. */
    uint8_t ni_protected_twt;
    uint8_t byte1114;
    uint8_t pad1115;
    /* The broadcast TWT parameter sets of the AP's TWT element and the
     * wake interval of each broadcast TWT ID the station is set up for. */
    uint64_t *ni_btwt_wake_interval;
    uint8_t *ni_btwt_id_present;
    struct btwt_param *ni_btwt_params;
    uint64_t dword1128;
    /* From the BSS Max Idle Period element, in units of 1000 TU. */
    uint16_t ni_bss_max_idle_period;
    uint8_t ni_bss_max_idle_protected;
    uint8_t pad1139;
    uint8_t *ni_sta_rsnxe;
    uint8_t ni_connect_retry_count;
    uint8_t ni_sta_rsn_ie_len;
    uint8_t ni_sta_rsn_ie[64];
    bool ni_sta_sae_h2e;
    bool ni_sta_sae_pk;
    uint8_t ni_ssid[32];
    /* hal_now() when the SA Query of ni_sa_query_pending started. */
    uint32_t ni_sa_query_start;
    uint8_t ni_sae_sequence;
    uint8_t pad1249[3];
    uint8_t *ni_rsnxe;
    uint16_t ni_rsnxe_len;
    /* A wifi_cipher_type_t, set when the softAP installs the pairwise key. */
    uint8_t ni_pairwise_cipher;
    uint8_t pad1259;
    uint16_t half1260;
    /* The authentication algorithm of the last Authentication frame sent. */
    uint16_t ni_auth_alg;
    uint8_t ni_assoc_comeback_count;
    bool ni_wps;
    uint8_t ni_nonht;
    uint8_t byte1267;
    uint8_t *ni_sta_rsne_override;
    uint8_t *ni_sta_rsnxe_override;
    uint8_t *ni_owe_transition;
    bool byte1280;
    uint8_t pad1281[3];
    uint8_t *ni_owe_dh;
    uint8_t ni_owe_dh_len;
    uint8_t pad1289[7];
};

_Static_assert(offsetof(struct ieee80211_node, ni_tstamp) == 24, "ieee80211_node layout");
_Static_assert(offsetof(struct ieee80211_node, ni_intval) == 40, "ieee80211_node layout");
_Static_assert(offsetof(struct ieee80211_node, ni_rsn_ie_len) == 48, "ieee80211_node layout");
_Static_assert(offsetof(struct ieee80211_node, ni_rsn_ie) == 51, "ieee80211_node layout");
_Static_assert(offsetof(struct ieee80211_node, ni_rc_rssi) == 164, "ieee80211_node layout");
_Static_assert(offsetof(struct ieee80211_node, ni_rc_age) == 169, "ieee80211_node layout");
_Static_assert(offsetof(struct ieee80211_node, ni_challenge) == 176, "ieee80211_node layout");
_Static_assert(offsetof(struct ieee80211_node, timer316) == 316, "ieee80211_node layout");
_Static_assert(offsetof(struct ieee80211_node, ni_htcap) == 348, "ieee80211_node layout");
_Static_assert(offsetof(struct ieee80211_node, ni_htrates) == 355, "ieee80211_node layout");
_Static_assert(offsetof(struct ieee80211_node, ni_tx_ampdu) == 580, "ieee80211_node layout");
_Static_assert(offsetof(struct ieee80211_node, ni_sta_dot11_authmode) == 668, "ieee80211_node layout");
_Static_assert(offsetof(struct ieee80211_node, ni_last_rx_time) == 680, "ieee80211_node layout");
_Static_assert(offsetof(struct ieee80211_node, ni_country) == 684, "ieee80211_node layout");
_Static_assert(offsetof(struct ieee80211_node, ni_max_rate_he) == 751, "ieee80211_node layout");
_Static_assert(offsetof(struct ieee80211_node, ni_rate_sig) == 756, "ieee80211_node layout");
_Static_assert(offsetof(struct ieee80211_node, ni_sa_query_trans_id) == 768, "ieee80211_node layout");
_Static_assert(offsetof(struct ieee80211_node, ni_htc_omc) == 904, "ieee80211_node layout");
_Static_assert(offsetof(struct ieee80211_node, dword912) == 912, "ieee80211_node layout");
_Static_assert(offsetof(struct ieee80211_node, dword928) == 928, "ieee80211_node layout");
_Static_assert(offsetof(struct ieee80211_node, ni_itwt_target_wake_time_offset) == 996, "ieee80211_node layout");
_Static_assert(offsetof(struct ieee80211_node, ni_btwt_wake_interval) == 1116, "ieee80211_node layout");
_Static_assert(offsetof(struct ieee80211_node, dword1128) == 1128, "ieee80211_node layout");
_Static_assert(offsetof(struct ieee80211_node, ni_sta_rsnxe) == 1140, "ieee80211_node layout");
_Static_assert(offsetof(struct ieee80211_node, ni_ssid) == 1212, "ieee80211_node layout");
_Static_assert(offsetof(struct ieee80211_node, ni_rsnxe) == 1252, "ieee80211_node layout");
_Static_assert(offsetof(struct ieee80211_node, ni_pairwise_cipher) == 1258, "ieee80211_node layout");
_Static_assert(offsetof(struct ieee80211_node, ni_nonht) == 1266, "ieee80211_node layout");
_Static_assert(offsetof(struct ieee80211_node, ni_sta_rsne_override) == 1268, "ieee80211_node layout");
_Static_assert(offsetof(struct ieee80211_node, ni_owe_transition) == 1276, "ieee80211_node layout");
_Static_assert(offsetof(struct ieee80211_node, ni_owe_dh) == 1284, "ieee80211_node layout");
_Static_assert(sizeof(struct ieee80211_node) == 1296, "ieee80211_node layout");

/* What ieee80211_parse_beacon() finds in a beacon or probe response, as
 * BSD's struct ieee80211_scanparams: pointers to the elements and the
 * fixed fields. ieee80211_parse_beacon() clears it from offset 4 on. */
struct ieee80211_scanparams {
    const uint8_t *bssid;
    uint8_t chan;
    uint8_t bchan;
    uint16_t capinfo;
    uint16_t erp;
    uint16_t bintval;
    uint8_t timoff;
    uint8_t pad13[3];
    const uint8_t *ies;
    uint32_t ies_len;
    const struct ieee80211_tim_ie *tim;
    const uint8_t *tstamp;
    const struct ieee80211_country_ie *country;
    const uint8_t *ssid;
    const uint8_t *rates;
    const uint8_t *xrates;
    uint8_t pad48[4];
    const uint8_t *wpa;
    const uint8_t *wapi;
    const uint8_t *rsn;
    const uint8_t *wme;
    const uint8_t *htcap;
    const uint8_t *htinfo;
    const uint8_t *hecap;
    const uint8_t *heopr;
    const uint8_t *mu_edca;
    const uint8_t *spatial_reuse;
    const uint8_t *uora;
    const struct ieee80211_csa_ie *csa;
    const uint8_t *wps;
    const uint8_t *mesh_association;
    const uint8_t *mesh_group;
    const uint8_t *mesh_network;
    const uint8_t *mesh_crypto;
    const uint8_t *mesh_id;
    const uint8_t *mesh_config;
    const uint8_t *mesh_channel_switch;
    uint8_t mesh_lr;
    uint8_t pad133;
    uint16_t half134;
    const uint8_t *obss_scan;
    const uint8_t *extcap;
    /* From the Multiple BSSID element. */
    uint8_t mbssid_max_indicator;
    uint8_t mbssid_index;
    uint8_t mbssid_tx_bssid[6];
    uint8_t authmode;
    uint8_t spp_capable;
    uint8_t spp_required;
    uint8_t pad155;
    const uint8_t *owe_transition;
    const uint8_t *rsnxe;
    const uint8_t *color_change;
    const uint8_t *twt;
    bool incompatible;
    uint8_t pad173[3];
    uint32_t akm;
    int32_t rssi;
    uint8_t lr_rates[4];
    const uint8_t *rsne_override;
    const uint8_t *rsnxe_override;
};

_Static_assert(offsetof(struct ieee80211_scanparams, ssid) == 36, "ieee80211_scanparams layout");
_Static_assert(offsetof(struct ieee80211_scanparams, wpa) == 52, "ieee80211_scanparams layout");
_Static_assert(offsetof(struct ieee80211_scanparams, hecap) == 76, "ieee80211_scanparams layout");
_Static_assert(offsetof(struct ieee80211_scanparams, wps) == 100, "ieee80211_scanparams layout");
_Static_assert(offsetof(struct ieee80211_scanparams, mesh_lr) == 132, "ieee80211_scanparams layout");
_Static_assert(offsetof(struct ieee80211_scanparams, extcap) == 140, "ieee80211_scanparams layout");
_Static_assert(offsetof(struct ieee80211_scanparams, authmode) == 152, "ieee80211_scanparams layout");
_Static_assert(offsetof(struct ieee80211_scanparams, owe_transition) == 156, "ieee80211_scanparams layout");
_Static_assert(offsetof(struct ieee80211_scanparams, akm) == 176, "ieee80211_scanparams layout");
_Static_assert(offsetof(struct ieee80211_scanparams, rsnxe_override) == 192, "ieee80211_scanparams layout");
_Static_assert(sizeof(struct ieee80211_scanparams) == 196, "ieee80211_scanparams layout");

/* The AKM bits of ieee80211_scanparams.akm. */
#define RSN_AKM_8021X BIT(4)
#define RSN_AKM_PSK BIT(5)
#define RSN_AKM_PSK_SHA256 BIT(8)
#define RSN_AKM_SAE BIT(9)
#define RSN_AKM_8021X_SHA256 BIT(10)
#define RSN_AKM_SUITE_B_192 BIT(13)
#define RSN_AKM_FT_PSK BIT(14)
#define RSN_AKM_OWE BIT(15)
#define RSN_AKM_SAE_EXT_KEY BIT(16)
#define RSN_AKM_DPP BIT(17)
#define RSN_AKM_FT_SAE BIT(18)
#define RSN_AKM_WPA3_PERSONAL (RSN_AKM_SAE | RSN_AKM_SAE_EXT_KEY | RSN_AKM_FT_SAE)

/* The PHY modes of iv_phymode and ni_phymode, named after phymode2str(). The
 * 11ac value comes from the logs of ieee80211_update_bandwidth(). */
enum {
    IEEE80211_PHYMODE_AUTO = 0,
    IEEE80211_PHYMODE_11B = 1,
    IEEE80211_PHYMODE_11BG = 2,
    IEEE80211_PHYMODE_11BGN = 3,
    IEEE80211_PHYMODE_LR = 4,
    IEEE80211_PHYMODE_11AC = 6,
    IEEE80211_PHYMODE_11AX = 7,
};

/* A scanned BSS, an entry of g_ic.bss_queue. */
struct scan_bss {
    struct scan_bss *next;
    uint8_t bssid[6];
    uint8_t ssid[32];
    uint8_t ssid_len;
    uint8_t primary;
    uint8_t second;
    int8_t rssi;
    uint8_t authmode;
    uint8_t hidden;
    uint16_t interval;
    uint16_t half50;
    /* Buffers that free_bss_info() frees with the entry. */
    void *buf52;
    void *buf56;
    uint8_t byte60;
    uint8_t pad61[3];
    wifi_cipher_type_t pairwise_cipher;
    wifi_cipher_type_t group_cipher;
    bool wps;
    uint8_t pad73[3];
    uint32_t phy_flags;
    wifi_country_t country;
    uint8_t ant;
    bool ftm_responder;
    uint8_t owe_transition_channel;
    uint8_t owe_transition_op_class;
    uint8_t pad96[6];
    struct {
        uint16_t bss_color : 6;
        uint16_t partial_bss_color : 1;
        uint16_t bss_color_disabled : 1;
        uint8_t bssid_index;
    } he_ap;
};

_Static_assert(offsetof(struct scan_bss, hidden) == 47, "scan_bss layout");
_Static_assert(offsetof(struct scan_bss, interval) == 48, "scan_bss layout");
_Static_assert(offsetof(struct scan_bss, buf52) == 52, "scan_bss layout");
_Static_assert(offsetof(struct scan_bss, owe_transition_channel) == 94, "scan_bss layout");
_Static_assert(offsetof(struct scan_bss, he_ap) == 102, "scan_bss layout");
_Static_assert(sizeof(struct scan_bss) == 104, "scan_bss layout");

struct scan_bss_queue {
    struct scan_bss *stqh_first;
    struct scan_bss **stqh_last;
};

/* One interface, 600 bytes as wifi_create_sta() allocates it. */
struct ieee80211vap {
    uint8_t pad0[4];
    ETSTimer iv_mgt_timer;
    uint8_t timer24[20];
    uint8_t pad44[40];
    uint8_t timer84[20];
    uint8_t pad104[44];
    uint8_t byte148;
    uint8_t pad149[3];
    uint32_t iv_state;
    uint8_t iv_bssid[6];
    uint8_t pad162[2];
    uint32_t iv_flags;
    uint8_t byte168;
    uint8_t pad169[3];
    uint32_t iv_jointime;
    uint8_t *iv_challenge;
    uint8_t pad180[48];
    struct ieee80211_node *iv_bss;
    /* The station's own node, which wifi_create_sta() allocates. */
    struct ieee80211_node *node232;
    /* The softAP's stations by association ID; IDs above 10 are in
     * iv_aid_node_ext. */
    struct ieee80211_node *iv_aid_node[11];
    /* The AIDs in use, bit n for AID n. */
    uint32_t iv_aid_bitmap;
    struct ieee80211_gpsq iv_gpsq;
    int8_t iv_noise;
    uint8_t pad305[7];
    /* WIFI_IF_STA or WIFI_IF_AP, as the index of the interface in g_ic.ic_vap. */
    wifi_interface_t iv_ifidx;
    void *iv_hostap_private;
    uint8_t byte320;
    uint8_t byte321;
    struct chm_chan iv_channel;
    union {
        uint32_t word324;
        uint32_t iv_flags_ht;
    };
    uint16_t iv_ampdu_params;
    uint8_t pad330[2];
    /* HT capabilities, bit 8 is RX STBC as in BSD IEEE80211_HTCAP_RXSTBC_1STREAM. */
    uint32_t iv_htcaps;
    uint16_t iv_htextcaps;
    uint8_t iv_rxstream;
    uint8_t iv_txstream;
    uint8_t iv_phymode;
    /* The supported rates that ieee80211_setup_ratetable() picks. */
    union {
        struct {
            uint8_t iv_nrates;
            uint8_t iv_rates[15];
        };
        struct ieee80211_rateset iv_rateset;
    };
    uint8_t pad357[48];
    union {
        struct {
            uint8_t byte405;
            union {
                uint8_t byte406;
                uint8_t iv_lr_nrates;
            };
            union {
                struct {
                    uint8_t byte407;
                    uint8_t byte408;
                };
                uint8_t iv_lr_rates[2];
            };
        };
        struct ieee80211_lr_rateset iv_lr_rateset;
    };
    uint8_t pad409[7];
    /* The rate bitmap of ieee80211_set_user_sup_rate(), 0 for all rates. */
    uint32_t iv_user_rates;
    /* The HT operation mode of the softAP, as hostapd's hostap_ht_operation_update(). */
    uint8_t iv_ht_op_mode;
    /* The basic rates of the BSS, as the HT Operation element's Basic
     * HT-MCS Set takes them. */
    struct ieee80211_rateset iv_basic_rateset;
    uint8_t pad437[47];
    /* Transmit packet rates that ieee80211_cal_tx_pps() measures. */
    struct ieee80211_tx_pps {
        uint32_t start;
        uint32_t count;
        uint32_t pps;
    } iv_tx_pps[4];
    uint8_t pad532[18];
    uint16_t iv_inactive_time;
    uint32_t word552;
    uint32_t word556;
    /* The probe timeout in milliseconds of esp_wifi_sta_itwt_send_probe_req(). */
    uint32_t iv_itwt_probe_timeout;
    /* hal_now() when esp_wifi_sta_itwt_send_probe_req() was called. */
    uint32_t iv_itwt_probe_time;
    uint8_t byte568;
    uint8_t iv_bss_max_idle_protected;
    uint16_t iv_bss_max_idle_period;
    /* hostap_ht_operation_update() tests byte573 and byte574 together. */
    union {
        uint32_t word572;
        struct {
            uint8_t byte572;
            uint8_t byte573;
            uint8_t byte574;
            uint8_t pad575;
        };
    };
    /* The beacon timeout that sta_get_beacon_timeout() uses while TWT runs. */
    uint16_t half576;
    uint8_t byte578;
    uint8_t pad579;
    struct ieee80211_node *iv_aid_node_ext[5];
};

_Static_assert(offsetof(struct ieee80211vap, timer24) == 24, "ieee80211vap layout");
_Static_assert(offsetof(struct ieee80211vap, iv_flags) == 164, "ieee80211vap layout");
_Static_assert(offsetof(struct ieee80211vap, iv_jointime) == 172, "ieee80211vap layout");
_Static_assert(offsetof(struct ieee80211vap, iv_challenge) == 176, "ieee80211vap layout");
_Static_assert(offsetof(struct ieee80211vap, iv_bss) == 228, "ieee80211vap layout");
_Static_assert(offsetof(struct ieee80211vap, iv_noise) == 304, "ieee80211vap layout");
_Static_assert(offsetof(struct ieee80211vap, iv_ifidx) == 312, "ieee80211vap layout");
_Static_assert(offsetof(struct ieee80211vap, iv_basic_rateset) == 421, "ieee80211vap layout");
_Static_assert(offsetof(struct ieee80211vap, iv_tx_pps) == 484, "ieee80211vap layout");
_Static_assert(offsetof(struct ieee80211vap, byte568) == 568, "ieee80211vap layout");
_Static_assert(offsetof(struct ieee80211vap, iv_bss_max_idle_period) == 570, "ieee80211vap layout");
_Static_assert(offsetof(struct ieee80211vap, byte578) == 578, "ieee80211vap layout");
_Static_assert(offsetof(struct ieee80211vap, iv_aid_node_ext) == 580, "ieee80211vap layout");
_Static_assert(sizeof(struct ieee80211vap) == 600, "ieee80211vap layout");

#define IEEE80211_AID_NODE_MAX 10

/* The BSS color of the softAP, as wifi_get_bss_color() returns it. */
struct bss_color_opr {
    bool enabled;
    uint8_t color;
    uint8_t countdown;
};

struct wifi_vendor_ie {
    uint8_t type;
    uint8_t pad1[3];
    uint8_t *data;
    uint16_t len;
    uint8_t pad10[2];
};

struct wifi_user_ie {
    uint8_t type;
    uint8_t oui[3];
    uint8_t *data;
    uint8_t len;
};

/* g_ic in ieee80211.o, 780 bytes. */
struct ieee80211com {
    struct cnx_mgr *cnx_mgr;
    /* gScanStruct, as ieee80211_scan_attach() sets it. */
    struct scan_ctx *ic_scan;
    uint8_t pad8[4];
    uint32_t ic_protmode;
    struct ieee80211vap *ic_vap[2];
    uint8_t byte24;
    uint8_t pad25[3];
    uint32_t ic_flags;
    uint16_t half32;
    uint8_t pad34[6];
    /* The application IEs, indexed by wifi_appie_t of ESP-IDF. */
    struct wifi_appie *ic_appie[11];
    /* Set for an IE of ic_appie that points to the caller's buffer. */
    uint8_t ic_appie_nocopy[11];
    uint8_t pad95;
    struct wifi_appie *ic_appie96;
    struct wifi_appie *ic_appie100;
    struct wifi_appie *ic_appie104;
    uint8_t pad108[8];
    void *ic_mesh;
    uint8_t pad120[16];
    /* The user IEs that wifi_set_user_ie() installs, indexed by its type. */
    struct wifi_user_ie *ic_user_ie[5];
    void *ic_user_ie_manufacturer_recv_cb;
    struct wifi_vendor_ie *ic_vendor_ie[5][2];
    void *vnd_ie_cb;
    void *vnd_ie_cb_ctx;
    struct scan_bss ic_scan_bss;
    /* The scanned BSSs, a STAILQ_HEAD that check_bss_queue() and
     * clear_bss_queue() walk. */
    struct scan_bss_queue bss_queue;
    uint8_t pad320[8];
    /* Indexed by the key indices of ieee80211_get_key(). */
    struct ieee80211_key *ic_keys[25];
    /* Frames waiting for the home channel, linked through esf_buf.next. */
    struct {
        struct esf_buf *stqh_first;
        struct esf_buf **stqh_last;
    } ic_pending_ebq;
    uint16_t half436;
    /* The TIM of the softAP: bit 0 of ic_tim_bitctl is the multicast bit,
     * ic_tim_bitmap has one bit per association ID. */
    uint8_t ic_tim_bitctl;
    uint8_t ic_tim_bitmap[3];
    uint8_t pad442[2];
    struct wpa_funcs *wpa_cb;
    struct wpa2_funcs *wpa2_cb;
    struct wps_funcs *wps_cb;
    /* The callback of esp_wifi_register_80211_tx_cb(). */
    esp_wifi_80211_tx_done_cb_t ic_80211_tx_cb;
    void (*rfid_locp_recv_cb)(void *frame, uint32_t arg1, uint32_t arg2);
    /* Bit n of word i, as ieee80211_mt_key_is_mask() tests it. */
    uint32_t ic_mt_key_mask[2];
    bool espnow_init_flag;
    uint8_t byte473;
    uint8_t byte474;
    uint8_t pad475;
    uint8_t byte476;
    uint8_t pad477;
    /* The receive block ack slots of the MAC, set while in use. */
    uint8_t ic_rx_ba_index[8];
    uint8_t pad486[6];
    /* The new channel and the count of the Channel Switch Announcement. */
    struct chm_chan ic_csa_chan;
    uint8_t byte494;
    uint8_t byte495;
    uint8_t ic_csa_count;
    uint8_t ic_wifi_state;
    uint8_t byte498;
    /* Set while promiscuous mode runs, as esp_wifi_get_promiscuous() reads it. */
    uint8_t ic_promis;
    /* The WEP key that cnx_connect_op() installs for both key indices. */
    uint8_t ic_wep_key[16];
    /* The security of the station's connection. sta_authmode holds the
     * supplicant's values (WPA_AUTH_PSK and so on). */
    uint8_t byte516;
    uint8_t sta_authmode;
    uint8_t sta_pairwise_cipher;
    uint8_t pad519;
    uint8_t sta_group_cipher;
    uint8_t pad521;
    uint8_t sta_reset_nvs_pmk;
    uint8_t sta_ap_notify_completed_rsne;
    uint16_t sta_pmf_enabled;
    uint8_t sta_mgmt_group_cipher;
    uint8_t byte527;
    uint8_t ap_macaddr[6];
    uint8_t sta_macaddr[6];
    uint8_t byte540;
    uint8_t ic_storage;
    uint8_t pad542[2];
    /* If this is 1, cnx_sta_connect_cmd() arms the timer of
     * cnx_sta_connect_led_timer_cb(). */
    uint8_t byte544;
    uint8_t pad545;
    /* Toggled by cnx_sta_connect_led_timer_cb(). */
    uint8_t ic_sta_connect_led;
    /* Set by esp_wifi_internal_set_sta_ip(). */
    uint8_t ic_sta_ip;
    uint8_t pad548[12];
    wifi_ant_config_t ant_config;
    uint8_t pad576[4];
    uint32_t word580;
    uint32_t wpa2_ent_state;
    bool ic_hmac_stop;
    uint8_t byte589;
    /* One bit per interface whose RF and PHY wifi_rf_phy_enable() turned on. */
    uint8_t rf_phy_mask;
    uint8_t ic_ampdu_age_timer_armed;
    uint8_t byte592;
    uint8_t pad593[3];
    /* The ETSTimer of ieee80211_ampdu_age_all(). */
    uint32_t ic_ampdu_age_timer[5];
    bool byte616;
    uint8_t pad617[3];
    int32_t rssi_threshold;
    uint32_t mgmt_frame_type;
    uint32_t mgmt_frame_subtype;
    /* The SPP A-MSDU attributes of the station and the softAP. */
    uint16_t spp_attr[2];
    union {
        void *wapi_cb;
        struct ieee80211_wapi_callbacks *wapi_ops;
    };
    uint8_t byte640;
    uint8_t pad641[3];
    /* IEs appended to the frames that the ieee80211_add_*_app_ies() helpers build. */
    union {
        struct {
            struct wifi_appie *ic_appie_beacon;
            struct wifi_appie *ic_appie_probe_resp;
            struct wifi_appie *ic_appie_auth;
            struct wifi_appie *ic_appie_ap_auth;
        };
        /* Indexed by wifi_appie_ram_t of ESP-IDF, from WIFI_APPIE_RAM_BEACON. */
        struct wifi_appie *ic_appie_ram[4];
    };
    uint8_t ic_appie_ram_nocopy[4];
    uint8_t byte664;
    uint8_t sta_sae_pk;
    uint8_t sta_sae_pk_only;
    bool sta_wpa2_authmode_disabled;
    struct ieee80211vap *vap668;
    /* Set while the dynamic carrier sense algorithm runs. */
    uint8_t dynamic_cs;
    uint8_t sta_owe_trans_disabled;
    uint8_t ap_bandwidth;
    uint8_t ap_bandwidth_5g;
    uint16_t ap_group_mgmt_cipher;
    uint8_t sta_bandwidth;
    uint8_t sta_bandwidth_5g;
    uint8_t byte680;
    /* The band mode, as wifi_set_band_mode_process() and chm_init() set it. */
    uint8_t ic_band_mode;
    uint8_t ap_phymode;
    uint8_t ap_phymode_5g;
    /* The station's PHY modes, copied from g_wifi_nvs by wifi_create_sta(). */
    uint8_t sta_phymode;
    uint8_t sta_phymode_5g;
    uint8_t pad686[2];
    /* The Espressif long range IE of esp_wifi_vnd_lora_enable(), per interface. */
    struct wifi_appie *ic_lora_ie[2];
    uint8_t byte696;
    uint8_t pad697[3];
    void *vnd_ie_cb_with_ret;
    void *vnd_ie_cb_with_ret_ctx;
    /* The ETSTimer that resets the random station MAC. */
    uint32_t rmac_timer[5];
    uint8_t rmac_macaddr[5][6];
    /* The per-SSID random MAC slots, cleared together when the rmac timer
     * fires. */
    bool rmac_valid[5];
    bool rmac_timer_pending;
    bool sta_dpp_configured;
    bool sta_wpa3_disabled;
    uint8_t pad766[2];
    union {
        struct {
            struct wifi_appie *ic_appie_beacon_probe_head;
            struct wifi_appie *ic_appie_beacon_probe_tail;
        };
        struct wifi_appie *ic_appie_beacon_probe[2];
    };
    uint8_t ic_appie_beacon_probe_nocopy[2];
    uint8_t pad778[2];
};

_Static_assert(offsetof(struct ieee80211com, ic_appie) == 40, "ieee80211com layout");
_Static_assert(offsetof(struct ieee80211com, ic_appie96) == 96, "ieee80211com layout");
_Static_assert(offsetof(struct ieee80211com, ic_mesh) == 116, "ieee80211com layout");
_Static_assert(offsetof(struct ieee80211com, ic_vendor_ie) == 160, "ieee80211com layout");
_Static_assert(offsetof(struct ieee80211com, vnd_ie_cb) == 200, "ieee80211com layout");
_Static_assert(offsetof(struct ieee80211com, ic_scan_bss) == 208, "ieee80211com layout");
_Static_assert(offsetof(struct ieee80211com, ic_scan_bss.rssi) == 253, "ieee80211com layout");
_Static_assert(offsetof(struct ieee80211com, bss_queue) == 312, "ieee80211com layout");
_Static_assert(offsetof(struct ieee80211com, ic_lora_ie) == 688, "ieee80211com layout");
_Static_assert(offsetof(struct ieee80211com, byte696) == 696, "ieee80211com layout");
_Static_assert(offsetof(struct ieee80211com, vnd_ie_cb_with_ret) == 700, "ieee80211com layout");
_Static_assert(sizeof(struct ieee80211com) == 780, "ieee80211com layout");

extern struct ieee80211com g_ic;

/* What g_cnxMgr.word5216 points to. wifi_sta_change_mac_internal()
 * overwrites half174 with random values when it clears the PMK. */
struct cnx_word5216 {
    uint8_t pad0[174];
    uint16_t half174[18];
};

/* A BSSID that the station does not connect to. */
struct cnx_blacklist {
    uint8_t bssid[6];
    uint8_t pad6[2];
    struct cnx_blacklist *next;
};

/* The start of a node slot as cnx_bss_alloc() reads it to find a free slot. */
struct cnx_node_slot {
    struct ieee80211vap *vap;
    volatile uint32_t macaddr_words[2];
    uint8_t pad12[sizeof(struct ieee80211_node) - 12];
};

/* The connection manager, g_cnxMgr in wl_cnx.o, 5256 bytes. */
struct cnx_mgr {
    uint32_t flags;
    uint32_t word4;
    union {
        struct ieee80211_node nodes[4];
        struct cnx_node_slot slots[4];
    };
    struct ieee80211_node *candidates[4];
    struct cnx_blacklist *blacklist;
    uint8_t blacklist_count;
    uint8_t utility_flags;
    uint8_t candidate_count;
    uint8_t next_candidate;
    union {
        struct cnx_word5216 *word5216;
        struct ieee80211_node *current_bss;
    };
    struct ieee80211_node *node5220;
    uint32_t word5224;
    uint32_t word5228;
    uint8_t byte5232;
    uint8_t pad5233[3];
    uint8_t timer5236[20];
};

extern struct cnx_mgr g_cnxMgr;

/* Bits of ic_flags and iv_flags, with the values of BSD net80211. */
#define IEEE80211_F_PRIVACY 0x00000010
#define IEEE80211_F_SHSLOT 0x00000400
#define IEEE80211_F_SHPREAMBLE 0x00040000
#define IEEE80211_F_COUNTERM 0x04000000

/* ic_protmode values, as in BSD net80211. */
#define IEEE80211_PROT_CTSONLY 1

/* Values of ic_wifi_state. wifi_start_process() sets WIFI_STATE_START. */
enum {
    WIFI_STATE_DEINIT = 0,
    WIFI_STATE_INIT = 1,
    WIFI_STATE_START = 2,
};

struct wifi_stored_ap {
    struct wifi_ssid ssid;
    uint8_t password[64];
    uint8_t bssid_set;
    uint8_t bssid[6];
    uint8_t pmk[32];
    uint8_t channel;
};

struct wifi_ap_pmk_info {
    struct wifi_ssid ssid;
    uint8_t password[64];
    uint8_t pmk[32];
};

struct wifi_owe_data {
    struct wifi_ssid ssid;
    uint8_t bssid[6];
    uint8_t pad42[2];
};

/* The stored Wi-Fi configuration, s_wifi_nvs in ieee80211_nvs.o, 1440 bytes.
 * g_wifi_nvs points to it. Field names follow the NVS keys that
 * wifi_nvs_cfg_init() gives each field. */
struct wifi_nvs {
    uint8_t mode;
    uint8_t lorate;
    uint8_t pad2[2];
    struct wifi_ssid sta_ssid;
    uint8_t pad40[6];
    uint8_t sta_authmode;
    uint8_t sta_password[65];
    uint8_t sta_pmk[32];
    uint8_t sta_channel;
    uint8_t auto_connect;
    bool sta_bssid_set;
    uint8_t sta_bssid[6];
    uint8_t pad153;
    uint16_t sta_listen_interval;
    uint8_t sta_phymode;
    uint8_t sta_bandwidth;
    uint8_t sta_apsw[2];
    union {
        uint8_t sta_apinfo[700];
        struct wifi_stored_ap sta_ap_records[5];
    };
    uint8_t sta_scan_method;
    uint8_t sta_sort_method;
    int8_t sta_minrssi;
    uint8_t sta_minauth;
    uint8_t sta_pmf_capable;
    uint8_t sta_pmf_required;
    uint8_t sta_rrm_enabled;
    uint8_t sta_btm_enabled;
    uint8_t sta_mbo_enabled;
    uint8_t pad869[3];
    struct wifi_ssid ap_ssid;
    uint8_t pad908[6];
    uint8_t ap_password[65];
    uint8_t ap_pmk[32];
    uint8_t ap_channel;
    uint8_t ap_authmode;
    uint8_t ap_hidden;
    uint8_t ap_max_connection;
    uint8_t pad1015;
    uint16_t beacon_interval;
    uint8_t ap_phymode;
    uint8_t ap_bandwidth;
    uint8_t ap_second_chan;
    uint8_t ap_pmf_capable;
    uint8_t ap_pmf_required;
    uint8_t ap_pairwise_cipher;
    uint8_t ap_ftm_responder;
    uint8_t ap_sae_ext;
    uint16_t ap_gtk_rekey;
    wifi_country_t country;
    uint32_t nvs_handle;
    uint8_t sta_ft;
    uint8_t sta_owe;
    uint8_t sta_transition_disable;
    uint8_t sta_sae_h2e;
    uint8_t sta_sae_pk_mode;
    uint8_t pad1049[3];
    union {
        uint8_t sta_owe_data[44];
        struct wifi_owe_data sta_owe_record;
    };
    uint8_t sta_bss_retry;
    uint8_t sta_he_dcm;
    uint8_t byte1098;
    uint8_t byte1099;
    /* Set by esp_wifi_set_he_mcs(), the HE MCS map then reports MCS 0 to 9
     * for one spatial stream. */
    uint8_t he_mcs9;
    uint8_t su_bmfmee_disabled;
    uint8_t byte1102;
    uint8_t byte1103;
    uint8_t byte1104;
    uint8_t sta_sae_h2e_id[32];
    uint8_t sta_pwr_reset;
    uint8_t sta_phymode_5g;
    uint8_t sta_bandwidth_5g;
    uint8_t sta_rssi_5g_adj;
    uint8_t sta_lowrate;
    uint8_t sta_vht_su_b_d;
    uint8_t sta_vht_mu_b_d;
    uint8_t sta_vht_mcs8_e;
    uint8_t pad1145;
    uint16_t sta_inactive_time;
    uint8_t sta_wpa3_com_d;
    uint8_t pad1149[3];
    uint8_t ap_sae_h2e;
    uint8_t pad1153[3];
    union {
        uint8_t ap_pmk_info[132];
        struct wifi_ap_pmk_info ap_pmk_record;
    };
    uint8_t ap_chan_is_set;
    uint8_t ap_phymode_5g;
    uint8_t ap_bandwidth_5g;
    uint8_t ap_second_chan_5g;
    uint8_t ap_channel_5g;
    uint8_t ap_chan_5g_is_set;
    uint8_t ap_csa_count;
    uint8_t ap_dtim_period;
    uint8_t ap_transition_disable;
    uint8_t ap_lowrate;
    uint16_t ap_bss_max_idle;
    uint8_t ap_protected_keep_alive;
    uint8_t pad1301;
    uint16_t ap_inactive_time;
    uint8_t ap_wpa3_com;
    uint8_t ap_owe;
    uint8_t pad1306[2];
    uint8_t nan_phymode;
    uint8_t nan_own_nik[16];
    uint8_t nan_peer_creds[108];
    uint8_t pad1433[3];
    uint32_t band_mode;
};

extern struct wifi_nvs *g_wifi_nvs;

/* The function table that the ROM code calls into, allocated by
 * net80211_funcs_init(), 236 bytes. Each member is named after the function
 * that net80211_funcs_init() or net80211_softap_funcs_init() stores. */
struct net80211_funcs {
    void *_cnx_node_is_existing;
    void *_cnx_node_search;
    void *_chm_is_at_home_channel;
    void *_ieee80211_copy_eb_header;
    void *_ieee80211_output_process;
    void *_ieee80211_output_pending_eb;
    void *_wifi_is_started;
    void *_ieee80211_search_node;
    void *_ieee80211_recycle_cache_eb;
    void *_ieee80211_classify;
    void *_ieee80211_output_raw_process;
    void *_ic_ebuf_alloc;
    void *_ic_ebuf_recycle_tx;
    void *_ieee80211_encap_esfbuf;
    void *_ieee80211_pwrsave;
    void *_ieee80211_is_tx_allowed;
    void *_wifi_get_macaddr;
    void *_ieee80211_crypto_encap;
    void *_ieee80211_align_eb;
    void *_ieee80211_ampdu_request;
    void *word80;
    void *_ieee80211_set_tx_desc;
    void *_sta_input;
    void *_ieee80211_ampdu_reorder;
    void *_ieee80211_crypto_decap;
    void *_ieee80211_decap;
    void *_sta_rx_eapol;
    void *_ieee80211_decap_amsdu;
    void *_ic_ebuf_recycle_rx;
    void *_sta_bip_check;
    void *_sta_recv_mgmt;
    void *_sta_recv_ctl;
    void *_ampdu_dispatch;
    void *_hostap_input;
    void *_ampdu_dispatch_as_many_as_possible;
    void *_ampdu_dispatch_movement;
    void *_ampdu_dispatch_all;
    void *_ampdu_dispatch_upto;
    void *_ieee80211_ampdu_start_age_timer;
    void *_ic_reset_rx_ba;
    void *_ieee80211_set_tx_pti;
    void *_esp_wifi_get_mode;
    void *_wifi_rf_phy_enable;
    void *_wifi_rf_phy_disable;
    void *_wifi_log;
    void *_wifi_softap_cur_max_ap_bss_num;
    void *_ieee80211_gettid;
    void *_ieee80211_encap_esfbuf_htc;
    void *_hal_he_set_ersu;
    void *_esp_wifi_get_mac;
    void *_sta_reset_beacon_timeout;
    void *_wifi_process_bsscolor_collision;
    int (*_wifi_create_softap)(void);
    void (*_wifi_destroy_softap)(void);
    void *_wifi_softap_start;
    void *_wifi_softap_stop;
    int (*_wifi_softap_set_config)(wifi_ap_config_t *ap, bool commit);
    void *_wifi_softap_get_config;
    void *word232;
};

extern struct net80211_funcs *net80211_funcs;

/* Commands of ieee80211_ioctl(), named after the handler each API function
 * puts into the request. */
enum ieee80211_ioctl_cmd {
    WIFI_IOCTL_DEINIT = 0,
    WIFI_IOCTL_START = 1,
    WIFI_IOCTL_STOP = 2,
    WIFI_IOCTL_CONNECT = 3,
    WIFI_IOCTL_DISCONNECT = 4,
    WIFI_IOCTL_SCAN_START = 5,
    WIFI_IOCTL_SCAN_STOP = 6,
    WIFI_IOCTL_GET_AP_LIST = 7,
    WIFI_IOCTL_GET_AP_INFO = 8,
    WIFI_IOCTL_GET_STA_LIST = 9,
    WIFI_IOCTL_SET_MODE = 10,
    WIFI_IOCTL_SET_CONFIG = 11,
    WIFI_IOCTL_SET_PROTOCOL = 12,
    WIFI_IOCTL_GET_PROTOCOL = 13,
    WIFI_IOCTL_SET_BW = 14,
    WIFI_IOCTL_GET_BW = 15,
    WIFI_IOCTL_SET_CHANNEL = 16,
    WIFI_IOCTL_SET_HOME_CHANNEL = 17,
    WIFI_IOCTL_GET_CHANNEL = 18,
    WIFI_IOCTL_SET_PS = 19,
    WIFI_IOCTL_SET_COUNTRY = 20,
    WIFI_IOCTL_GET_COUNTRY = 21,
    WIFI_IOCTL_SET_MAC = 22,
    WIFI_IOCTL_SET_PROMIS = 23,
    WIFI_IOCTL_SET_PROMIS_CTRL_FILTER = 24,
    WIFI_IOCTL_RESTART = 25,
    WIFI_IOCTL_SET_RXCB = 26,
    WIFI_IOCTL_SET_AUTO_CONNECT = 27,
    WIFI_IOCTL_RESTORE = 28,
    WIFI_IOCTL_SET_VND_IE = 29,
    WIFI_IOCTL_SET_VND_IE_CB = 30,
    WIFI_IOCTL_SET_PROMIS_FILTER = 31,
    WIFI_IOCTL_SET_MAX_TPW = 32,
    WIFI_IOCTL_SET_EVENT_MASK = 33,
    WIFI_IOCTL_SET_CSI = 34,
    WIFI_IOCTL_CSI_SET_CONFIG = 35,
    WIFI_IOCTL_SET_FIX_RATE = 36,
    WIFI_IOCTL_DEAUTH_STA = 37,
    WIFI_IOCTL_INIT = 38,
    WIFI_IOCTL_WPA2_ENT_ENABLE = 41,
    WIFI_IOCTL_WPA2_ENT_DISABLE = 42,
    WIFI_IOCTL_SET_LOG_MOD = 43,
    WIFI_IOCTL_SET_WPS_TYPE = 44,
    WIFI_IOCTL_SET_WPS_STATUS = 45,
    WIFI_IOCTL_SET_APPIE = 46,
    WIFI_IOCTL_SET_WPS_CB = 47,
    WIFI_IOCTL_INTERNAL_IOCTL = 48,
    WIFI_IOCTL_IPC = 49,
    WIFI_IOCTL_GET_TSF_TIME = 50,
    WIFI_IOCTL_FTM_START_INITIATOR = 51,
    WIFI_IOCTL_MESH_IE_SET = 53,
    WIFI_IOCTL_MESH_IE_GET = 54,
    WIFI_IOCTL_MESH_IE_INIT = 55,
    WIFI_IOCTL_MESH_IE_DEINIT = 56,
    WIFI_IOCTL_MESH_IE_CRYPTO_FUNCS_SET = 57,
    WIFI_IOCTL_MESH_IE_CRYPTO_KEY_SET = 58,
    WIFI_IOCTL_MESH_STA_DISASSOC = 59,
    WIFI_IOCTL_MESH_SET_BEACON_INTERVAL = 60,
    WIFI_IOCTL_MESH_ASSOC_EXPIRE_SET = 61,
    WIFI_IOCTL_MESH_ROUTER_BSSID_SET = 62,
    WIFI_IOCTL_MESH_ROUTER_BSSID_GET = 63,
    WIFI_IOCTL_MESH_ROOTS_IE_SET = 64,
    WIFI_IOCTL_MESH_ROOTS_IE_GET = 65,
    WIFI_IOCTL_MESH_ROOT_CONFLICTS_SET = 66,
    WIFI_IOCTL_MESH_PARENT_MONITOR_SET = 67,
    WIFI_IOCTL_MESH_PARENT_MONITOR_GET = 68,
    WIFI_IOCTL_MESH_PARENT_CANDIDATE_SET = 69,
    WIFI_IOCTL_MESH_PARENT_CANDIDATE_GET = 70,
    WIFI_IOCTL_MESH_PARENT_CANDIDATE_CLEAR = 71,
    WIFI_IOCTL_MESH_RSSI_THRESHOLD_SET = 72,
    WIFI_IOCTL_MESH_RSSI_THRESHOLD_GET = 73,
    WIFI_IOCTL_MESH_IS_ROOTS_FOUND = 74,
    WIFI_IOCTL_MESH_SWITCH_CHANNEL = 75,
    WIFI_IOCTL_MESH_PS_DUTY_CYCLE_SET = 76,
    WIFI_IOCTL_MESH_PS_DUTY_CYCLE_GET = 77,
    WIFI_IOCTL_MESH_PS_DUTY_EXT_GET = 79,
    WIFI_IOCTL_SEND_MGMT_FRAME = 82,
    WIFI_IOCTL_SET_RSSI_THRESHOLD = 83,
    WIFI_IOCTL_REGISTER_MGMT_FRAME = 84,
    WIFI_IOCTL_ACTION_TX = 85,
    WIFI_IOCTL_ROC = 86,
    WIFI_IOCTL_CONFIGURE_WAKE_WINDOW = 87,
    WIFI_IOCTL_DISABLE_PMF_CONFIG = 89,
    WIFI_IOCTL_CLEAR_AP_LIST = 90,
    WIFI_IOCTL_MESH_ACT_DUTY_SIGNALING = 91,
    WIFI_IOCTL_UPDATE_TSF_TICK_INTERVAL = 92,
    WIFI_IOCTL_CERT_SET_TX_MCS = 93,
    WIFI_IOCTL_CERT_SET_TX_BCC = 94,
    WIFI_IOCTL_CERT_SET_TX_LTF = 95,
    WIFI_IOCTL_CERT_SET_TX_GI = 96,
    WIFI_IOCTL_CERT_SET_TX_NSS = 97,
    WIFI_IOCTL_CERT_SET_POWER_SAVE = 98,
    WIFI_IOCTL_SET_HTC_OMC = 99,
    WIFI_IOCTL_SET_RX_STATISTICS = 100,
    WIFI_IOCTL_GET_RX_STATISTICS = 101,
    WIFI_IOCTL_CLR_RX_STATISTICS = 102,
    WIFI_IOCTL_GET_RX_MU_STATISTICS = 103,
    WIFI_IOCTL_CLR_RX_MU_STATISTICS = 104,
    WIFI_IOCTL_SET_TX_STATISTICS = 105,
    WIFI_IOCTL_GET_TX_STATISTICS = 106,
    WIFI_IOCTL_CLR_TX_STATISTICS = 107,
    WIFI_IOCTL_GET_TX_TB_STATISTICS = 108,
    WIFI_IOCTL_CLR_TX_TB_STATISTICS = 109,
    WIFI_IOCTL_STA_ITWT_SETUP = 110,
    WIFI_IOCTL_STA_ITWT_TEARDOWN = 111,
    WIFI_IOCTL_STA_ITWT_GET_FLOW_ID_STATUS = 112,
    WIFI_IOCTL_STA_ITWT_SEND_PROBE_REQ = 113,
    WIFI_IOCTL_STA_ITWT_SET_TARGET_WAKE_TIME_OFFSET = 114,
    WIFI_IOCTL_STA_ITWT_SUSPEND = 115,
    WIFI_IOCTL_STA_TWT_CONFIG = 116,
    WIFI_IOCTL_STA_BTWT_SETUP = 117,
    WIFI_IOCTL_STA_BTWT_TEARDOWN = 118,
    WIFI_IOCTL_STA_BTWT_GET_INFO = 119,
    WIFI_IOCTL_SOFTAP_ADD_COLOR_CHANGE_ANNOUNCEMENT = 120,
    WIFI_IOCTL_STA_RESET_MUEDCA_TIMER = 121,
    WIFI_IOCTL_CERT_SET_TX_ERSU = 122,
    WIFI_IOCTL_STA_SET_BSS_COLOR_COLLISION_DETECTION = 123,
    WIFI_IOCTL_ENABLE_BSS_COLOR_COLLISION_DETECTION = 124,
    WIFI_IOCTL_AP_REMOVE_STA_NODE = 126,
    WIFI_IOCTL_SET_DYNAMIC_CS = 127,
    WIFI_IOCTL_AP_STA_SAE_AUTH_DONE = 128,
    WIFI_IOCTL_FORCE_WAKEUP = 129,
    WIFI_IOCTL_UPDATE_LISTEN_INTERVAL = 130,
    WIFI_IOCTL_GET_AP_RECORD = 131,
    WIFI_IOCTL_CSI_GET_CONFIG = 132,
    WIFI_IOCTL_SET_BAND = 133,
    WIFI_IOCTL_SET_SCAN_PARAMS = 134,
    WIFI_IOCTL_GET_SCAN_PARAMS = 135,
    WIFI_IOCTL_COEX_PWR = 136,
    WIFI_IOCTL_SET_BAND_MODE = 137,
    WIFI_IOCTL_SAMPLE_BEACON = 138,
    WIFI_IOCTL_TBTT_QUICK_WAKE_CONFIGURE = 139,
    WIFI_IOCTL_SOFTAP_SET_OBSS_OVERLAP = 140,
    WIFI_IOCTL_CONFIGURE_WAKE_INTERVAL = 141,
    WIFI_IOCTL_GET_PROTOCOLS = 142,
    WIFI_IOCTL_SET_VND_IE_CB_WITH_RET = 143,
    WIFI_IOCTL_GET_HOME_CHANNEL = 144,
    WIFI_IOCTL_SET_PARTIAL_RU_MAX_TXPWR = 145,
    WIFI_IOCTL_GET_PARTIAL_RU_MAX_TXPWR = 146,
};

/* A request to ieee80211_ioctl(), 24 bytes, allocated by the caller with
 * _wifi_zalloc() and freed by the Wi-Fi task. process() reads its arguments
 * and the result replaces arg. A payload copied to extra may run past the
 * end of the structure, into the extra space the caller allocated. */
struct ieee80211_ioctl_req {
    uint8_t cmd;
    uint8_t flags;
    int (*process)(struct ieee80211_ioctl_req *req);
    uint8_t byte8;
    uint8_t byte9;
    uint8_t byte10;
    union {
        void *ptr;
        uint32_t value;
        int ret;
    } arg;
    void *sem;
    union {
        void *ptr;
        uint32_t value;
        uint8_t data[4];
        wifi_csi_acquire_config_t csi_config;
        wifi_config_t config[0];
        wifi_scan_config_t scan_config[0];
    } extra;
};

int ieee80211_ioctl(struct ieee80211_ioctl_req *req);

/* The state of esp_wifi_init() that wifi_get_init_state() returns. */
enum wifi_init_state {
    WIFI_INIT_STATE_DEINIT = 1,
    WIFI_INIT_STATE_INITIALIZING = 2,
    WIFI_INIT_STATE_DONE = 3,
    WIFI_INIT_STATE_DEINITIALIZING = 4,
};

/* The off-channel operation in progress, an action frame transmission or a
 * remain-on-channel request. */
struct offchan_ctx {
    bool tx_in_progress;
    bool roc_in_progress;
    uint8_t channel;
    uint8_t pad3;
    wifi_action_rx_cb_t rx_cb;
    wifi_interface_t ifx;
    uint8_t op_id;
    uint8_t pad13[3];
    wifi_action_roc_done_cb_t done_cb;
    wifi_second_chan_t second;
    uint8_t type;
    bool allow_broadcast;
    uint8_t rx_policy;
    bool on_home_channel;
};

extern struct offchan_ctx g_offchan_ctx;
