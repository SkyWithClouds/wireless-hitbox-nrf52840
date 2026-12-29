#include "pair_protocol.h"
#include "radio_config.h"
#include <string.h>

// Last two application pages. The Adafruit loader owns the top of the chip.
extern uint32_t __network_a[], __network_b[];
static volatile uint32_t *const pages[]={__network_a,__network_b};
network_t game_network;

// Flash can change outside the C abstract machine through NVMC. Snapshot
// volatile words before passing either record to the pure validation code.
static int read_journal(slot_t records[2])
{
    for(unsigned i=0;i<2;i++){
        uint32_t words[sizeof(slot_t)/4];
        for(unsigned j=0;j<sizeof(words)/4;j++)words[j]=pages[i][j];
        memcpy(&records[i],words,sizeof(words));
    }
    return newest_slot(&records[0],&records[1]);
}
void network_load(void)
{
    slot_t records[2];
    int i=read_journal(records);
    game_network=i<0?network_default:records[i].net;
}

#ifndef TX_UNIVERSAL
static bool persist(uint32_t id)
{
    slot_t records[2];
    int active=read_journal(records);
    network_t desired=network_for(id);
    if(active>=0 && !memcmp(&records[active].net,&desired,sizeof(desired)))return true;
    slot_t record=make_slot(desired,active<0?1:records[active].generation+1);
    volatile uint32_t *dst=pages[active==0?1:0];
    uint32_t words[sizeof(record)/4];
    memcpy(words,&record,sizeof(words));
    NRF_NVMC->CONFIG=NVMC_CONFIG_WEN_Een;
    while(!NRF_NVMC->READY){}
    NRF_NVMC->ERASEPAGE=(uintptr_t)dst;
    while(!NRF_NVMC->READY){}
    NRF_NVMC->CONFIG=NVMC_CONFIG_WEN_Wen;
    while(!NRF_NVMC->READY){}
    for(unsigned i=1;i<sizeof(words)/4;i++){
        dst[i]=words[i];while(!NRF_NVMC->READY){}
    }
    dst[0]=words[0];while(!NRF_NVMC->READY){} // commit marker last
    NRF_NVMC->CONFIG=NVMC_CONFIG_WEN_Ren;
    while(!NRF_NVMC->READY){}
    __DSB();
    network_load();
    return !memcmp(&game_network,&desired,sizeof(desired));
}

#else
static bool persist_network(network_t desired)
{
    slot_t records[2];
    int active=read_journal(records);
    if(active>=0 && !memcmp(&records[active].net,&desired,sizeof(desired)))return true;
    slot_t record=make_slot(desired,active<0?1:records[active].generation+1);
    volatile uint32_t *dst=pages[active==0?1:0];
    uint32_t words[sizeof(record)/4];
    memcpy(words,&record,sizeof(words));
    NRF_NVMC->CONFIG=NVMC_CONFIG_WEN_Een;
    while(!NRF_NVMC->READY){}
    NRF_NVMC->ERASEPAGE=(uintptr_t)dst;
    while(!NRF_NVMC->READY){}
    NRF_NVMC->CONFIG=NVMC_CONFIG_WEN_Wen;
    while(!NRF_NVMC->READY){}
    for(unsigned i=1;i<sizeof(words)/4;i++){
        dst[i]=words[i];while(!NRF_NVMC->READY){}
    }
    dst[0]=words[0];while(!NRF_NVMC->READY){} // commit marker last
    NRF_NVMC->CONFIG=NVMC_CONFIG_WEN_Ren;
    while(!NRF_NVMC->READY){}
    __DSB();
    network_load();
    return !memcmp(&game_network,&desired,sizeof(desired));
}

bool network_configure(network_t net)
{
    const uint8_t *ch=net.channel;
    if(!valid_id(net.base) || ch[0]>80 || ch[1]>80 || ch[2]>80 ||
       ch[0]==ch[1] || ch[0]==ch[2] || ch[1]==ch[2]) return false;
    return persist_network(net);
}

uint32_t network_generation(void)
{
    slot_t records[2];
    int active=read_journal(records);
    return active<0?0:records[active].generation;
}

static bool persist(uint32_t id){return network_configure(network_for(id));}
#endif
static uint32_t micros3(void){NRF_TIMER3->TASKS_CAPTURE[0]=1;return NRF_TIMER3->CC[0];}
static void delay_us(unsigned us){uint32_t t=micros3();while(micros3()-t<us){}}
static uint32_t entropy(void)
{
    uint32_t value=0;
    NRF_RNG->CONFIG=1;
    NRF_RNG->EVENTS_VALRDY=0;
    NRF_RNG->TASKS_START=1;
    for(unsigned i=0;i<4;i++){
        while(!NRF_RNG->EVENTS_VALRDY){}
        value=(value<<8)|NRF_RNG->VALUE;
        NRF_RNG->EVENTS_VALRDY=0;
    }
    NRF_RNG->TASKS_STOP=1;
    return value;
}
static void stop_radio(void)
{
    if(NRF_RADIO->STATE!=RADIO_STATE_STATE_Disabled){
        NRF_RADIO->EVENTS_DISABLED=0;
        NRF_RADIO->TASKS_DISABLE=1;
        while(NRF_RADIO->STATE!=RADIO_STATE_STATE_Disabled){}
    }
    NRF_RADIO->EVENTS_END=NRF_RADIO->EVENTS_DISABLED=0;
}
static bool exchange(bool send,pair_frame_t *frame,unsigned budget)
{
    NRF_RADIO->PACKETPTR=(uintptr_t)frame;
    NRF_RADIO->EVENTS_END=NRF_RADIO->EVENTS_DISABLED=0;
    NRF_RADIO->EVENTS_RSSIEND=0;
    __DMB();
    if(send)NRF_RADIO->TASKS_TXEN=1;else NRF_RADIO->TASKS_RXEN=1;
    uint32_t start=micros3();
    while(!NRF_RADIO->EVENTS_DISABLED && micros3()-start<budget){}
    bool ok=NRF_RADIO->EVENTS_END && (send || (NRF_RADIO->CRCSTATUS && NRF_RADIO->EVENTS_RSSIEND && NRF_RADIO->RSSISAMPLE<=55));
    stop_radio();
    return ok;
}

void pair_window(bool transmitter)
{
    NRF_CLOCK->TASKS_HFCLKSTART=1;
    while(!(NRF_CLOCK->HFCLKSTAT&CLOCK_HFCLKSTAT_SRC_Msk)){}
    stop_radio();
    NRF_TIMER3->BITMODE=TIMER_BITMODE_BITMODE_32Bit;
    NRF_TIMER3->PRESCALER=4;
    NRF_TIMER3->TASKS_CLEAR=1;NRF_TIMER3->TASKS_START=1;
    uint32_t proposal;
    do {proposal=entropy();} while(!valid_id(proposal) || proposal==game_network.base);
    pair_session_t session={.token=transmitter?proposal:0};
    configure_radio();
    NRF_RADIO->BASE0=PAIR_BASE;NRF_RADIO->PREFIX0=0x97;
    NRF_RADIO->TXADDRESS=0;NRF_RADIO->RXADDRESSES=1;NRF_RADIO->FREQUENCY=25;
    NRF_RADIO->TXPOWER=RADIO_TXPOWER_TXPOWER_Neg20dBm;
    NRF_RADIO->SHORTS|=RADIO_SHORTS_ADDRESS_RSSISTART_Msk|RADIO_SHORTS_DISABLED_RSSISTOP_Msk;
    unsigned op=HELLO;
    uint32_t start=micros3();
    while(micros3()-start<20000000u){
#if defined(ROLE_TX_INTEGRATED) || defined(ROLE_TX_UNIVERSAL)
        extern bool tx_pair_allowed(void);
        if(!tx_pair_allowed())break;
#endif
        pair_frame_t m={op,session.token,session.id};
        if(transmitter)exchange(true,&m,500);
        if(!exchange(false,&m,transmitter?6000:14000))continue;
        unsigned reply=transmitter?tx_step(&session,m):rx_step(&session,m,proposal);
        if(!reply)continue;
        if((!transmitter && reply==STORED) || (transmitter && reply==FINISH)){
#if defined(ROLE_TX_INTEGRATED) || defined(ROLE_TX_UNIVERSAL)
            if(!tx_pair_allowed())break;
#endif
            if(!session.committed && !persist(session.id))break;
            session.committed=true;
        }
        if(!transmitter && reply==FINISH)break;
        op=reply;
        if(!transmitter || reply==FINISH){
            m=(pair_frame_t){reply,session.token,session.id};
            delay_us(220);
            exchange(true,&m,500);
            if(transmitter)break;
        }
    }
    stop_radio();
    NRF_RADIO->TXPOWER=RADIO_TXPOWER_TXPOWER_0dBm;
    NRF_TIMER3->TASKS_STOP=1;
    configure_radio();
    NRF_RADIO->BASE0=game_network.base;NRF_RADIO->PREFIX0=game_network.prefix;
    if(transmitter)NRF_CLOCK->TASKS_HFCLKSTOP=1;
}
