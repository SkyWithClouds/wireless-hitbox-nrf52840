#pragma once
#include <stdint.h>
enum { RF_DWELL_US = 750, RF_SOF_EXTENSION_US = 125, RF_SLOT_US = 160,
       RF_COPIES = 9, RF_CHANNELS = 3, RF_AIR_US = (2 + 5 + 12 + 2) * 4 };
static const uint8_t frequencies[RF_CHANNELS] = {3, 41, 79};
