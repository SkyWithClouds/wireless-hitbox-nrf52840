#pragma once
#include <stdint.h>
#include <stdbool.h>

enum tx_power { TX_ACTIVE, TX_LIGHT, TX_DEEP };
static inline enum tx_power tx_power_state_elapsed(uint64_t quiet_us,bool held,
                                                    bool settling,bool transmitting,
                                                    uint64_t deep_after_us)
{
    if(settling || quiet_us<2000000u)return TX_ACTIVE;
    if(held || transmitting || quiet_us<deep_after_us)return TX_LIGHT;
    return TX_DEEP;
}
static inline enum tx_power tx_power_state(uint32_t now,uint32_t last_input,
                                         bool held,bool settling,bool transmitting)
{
    uint32_t quiet=now-last_input;
    if(settling || quiet<2000000u)return TX_ACTIVE;
    // A held control must remain on the receiver past its 150 ms watchdog.
    if(quiet<300000000u || held || transmitting)return TX_LIGHT;
    return TX_DEEP;
}
