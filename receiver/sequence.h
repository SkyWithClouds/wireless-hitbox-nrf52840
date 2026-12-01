#pragma once
#include <stdbool.h>
#include <stdint.h>
typedef struct { bool synced; uint8_t last; uint32_t seen_at; } rf_sequence_t;
static inline bool accept_sequence(rf_sequence_t *s,uint8_t seq,uint32_t now)
{
    uint8_t distance=(uint8_t)(seq-s->last);
    if(s->synced && now-s->seen_at<100000u && (!distance || distance>=128u))return false;
    s->synced=true; s->last=seq; s->seen_at=now;
    return true;
}
