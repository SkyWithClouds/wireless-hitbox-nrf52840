#include "input.h"
#include "power.h"
#include "network.h"
#include "radio_config.h"
#include "tx_io.h"
#include "protocol.h"
#ifdef TX_UNIVERSAL
#include "universal_cfg_runtime.h"
#include "universal_usb.h"
#endif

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

static void idle_until_input(uint32_t raw, unsigned switches, unsigned ticks)
{
    NRF_GPIOTE->INTENCLR = GPIOTE_INTENCLR_PORT_Msk;
    NRF_GPIOTE->EVENTS_PORT = 0;
    board_arm_wakeup(raw,switches);
    NRF_GPIOTE->INTENSET = GPIOTE_INTENSET_PORT_Msk;
    NRF_RTC2->CC[0] = (NRF_RTC2->COUNTER + ticks) & RTC_MASK;
    // Recheck the observed level after arming to close the PORT DETECT race.
    if (board_keys()!=raw || board_switches()!=switches) return;
    __disable_irq();
    if (!wake) { __DSB(); __WFI(); }
    wake = false;
    __enable_irq();
}

static void deep_wait(unsigned switches)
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
    board_arm_wakeup(0,switches);
    NRF_GPIOTE->INTENSET=GPIOTE_INTENSET_PORT_Msk;
    __DSB();
    if(!board_keys() && board_switches()==switches && !NRF_GPIOTE->EVENTS_PORT
#ifdef TX_UNIVERSAL
       && !universal_usb_requested
#endif
    )__WFI();
    NRF_RTC2->TASKS_START=1;
    NRF_RTC2->CC[0]=(NRF_RTC2->COUNTER+4)&RTC_MASK;
    NRF_RTC2->INTENSET=RTC_INTENSET_COMPARE0_Msk;
    __enable_irq();
}

// Pairing uses the radio in polling mode. Drain the neutral snapshot first.
// A physical selector that leaves SPECIAL invalidates the open pairing window.
bool tx_pair_allowed(void){
#ifdef TX_UNIVERSAL
    if(universal_usb_requested)return false;
#endif
    return board_sample_mode()==SPECIAL;
}

static void cancel_game_burst(void)
{
    NVIC_DisableIRQ(RADIO_IRQn);
    NRF_PPI->CHENCLR=1;
    NRF_TIMER2->TASKS_STOP=1;
    if(NRF_RADIO->STATE!=RADIO_STATE_STATE_Disabled){
        NRF_RADIO->TASKS_DISABLE=1;
        while(NRF_RADIO->STATE!=RADIO_STATE_STATE_Disabled){}
    }
    NRF_RADIO->EVENTS_DISABLED=0;
    NVIC_ClearPendingIRQ(RADIO_IRQn);
    busy=false;count=head=0;
    NVIC_EnableIRQ(RADIO_IRQn);
}

#ifdef TX_UNIVERSAL
// The configuration session owns HFCLK and NVMC. No radio or UI DMA is
// started until the next battery boot. Re-read the journal after each save.
static void configure_usb(void)
{
    static hb_keys_t keys;
    static telemetry_t telemetry;
    uint8_t battery=0;
    uint32_t measured=0,sampled=0;
    uint16_t sample_seq=0;
    bool sample_valid=false,have_sample=false,reload=true,valid=false;
    network_load();
    __enable_irq();
    while(universal_usb_present()){
        if(reload){
            board_safe_isolate();
            valid=universal_cfg_load();
            // NFC mux changes require a reset. Defer them to battery boot
            // so the initiating host can finish its full readback.
            if(!board_init())valid=false;
            NRF_RTC2->PRESCALER=0;
            NRF_RTC2->TASKS_START=1;
            keys=(hb_keys_t){0};
            measured=now_us()-5000000u;
            sampled=0;sample_seq=0;sample_valid=false;have_sample=false;battery=0;
            telemetry=(telemetry_t){0};
            telemetry.percent=TELEMETRY_PERCENT_INVALID;
            telemetry.age_ms=TELEMETRY_AGE_UNKNOWN;
        }
        uint32_t now=now_us(),stable=0;
        enum tx_mode mode=UNCERTAIN;
        bool usb_present=universal_usb_present();
        if(valid){
            stable=hb_sample_for(&keys,board_keys(),now,tx_board.debounce_ms*1000u);
            mode=board_sample_mode();
            if(now-measured>=5000000u){
                board_battery_sample_t sample;
                bool ok=board_battery_measure(&sample);
                sample_seq++;
                sampled=now;
                have_sample=true;
                sample_valid=ok;
                telemetry.seq=sample_seq;
                telemetry.raw_mv=telemetry.mv=0;
                telemetry.source=TELEMETRY_SOURCE_NONE;
                if(ok){
                    battery=sample.percent;
                    telemetry.raw_mv=sample.raw_mv;
                    telemetry.mv=sample.mv>0xffffu?0xffffu:(uint16_t)sample.mv;
                    telemetry.source=sample.source==BATTERY_SRC_INTERNAL_VDDH?
                        TELEMETRY_SOURCE_INTERNAL_VDDH:TELEMETRY_SOURCE_EXTERNAL_AIN;
                }
                measured=now;
            }
        }
        uint8_t caps=TELEMETRY_CAP_MV|TELEMETRY_CAP_AGE|TELEMETRY_CAP_USB|TELEMETRY_CAP_CONFIG_WRITE;
        if(valid)caps|=tx_board.battery==INTERNAL_VDDH?TELEMETRY_CAP_RAIL_SOURCE:TELEMETRY_CAP_CELL_SOURCE;
        telemetry.caps=caps;
        telemetry.usb_present=usb_present?1:0;
        uint32_t age=have_sample?(now-sampled)/1000u:TELEMETRY_AGE_UNKNOWN;
        telemetry.age_ms=age;
        telemetry.validity=0;
        telemetry.percent=TELEMETRY_PERCENT_INVALID;
        if(sample_valid){
            if(age<=TELEMETRY_FRESH_MS)telemetry.validity|=TELEMETRY_VALID_FRESH;
            telemetry.validity|=TELEMETRY_VALID_SAMPLE;
            // Internal VDDH/5 follows the USB supply rail when VBUS is present,
            // so it must never be reported or estimated as a battery cell.
            bool cell=telemetry.source==TELEMETRY_SOURCE_EXTERNAL_AIN ||
                (telemetry.source==TELEMETRY_SOURCE_INTERNAL_VDDH && !usb_present);
            if(cell){
                telemetry.validity|=TELEMETRY_VALID_CELL;
                if(telemetry.validity&TELEMETRY_VALID_FRESH){
                    telemetry.validity|=TELEMETRY_VALID_ESTIMATE;
                    telemetry.percent=battery;
                }
            }
        }
        universal_usb_snapshot(stable,mode,battery,&telemetry);
        universal_usb_service();
        reload=universal_cfg_take_apply_pending();
    }
    universal_usb_stop();
    board_safe_isolate();
    NVIC_SystemReset();
}
#endif

static void run(void)
{
#ifdef TX_UNIVERSAL
    universal_usb_init();
    board_safe_isolate();
    if(!universal_cfg_load()){
        NRF_CLOCK->LFCLKSRC=CLOCK_LFCLKSRC_SRC_RC;
        NRF_CLOCK->TASKS_LFCLKSTART=1;
        while(!(NRF_CLOCK->LFCLKSTAT&CLOCK_LFCLKSTAT_STATE_Msk)){}
        __enable_irq();
        while(!universal_usb_present())__WFE();
    }
    if(universal_usb_present())configure_usb();
#endif
    if(!board_init()){
#ifdef TX_UNIVERSAL
        board_safe_isolate();
        __enable_irq();
        while(!universal_usb_present())__WFE();
        configure_usb();
#endif
        for(;;)__WFE();
    }
    NRF_RTC2->PRESCALER = 0;
    NRF_RTC2->TASKS_CLEAR = 1;
    NRF_RTC2->TASKS_START = 1;
    NRF_RTC2->INTENSET = RTC_INTENSET_COMPARE0_Msk;
    network_load();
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

    hb_keys_t keys={0};
    selector_t selector={.stable=LOCKED,.candidate=UNCERTAIN};
    layer_state_t layer={.mode=LOCKED};
    uint32_t activity=0,sent=0,mode_time=0,measured=0,last_raw=0;
#ifdef TX_UNIVERSAL
    uint32_t deep_last_now=0,deep_activity=activity;
    uint64_t quiet_us=0;
#endif
    uint8_t battery=0;
    bool first=true,resumed=false,oled=true,rgb=true,pair_requested=false;
    bool selector_ready=tx_board.selector!=ANALOG_SELECTOR;
    snapshot_t prev={0};
    for(;;){
#ifdef TX_UNIVERSAL
        if(universal_usb_requested){
            cancel_game_burst();
            ui_sleep();
            configure_usb();
        }
#endif
        uint32_t now=now_us();
        unsigned switches=board_switches();
        if(tx_board.selector!=ANALOG_SELECTOR){
            selector.stable=board_sample_mode();
        }else if(first || resumed || now-mode_time>=MODE_PERIOD_US){
            if(resumed){
                // The analog switch could have moved while RTC sampling was off.
                // Confirm it before emitting a waking key in the old layer.
                enum tx_mode saved=selector.stable;
                selector.samples=0;
                for(unsigned i=0;i<3;i++){
                    if(i){uint32_t t=NRF_RTC2->COUNTER;while(((NRF_RTC2->COUNTER-t)&RTC_MASK)<4){}}
                    confirm_mode(&selector,board_sample_mode(),now);
                }
                if(selector.samples!=3)selector.stable=LOCKED;
                if(saved!=selector.stable)activity=now;
            }else confirm_mode(&selector,board_sample_mode(),now);
            if(selector.samples==3 || now>=FAULT_US)selector_ready=true;
            mode_time=now;
        }
        if(first || now-measured>=5000000u){board_battery(&battery);measured=now;}
        uint32_t raw=board_keys(),stable;
#ifdef TX_UNIVERSAL
        stable=hb_sample_for(&keys,raw,now,(uint32_t)tx_board.debounce_ms*1000u);
#else
        stable=hb_sample(&keys,raw,now);
#endif
        layer_output_t out=map_layer(&layer,&tx_board,selector.stable,raw,stable,keys.blocked);
        if(!selector_ready)out=(layer_output_t){0};
        if(out.changed){
            cancel_game_burst();
            pair_requested=false;
        }
        if(out.local&(1u<<OLED_TOGGLE))oled=!oled;
        if(out.local&(1u<<RGB_TOGGLE))rgb=!rgb;
        bool begin_pair=(out.local&(1u<<PAIR))!=0;
        if(begin_pair){
            cancel_game_burst();
            pair_requested=true;
        }
        if(pair_requested)out.buttons=0;
        snapshot_t item={out.buttons,HITBOX_FLAG_SOCD_MODE |
            (selector.stable==LOCKED?HITBOX_FLAG_TOURNAMENT_LOCK:0)};
        if(raw!=last_raw || out.changed)activity=now;
        last_raw=raw;
        if(first || resumed || out.changed || begin_pair || item.buttons!=prev.buttons || item.flags!=prev.flags){
            enqueue(item);prev=item;
        }
        first=resumed=false;
        if(pair_requested && !busy && !count && selector.stable==SPECIAL){
            pair_requested=false;
            if(tx_pair_allowed()){
                NVIC_DisableIRQ(RADIO_IRQn);
                NRF_RADIO->INTENCLR=RADIO_INTENCLR_DISABLED_Msk;
                pair_window(true);
                NRF_RADIO->EVENTS_DISABLED=0;
                NVIC_ClearPendingIRQ(RADIO_IRQn);
                NRF_RADIO->INTENSET=RADIO_INTENSET_DISABLED_Msk;
                NVIC_EnableIRQ(RADIO_IRQn);
                crystal=false;
                layer.suppressed|=board_keys();
                activity=now_us();resumed=true;continue;
            }
        }
        enum tx_power power;
#ifdef TX_UNIVERSAL
        if(activity!=deep_activity){deep_activity=activity;quiet_us=0;}
        else quiet_us+=(uint32_t)(now-deep_last_now);
        deep_last_now=now;
        uint64_t deep_after=tx_board.deep_sleep_min?
            (uint64_t)tx_board.deep_sleep_min*60000000u:UINT64_MAX;
        power=tx_power_state_elapsed(quiet_us,raw!=0,keys.blocked!=0,busy||count,deep_after);
#else
        power=tx_power_state(now,activity,raw!=0,keys.blocked!=0,busy || count);
#endif
        if(power==TX_DEEP){
            if(crystal){NRF_CLOCK->TASKS_HFCLKSTOP=1;crystal=false;}
            ui_sleep();
            deep_wait(switches);
            activity=now_us();
            measured=activity; // service the waking edge before the next ADC sample
            resumed=true;
            continue;
        }
        if (!busy && count) {
            item=queue[head];
            head=(head+1)%QUEUE_SIZE;
            --count;
            start_burst(item,battery);
            sent=now;
        } else if (!busy && now-sent >= HEARTBEAT_US) {
            item.flags |= HITBOX_FLAG_HEARTBEAT;
            start_burst(item,battery);
            sent=now;
        }
        ui_update(oled,rgb,selector.stable,battery);
        bool sleeping = power==TX_LIGHT;
        if (sleeping && !busy && crystal ) {
            NRF_CLOCK->TASKS_HFCLKSTOP = 1;
            crystal=false;
        }
        // Four LF ticks while active, at most one 40 ms heartbeat in System ON sleep.
        uint32_t until = now - sent >= HEARTBEAT_US ? 0 : HEARTBEAT_US - (now-sent);
        unsigned ticks = sleeping ? 2u + until*32768u/1000000u : 4u;
        // Keep selector confirmation and fault deadlines bounded in light sleep.
        if(tx_board.selector==ANALOG_SELECTOR && ticks>164)ticks=164;
        idle_until_input(raw,switches,ticks);
    }
}

extern uint32_t _estack, _sidata, _sdata, _edata, _sbss, _ebss;
void Reset_Handler(void);
static void fault(void) { NVIC_SystemReset(); }
#ifdef TX_UNIVERSAL
static void usb_irq(void){universal_usb_irq();}
static void power_clock_irq(void){universal_usb_power_irq();wake=true;__SEV();}
#endif
__attribute__((section(".isr_vector"),used))
static const uintptr_t vectors[64] = {
    [0]=(uintptr_t)&_estack, [1]=(uintptr_t)Reset_Handler,
    [2 ... 15]=(uintptr_t)fault,
    [16+RADIO_IRQn]=(uintptr_t)radio_irq, [16+GPIOTE_IRQn]=(uintptr_t)port_irq,
    [16+RTC2_IRQn]=(uintptr_t)rtc_irq
#ifdef TX_UNIVERSAL
    ,[16+USBD_IRQn]=(uintptr_t)usb_irq,[16+POWER_CLOCK_IRQn]=(uintptr_t)power_clock_irq
#endif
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
