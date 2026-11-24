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
