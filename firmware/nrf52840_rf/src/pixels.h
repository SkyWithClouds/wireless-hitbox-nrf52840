#pragma once
#include <stdint.h>
// Conservative per-pixel envelope: 2 mA idle plus 24 mA/channel at 255.
// All pixels display the same color. Floor rounding keeps the estimate below 120 mA.
static inline void limit_pixel_ma(uint8_t grbw[4],unsigned count,unsigned channels,unsigned ma)
{
    if(!count)return;
    if(ma<2*count)ma=2*count;
    unsigned total=0;
    for(unsigned i=0;i<channels;i++)total+=grbw[i];
    unsigned allowance=(ma-2*count)*255/(24*count);
    if(total>allowance)
        for(unsigned i=0;i<channels;i++)grbw[i]=(unsigned)grbw[i]*allowance/total;
}
static inline void limit_pixel(uint8_t color[4],unsigned n,unsigned channels)
{ limit_pixel_ma(color,n,channels,120); }
