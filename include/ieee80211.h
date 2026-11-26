#pragma once

#include <stdint.h>

#define __predict_true(exp) __builtin_expect((exp), 1)
#define __predict_false(exp) __builtin_expect((exp), 0)

/* The IEEE 802.11 MAC header, with the field names of the BSD net80211. */
struct ieee80211_frame {
    uint8_t i_fc[2];
    uint16_t i_dur;
    uint8_t i_addr1[6];
    uint8_t i_addr2[6];
    uint8_t i_addr3[6];
    uint16_t i_seq;
};

/* The frame control field at the start of a frame, read as one halfword. */
struct ieee80211_frame_fc {
    uint16_t fc;
};

/* The fixed fields at the start of a beacon body. */
struct ieee80211_beacon_body {
    uint64_t timestamp;
    uint16_t beacon_int;
    uint16_t capab_info;
};

/* The fixed fields at the start of an association response body. */
struct ieee80211_assoc_resp_body {
    uint16_t capinfo;
    uint16_t status;
    uint16_t associd;
    uint8_t ies[];
};

#define IEEE80211_AUTH_ALG_OPEN 0
#define IEEE80211_AUTH_ALG_SHARED 1
#define IEEE80211_AUTH_ALG_FT 2
#define IEEE80211_AUTH_ALG_SAE 3

struct ieee80211_auth_frame {
    struct ieee80211_frame header;
    uint16_t algorithm;
    uint16_t sequence;
    uint16_t status;
    uint8_t ies[];
};

struct ieee80211_reason_body {
    uint16_t reason;
};

#define IEEE80211_FC1_ORDER 0x80

#define IEEE80211_FC0_TYPE_MASK 0x0c
#define IEEE80211_FC0_TYPE_MGT 0x00
#define IEEE80211_FC0_TYPE_CTL 0x04
#define IEEE80211_FC0_TYPE_DATA 0x08

#define IEEE80211_FC0_SUBTYPE_MASK 0xf0
#define IEEE80211_FC0_SUBTYPE_ASSOC_REQ 0x00
#define IEEE80211_FC0_SUBTYPE_ASSOC_RESP 0x10
#define IEEE80211_FC0_SUBTYPE_REASSOC_REQ 0x20
#define IEEE80211_FC0_SUBTYPE_REASSOC_RESP 0x30
#define IEEE80211_FC0_SUBTYPE_PROBE_REQ 0x40
#define IEEE80211_FC0_SUBTYPE_PROBE_RESP 0x50
#define IEEE80211_FC0_SUBTYPE_BEACON 0x80
#define IEEE80211_FC0_SUBTYPE_DISASSOC 0xa0
#define IEEE80211_FC0_SUBTYPE_AUTH 0xb0
#define IEEE80211_FC0_SUBTYPE_DEAUTH 0xc0
#define IEEE80211_FC0_SUBTYPE_ACTION 0xd0
#define IEEE80211_FC0_SUBTYPE_NODATA 0x40
#define IEEE80211_FC0_SUBTYPE_QOS 0x80
#define IEEE80211_FC0_SUBTYPE_QOS_NULL 0xc0
#define IEEE80211_FC0_SUBTYPE_NDPA 0x50
#define IEEE80211_FC0_SUBTYPE_BAR 0x80
#define IEEE80211_FC0_SUBTYPE_BA 0x90
#define IEEE80211_FC0_SUBTYPE_PS_POLL 0xa0
#define IEEE80211_FC0_SUBTYPE_RTS 0xb0
#define IEEE80211_FC0_SUBTYPE_CTS 0xc0
#define IEEE80211_FC0_SUBTYPE_ACK 0xd0

#define IEEE80211_FC1_DIR_MASK 0x03
#define IEEE80211_FC1_DIR_NODS 0x00
#define IEEE80211_FC1_DIR_TODS 0x01
#define IEEE80211_FC1_DIR_FROMDS 0x02
#define IEEE80211_FC1_DIR_DSTODS 0x03
#define IEEE80211_FC1_MORE_FRAG 0x04
#define IEEE80211_FC1_MORE_DATA 0x20
#define IEEE80211_FC1_RETRY 0x08
#define IEEE80211_FC1_PWR_MGT 0x10
#define IEEE80211_FC1_PROTECTED 0x40

#define ETHERTYPE_PAE 0x888e
#define ETHERTYPE_WAI 0x88b4

/* The Channel Switch Announcement element, as in BSD net80211. */
struct ieee80211_csa_ie {
    uint8_t csa_ie;
    uint8_t csa_len;
    uint8_t csa_mode;
    uint8_t csa_newchan;
    uint8_t csa_count;
};

struct ether_header {
    uint8_t ether_dhost[6];
    uint8_t ether_shost[6];
    uint16_t ether_type;
} __attribute__((packed));

#define IEEE80211_FC0_SUBTYPE_BAR 0x80

/* A Block Ack Request frame. The vendor stores its control and sequence
 * fields byte by byte, as for the packed BSD structure. */
struct ieee80211_frame_bar {
    uint8_t i_fc[2];
    uint16_t i_dur;
    uint8_t i_ra[6];
    uint8_t i_ta[6];
    uint16_t i_ctl;
    uint16_t i_seq;
} __attribute__((packed));

/* A Block Ack frame. */
struct ieee80211_frame_ba {
    uint8_t i_fc[2];
    uint16_t i_dur;
    uint8_t i_ra[6];
    uint8_t i_ta[6];
    uint16_t i_ctl;
    uint16_t i_ssc;
    uint32_t i_bitmap_low;
    uint32_t i_bitmap_high;
} __attribute__((packed));

/* One Per AID TID Info field of a Multi-STA Block Ack frame. An entry for
 * AID 2045 carries an RA, an entry with ack_type clear a 64-bit bitmap.
 * The vendor tests the AID through the whole AID TID word. */
struct ieee80211_ba_aid_tid_info {
    union {
        uint16_t aid_tid;
        struct {
            uint16_t aid11 : 11;
            uint16_t ack_type : 1;
            uint16_t tid : 4;
        } __attribute__((packed));
    };
    union {
        struct {
            uint16_t ssc;
            uint32_t bitmap_low;
            uint32_t bitmap_high;
        } __attribute__((packed));
        struct {
            uint8_t reserved[4];
            uint8_t ra[6];
        } __attribute__((packed));
    };
} __attribute__((packed));

#define IEEE80211_BA_ACK_POLICY 0x0001
#define IEEE80211_BA_TYPE_M 0x001e
#define IEEE80211_BA_TYPE_S 1
#define IEEE80211_BA_TID_S 12
#define IEEE80211_BA_AID_M 0x07ff
#define IEEE80211_BA_TYPE_COMPRESSED 0x0004
#define IEEE80211_BA_TYPE_MULTI_STA 0x0016

#define IEEE80211_BAR_COMP 0x0004
#define IEEE80211_BAR_TID_S 12
#define IEEE80211_BAR_SEQ_START_S 4

struct ieee80211_frame_addr4 {
    uint8_t i_fc[2];
    uint16_t i_dur;
    uint8_t i_addr1[6];
    uint8_t i_addr2[6];
    uint8_t i_addr3[6];
    uint16_t i_seq;
    uint8_t i_addr4[6];
};

/* The QoS Control field follows the header, after a fourth address in a
 * frame between two distribution systems. */
struct ieee80211_frame_min {
    uint8_t i_fc[2];
    uint16_t i_dur;
    uint8_t i_addr1[6];
    uint8_t i_addr2[6];
};

struct ieee80211_qosframe {
    uint8_t i_fc[2];
    uint16_t i_dur;
    uint8_t i_addr1[6];
    uint8_t i_addr2[6];
    uint8_t i_addr3[6];
    uint16_t i_seq;
    uint8_t i_qos[2];
};

struct ieee80211_qosframe_addr4 {
    uint8_t i_fc[2];
    uint16_t i_dur;
    uint8_t i_addr1[6];
    uint8_t i_addr2[6];
    uint8_t i_addr3[6];
    uint16_t i_seq;
    uint8_t i_addr4[6];
    uint8_t i_qos[2];
};

struct ieee80211_qosframe_htc {
    uint8_t i_fc[2];
    uint8_t i_dur[2];
    uint8_t i_addr1[6];
    uint8_t i_addr2[6];
    uint8_t i_addr3[6];
    uint8_t i_seq[2];
    uint8_t i_qos[2];
    uint8_t i_htc[4];
};

/* The QoS Control field, with the queue size of a QoS Data frame from a STA. */
struct ieee80211_qos_control {
    uint8_t tid : 4;
    uint8_t bit4 : 1;
    uint8_t ack_policy : 2;
    uint8_t amsdu_present : 1;
    uint8_t queue_size : 6;
    uint8_t scaling_factor : 2;
};

#define IEEE80211_QOS_TID 0x0f

#define IEEE80211_SEQ_FRAG_MASK 0x000f
#define IEEE80211_SEQ_SEQ_MASK 0xfff0

#define IEEE80211_IS_MULTICAST(addr) ((addr)[0] & 0x01)

/* Bit of the key ID byte, the fourth byte after the 802.11 header, that marks an extended IV. */
#define IEEE80211_WEP_EXTIV 0x20

#define IEEE80211_ADDR_LEN 6

#define IEEE80211_AID(b) ((b) & ~0xc000)

/* The station states, as in BSD net80211 and in the order of state_desc in
 * ieee80211_sta.o. */
enum ieee80211_state {
    IEEE80211_S_INIT = 0,
    IEEE80211_S_SCAN = 1,
    IEEE80211_S_AUTH = 2,
    IEEE80211_S_ASSOC = 3,
    IEEE80211_S_CAC = 4,
    IEEE80211_S_RUN = 5,
    IEEE80211_S_CSA = 6,
    IEEE80211_S_SLEEP = 7,
};

#define IEEE80211_ELEMID_TIM 5
#define IEEE80211_ELEMID_COUNTRY 7
#define IEEE80211_ELEMID_TWT 216
#define IEEE80211_ELEMID_VENDOR 221

/* The TIM element, as in BSD net80211. */
struct ieee80211_tim_ie {
    uint8_t ie;
    uint8_t len;
    uint8_t count;
    uint8_t period;
    uint8_t bitctl;
    uint8_t bitmap[];
};

/* The Country element, as in BSD net80211. */
struct ieee80211_country_ie {
    uint8_t ie;
    uint8_t len;
    uint8_t cc[3];
    struct {
        uint8_t schan;
        uint8_t nchan;
        uint8_t maxtxpwr;
    } band[];
};

/* The Overlapping BSS Scan Parameters element of IEEE 802.11, 9.4.2.58.
 * The times are in TUs and seconds as the standard has them. */
struct ieee80211_obss_scan_ie {
    uint8_t ie;
    uint8_t len;
    uint16_t passive_dwell;
    uint16_t active_dwell;
    uint16_t trigger_interval;
    uint16_t passive_total;
    uint16_t active_total;
    uint16_t width_trigger_delay;
    uint16_t activity_threshold;
} __attribute__((packed));

/* The start of the HE Operation element of IEEE 802.11ax, 9.4.2.249, up to
 * its BSS Color Information field. */
struct ieee80211_he_operation_ie {
    uint8_t id;
    uint8_t len;
    uint8_t ext_id;
    uint8_t params[3];
    uint8_t bss_color : 6;
    uint8_t partial_bss_color : 1;
    uint8_t bss_color_disabled : 1;
};

/* The HT Operation element, as BSD's ieee80211_ie_htinfo. */
struct ieee80211_ie_htinfo {
    uint8_t hi_id;
    uint8_t hi_len;
    uint8_t hi_ctrlchannel;
    uint8_t hi_byte1;
    uint8_t hi_byte2;
    uint8_t hi_byte3;
    uint16_t hi_byte45;
    uint8_t hi_basicmcsset[16];
} __attribute__((packed));

/* An element as the Linux cfg80211 struct element. */
struct ieee80211_elem {
    uint8_t id;
    uint8_t datalen;
    uint8_t data[];
};
