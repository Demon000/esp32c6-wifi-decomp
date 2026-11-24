#include <stdint.h>
#include <stdio.h>

#include "pp_api.h"
#include "wifi_log.h"
#include "wifi_phy_rate.h"

const char *spacing2str(int spacing)
{
    switch (spacing) {
    case 0:
        return "no restriction";
    case 1:
        return "1/4 us";
    case 2:
        return "1/2 us";
    case 3:
        return "1 us";
    case 4:
        return "2 us";
    case 5:
        return "4 us";
    case 6:
        return "8 us";
    case 7:
        return "16 us";
    default:
        return "unknown";
    }
}

const char *rate2str(int rate)
{
    static char strid[20];

    sprintf(strid, "unknown id:%d", rate);

    switch (rate) {
    case WIFI_PHY_RATE_1M_L:
        return "LP-1Mbps";
    case WIFI_PHY_RATE_2M_L:
        return "LP-2Mbps";
    case WIFI_PHY_RATE_5M_L:
        return "LP-5.5Mbps";
    case WIFI_PHY_RATE_11M_L:
        return "LP-11Mbps";
    case WIFI_PHY_RATE_2M_S:
        return "SP-2Mbps";
    case WIFI_PHY_RATE_5M_S:
        return "SP-5.5Mbps";
    case WIFI_PHY_RATE_11M_S:
        return "SP-11Mbps";
    case WIFI_PHY_RATE_48M:
        return "48Mbps";
    case WIFI_PHY_RATE_24M:
        return "24Mbps";
    case WIFI_PHY_RATE_12M:
        return "12Mbps";
    case WIFI_PHY_RATE_6M:
        return "6Mbps";
    case WIFI_PHY_RATE_54M:
        return "54Mbps";
    case WIFI_PHY_RATE_36M:
        return "36Mbps";
    case WIFI_PHY_RATE_18M:
        return "18Mbps";
    case WIFI_PHY_RATE_9M:
        return "9Mbps";
    case WIFI_PHY_RATE_MCS0_LGI:
        return "L-MCS0";
    case WIFI_PHY_RATE_MCS1_LGI:
        return "L-MCS1";
    case WIFI_PHY_RATE_MCS2_LGI:
        return "L-MCS2";
    case WIFI_PHY_RATE_MCS3_LGI:
        return "L-MCS3";
    case WIFI_PHY_RATE_MCS4_LGI:
        return "L-MCS4";
    case WIFI_PHY_RATE_MCS5_LGI:
        return "L-MCS5";
    case WIFI_PHY_RATE_MCS6_LGI:
        return "L-MCS6";
    case WIFI_PHY_RATE_MCS7_LGI:
        return "L-MCS7";
    case WIFI_PHY_RATE_MCS8_LGI:
        return "L-MCS8";
    case WIFI_PHY_RATE_MCS9_LGI:
        return "L-MCS9";
    case WIFI_PHY_RATE_MCS0_SGI:
        return "S-MCS0";
    case WIFI_PHY_RATE_MCS1_SGI:
        return "S-MCS1";
    case WIFI_PHY_RATE_MCS2_SGI:
        return "S-MCS2";
    case WIFI_PHY_RATE_MCS3_SGI:
        return "S-MCS3";
    case WIFI_PHY_RATE_MCS4_SGI:
        return "S-MCS4";
    case WIFI_PHY_RATE_MCS5_SGI:
        return "S-MCS5";
    case WIFI_PHY_RATE_MCS6_SGI:
        return "S-MCS6";
    case WIFI_PHY_RATE_MCS7_SGI:
        return "S-MCS7";
    case WIFI_PHY_RATE_MCS8_SGI:
        return "S-MCS8";
    case WIFI_PHY_RATE_MCS9_SGI:
        return "S-MCS9";
    case WIFI_PHY_RATE_LORA_250K:
        return "LR250K";
    case WIFI_PHY_RATE_LORA_500K:
        return "LR500K";
    default:
        return strid;
    }
}

const char *lratecoding2str(uint8_t rate)
{
    switch (rate) {
    case WIFI_PHY_RATE_24M:
        return "24Mbps";
    case WIFI_PHY_RATE_12M:
        return "12Mbps";
    case WIFI_PHY_RATE_6M:
        return "6Mbps";
    default:
        return "unexpected";
    }
}

const char *trig2str(int type)
{
    switch (type) {
    case 0:
        return "Basic";
    case 1:
        return "BFRP";
    case 2:
        return "MU-BAR";
    case 3:
        return "MU-RTS";
    case 4:
        return "BSRP";
    case 5:
        return "GCR-MU-BAR";
    case 6:
        return "BQRP";
    case 7:
        return "NFRP";
    default:
        return "Unknown";
    }
}

const char *giltf2str(int giltf)
{
    switch (giltf) {
    case 0:
        return "1x HE-LTF + 1.6us GI";
    case 1:
        return "2x HE-LTF + 1.6us GI";
    case 2:
        return "4x HE-LTF + 3.2us GI";
    default:
        WIFI_LOGW(2, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5), "(tb)invalid GI+LTF Size:%d", giltf);
        return "Unknown";
    }
}

const char *su_giltf2str(int giltf)
{
    switch (giltf) {
    case 0:
        return "1x HE-LTF + 0.8us GI";
    case 1:
        return "2x HE-LTF + 0.8us GI";
    case 2:
        return "2x HE-LTF + 1.6us GI";
    case 3:
        return "4x HE-LTF + 3.2us GI";
    default:
        WIFI_LOGW(3, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(5), "(su)invalid GI+LTF Size:%d", giltf);
        return "Unknown";
    }
}

const char *rutype2str(int type)
{
    switch (type) {
    case 0:
        return "26-tone";
    case 1:
        return "52-tone";
    case 2:
        return "106-tone";
    case 3:
        return "242-tone";
    default:
        return "unknown";
    }
}

const char *ru2str(int ru)
{
    static char allocation_str[32];

    if (ru <= 8)
        sprintf(allocation_str, " 26 tones, idx:%d", ru + 1);
    else if (ru <= 40)
        sprintf(allocation_str, " 52 tones, idx:%d", ru - 36);
    else if (ru <= 54)
        sprintf(allocation_str, "106 tones, idx:%d", ru - 52);
    else if (ru == 61 || ru == 62)
        sprintf(allocation_str, "242 tones, idx:%d", ru - 60);
    else if (ru > 68)
        sprintf(allocation_str, "unknown allocation:%d", ru);

    return allocation_str;
}

const char *phytype2str(int type)
{
    switch (type) {
    case 0:
        return "CCK";
    case 1:
        return "OFDM";
    case 2:
        return "CBW20-LGI";
    case 3:
        return "CBW20-SGI";
    case 4:
        return "HT40-LGI";
    case 5:
        return "HT40-SGI";
    case 6:
        return "Low Rate";
    default:
        WIFI_LOGW(4, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "unknown phytype:%d", type);
        return "unknown";
    }
}

const char *txstatus2str(int status)
{
    switch (status) {
    case 0:
        return "new";
    case 1:
        return "success";
    case 2:
        return "src exceed";
    case 3:
        return "lrc exceed";
    case 4:
        return "discard";
    case 5:
        return "retransmit";
    default:
        return "unknown";
    }
}

const char *ampduTidState2str(int state)
{
    switch (state) {
    case 1:
        return "stopped";
    case 2:
        return "operational";
    case 3:
        return "wait stopped";
    case 4:
        return "wait operational";
    case 5:
        return "start";
    default:
        return "unknown";
    }
}

const char *txformat2str(int format)
{
    switch (format) {
    case 0:
        return "11b";
    case 1:
        return "11g/11a";
    case 2:
        return "ht non-ampdu";
    case 3:
        return "ht";
    case 4:
        return "ht mcs32";
    case 5:
        return "vht";
    case 6:
        return "he su";
    case 7:
        return "he ersu";
    case 8:
        return "he mu";
    case 9:
        return "he tb";
    case 10:
        return "lr";
    default:
        WIFI_LOGW(5, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "unknown tx_format:%d", format);
        return "unknown";
    }
}

const char *rxformat2str(int format)
{
    switch (format) {
    case 0:
        return "11b";
    case 1:
        return "11g/11a";
    case 2:
        return "ht";
    case 3:
        return "vht";
    case 4:
        return "he su";
    case 5:
        return "he mu";
    case 6:
        return "he ersu";
    case 7:
        return "he tb";
    default:
        WIFI_LOGW(6, WIFI_LOG_MODULE_WIFI, WIFI_LOG_SUBMODULE(2), "unknown rx_format:%d", format);
        return "unknown";
    }
}
