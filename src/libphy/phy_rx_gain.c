#include "phy_api.h"

uint16_t phy_get_interp_data(const uint16_t *values, const uint16_t *positions, uint16_t position)
{
    if (position <= positions[0])
        return values[0];
    if (position >= positions[1])
        return values[1];
    return values[0] + (values[1] - values[0]) * (position - positions[0]) /
           (positions[1] - positions[0]);
}
