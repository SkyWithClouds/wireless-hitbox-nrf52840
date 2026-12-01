#pragma once
#include "protocol.h"
enum hitbox_button_bit {
    HB_K07 = 0,
    HB_K02 = 1,
    HB_K01 = 2,
    HB_K03 = 3,
    HB_K04 = 4,
    HB_K05 = 5,
    HB_K06 = 6,
    HB_K08 = 7,
    HB_K09 = 8,
    HB_K10 = 9,
    HB_K11 = 10,
    HB_K12 = 11,
    HB_K13 = 12,
    HB_K14 = 13,
    HB_K15 = 14,
    HB_K16 = 15,
    HB_K17 = 16,
    HB_K18 = 17,
    HB_F1 = 18,
    HB_F2 = 19,
    HB_F3 = 20,
    HB_F4 = 21,
    HB_F5 = 22,
};
static inline uint32_t hitbox_report_buttons(uint32_t bits, bool locked)
{
    bits &= locked ? UINT32_C(0x3ffff) : UINT32_C(0x7fffff);
    if ((bits & 3u) == 3u) bits &= ~3u;
    if ((bits & 12u) == 12u) bits &= ~12u;
    return bits;
}
