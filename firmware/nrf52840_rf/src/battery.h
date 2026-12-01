#pragma once
#include <stdint.h>

static inline uint8_t battery_percent_mv(int32_t voltage)
{
    static const uint16_t mv[] = {3300,3500,3650,3750,3850,4000,4200};
    static const uint8_t pct[] = {0,5,15,40,65,85,100};
    if (voltage <= mv[0]) return 0;
    for (unsigned i = 1; i < sizeof(pct); ++i) {
        if (voltage <= mv[i])
            return pct[i-1] + (voltage-mv[i-1]) * (pct[i]-pct[i-1]) / (mv[i]-mv[i-1]);
    }
    return 100;
}
