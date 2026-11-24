#include "phy_api.h"

void phy_version_print(void)
{
    phy_printf("phy_version: %d, %s, %s, %s\n", phy_get_rf_cal_version(),
               "552b044", "Jul 14 2026", "10:37:00");
}

void get_dc_value(uint16_t *output, uint32_t data)
{
    output[0] = data >> 16;
    output[1] = data;
}

int get_bias_ref_code(void)
{
    return 0;
}

void debug_print_line(const char *text, int value)
{
    phy_printf("%s, %d\n", text, value);
}
