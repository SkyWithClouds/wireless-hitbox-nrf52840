#include "layers.h"
#include "pixels.h"
#undef NDEBUG
#include <assert.h>

static void validate_pins(void)
{
    tx_board_t b=tx_board;
    uint64_t used=0;
    assert(board_valid(&b,&used));
#ifdef TEST_promicro
    const int direct[]={6,8,17,20,22,24,32,11,36,38,9,10,43,45,47,2,29};
    for(unsigned i=0;i<KEY_COUNT;i++)assert(b.keys[i]==(i<17?direct[i]:PIN_NONE));
    assert((used&(3u<<9))==(3u<<9) && b.extvcc_en_pin==13 && b.mode_ain_pin==31);
    b.sda_pin=b.rgb_pin;assert(!board_valid(&b,NULL));
    b=tx_board;b.mode_ain_pin=7;assert(!board_valid(&b,NULL));
    b=tx_board;b.led_count=MAX_PIXELS+1;assert(!board_valid(&b,NULL));
#elif defined(TEST_20cm_nrf)
    const int expected[KEY_COUNT]={
        43,47,45,31, 33,32,24,22, 9,38,36,11, 2,29,20,10,
        PIN_NONE,PIN_NONE, 6,8,17, PIN_NONE,PIN_NONE
    };
    for(unsigned i=0;i<KEY_COUNT;i++)assert(b.keys[i]==expected[i]);
    assert((used&(3u<<9))==(3u<<9) && b.extvcc_en_pin==13 && b.selector==NO_SELECTOR);
    assert(b.sda_pin==PIN_NONE && b.scl_pin==PIN_NONE && b.rgb_pin==PIN_NONE && b.led_count==0);
    assert(b.normal_mask==0x1cffff && b.pull==INTERNAL_PULLUP && b.battery==INTERNAL_VDDH);
    b.keys[4]=b.extvcc_en_pin;assert(!board_valid(&b,NULL));
#else
    assert(!(used&(3u<<9)) && b.keys[22]==47 && b.layer[22]==OPTIONS);
    b.battery_pin=b.lock_pin;assert(!board_valid(&b,NULL));
#endif
    b=tx_board;b.keys[2]=b.keys[0];assert(!board_valid(&b,NULL));
    b=tx_board;b.keys[2]=48;assert(!board_valid(&b,NULL));
    b.keys[2]=-2;assert(!board_valid(&b,NULL));
    b.selector=NO_SELECTOR;b.lock_pin=b.special_pin=b.mode_ain_pin=PIN_NONE;
    b.sda_pin=b.scl_pin=b.extvcc_en_pin=b.rgb_pin=PIN_NONE;b.led_count=0;
    b.battery=INTERNAL_VDDH;b.battery_pin=PIN_NONE;
    for(unsigned i=0;i<KEY_COUNT;i++)b.keys[i]=PIN_NONE;
    for(unsigned i=0;i<KEY_COUNT;i++){
        for(int pin=0;pin<48;pin++){
            b.keys[i]=pin;assert(board_valid(&b,&used) && used==(UINT64_C(1)<<pin));
        }
        b.keys[i]=PIN_NONE;
    }
}
static void check_selector(void)
{
    tx_board_t b=tx_board;
    b.normal_max=200;b.special_min=300;b.special_max=1150;b.lock_min=1350;b.valid_max=3100;
    assert(classify_mv(&b,199)==NORMAL && classify_mv(&b,200)==UNCERTAIN);
    assert(classify_mv(&b,299)==UNCERTAIN && classify_mv(&b,300)==SPECIAL);
    assert(classify_mv(&b,1150)==SPECIAL && classify_mv(&b,1151)==UNCERTAIN);
    assert(classify_mv(&b,1350)==UNCERTAIN && classify_mv(&b,1351)==LOCKED);
    assert(classify_mv(&b,-1)==UNCERTAIN && classify_mv(&b,3600)==UNCERTAIN);
    uint32_t t=UINT32_MAX-20000;
    selector_t s={.stable=LOCKED,.trusted=t};
    confirm_mode(&s,SPECIAL,t);
    confirm_mode(&s,UNCERTAIN,t+5000);
    confirm_mode(&s,SPECIAL,t+10000);confirm_mode(&s,SPECIAL,t+15000);
    assert(s.stable==LOCKED);
    confirm_mode(&s,SPECIAL,t+20000);assert(s.stable==SPECIAL);
    confirm_mode(&s,UNCERTAIN,t+119999);assert(s.stable==SPECIAL);
    confirm_mode(&s,UNCERTAIN,t+120000);assert(s.stable==LOCKED);
}
static void check_layers(void)
{
    tx_board_t b=tx_board;
    layer_state_t s={.mode=NORMAL};
    uint32_t held=1u<<4;
    b.normal_mask=0x1ffff;b.layer[4]=OPTIONS;b.layer[22]=RGB_TOGGLE;
    assert(map_layer(&s,&b,NORMAL,held,held,0).buttons==held);
    layer_output_t o=map_layer(&s,&b,SPECIAL,held,held,0);
    assert(o.changed && !o.buttons && !o.local);
    assert(!map_layer(&s,&b,SPECIAL,0,held,held).buttons);
    assert(!map_layer(&s,&b,SPECIAL,0,0,held).buttons);
    assert(!map_layer(&s,&b,SPECIAL,held,held,0).buttons);
    map_layer(&s,&b,SPECIAL,0,0,0);
    o=map_layer(&s,&b,SPECIAL,held|(1u<<22),held|(1u<<22),0);
    assert(o.buttons==(1u<<18) && o.local==(1u<<RGB_TOGGLE));
    assert(!map_layer(&s,&b,SPECIAL,1u<<22,1u<<22,0).local);
    assert(map_layer(&s,&b,LOCKED,1u<<22,1u<<22,0).changed);
    o=map_layer(&s,&b,LOCKED,15,15,0);assert(!o.buttons && !o.local);
    for(unsigned i=0;i<5;i++){
        b.layer[16]=(enum binding)(OPTIONS+i);s=(layer_state_t){.mode=SPECIAL};
        assert(map_layer(&s,&b,SPECIAL,1u<<16,1u<<16,0).buttons==(1u<<(18+i)));
    }
}
int main(void)
{
    validate_pins();check_selector();check_layers();
    for(unsigned n=1;n<=MAX_PIXELS;n++){
        uint8_t c[]={255,255,255,255};limit_pixel(c,n,4);
        assert(2*n*255+24*n*(c[0]+c[1]+c[2]+c[3])<=120*255);
    }
}
