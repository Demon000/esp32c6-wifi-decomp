#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "ieee80211.h"
#include "net80211_api.h"
#include "net80211_types.h"
#include "wifi_log.h"
#include "wifi_osi.h"

#define REGDOMAIN_LOGE(n, format, ...) \
    WIFI_LOGE(n, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(0), format, ##__VA_ARGS__)

/* A channel range of a regulatory domain, with its widest bandwidth and its
 * transmit power limit in dBm. */
struct regdomain_rule {
    uint8_t first_chan;
    uint8_t last_chan;
    uint16_t max_bw : 3;
    uint16_t max_power : 6;
};

struct regdomain {
    uint8_t num_rules;
    struct regdomain_rule rules[2];
};

/* Maps a country code to an index of regulatory_data. A '#' ends it. */
struct regdomain_map {
    char cc[2];
    uint8_t index;
};

/* Maps a transmit power limit of the PHY, in units of 0.25 dBm, to dBm. */
struct tx_power_map {
    int8_t power;
    int8_t dbm;
};

extern const struct regdomain_map regdomain_table[];
extern const struct regdomain regulatory_data[];

int8_t phy_get_most_tpw(void);
void hal_init_tx_pwr(void);
uint8_t chm_get_current_band(void);
uint8_t chm_get_band_from_chan(uint8_t chan);
uint8_t chm_check_channel_is_valid(uint8_t chan);

struct tx_power_map s_map[12] = {
    { -4, -1 }, { 8, 2 }, { 20, 5 }, { 28, 7 }, { 34, 8 }, { 44, 11 },
    { 52, 13 }, { 56, 14 }, { 60, 15 }, { 66, 16 }, { 72, 18 }, { 80, 20 },
};

int8_t ieee80211_regdomain_max_tx_power(void)
{
    int8_t power = phy_get_most_tpw();

    for (int i = 0; i < 12; i++) {
        if (power <= s_map[i].power)
            return s_map[i].dbm;
    }

    return 20;
}

wifi_country_t *ieee80211_regdomain_get_country(void)
{
    wifi_country_t *country = &g_wifi_nvs->country;
    struct ieee80211vap *vap;

    if (country->policy == WIFI_COUNTRY_POLICY_AUTO) {
        vap = g_ic.ic_vap[NET80211_IF_STA];
        if (vap && vap->iv_state == IEEE80211_S_RUN && vap->iv_bss && vap->iv_bss->ni_country.schan)
            country = &vap->iv_bss->ni_country;
    }

    return country;
}

int ieee80211_update_phy_country(void)
{
    if (g_ic.ic_wifi_state <= WIFI_STATE_INIT)
        return 0;

    wifi_country_t *country = ieee80211_regdomain_get_country();

    g_osi_funcs_p->_phy_update_country_info(country->cc);
    hal_init_tx_pwr();

    return 0;
}

int ieee80211_regdomain_update(wifi_country_t *dst, const struct ieee80211_country_ie *ie)
{
    struct wifi_nvs *nvs = g_wifi_nvs;
    struct ieee80211vap *vap = g_ic.ic_vap[NET80211_IF_STA];
    uint8_t band = chm_get_current_band();
    wifi_country_t country;
    uint8_t nband;

    if (!dst || !ie)
        return 0;

    nband = (ie->len - 3) / 3;
    if (band == WIFI_BAND_2G && nband > 1)
        return 0;

    memset(&country, 0, sizeof(country));
    country.cc[0] = ie->cc[0];
    country.cc[1] = ie->cc[1];
    country.cc[2] = ie->cc[2];
    for (uint8_t i = 0; i < nband; i++) {
        if (band == WIFI_BAND_2G && ie->band[i].schan <= 14 && ie->band[i].nchan + ie->band[i].schan <= 15) {
            country.schan = ie->band[i].schan;
            country.nchan = ie->band[i].nchan;
            country.max_tx_power = ie->band[i].maxtxpwr;
        }
    }

    if (!country.schan)
        return 0;

    if (nvs->country.policy == WIFI_COUNTRY_POLICY_AUTO &&
        (vap->iv_state == IEEE80211_S_ASSOC || vap->iv_state == IEEE80211_S_RUN) &&
        memcmp(&nvs->country, &country, sizeof(country))) {
        ieee80211_update_phy_country();
        g_ic.byte540 = 1;
    }

    if (memcmp(dst, &country, sizeof(country))) {
        memcpy(dst, &country, sizeof(country));
        g_ic.byte540 = 1;
        if (nvs->country.policy != WIFI_COUNTRY_POLICY_MANUAL &&
            (vap->iv_state == IEEE80211_S_ASSOC || vap->iv_state == IEEE80211_S_RUN))
            ieee80211_update_phy_country();
    }

    return 1;
}

int ieee80211_regdomain_update_in_scan(struct scan_bss *bss, const struct ieee80211_country_ie *ie)
{
    return ieee80211_regdomain_update(&bss->country, ie);
}

int ieee80211_regdomain_update_in_connect(struct ieee80211_node *ni, const struct ieee80211_country_ie *ie)
{
    return ieee80211_regdomain_update(&ni->ni_country, ie);
}

uint8_t *ieee80211_add_countryie(uint8_t *frm)
{
    wifi_country_t *country = ieee80211_regdomain_get_country();

    if (memcmp(country->cc, "01", 2)) {
        frm[0] = IEEE80211_ELEMID_COUNTRY;
        frm[2] = country->cc[0];
        frm[3] = country->cc[1];
        frm[4] = country->cc[2];
        frm[1] = 6;
        frm[5] = country->schan;
        frm[6] = country->nchan;
        frm[7] = country->max_tx_power;
        frm += 8;
    }

    return frm;
}

uint8_t ieee80211_regdomain_max_chan(uint8_t band)
{
    wifi_country_t *country;

    if (g_wifi_nvs->country.policy == WIFI_COUNTRY_POLICY_AUTO)
        return 14;

    country = ieee80211_regdomain_get_country();

    return country->schan + country->nchan - 1;
}

uint8_t ieee80211_regdomain_ap_max_chan(uint8_t band)
{
    wifi_country_t *country = ieee80211_regdomain_get_country();
    uint8_t schan = country->schan;
    uint8_t nchan = country->nchan;

    if (schan == 0 && nchan == 0)
        return 0;

    return schan + nchan - 1;
}

uint8_t ieee80211_regdomain_min_chan(uint8_t band)
{
    if (g_wifi_nvs->country.policy == WIFI_COUNTRY_POLICY_AUTO)
        return 1;

    return ieee80211_regdomain_get_country()->schan;
}

uint8_t ieee80211_regdomain_ap_min_chan(uint8_t band)
{
    uint8_t schan = ieee80211_regdomain_get_country()->schan;

    if (!schan)
        schan = g_wifi_nvs->country.schan;

    return schan;
}

uint8_t ieee80211_regdomain_chan_num(uint8_t band)
{
    if (g_wifi_nvs->country.policy == WIFI_COUNTRY_POLICY_AUTO)
        return 14;

    return ieee80211_regdomain_get_country()->nchan;
}

wifi_country_policy_t ieee80211_regdomain_policy(void)
{
    return ieee80211_regdomain_get_country()->policy;
}

bool ieee80211_regdomain_chan_in_range(uint8_t chan)
{
    uint8_t band = chm_get_band_from_chan(chan);

    if (chan > ieee80211_regdomain_max_chan(band))
        return false;

    return chan >= ieee80211_regdomain_min_chan(band);
}

bool ieee80211_regdomain_check_channel(uint8_t chan)
{
    return chm_check_channel_is_valid(chan) && ieee80211_regdomain_chan_in_range(chan);
}

int ieee80211_regdomain_check_ap_channel(uint8_t chan)
{
    int valid = chm_check_channel_is_valid(chan);
    uint8_t band;

    if (!valid)
        return 0;

    band = chm_get_band_from_chan(chan);
    if (chan > ieee80211_regdomain_ap_max_chan(band) || chan < ieee80211_regdomain_ap_min_chan(band))
        return 0;

    return valid;
}

bool ieee80211_regdomain_is_active_scan(uint8_t chan)
{
    if (g_wifi_nvs->country.policy == WIFI_COUNTRY_POLICY_AUTO)
        return chan < 12;

    return true;
}

const struct regdomain *ieee80211_get_regdomain(const char *cc)
{
    for (int i = 0; regdomain_table[i].cc[0] != '#'; i++) {
        if (!memcmp(cc, regdomain_table[i].cc, 2))
            return &regulatory_data[regdomain_table[i].index];
    }

    return NULL;
}

uint8_t get_channel_max_bandwidth(uint8_t chan, const struct regdomain *rd)
{
    uint8_t i;

    if (!rd) {
        REGDOMAIN_LOGE(2, "rd is null");
        return 0;
    }

    for (i = 0; i < rd->num_rules; i++) {
        if (rd->rules[i].first_chan <= chan && chan <= rd->rules[i].last_chan)
            return rd->rules[i].max_bw;
    }

    if (chan == 14)
        return 1;

    chan = ieee80211_regdomain_min_chan(chm_get_band_from_chan(chan));
    for (i = 0; i < rd->num_rules; i++) {
        if (rd->rules[i].first_chan <= chan && chan <= rd->rules[i].last_chan)
            return rd->rules[i].max_bw;
    }

    return 0;
}

bool ieee80211_is_40mhz_valid_bw(uint8_t chan)
{
    const struct regdomain *rd = ieee80211_get_regdomain(ieee80211_regdomain_get_country()->cc);

    if (!rd)
        return true;

    return get_channel_max_bandwidth(chan, rd) > 1;
}

int ieee80211_regdomain_get_country_info(const char *cc, wifi_country_t *country, uint8_t *max_chan)
{
    const struct regdomain *rd = ieee80211_get_regdomain(cc);

    if (!rd)
        return -1;

    memcpy(country->cc, cc, 3);
    for (uint8_t i = 0; i < rd->num_rules; i++) {
        uint8_t last = rd->rules[i].last_chan;
        uint8_t first = rd->rules[i].first_chan;

        if (chm_get_band_from_chan(last) != WIFI_BAND_2G)
            continue;

        if (!country->schan)
            country->schan = first;
        country->nchan += last + 1 - first;
        *max_chan = last;
        country->max_tx_power = rd->rules[i].max_power;
    }

    return 0;
}
