#pragma once
#include <stdint.h>
// Index is the RF wire bit. GPIO encoding is port * 32 + pin.
static const uint8_t key_pin[18] = {6, 8, 22, 24, 32, 11, 36, 38, 9, 10, 43, 45, 47, 2, 29, 33, 34, 39};
enum { SDA_PIN = 17, SCL_PIN = 20, INT_AIN_PIN = 31, TCA_ADDR = 0x20 };
