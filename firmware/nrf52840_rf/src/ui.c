#if !defined(ROLE_TX_INTEGRATED) && !defined(ROLE_TX_UNIVERSAL)
#error "The gated peripheral rail is exclusive to the TX image"
#endif
#include "tx_io.h"
#include "pixels.h"
#include <string.h>

enum { RTC_MASK=0xffffff, RAIL_TICKS=230 }; // ~7 ms at 32768 Hz
static bool powered,stable,screen,strip;
static uint32_t power_time;
static unsigned cursor,shown_mode=99,shown_battery=101,pixel_mode=99;
static uint16_t pulses[MAX_PIXELS*32+1] __attribute__((aligned(4)));
static uint32_t age(uint32_t t){return (NRF_RTC2->COUNTER-t)&RTC_MASK;}
static void extvcc_disable(void)
{
#ifdef TX_UNIVERSAL
    if(tx_board.extvcc_en_pin==P0(13)){gpio_output(tx_board.extvcc_en_pin,true);return;}
#endif
    gpio_output(tx_board.extvcc_en_pin,false);
}
static void panel_bus(bool on)
{
    NRF_TWIM0->ENABLE=0;
    if(on){
        unsigned drive=GPIO_PIN_CNF_DRIVE_S0D1<<GPIO_PIN_CNF_DRIVE_Pos;
        // External I2C pullups must terminate on the switched rail.
        gpio_port(tx_board.sda_pin)->PIN_CNF[tx_board.sda_pin%32]=drive;
        gpio_port(tx_board.scl_pin)->PIN_CNF[tx_board.scl_pin%32]=drive;
        NRF_TWIM0->PSEL.SDA=tx_board.sda_pin;NRF_TWIM0->PSEL.SCL=tx_board.scl_pin;
        NRF_TWIM0->FREQUENCY=TWIM_FREQUENCY_FREQUENCY_K400;
        NRF_TWIM0->ADDRESS=tx_board.oled_address;
        NRF_TWIM0->ENABLE=TWIM_ENABLE_ENABLE_Enabled;
    }else{
        NRF_TWIM0->PSEL.SDA=NRF_TWIM0->PSEL.SCL=UINT32_MAX;
        gpio_isolate(tx_board.sda_pin);gpio_isolate(tx_board.scl_pin);
    }
}
static bool write_panel(uint8_t *bytes,unsigned len)
{
    NRF_TWIM0->TXD.PTR=(uintptr_t)bytes;NRF_TWIM0->TXD.MAXCNT=len;
    NRF_TWIM0->ERRORSRC=NRF_TWIM0->ERRORSRC;
    NRF_TWIM0->EVENTS_STOPPED=NRF_TWIM0->EVENTS_ERROR=0;
    NRF_TWIM0->SHORTS=TWIM_SHORTS_LASTTX_STOP_Msk;
    __DMB();
    NRF_TWIM0->TASKS_STARTTX=1;
    uint32_t t=NRF_RTC2->COUNTER;
    while(!NRF_TWIM0->EVENTS_STOPPED && !NRF_TWIM0->EVENTS_ERROR && age(t)<64){}
    bool ok=NRF_TWIM0->EVENTS_STOPPED && !NRF_TWIM0->EVENTS_ERROR && NRF_TWIM0->TXD.AMOUNT==len;
    if(!ok){
        NRF_TWIM0->TASKS_STOP=1;
        t=NRF_RTC2->COUNTER;
        while(!NRF_TWIM0->EVENTS_STOPPED && age(t)<64){}
        NRF_TWIM0->ENABLE=0;
        NRF_TWIM0->ENABLE=TWIM_ENABLE_ENABLE_Enabled;
    }
    return ok;
}
static bool panel_begin(void)
{
    bool sh=tx_board.panel==SH1106;
    uint8_t init[]={0,0xae,0xd5,0x80,0xa8,63,0xd3,0,0x40,
        sh?0xad:0x8d,sh?0x8b:0x14,0xa1,0xc8,0xda,0x12,0x81,0x60,0xa4,0xa6};
    panel_bus(true);
    if(!write_panel(init,sizeof(init)))return false;
    if(!sh){uint8_t page_mode[]={0,0x20,2};return write_panel(page_mode,3);}
    return true;
}
// Page 1 shows one/two/three bars for normal/layer/lock; page 4 is battery %.
static void paint_chunk(enum tx_mode mode,unsigned battery)
{
    unsigned page=cursor/128,x=cursor%128,column=x+(tx_board.panel==SH1106?2:0);
    uint8_t address[]={0,0xb0|page,column&15,0x10|(column>>4)},data[17]={0x40};
    for(unsigned i=0;i<16;i++){
        unsigned pos=x+i;
        if(page==1 && pos>=8 && pos<8+12*((unsigned)mode+1) && (pos-8)%12<8)data[i+1]=0x7e;
        if(page==4 && pos>=8 && pos<=109)
            data[i+1]=(pos==8 || pos==109 || pos<9+battery)?0xff:0x81;
    }
    if(write_panel(address,sizeof(address)) && write_panel(data,sizeof(data)))cursor+=16;
}
static void pixels(bool black,enum tx_mode mode)
{
    int pin=tx_board.rgb_pin;
    uint8_t color[4]={0};
    if(!black)color[mode==NORMAL?0:mode==SPECIAL?2:1]=255;
#ifdef TX_UNIVERSAL
    limit_pixel_ma(color,tx_board.led_count,tx_board.pixel_bytes,
                   tx_board.rgb_max_ma?tx_board.rgb_max_ma:120);
#else
    limit_pixel(color,tx_board.led_count,tx_board.pixel_bytes);
#endif
    unsigned n=0;
    for(unsigned i=0;i<tx_board.led_count;i++)
        for(unsigned c=0;c<tx_board.pixel_bytes;c++)
            for(unsigned mask=128;mask;mask>>=1)pulses[n++]=0x8000|(color[c]&mask?11:6);
    pulses[n++]=0x8000; // zero high time before STOP and reset/latch
    gpio_output(pin,false);
    NRF_PWM0->PSEL.OUT[0]=pin;
    NRF_PWM0->ENABLE=1;
    NRF_PWM0->MODE=0;NRF_PWM0->PRESCALER=0;NRF_PWM0->COUNTERTOP=20;
    NRF_PWM0->LOOP=0;NRF_PWM0->DECODER=0;
    NRF_PWM0->SEQ[0].PTR=(uintptr_t)pulses;
    NRF_PWM0->SEQ[0].CNT=n;NRF_PWM0->SEQ[0].REFRESH=0;NRF_PWM0->SEQ[0].ENDDELAY=0;
    NRF_PWM0->SHORTS=PWM_SHORTS_SEQEND0_STOP_Msk;
    NRF_PWM0->EVENTS_STOPPED=0;
    __DMB();NRF_PWM0->TASKS_SEQSTART[0]=1;
    uint32_t started=NRF_RTC2->COUNTER;
    // Even the longest valid GRBW strip finishes in under 2 ms.
    while(!NRF_PWM0->EVENTS_STOPPED && age(started)<132){}
    if(!NRF_PWM0->EVENTS_STOPPED){
        NRF_PWM0->TASKS_STOP=1;
        started=NRF_RTC2->COUNTER;
        while(!NRF_PWM0->EVENTS_STOPPED && age(started)<34){}
    }
    NRF_PWM0->ENABLE=0;NRF_PWM0->PSEL.OUT[0]=UINT32_MAX;
    uint32_t t=NRF_RTC2->COUNTER;
    while(age(t)<12){} // >300 us continuously low including LF quantization
}

static void panel_off(void)
{
    uint8_t off[]={0,0xae};
    panel_bus(true);
    write_panel(off,sizeof(off));
    panel_bus(false);screen=false;
}
void ui_sleep(void)
{
    if(powered){
        while(age(power_time)<RAIL_TICKS){}
        if(tx_board.sda_pin!=PIN_NONE){
            uint8_t off[]={0,0xae};
            panel_bus(true);write_panel(off,sizeof(off));
        }
        if(tx_board.rgb_pin!=PIN_NONE)pixels(true,NORMAL);
        if(tx_board.sda_pin!=PIN_NONE)panel_bus(false);
        screen=false;
    }
    gpio_isolate(tx_board.sda_pin);gpio_isolate(tx_board.scl_pin);gpio_isolate(tx_board.rgb_pin);
    extvcc_disable();
    powered=stable=strip=false;pixel_mode=99;
}
void ui_update(bool oled,bool rgb,enum tx_mode mode,unsigned battery)
{
    static uint32_t retry;
    static bool failed;
    oled=oled && tx_board.sda_pin!=PIN_NONE;rgb=rgb && tx_board.rgb_pin!=PIN_NONE;
    if(!oled && !rgb){
        if(powered)ui_sleep();
        else extvcc_disable();
        return;
    }
    if(!powered){
        gpio_output(tx_board.extvcc_en_pin,true);power_time=NRF_RTC2->COUNTER;
        powered=true;failed=false;return;
    }
    if(!stable){if(age(power_time)<RAIL_TICKS)return;stable=true;}
    if(rgb && (!strip || pixel_mode!=(unsigned)mode)){
        pixels(false,mode);strip=true;pixel_mode=mode;
    }else if(!rgb && strip){pixels(true,mode);gpio_isolate(tx_board.rgb_pin);strip=false;}
    if(!oled){if(screen || failed)panel_off();failed=false;return;}
    if(failed && age(retry)<32768)return;
    if(!screen){
        screen=panel_begin();failed=!screen;retry=NRF_RTC2->COUNTER;
        if(!screen){panel_bus(false);return;}
        cursor=0;shown_mode=mode;shown_battery=battery;
    }
    if(shown_mode!=(unsigned)mode || shown_battery!=battery){
        shown_mode=mode;shown_battery=battery;cursor=0;
    }
    if(cursor<1024){
        unsigned prev=cursor;
        paint_chunk(mode,battery);
        if(cursor==prev){failed=true;screen=false;retry=NRF_RTC2->COUNTER;panel_bus(false);}
        else if(cursor==1024){uint8_t on[]={0,0xaf};write_panel(on,sizeof(on));}
    }
}
