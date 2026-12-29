#pragma once
#include "buttons.h"

// One independent eager lockout per switch. Unsigned elapsed time survives wrap.
typedef struct {
    uint32_t state, blocked;
    uint32_t changed_at[23];
} hb_keys_t;

static inline uint32_t hb_sample_for(hb_keys_t *k, uint32_t raw, uint32_t now_us, uint32_t lockout_us)
{
    for (unsigned i = 0; i < 23; ++i) {
        uint32_t bit = 1u << i;
        if ((k->blocked & bit) && now_us - k->changed_at[i] >= lockout_us) k->blocked &= ~bit;
        if (((raw ^ k->state) & bit) && !(k->blocked & bit)) {
            k->state ^= bit;
            k->blocked |= bit;
            k->changed_at[i] = now_us;
        }
    }
    return k->state;
}
static inline uint32_t hb_sample(hb_keys_t *k,uint32_t raw,uint32_t now_us)
{ return hb_sample_for(k,raw,now_us,5000); }

static inline uint32_t hb_clean(uint32_t keys, bool locked)
{
    return hitbox_report_buttons(keys, locked);
}
