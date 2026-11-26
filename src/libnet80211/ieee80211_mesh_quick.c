#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "esp_wifi.h"

#include "ieee80211.h"
#include "net80211_api.h"
#include "net80211_types.h"
#include "pp_types.h"
#include "wifi_mac_reg.h"
#include "wifi_osi.h"

#define IEEE80211_FC0_SUBTYPE_ACTION 0xd0
#define IEEE80211_NONQOS_TID 16
#define IEEE80211_ACTION_CAT_PUBLIC 4
#define IEEE80211_ACTION_PUBLIC_VENDOR 9

/* ESP-IDF esp_mesh.h esp_mesh_topology_t. */
#define MESH_TOPO_CHAIN 1

/* The OUI and ESP defined IE type at the start of a mesh networking IE. */
#define MESH_IE_OUI_TYPE_ASSOC 0x0134fe18
#define MESH_IE_OUI_TYPE_CHAIN_ASSOC 0x0d34fe18

/* The length of a mesh_assoc_t IE after its length byte. */
#define MESH_ASSOC_IE_LEN 69

/* The head of a mesh networking IE, as in ESP-IDF esp_mesh_internal.h
 * mesh_assoc_t, with the OUI and the type read as one word. */
struct mesh_ie_head {
    uint8_t eid;
    uint8_t len;
    uint32_t oui_type;
    uint8_t encrypted : 1;
    uint8_t version : 7;
} __attribute__((packed));

/* Copied from ESP-IDF v6.1 components/esp_wifi/include/esp_mesh_internal.h. */
typedef struct {
    uint8_t eid;
    uint8_t len;
    uint8_t oui[3];
    uint8_t type;
    uint8_t encrypted : 1;
    uint8_t version : 7;
    uint8_t mesh_type;
    uint8_t mesh_id[6];
    uint8_t layer_cap;
    uint8_t layer;
    uint8_t assoc_cap;
    uint8_t assoc;
    uint8_t leaf_cap;
    uint8_t leaf_assoc;
    uint16_t root_cap;
    uint16_t self_cap;
    uint16_t layer2_cap;
    uint16_t scan_ap_num;
    int8_t rssi;
    int8_t router_rssi;
    uint8_t flag;
    uint8_t rc_addr[6];
    int8_t rc_rssi;
    uint8_t vote_addr[6];
    int8_t vote_rssi;
    uint8_t vote_ttl;
    uint16_t votes;
    uint16_t my_votes;
    uint8_t reason;
    uint8_t child[6];
    uint8_t toDS;
} __attribute__((packed)) mesh_assoc_t;

/* The mesh IE that the softAP adds to its beacons, g_ic.ic_mesh, allocated
 * as MESH_APPIE_SIZE bytes. */
struct mesh_appie {
    uint16_t len;
    uint8_t ie[71];
};

#define MESH_APPIE_SIZE (sizeof(uint16_t) + 71)

/* The body of a vendor specific public action frame. */
struct ieee80211_action_vendor {
    uint8_t category;
    uint8_t action;
    uint8_t oui[3];
};

void pp_register_tx_cb(void *cb, uint32_t id, uint32_t arg2);
void pp_unregister_tx_cb(uint32_t id);
void ieee80211_hostapd_data_txcb(struct esf_buf *eb);
void ieee80211_init_mesh_assoc_ie(uint8_t *ie, const mesh_assoc_t *assoc, const void *config);
int esp_wifi_internal_set_msdu_lifetime(uint32_t arg0, uint32_t lifetime);
int esp_wifi_internal_set_retry_counter(uint32_t src, uint32_t lrc);
void wDev_Mesh_Enable_Tsf(void);
void wDev_Mesh_Disable_Tsf(void);
int ieee80211_recv_action_register(int category, int action, void *func);
int wifi_get_macaddr(int ifidx, uint8_t *mac);
struct esf_buf *ieee80211_getmgtframe(uint8_t **frm, int headroom, int pktlen);
void ieee80211_send_setup(struct ieee80211_node *ni, struct esf_buf *eb, int type, int tid, const uint8_t *sa,
                          const uint8_t *da, const uint8_t *bssid);
bool chm_is_at_home_channel(void);

int ieee80211_public_action_recv_mesh_awake(struct ieee80211_node *ni, const struct ieee80211_frame *wh,
                                            const uint8_t *frm, const uint8_t *efrm);

extern void *g_wifi_global_lock;

struct mesh_appie *esp_mesh_appie;
struct mesh_ps_duty esp_mesh_ps_duty;
struct esp_mesh_quick_funcs esp_mesh_quick_funcs;
uint32_t g_mesh_topology;
uint8_t g_mesh_self_organized = 1;
uint8_t g_mesh_is_started DRAM_SECTION(2);
int g_mesh_init_ps_type DRAM_SECTION(3);
volatile uint8_t g_mesh_is_root DRAM_SECTION(4);

int ieee80211_public_action_recv_mesh_awake(struct ieee80211_node *ni, const struct ieee80211_frame *wh,
                                            const uint8_t *frm, const uint8_t *efrm)
{
    if (!esp_mesh_quick_funcs.awake_recv)
        return -1;

    esp_mesh_quick_funcs.awake_recv(frm + 5, efrm - 5 - frm);

    return 0;
}


esp_err_t ieee80211_mesh_quick_init(void (*cb)(void), void *tx_cb, const void *config)
{
    struct mesh_appie *appie;
    mesh_assoc_t assoc;
    uint32_t lifetime;

    if (!cb || !tx_cb)
        return ESP_ERR_INVALID_ARG;

    if (g_ic.ic_mesh)
        return ESP_OK;

    pp_register_tx_cb(tx_cb, 10, 0);
    pp_register_tx_cb(ieee80211_hostapd_data_txcb, 11, 0);
    appie = g_osi_funcs_p->_wifi_zalloc(MESH_APPIE_SIZE);
    if (!appie)
        return ESP_ERR_NO_MEM;

    memset(appie, 0, MESH_APPIE_SIZE);
    memset(&assoc, 0, sizeof(assoc));
    memset(assoc.mesh_id, 0xff, sizeof(assoc.mesh_id));
    assoc.rssi = -120;
    assoc.router_rssi = -120;
    assoc.rc_rssi = -120;
    assoc.vote_rssi = -120;
    ieee80211_init_mesh_assoc_ie(appie->ie, &assoc, config);

    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    g_ic.ic_mesh = appie;
    appie->len = sizeof(appie->ie);
    g_ic.byte540 = 1;
    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);

    cb();
    esp_mesh_appie = appie;
    appie->len = sizeof(appie->ie);
    lifetime = 768;
    if (g_mesh_init_ps_type)
        lifetime = 1280;
    esp_wifi_internal_set_msdu_lifetime(512, lifetime);
    esp_wifi_internal_set_retry_counter(11, 11);
    wDev_Mesh_Enable_Tsf();

    esp_mesh_ps_duty.type = 1;
    esp_mesh_ps_duty.duty = 10;
    esp_mesh_ps_duty.byte2 = 10;
    esp_mesh_ps_duty.byte3 = -1;
    esp_mesh_ps_duty.byte4 = -1;
    esp_mesh_ps_duty.byte5 = -1;
    esp_mesh_ps_duty.byte6 = -1;
    esp_mesh_ps_duty.byte14 = 10;
    ieee80211_recv_action_register(IEEE80211_ACTION_CAT_PUBLIC, IEEE80211_ACTION_PUBLIC_VENDOR,
                                   ieee80211_public_action_recv_mesh_awake);
    g_mesh_is_started = 1;

    return ESP_OK;
}

esp_err_t ieee80211_mesh_quick_deinit(void (*cb)(void))
{
    if (!g_ic.ic_mesh)
        return ESP_ERR_INVALID_ARG;

    if (!cb)
        return ESP_ERR_INVALID_ARG;

    wDev_Mesh_Disable_Tsf();

    g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);
    g_osi_funcs_p->_free(g_ic.ic_mesh);
    g_ic.byte540 = 1;
    g_ic.ic_mesh = NULL;
    g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);

    esp_mesh_appie = NULL;
    pp_unregister_tx_cb(10);
    pp_unregister_tx_cb(11);
    cb();
    g_mesh_is_started = 0;

    return ESP_OK;
}

void ieee80211_vnd_mesh_update_beacon(bool lock)
{
    if (lock)
        g_osi_funcs_p->_mutex_lock(g_wifi_global_lock);

    g_ic.byte540 = 1;

    if (lock)
        g_osi_funcs_p->_mutex_unlock(g_wifi_global_lock);
}

bool ieee80211_vnd_mesh_fully_associated(int num)
{
    struct ieee80211vap *vap = g_ic.ic_vap[WIFI_IF_AP];
    int count = 0;

    for (int aid = 1; aid <= g_wifi_nvs->ap_max_connection; aid++) {
        if (vap) {
            struct ieee80211_node *ni;

            if (aid <= IEEE80211_AID_NODE_MAX)
                ni = vap->iv_aid_node[aid];
            else
                ni = vap->iv_aid_node_ext[aid - IEEE80211_AID_NODE_MAX - 1];
            if (ni)
                count++;
        }
    }

    return count >= num;
}

bool is_esp_mesh_assoc(const uint8_t *ie)
{
    const struct mesh_ie_head *head = (const struct mesh_ie_head *)ie;

    if (g_mesh_topology == MESH_TOPO_CHAIN)
        return head->len > 3 && head->oui_type == MESH_IE_OUI_TYPE_CHAIN_ASSOC && head->len > 6 &&
               head->version == (g_mesh_init_ps_type ? 2 : 1) && head->len == MESH_ASSOC_IE_LEN;

    return head->len > 3 && head->oui_type == MESH_IE_OUI_TYPE_ASSOC && head->len > 6 &&
           head->version == (g_mesh_init_ps_type ? 2 : 1) && head->len == MESH_ASSOC_IE_LEN;
}

int ieee80211_public_action_send_mesh_awake(uint32_t arg1, uint32_t arg2, uint32_t arg3)
{
    struct ieee80211_node *ni;
    struct esf_buf *eb;
    uint8_t *frm;

    if (!esp_mesh_quick_funcs.awake_build)
        return -1;

    ni = g_ic.ic_vap[WIFI_IF_STA]->iv_bss;
    if (!ni)
        return -1;

    uint8_t broadcast[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
    uint8_t sa[6] = {0};

    wifi_get_macaddr(WIFI_IF_STA, sa);
    frm = NULL;
    eb = ieee80211_getmgtframe(&frm, sizeof(struct ieee80211_frame), 60);
    if (!eb)
        return -1;

    eb->prefix_len = sizeof(struct ieee80211_frame);
    struct ieee80211_action_vendor *action = (struct ieee80211_action_vendor *)frm;

    action->category = IEEE80211_ACTION_CAT_PUBLIC;
    action->action = IEEE80211_ACTION_PUBLIC_VENDOR;
    memcpy(action->oui, "\x18\xfe\x34", sizeof(action->oui));
    frm += sizeof(struct ieee80211_action_vendor);
    frm = esp_mesh_quick_funcs.awake_build(frm, sa, arg1, arg2, arg3);

    struct esf_dma_desc *desc = eb->desc;

    eb->payload_len = frm - ((uint8_t *)desc->buf + eb->prefix_len);
    desc->owner = 1;
    desc->eof = 1;
    desc->sosf = 0;
    desc->length = eb->prefix_len + eb->payload_len;
    ieee80211_send_setup(ni, eb, IEEE80211_FC0_SUBTYPE_ACTION, IEEE80211_NONQOS_TID, sa, broadcast, broadcast);
    ieee80211_set_tx_desc(ni, eb, 7, 2, 0);
    if (chm_is_at_home_channel())
        ic_tx_pkt(eb);

    return 0;
}
