#pragma once
#include "protocol.h"

// One independent eager lockout per switch. Unsigned elapsed time survives wrap.
typedef struct {
    uint32_t state, blocked;
    uint32_t changed_at[23];
} hb_keys_t;

static inline uint32_t hb_sample(hb_keys_t *k, uint32_t raw, uint32_t now_us)
{
    for (unsigned i = 0; i < 23; ++i) {
        uint32_t bit = 1u << i;
        if (now_us - k->changed_at[i] >= 5000) k->blocked &= ~bit;
        if (((raw ^ k->state) & bit) && !(k->blocked & bit)) {
            k->state ^= bit;
            k->blocked |= bit;
            k->changed_at[i] = now_us;
        }
    }
    return k->state;
}

static inline uint32_t hb_clean(uint32_t keys, bool locked)
{
    if ((keys & 3) == 3) keys &= ~3u;
    if ((keys & 12) == 12) keys &= ~12u;
    return locked ? keys & ((1u << 18) - 1) : keys;
}
