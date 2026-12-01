#include "input.h"
#include "power.h"
#include "network.h"
#include "radio_config.h"
#include "tx_io.h"
#include "protocol.h"

enum { QUEUE_SIZE = 32, RTC_MASK = 0xffffff, HEARTBEAT_US = 40000 };
typedef struct { uint32_t buttons; uint8_t flags; } snapshot_t;
static snapshot_t queue[QUEUE_SIZE];
static unsigned count, head;
static uint8_t sequence, wire[SPI_FRAME_SIZE] __attribute__((aligned(4)));
static volatile unsigned copy;
static volatile bool busy, wake;
static bool crystal;
static uint32_t elapsed_us, last_tick, fraction;

static uint32_t now_us(void)
{
    uint32_t tick = NRF_RTC2->COUNTER;
    uint64_t scaled = (uint64_t)((tick - last_tick) & RTC_MASK) * 15625u + fraction;
    last_tick = tick;
    fraction = scaled & 511;
    elapsed_us += scaled >> 9;
    return elapsed_us;
}

static void enqueue(snapshot_t item)
{
    // Under overload preserve queued edges and replace the tail with the latest state.
    if (count == QUEUE_SIZE) {
        queue[(head + count - 1) % QUEUE_SIZE] = item;
        return;
    }
    queue[(head + count++) % QUEUE_SIZE] = item;
}

static void start_burst(snapshot_t item, uint8_t battery)
{
    hitbox_packet_t packet = {.buttons=item.buttons, .flags=item.flags, .battery_pct=battery,
                              .seq_id=sequence++};
    hitbox_packet_encode(wire,&packet);
    if (!crystal) {
        NRF_CLOCK->TASKS_HFCLKSTART = 1;
        while (!(NRF_CLOCK->HFCLKSTAT & CLOCK_HFCLKSTAT_SRC_Msk)) {}
        crystal = true;
    }
    NRF_RADIO->PACKETPTR = (uintptr_t)wire;
    NRF_RADIO->FREQUENCY = game_network.channel[0];
    NRF_RADIO->EVENTS_DISABLED = 0;
    copy = 0;
    busy = true;
    NRF_TIMER2->TASKS_CLEAR = 1;
    NRF_TIMER2->CC[0] = 16;
    NRF_TIMER2->EVENTS_COMPARE[0] = 0;
    __DMB();
    NRF_PPI->CHENSET = 1;
    NRF_TIMER2->TASKS_START = 1;
}

static void radio_irq(void)
{
    NRF_RADIO->EVENTS_DISABLED = 0;
    if (++copy < RF_COPIES) {
        NRF_RADIO->FREQUENCY = game_network.channel[copy % RF_CHANNELS];
        NRF_TIMER2->CC[0] = 16 + copy * RF_SLOT_US;
    } else {
        NRF_PPI->CHENCLR = 1;
        NRF_TIMER2->TASKS_STOP = 1;
        busy = false;
        wake = true;
    }
    __DSB();
}
static void rtc_irq(void)
{
    NRF_RTC2->EVENTS_COMPARE[0] = 0;
    wake = true;
    __DSB();
}
static void port_irq(void)
{
    NRF_GPIOTE->INTENCLR = GPIOTE_INTENCLR_PORT_Msk;
    NRF_GPIOTE->EVENTS_PORT = 0;
    wake = true;
    __DSB();
}

static void idle_until_input(uint32_t raw, bool expander_ok, unsigned ticks)
{
    NRF_GPIOTE->INTENCLR = GPIOTE_INTENCLR_PORT_Msk;
    NRF_GPIOTE->EVENTS_PORT = 0;
    board_arm_wakeup(raw, expander_ok);
    NRF_GPIOTE->INTENSET = GPIOTE_INTENSET_PORT_Msk;
    NRF_RTC2->CC[0] = (NRF_RTC2->COUNTER + ticks) & RTC_MASK;
    // Recheck the observed level after arming to close the PORT DETECT race.
    if (board_keys()!=raw || (expander_ok && interrupt_low())) return;
    __disable_irq();
    if (!wake) { __DSB(); __WFI(); }
    wake = false;
    __enable_irq();
}

static void deep_wait(void)
{
    // Stop the periodic source before arming level wake. Pausing the RTC also
    // keeps the logical clock unambiguous across arbitrarily long sleeps.
    __disable_irq();
    NRF_RTC2->INTENCLR=RTC_INTENCLR_COMPARE0_Msk;
    NRF_RTC2->TASKS_STOP=1;
    NRF_RTC2->EVENTS_COMPARE[0]=0;
    NVIC_ClearPendingIRQ(RTC2_IRQn);
    NRF_GPIOTE->INTENCLR=GPIOTE_INTENCLR_PORT_Msk;
    NRF_GPIOTE->EVENTS_PORT=0;
    NVIC_ClearPendingIRQ(GPIOTE_IRQn);
    board_arm_wakeup(0,true);
    NRF_GPIOTE->INTENSET=GPIOTE_INTENSET_PORT_Msk;
    __DSB();
    if(!board_keys() && !interrupt_low() && !NRF_GPIOTE->EVENTS_PORT)__WFI();
    NRF_RTC2->TASKS_START=1;
    NRF_RTC2->CC[0]=(NRF_RTC2->COUNTER+4)&RTC_MASK;
    NRF_RTC2->INTENSET=RTC_INTENSET_COMPARE0_Msk;
    __enable_irq();
}

static void run(void)
{
    board_init();
    if (!(NRF_CLOCK->LFCLKSTAT & CLOCK_LFCLKSTAT_STATE_Msk)) {
        NRF_CLOCK->LFCLKSRC = CLOCK_LFCLKSRC_SRC_Xtal;
        NRF_CLOCK->TASKS_LFCLKSTART = 1;
        while (!(NRF_CLOCK->LFCLKSTAT & CLOCK_LFCLKSTAT_STATE_Msk)) {}
    }
    NRF_RTC2->PRESCALER = 0;
    NRF_RTC2->TASKS_CLEAR = 1;
    NRF_RTC2->TASKS_START = 1;
    NRF_RTC2->INTENSET = RTC_INTENSET_COMPARE0_Msk;
    network_load();
    expansion_t boot={0};
    bool pairing_keys=board_expansion(&boot,false) && !boot.locked && (boot.functions&17)==17;
    if(pairing_keys)pair_window(true);
    configure_radio();
    NRF_RADIO->BASE0=game_network.base;
    NRF_RADIO->PREFIX0=game_network.prefix;
    NRF_RADIO->TXADDRESS = 0;
    NRF_RADIO->INTENSET = RADIO_INTENSET_DISABLED_Msk;
    NRF_TIMER2->PRESCALER = 4;
    NRF_TIMER2->BITMODE = TIMER_BITMODE_BITMODE_32Bit;
    NRF_PPI->CH[0].EEP = (uintptr_t)&NRF_TIMER2->EVENTS_COMPARE[0];
    NRF_PPI->CH[0].TEP = (uintptr_t)&NRF_RADIO->TASKS_TXEN;
    NVIC_SetPriority(RADIO_IRQn,0);
    NVIC_SetPriority(GPIOTE_IRQn,3);
    NVIC_SetPriority(RTC2_IRQn,3);
    NVIC_EnableIRQ(RADIO_IRQn);
    NVIC_EnableIRQ(GPIOTE_IRQn);
    NVIC_EnableIRQ(RTC2_IRQn);
    __enable_irq();

    hb_keys_t keys = {0};
    expansion_t exp = {.locked=true};
    uint32_t activity=0, sent=0, refreshed=0, measured=0, last_raw=0;
    bool first=true, exp_ok=false, resumed=false;
    snapshot_t prev = {0};
    for (;;) {
        uint32_t now=now_us();
        bool adc = first || now-measured >= 5000000;
        if (first || resumed || adc || (exp_ok && interrupt_low()) || now-refreshed >= HEARTBEAT_US) {
            exp_ok = board_expansion(&exp,adc);
            refreshed = now;
            if (adc) measured = now;
        }
        if(pairing_keys && !(exp.functions&17))pairing_keys=false;
        uint32_t direct = board_keys();
        uint32_t raw = direct | ((uint32_t)(pairing_keys ? exp.functions&~17u : exp.functions) << HB_F1);
        uint32_t stable = hb_sample(&keys,raw,now);
        snapshot_t item = {.buttons=hb_clean(stable,exp.locked),
            .flags=HITBOX_FLAG_SOCD_MODE | (exp.locked ? HITBOX_FLAG_TOURNAMENT_LOCK : 0)};
        if (raw!=last_raw) activity=now;
        last_raw = raw;
        if (first || resumed || item.buttons!=prev.buttons || item.flags!=prev.flags) {
            activity=now;
            if (exp.locked && !(prev.flags & HITBOX_FLAG_TOURNAMENT_LOCK)) {
                // Drop pre-lock snapshots waiting for an RF slot.
                count=0;
            }
            enqueue(item);
            prev=item;
        }
        first=resumed=false;
        enum tx_power power=tx_power_state(now,activity,raw!=0,keys.blocked!=0,busy || count);
        if(power==TX_DEEP){
            if(crystal){NRF_CLOCK->TASKS_HFCLKSTOP=1;crystal=false;}
            deep_wait();
            activity=now_us();
            measured=activity; // service the waking edge before the next ADC sample
            resumed=true;
            continue;
        }
        if (!busy && count) {
            item=queue[head];
            head=(head+1)%QUEUE_SIZE;
            --count;
            start_burst(item,exp.battery);
            sent=now;
        } else if (!busy && now-sent >= HEARTBEAT_US) {
            item.flags |= HITBOX_FLAG_HEARTBEAT;
            start_burst(item,exp.battery);
            sent=now;
        }
        bool sleeping = power==TX_LIGHT;
        if (sleeping && !busy && crystal) {
            NRF_CLOCK->TASKS_HFCLKSTOP = 1;
            crystal=false;
        }
        // Four LF ticks while active, at most one 40 ms heartbeat in System ON sleep.
        uint32_t until = now - sent >= HEARTBEAT_US ? 0 : HEARTBEAT_US - (now-sent);
        unsigned ticks = sleeping ? 2u + until*32768u/1000000u : 4u;
        idle_until_input(direct, exp_ok, ticks);
    }
}

extern uint32_t _estack, _sidata, _sdata, _edata, _sbss, _ebss;
void Reset_Handler(void);
static void fault(void) { NVIC_SystemReset(); }
__attribute__((section(".isr_vector"),used))
static const uintptr_t vectors[64] = {
    [0]=(uintptr_t)&_estack, [1]=(uintptr_t)Reset_Handler,
    [2 ... 15]=(uintptr_t)fault,
    [16+RADIO_IRQn]=(uintptr_t)radio_irq, [16+GPIOTE_IRQn]=(uintptr_t)port_irq,
    [16+RTC2_IRQn]=(uintptr_t)rtc_irq
};

void Reset_Handler(void)
{
    __disable_irq();
    SysTick->CTRL=0;
    for(unsigned i=0;i<2;++i) { NVIC->ICER[i]=UINT32_MAX; NVIC->ICPR[i]=UINT32_MAX; }
    SCB->VTOR=(uintptr_t)vectors;
    __DSB(); __ISB();
    const uint32_t *src=&_sidata;
    for(uint32_t *dst=&_sdata; dst<&_edata;) *dst++=*src++;
    for(uint32_t *dst=&_sbss; dst<&_ebss;) *dst++=0;
    run();
}
