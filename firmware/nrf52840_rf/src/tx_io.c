#include "tx_io.h"
#include "battery.h"
#ifdef TX_UNIVERSAL
#include "universal_usb.h"
#endif

enum { ISOLATE=GPIO_PIN_CNF_INPUT_Disconnect << GPIO_PIN_CNF_INPUT_Pos,
       PULL_UP=GPIO_PIN_CNF_PULL_Pullup << GPIO_PIN_CNF_PULL_Pos };
void gpio_isolate(int pin)
{
    if(pin!=PIN_NONE)gpio_port(pin)->PIN_CNF[pin%32]=ISOLATE;
}
void gpio_output(int pin,bool high)
{
    if(pin==PIN_NONE)return;
    NRF_GPIO_Type *port=gpio_port(pin);
    if(high)port->OUTSET=1u<<(pin%32);else port->OUTCLR=1u<<(pin%32);
    port->PIN_CNF[pin%32]=GPIO_PIN_CNF_DIR_Output|ISOLATE;
}
static void input(int pin,unsigned pull,unsigned sense)
{
    if(pin!=PIN_NONE)gpio_port(pin)->PIN_CNF[pin%32]=pull|(sense<<GPIO_PIN_CNF_SENSE_Pos);
}
static bool low(int pin)
{
    return pin!=PIN_NONE && !(gpio_port(pin)->IN & (1u<<(pin%32)));
}
#ifdef TX_UNIVERSAL
// SWDIO/SWDCLK are dedicated pads. P1.13/14 are normal GPIO.
static bool reserved(unsigned pin)
{
    return pin==18 || NRF_UICR->PSELRESET[0]==pin || NRF_UICR->PSELRESET[1]==pin;
}
void board_safe_isolate(void)
{
    for(unsigned pin=0;pin<GPIO_COUNT;pin++)if(!reserved(pin))gpio_isolate(pin);
}
void board_probe(bool enable)
{
    uint64_t used=0;
    board_valid(&tx_board,&used);
    for(unsigned pin=2;pin<GPIO_COUNT;pin++){
        if(reserved(pin)||pin==13||(used&(1ull<<pin)))continue;
        if((pin==9||pin==10)&&(NRF_UICR->NFCPINS&UICR_NFCPINS_PROTECT_Msk))continue;
        if(enable)input(pin,PULL_UP,0);
        else gpio_isolate(pin);
    }
}
#endif
bool board_init(void)
{
    uint64_t used;
    if(!board_valid(&tx_board,&used))return false;
    for(unsigned i=0;i<2;i++){
        uint32_t reset=NRF_UICR->PSELRESET[i];
        if(reset<GPIO_COUNT && (used&(UINT64_C(1)<<reset)))return false;
    }
    if((used&((1u<<9)|(1u<<10))) && (NRF_UICR->NFCPINS&UICR_NFCPINS_PROTECT_Msk)){
#ifdef TX_UNIVERSAL
        if(!universal_usb_present()){
#endif
        NRF_NVMC->CONFIG=NVMC_CONFIG_WEN_Wen;
        while(!NRF_NVMC->READY){}
        NRF_UICR->NFCPINS &= ~UICR_NFCPINS_PROTECT_Msk;
        while(!NRF_NVMC->READY){}
        NRF_NVMC->CONFIG=NVMC_CONFIG_WEN_Ren;
        while(!NRF_NVMC->READY){}
        if(NRF_UICR->NFCPINS&UICR_NFCPINS_PROTECT_Msk)return false;
        NVIC_SystemReset();
#ifdef TX_UNIVERSAL
        }
#endif
    }
    // Free XL1/XL2 on profiles that assign either pin to GPIO.
    unsigned source=tx_board.lf_xtal && !(used&3)?CLOCK_LFCLKSRC_SRC_Xtal:CLOCK_LFCLKSRC_SRC_RC;
#ifdef TX_UNIVERSAL
    // USB must remain usable for correcting a profile that assumes an
    // external LF crystal on a board that has none.
    if(universal_usb_present())source=CLOCK_LFCLKSRC_SRC_RC;
#endif
    if((NRF_CLOCK->LFCLKSTAT&CLOCK_LFCLKSTAT_STATE_Msk) &&
       ((NRF_CLOCK->LFCLKSTAT&CLOCK_LFCLKSTAT_SRC_Msk)>>CLOCK_LFCLKSTAT_SRC_Pos)!=source){
        NRF_CLOCK->TASKS_LFCLKSTOP=1;
#ifdef TX_UNIVERSAL
        uint32_t spins=0;
#endif
        while(NRF_CLOCK->LFCLKSTAT&CLOCK_LFCLKSTAT_STATE_Msk){
#ifdef TX_UNIVERSAL
            if(universal_usb_present() && ++spins>1000000u)return false;
#endif
        }
    }
    if(!(NRF_CLOCK->LFCLKSTAT&CLOCK_LFCLKSTAT_STATE_Msk)){
        NRF_CLOCK->LFCLKSRC=source;
        NRF_CLOCK->TASKS_LFCLKSTART=1;
#ifdef TX_UNIVERSAL
        uint32_t spins=0;
#endif
        while(!(NRF_CLOCK->LFCLKSTAT&CLOCK_LFCLKSTAT_STATE_Msk)){
#ifdef TX_UNIVERSAL
            if(source==CLOCK_LFCLKSRC_SRC_Xtal && universal_usb_present())NVIC_SystemReset();
            if(universal_usb_present() && ++spins>4000000u)return false;
#endif
        }
    }
    gpio_isolate(tx_board.sda_pin);gpio_isolate(tx_board.scl_pin);gpio_isolate(tx_board.rgb_pin);
    gpio_isolate(tx_board.mode_ain_pin);gpio_isolate(tx_board.battery_pin);
    board_arm_wakeup(0,0);
    return true;
}
uint32_t board_keys(void)
{
    uint32_t levels[]={NRF_P0->IN,NRF_P1->IN}, keys=0;
    for(unsigned i=0;i<KEY_COUNT;i++){
        int pin=tx_board.keys[i];
        if(pin!=PIN_NONE && !(levels[pin/32]&(1u<<(pin%32))))keys|=1u<<i;
    }
    return keys;
}
unsigned board_switches(void){return low(tx_board.lock_pin)|(low(tx_board.special_pin)<<1);}
void board_arm_wakeup(uint32_t raw,unsigned switches)
{
    unsigned pull=(tx_board.pull==INTERNAL_PULLUP)?PULL_UP:0;
    for(unsigned i=0;i<KEY_COUNT;i++)
        input(tx_board.keys[i],pull,(raw&(1u<<i))?GPIO_PIN_CNF_SENSE_High:GPIO_PIN_CNF_SENSE_Low);
    input(tx_board.lock_pin,PULL_UP,(switches&1)?GPIO_PIN_CNF_SENSE_High:GPIO_PIN_CNF_SENSE_Low);
    input(tx_board.special_pin,PULL_UP,(switches&2)?GPIO_PIN_CNF_SENSE_High:GPIO_PIN_CNF_SENSE_Low);
}

static bool wait_event(volatile uint32_t *event)
{
    uint32_t start=NRF_RTC2->COUNTER, spins=0;
    // Bounded by both the LF clock and a spin guard so a stopped RTC or stuck
    // SAADC event cannot hang the USB service loop.
    while(!*event && ((NRF_RTC2->COUNTER-start)&0xffffff)<32 && ++spins<100000u){}
    return *event!=0;
}
static int adc_mv(unsigned channel)
{
    static int16_t result __attribute__((aligned(4)));
    NRF_SAADC->ENABLE=1;
    NRF_SAADC->RESOLUTION=SAADC_RESOLUTION_VAL_12bit;
    NRF_SAADC->CH[0].PSELP=channel;
    NRF_SAADC->CH[0].PSELN=0;
    NRF_SAADC->CH[0].CONFIG=(SAADC_CH_CONFIG_TACQ_40us<<SAADC_CH_CONFIG_TACQ_Pos) |
        (SAADC_CH_CONFIG_GAIN_Gain1_6<<SAADC_CH_CONFIG_GAIN_Pos);
    NRF_SAADC->RESULT.PTR=(uintptr_t)&result;
    NRF_SAADC->RESULT.MAXCNT=1;
    NRF_SAADC->EVENTS_STARTED=NRF_SAADC->EVENTS_END=NRF_SAADC->EVENTS_STOPPED=0;
    NRF_SAADC->TASKS_START=1;
    bool ok=wait_event(&NRF_SAADC->EVENTS_STARTED);
    if(ok){
        NRF_SAADC->TASKS_SAMPLE=1;
        ok=wait_event(&NRF_SAADC->EVENTS_END) && NRF_SAADC->RESULT.AMOUNT==1;
    }
    NRF_SAADC->TASKS_STOP=1;
    ok=wait_event(&NRF_SAADC->EVENTS_STOPPED) && ok;
    NRF_SAADC->ENABLE=0;
    __DMB();
    if(!ok)return -1;
    return result<0?0:((int32_t)result*3600+2048)/4096;
}
enum tx_mode board_sample_mode(void)
{
    if(tx_board.selector==ANALOG_SELECTOR)
        return classify_mv(&tx_board,adc_mv(1+ain_index(tx_board.mode_ain_pin)));
    unsigned switches=board_switches();
    if(switches&1)return LOCKED;
    return switches&2?SPECIAL:NORMAL;
}
bool board_battery_measure(board_battery_sample_t *sample)
{
    bool internal=tx_board.battery==INTERNAL_VDDH;
    sample->raw_mv=0;sample->mv=0;sample->percent=0;sample->source=BATTERY_SRC_NONE;
    if(!internal && (tx_board.battery_pin==PIN_NONE || !tx_board.divider_den))return false;
    unsigned channel=internal?SAADC_CH_PSELP_PSELP_VDDHDIV5:1u+ain_index(tx_board.battery_pin);
    int mv=adc_mv(channel);
    if(mv<0)return false;
    sample->source=internal?BATTERY_SRC_INTERNAL_VDDH:BATTERY_SRC_EXTERNAL_AIN;
    sample->raw_mv=(uint16_t)mv;
    sample->mv=internal?(uint32_t)mv*5u:(uint32_t)mv*tx_board.divider_num/tx_board.divider_den;
    sample->percent=battery_percent_mv((int32_t)sample->mv);
    return true;
}
bool board_battery(uint8_t *percent)
{
    board_battery_sample_t sample;
    if(!board_battery_measure(&sample))return false;
    *percent=sample.percent;
    return true;
}
