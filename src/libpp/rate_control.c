#include <stdint.h>

#include "pp_api.h"

/* One entry per PHY rate of the ROM table our_controls_ptr points to.
 * duration_factor is the airtime of one bit in microseconds, scaled by 2^18. */
struct rc_control {
    uint32_t duration_factor;
    uint16_t ack_time;
    uint8_t ack_rate;
    uint8_t byte7;
};

extern struct rc_control *our_controls_ptr;

static uint16_t RC_GetDuration(uint8_t rate, uint16_t len)
{
    uint32_t bits = len << 3;
    uint32_t factor;
    uint32_t duration;

    if (rate > WIFI_PHY_RATE_11M_S)
        bits += 22;

    factor = our_controls_ptr[rate].duration_factor;
    if (bits < 0x4000) {
        duration = (bits * factor + 0x3ffff) >> 18;
    } else {
        uint16_t factor_hi = factor >> 9;
        uint16_t factor_lo = factor & 0x1ff;
        uint16_t bits_hi = bits >> 9;
        uint16_t bits_lo = bits & 0x1ff;

        duration = bits_hi * factor_hi;
        duration += (((bits_hi * factor_lo + factor_hi * bits_lo) << 9) + factor_lo * bits_lo + 0x3ffff) >> 18;
    }

    if (rate > WIFI_PHY_RATE_11M_S)
        duration = (duration + 3) & ~3;

    return duration;
}

int RC_SetBasicRate(void)
{
    return 0;
}

uint8_t RC_GetAckRate(uint8_t rate)
{
    return our_controls_ptr[rate].ack_rate;
}

uint8_t RC_GetRtsRate(uint8_t rate)
{
    return our_controls_ptr[rate].ack_rate;
}

uint16_t RC_GetAckTime(uint8_t rate)
{
    return our_controls_ptr[our_controls_ptr[rate].ack_rate].ack_time;
}

uint16_t RC_GetCtsTime(uint8_t rate, uint16_t len, uint16_t extra)
{
    uint16_t preamble;
    uint16_t sifs;

    switch (rate) {
    case WIFI_PHY_RATE_1M_L ... WIFI_PHY_RATE_11M_S:
        sifs = 10;
        if (rate >= WIFI_PHY_RATE_2M_S)
            preamble = 96;
        else
            preamble = 192;
        break;

    case WIFI_PHY_RATE_LORA_250K:
    case WIFI_PHY_RATE_LORA_500K:
        sifs = 16;
        preamble = 288;
        break;

    default:
        sifs = 16;
        if (rate >= WIFI_PHY_RATE_MCS0_LGI)
            preamble = 36;
        else
            preamble = 20;
        break;
    }

    return preamble + sifs + RC_GetDuration(rate, len) + extra;
}

uint16_t RC_GetBlockAckTime(uint8_t rate)
{
    uint8_t ack_rate = our_controls_ptr[rate].ack_rate;
    uint16_t preamble;
    uint16_t sifs;

    switch (ack_rate) {
    case WIFI_PHY_RATE_1M_L ... WIFI_PHY_RATE_11M_S:
        sifs = 10;
        if (ack_rate >= WIFI_PHY_RATE_2M_S)
            preamble = 96;
        else
            preamble = 192;
        break;

    case WIFI_PHY_RATE_LORA_250K:
    case WIFI_PHY_RATE_LORA_500K:
        sifs = 16;
        preamble = 288;
        break;

    default:
        sifs = 16;
        if (ack_rate >= WIFI_PHY_RATE_MCS0_LGI)
            preamble = 36;
        else
            preamble = 20;
        break;
    }

    return preamble + sifs + RC_GetDuration(ack_rate, 32);
}

