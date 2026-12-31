#pragma once
#include "board.h"
#include "input.h"
enum tx_mode { NORMAL, SPECIAL, LOCKED, UNCERTAIN };
enum { MODE_PERIOD_US=5000, FAULT_US=100000 };
typedef struct { enum tx_mode stable,candidate; unsigned samples; uint32_t trusted; } selector_t;
static inline enum tx_mode classify_mv(const tx_board_t *b,int mv)
{
    if(mv<0 || (unsigned)mv>b->valid_max)return UNCERTAIN;
    if((unsigned)mv<b->normal_max)return NORMAL;
    if((unsigned)mv>=b->special_min && (unsigned)mv<=b->special_max)return SPECIAL;
    if((unsigned)mv>b->lock_min)return LOCKED;
    return UNCERTAIN;
}
// Called once per independent ADC sample. Separate entry windows give hysteresis.
static inline void confirm_mode(selector_t *s,enum tx_mode sample,uint32_t now)
{
    if(sample==UNCERTAIN)s->samples=0;
    else {
        if(s->candidate!=sample){s->candidate=sample;s->samples=0;}
        if(s->samples<3)++s->samples;
        if(s->samples==3){s->stable=sample;s->trusted=now;return;}
    }
    if(now-s->trusted>=FAULT_US)s->stable=LOCKED;
}
typedef struct { enum tx_mode mode; uint32_t suppressed,previous; } layer_state_t;
typedef struct { uint32_t buttons,local; bool changed; } layer_output_t;
static inline layer_output_t map_layer(layer_state_t *s,const tx_board_t *b,enum tx_mode mode,
                                       uint32_t raw,uint32_t stable,uint32_t debouncing)
{
    layer_output_t out={0};
    if(s->mode!=mode){
        s->mode=mode;s->suppressed|=raw|stable;s->previous=0;
        out.changed=true;
        return out;
    }
    s->suppressed &= raw|stable|debouncing;
    uint32_t active=stable & ~s->suppressed, rising=active & ~s->previous;
    s->previous=active;
    if(mode!=SPECIAL){
        uint32_t normal=active & b->normal_mask,mapped=0;
        if(b->outputs_mapped){
            for(unsigned i=0;i<KEY_COUNT;i++)
                if(normal&(1u<<i))mapped|=b->outputs[i]&UINT32_C(0x7fffff);
        }else mapped=normal;
        out.buttons=hb_clean(mapped,mode==LOCKED);
        return out;
    }
    for(unsigned i=0;i<KEY_COUNT;i++){
        enum binding a=b->layer[i];
        if(!(active&(1u<<i)) || a==UNMAPPED)continue;
        if(a<=CAPTURE)out.buttons|=1u<<(HB_F1+a-OPTIONS);
        else if(rising&(1u<<i))out.local|=1u<<a;
    }
    return out;
}
