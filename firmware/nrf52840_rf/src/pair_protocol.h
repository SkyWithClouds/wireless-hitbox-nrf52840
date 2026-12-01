#pragma once
#include "network.h"
enum pair_op { HELLO=1, OFFER, ACCEPT, STORED, FINISH };
typedef struct { uint32_t op,token,id; } pair_frame_t;
_Static_assert(sizeof(pair_frame_t)==12,"pair control channel payload");
typedef struct { uint32_t token,id; bool committed; } pair_session_t;

// An active window binds to its first peer. Duplicate requests repeat the
// response without generating another network or wearing flash.
static inline unsigned rx_step(pair_session_t *s,pair_frame_t m,uint32_t proposal)
{
    if(!m.token || (s->token && s->token!=m.token))return 0;
    if(m.op==HELLO && !m.id && valid_id(proposal)){
        if(!s->token){s->token=m.token;s->id=proposal;}
        return OFFER;
    }
    if(!s->token || s->id!=m.id)return 0;
    if(m.op==ACCEPT)return STORED; // caller persists before transmitting STORED
    if(m.op==FINISH && s->committed)return FINISH;
    return 0;
}
static inline unsigned tx_step(pair_session_t *s,pair_frame_t m)
{
    if(s->token!=m.token || !valid_id(m.id) || (s->id && s->id!=m.id))return 0;
    if(m.op==OFFER){s->id=m.id;return ACCEPT;}
    if(m.op==STORED && m.id==s->id)return FINISH;
    return 0;
}

static inline bool pairing_strobe(bool high,uint32_t sampled,uint32_t rising)
{
    uint32_t age=sampled-rising;
    // Capture can update between sampling the counter and reading GPIO.
    // Reject that future capture to avoid promoting a normal HS SOF pulse.
    return high && age>=5000 && age<0x80000000u;
}
