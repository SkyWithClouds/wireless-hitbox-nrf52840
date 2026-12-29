#include "board.h"
#ifndef TX_UNIVERSAL
#include <board_config.h>
#endif

int ain_index(int pin)
{
    const int gpio[]={2,3,4,5,28,29,30,31};
    for(int i=0;i<8;i++)if(pin==gpio[i])return i;
    return -1;
}
static bool claim(int pin,uint64_t *used)
{
    if(pin==PIN_NONE)return true;
    if(pin<0 || pin>=GPIO_COUNT)return false;
    uint64_t bit=UINT64_C(1)<<pin;
    if(*used&bit)return false;
    *used|=bit;
    return true;
}
bool board_valid(const tx_board_t *b,uint64_t *pins)
{
    uint64_t used=0;
    for(unsigned i=0;i<KEY_COUNT;i++){
        if(!claim(b->keys[i],&used) || (unsigned)b->layer[i]>OLED_TOGGLE)return false;
    }
    const int io[]={b->sda_pin,b->scl_pin,b->rgb_pin,b->extvcc_en_pin,
                    b->mode_ain_pin,b->lock_pin,b->special_pin,b->battery_pin};
    for(unsigned i=0;i<sizeof(io)/sizeof(io[0]);i++)if(!claim(io[i],&used))return false;
    if((unsigned)b->pull>INTERNAL_PULLUP || b->normal_mask>>KEY_COUNT)return false;
    if((b->sda_pin==PIN_NONE)!=(b->scl_pin==PIN_NONE))return false;
    if(b->sda_pin!=PIN_NONE && ((unsigned)b->panel>SH1106 ||
        b->oled_address<8 || b->oled_address>0x77))return false;
    if((b->rgb_pin==PIN_NONE)!=(b->led_count==0) || b->led_count>MAX_PIXELS ||
       (b->led_count && b->pixel_bytes!=3 && b->pixel_bytes!=4))return false;
    if((unsigned)b->selector>GPIO_SELECTOR ||
       (b->selector==ANALOG_SELECTOR)!=(b->mode_ain_pin!=PIN_NONE) ||
       (b->selector==GPIO_SELECTOR)!=(b->lock_pin!=PIN_NONE || b->special_pin!=PIN_NONE))return false;
    if(b->selector==ANALOG_SELECTOR && (ain_index(b->mode_ain_pin)<0 ||
       !(b->normal_max<b->special_min && b->special_min<=b->special_max &&
         b->special_max<b->lock_min && b->lock_min<b->valid_max && b->valid_max<=3600)))return false;
    if((unsigned)b->battery>EXTERNAL_AIN ||
       (b->battery==EXTERNAL_AIN)!=(b->battery_pin!=PIN_NONE))return false;
    if(b->battery==EXTERNAL_AIN && (ain_index(b->battery_pin)<0 || !b->divider_den ||
       b->divider_num<b->divider_den || b->divider_num>65535))return false;
    if(pins)*pins=used;
    return true;
}
