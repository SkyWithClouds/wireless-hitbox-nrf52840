#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

typedef struct { uint32_t base; uint8_t prefix, channel[3]; } network_t;
typedef struct { uint32_t magic, generation; network_t net; uint32_t crc; } slot_t;
#define NETWORK_MAGIC UINT32_C(0x314e4248)
#define PAIR_BASE UINT32_C(0x37504248)
#define DEFAULT_BASE UINT32_C(0x42485832)
static const network_t network_default={DEFAULT_BASE,0xc7,{3,41,79}};
_Static_assert(sizeof(slot_t)==20 && offsetof(slot_t,crc)==16,"slot layout v1");
static inline uint32_t net_crc(const void *bytes,size_t len)
{
    const uint8_t *p=bytes;
    uint32_t crc=UINT32_MAX;
    while(len--){
        crc^=*p++;
        for(unsigned i=0;i<8;i++)crc=(crc>>1)^((0u-(crc&1u))&0xedb88320u);
    }
    return ~crc;
}
static inline network_t network_for(uint32_t id)
{
    uint32_t mix=net_crc(&id,sizeof(id));
    return (network_t){id,(uint8_t)(0x40+(mix&0x3f)),
        {(uint8_t)(2+(mix>>8)%14),(uint8_t)(31+(mix>>16)%18),(uint8_t)(66+(mix>>24)%15)}};
}
static inline bool valid_id(uint32_t id)
{
    return id && id!=UINT32_MAX && id!=PAIR_BASE && id!=DEFAULT_BASE;
}
static inline bool valid_slot(const slot_t *s)
{
    const uint8_t *ch=s->net.channel;
    return s->magic==NETWORK_MAGIC && valid_id(s->net.base) &&
        ch[0]<=80 && ch[1]<=80 && ch[2]<=80 && ch[0]!=ch[1] && ch[1]!=ch[2] && ch[0]!=ch[2] &&
        s->crc==net_crc(s,offsetof(slot_t,crc));
}
static inline int newest_slot(const slot_t *a,const slot_t *b)
{
    if(!valid_slot(a))return valid_slot(b)?1:-1;
    if(!valid_slot(b))return 0;
    uint32_t delta=b->generation-a->generation;
    return delta && delta<0x80000000u?1:0;
}
static inline slot_t make_slot(network_t net,uint32_t generation)
{
    slot_t s={NETWORK_MAGIC,generation,net,0};
    s.crc=net_crc(&s,offsetof(slot_t,crc));
    return s;
}
extern network_t game_network;
void network_load(void);
bool network_configure(network_t net);
uint32_t network_generation(void);
void pair_window(bool transmitter);
