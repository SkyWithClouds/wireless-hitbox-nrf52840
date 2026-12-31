#include "input.h"
#include "power.h"
#include "network.h"
#include "radio_config.h"
#include "tx_io.h"
#include "protocol.h"
#ifdef TX_UNIVERSAL
#include "config_channel.h"
#include <string.h>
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
    static layer_state_t layer;
    static selector_t selector;
    uint8_t battery=0;
    uint32_t sampled=0,mode_time=0;
    uint16_t sample_seq=0;
    bool sample_valid=false,have_sample=false,reload=true,valid=false;
    bool selector_ready=false,mode_started=false,was_active=false,was_probing=false;
    network_load();
    __enable_irq();
    while(universal_usb_present()){
        // USB startup and control transfers run before any ADC, key scan,
        // telemetry or layer work so none of them can delay first enumeration.
        universal_usb_service();
        bool active=universal_usb_active();
        bool probing=universal_usb_probing();
        if(reload){
            board_safe_isolate();
            valid=universal_cfg_load();
            universal_usb_select_mode(valid && tx_board.xinput);
            // NFC mux changes require a reset. Defer them to battery boot
            // so the initiating host can finish its full readback.
            if(!board_init())valid=false;
            NRF_RTC2->PRESCALER=0;
            NRF_RTC2->TASKS_START=1;
            keys=(hb_keys_t){0};
            layer=(layer_state_t){.mode=LOCKED};
            selector=(selector_t){.stable=LOCKED,.candidate=UNCERTAIN};
            selector_ready=tx_board.selector!=ANALOG_SELECTOR;
            mode_started=false;
            sampled=0;sample_seq=0;sample_valid=false;have_sample=false;battery=0;
            telemetry=(telemetry_t){0};
            telemetry.percent=TELEMETRY_PERCENT_INVALID;
            telemetry.age_ms=TELEMETRY_AGE_UNKNOWN;
            universal_usb_gamepad_neutral();
            reload=false;
        }
        if(!active || probing){
            // Suspend/disconnect, probe, unconfigured or reload: no game input.
            layer.mode=UNCERTAIN;
            selector_ready=tx_board.selector!=ANALOG_SELECTOR;
            mode_started=false;
            if(tx_board.selector==ANALOG_SELECTOR)selector_ready=false;
            if(was_active || was_probing)universal_usb_gamepad_neutral();
        }else if(!was_active || was_probing){
            // Becoming active (enumeration/resume/probe end) requires a fresh
            // sample and suppresses keys already held across the transition.
            keys=(hb_keys_t){0};
            layer=(layer_state_t){.mode=UNCERTAIN};
            selector=(selector_t){.stable=LOCKED,.candidate=UNCERTAIN};
            selector_ready=tx_board.selector!=ANALOG_SELECTOR;
            mode_started=false;
            universal_usb_gamepad_neutral();
        }
        uint32_t now=now_us(),raw=0,stable=0,mapped=0;
        enum tx_mode mode=UNCERTAIN;
        if(valid){
            raw=board_keys();
            stable=hb_sample_for(&keys,raw,now,(uint32_t)tx_board.debounce_ms*1000u);
            if(tx_board.selector!=ANALOG_SELECTOR){
                mode=board_sample_mode();
            }else if(active && !probing){
                // Analog selector is sampled only after USB is active, with
                // the same confirmation/Fault timing used by the game loop.
                if(!mode_started || now-mode_time>=MODE_PERIOD_US){
                    confirm_mode(&selector,board_sample_mode(),now);
                    if(selector.samples==3 || now>=FAULT_US)selector_ready=true;
                    mode_time=now;
                    mode_started=true;
                }
                mode=selector.stable;
            }else{
                mode=selector.stable;
            }
            if(active && !probing){
                layer_output_t out=map_layer(&layer,&tx_board,mode,raw,stable,keys.blocked);
                if(selector_ready)mapped=out.buttons;
            }else{
                layer.mode=UNCERTAIN;
            }
        }
        // Telemetry is never sampled before USB first enumerates. Sampling is
        // bounded in adc_mv() and failure only clears the sample fields.
        if(wired_telemetry_should_sample(active && valid && !probing,valid,
                                         have_sample,now,sampled)){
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
        }
        uint32_t age=have_sample?(now-sampled)/1000u:TELEMETRY_AGE_UNKNOWN;
        wired_telemetry_finalize(&telemetry,battery,valid,
                                 tx_board.battery==INTERNAL_VDDH,universal_usb_present(),
                                 sample_valid,have_sample,age);
        uint8_t report[WIRED_GAMEPAD_REPORT_LEN];
        bool game_enabled=valid && active && !probing && selector_ready;
        if(game_enabled)wired_gamepad_report(mapped,mode==LOCKED,report);
        else wired_gamepad_report(0,false,report);
        universal_usb_snapshot(stable,mode,battery,&telemetry);
        universal_usb_gamepad_set(report);
        universal_usb_service();
        reload=universal_cfg_take_apply_pending();
        was_active=active;
        was_probing=probing;
    }
    universal_usb_stop();
    board_safe_isolate();
    NVIC_SystemReset();
}
#endif

#ifdef TX_UNIVERSAL
// Wireless configuration (beta): NORMAL + physical Up/Left/Right alone for
// 3 seconds pauses the game and runs the close-range, unencrypted config link.
// The window ends after 60 s without a new command or immediately on USB.
// Committed configuration stays readable during the window and is applied by
// the restart on exit (or by configure_usb when VBUS takes over).
enum {
    CFG_CHORD_MASK = (1u << 0) | (1u << 2) | (1u << 3),
    CFG_HOLD_US = 3000000u,
    CFG_CMD_TIMEOUT_US = 60000000u,
    CFG_TX_CYCLE_US = 1000u,
    CFG_TX_RX_WINDOW_US = 600u,
    CFG_RADIO_TIMEOUT_US = 600u,
    CFG_BATT_PERIOD_US = 5000000u,
};
static uint8_t cfg_radio_tx[SPI_FRAME_SIZE] __attribute__((aligned(4)));
static uint8_t cfg_radio_rx[SPI_FRAME_SIZE] __attribute__((aligned(4)));
static cfg_tx_session_t cfg_session;
static monitor_t cfg_live;
static uint8_t cfg_request[CFG_MESSAGE_SIZE];
static uint8_t cfg_response[CFG_MESSAGE_SIZE];
static bool cfg_have_sample, cfg_sample_valid;
static uint16_t cfg_sample_seq;
static uint32_t cfg_sampled_us;
static uint8_t cfg_battery_pct;

static void cfg_timer_init(void)
{
    NRF_TIMER1->TASKS_STOP = 1;
    NRF_TIMER1->MODE = TIMER_MODE_MODE_Timer;
    NRF_TIMER1->PRESCALER = 4;
    NRF_TIMER1->BITMODE = TIMER_BITMODE_BITMODE_32Bit;
    NRF_TIMER1->TASKS_CLEAR = 1;
    NRF_TIMER1->TASKS_START = 1;
}
static uint32_t cfg_micros(void)
{
    NRF_TIMER1->TASKS_CAPTURE[0] = 1;
    return NRF_TIMER1->CC[0];
}
static void cfg_radio_stop(void)
{
    if (NRF_RADIO->STATE != RADIO_STATE_STATE_Disabled) {
        NRF_RADIO->EVENTS_DISABLED = 0;
        NRF_RADIO->TASKS_DISABLE = 1;
        uint32_t start = cfg_micros();
        while (NRF_RADIO->STATE != RADIO_STATE_STATE_Disabled &&
               cfg_micros() - start < 200u) {}
    }
    NRF_RADIO->EVENTS_END = 0;
    NRF_RADIO->EVENTS_DISABLED = 0;
}
static bool cfg_radio_exchange(const uint8_t tx[SPI_FRAME_SIZE],
                               uint8_t rx[SPI_FRAME_SIZE])
{
    cfg_radio_stop();
    memcpy(cfg_radio_tx, tx, SPI_FRAME_SIZE);
    NRF_RADIO->PACKETPTR = (uintptr_t)cfg_radio_tx;
    NRF_RADIO->FREQUENCY = game_network.channel[0];
    NRF_RADIO->TXADDRESS = 0;
    NRF_RADIO->EVENTS_END = 0;
    NRF_RADIO->EVENTS_DISABLED = 0;
    __DMB();
    NRF_RADIO->TASKS_TXEN = 1;
    uint32_t start = cfg_micros();
    while (!NRF_RADIO->EVENTS_DISABLED &&
           cfg_micros() - start < CFG_RADIO_TIMEOUT_US) {}
    bool sent = NRF_RADIO->EVENTS_END != 0;
    cfg_radio_stop();
    if (!sent) return false;
    NRF_RADIO->PACKETPTR = (uintptr_t)cfg_radio_rx;
    NRF_RADIO->EVENTS_END = 0;
    NRF_RADIO->EVENTS_DISABLED = 0;
    __DMB();
    NRF_RADIO->TASKS_RXEN = 1;
    bool got = false;
    start = cfg_micros();
    while (cfg_micros() - start < CFG_TX_RX_WINDOW_US) {
        if (NRF_RADIO->EVENTS_END) {
            if (NRF_RADIO->CRCSTATUS) {
                __DMB();
                memcpy(rx, cfg_radio_rx, SPI_FRAME_SIZE);
                got = true;
            }
            break;
        }
        if (universal_usb_requested || universal_usb_present()) break;
    }
    cfg_radio_stop();
    return got;
}
static void cfg_monitor_sample(uint32_t now)
{
    board_battery_sample_t sample;
    cfg_sample_seq++;
    cfg_sampled_us = now;
    cfg_have_sample = true;
    cfg_sample_valid = board_battery_measure(&sample);
    cfg_live.telemetry.seq = cfg_sample_seq;
    cfg_live.telemetry.raw_mv = 0;
    cfg_live.telemetry.mv = 0;
    cfg_live.telemetry.source = TELEMETRY_SOURCE_NONE;
    if (cfg_sample_valid) {
        cfg_battery_pct = sample.percent;
        cfg_live.telemetry.raw_mv = sample.raw_mv;
        cfg_live.telemetry.mv = sample.mv > 0xffffu ? 0xffffu : (uint16_t)sample.mv;
        cfg_live.telemetry.source = sample.source == BATTERY_SRC_INTERNAL_VDDH
            ? TELEMETRY_SOURCE_INTERNAL_VDDH : TELEMETRY_SOURCE_EXTERNAL_AIN;
    }
}
static void cfg_monitor_refresh(uint32_t now)
{
    cfg_live.keys = board_keys();
    cfg_live.p0 = NRF_P0->IN;
    cfg_live.p1 = (uint16_t)NRF_P1->IN;
    cfg_live.selector = (uint8_t)NORMAL;
    cfg_live.battery = cfg_battery_pct;
    uint32_t age = cfg_have_sample ? (now - cfg_sampled_us) / 1000u
                                   : TELEMETRY_AGE_UNKNOWN;
    wired_telemetry_finalize(&cfg_live.telemetry, cfg_battery_pct, true,
                             tx_board.battery == INTERNAL_VDDH, false,
                             cfg_sample_valid, cfg_have_sample, age);
}
static bool cfg_window_run(void)
{
    cfg_timer_init();
    NVIC_DisableIRQ(RADIO_IRQn);
    NRF_RADIO->INTENCLR = RADIO_INTENCLR_DISABLED_Msk;
    NVIC_ClearPendingIRQ(RADIO_IRQn);
    if (!crystal) {
        NRF_CLOCK->TASKS_HFCLKSTART = 1;
        while (!(NRF_CLOCK->HFCLKSTAT & CLOCK_HFCLKSTAT_SRC_Msk)) {}
        crystal = true;
    }
    configure_radio();
    NRF_RADIO->BASE0 = game_network.base;
    NRF_RADIO->PREFIX0 = game_network.prefix;
    NRF_RADIO->TXADDRESS = 0;
    NRF_RADIO->RXADDRESSES = 1;
    cfg_tx_reset(&cfg_session);
    memset(&cfg_live, 0, sizeof(cfg_live));
    for (unsigned i = 0; i < 2; ++i) {
        unsigned pin = NRF_UICR->PSELRESET[i];
        if (pin < GPIO_COUNT) cfg_live.reset |= UINT64_C(1) << pin;
    }
    cfg_live.selector = (uint8_t)NORMAL;
    cfg_have_sample = false;
    cfg_sample_valid = false;
    cfg_sample_seq = 0;
    cfg_sampled_us = 0;
    cfg_battery_pct = 0;
    cfg_monitor_sample(cfg_micros());
    cfg_monitor_refresh(cfg_micros());
    uint32_t now = cfg_micros();
    uint32_t next_cycle = now;
    uint32_t last_command = now, checked_mode = now;
    bool usb = false;
    for (;;) {
        if (universal_usb_requested || universal_usb_present()) {
            usb = true;
            break;
        }
        now = cfg_micros();
        if (now - last_command >= CFG_CMD_TIMEOUT_US) break;
        if (now - checked_mode >= MODE_PERIOD_US) {
            checked_mode = now;
            if (board_sample_mode() != NORMAL) break;
        }
        if (now - cfg_sampled_us >= CFG_BATT_PERIOD_US)
            cfg_monitor_sample(now);
        if ((int32_t)(now - next_cycle) >= 0) {
            uint32_t cycle_start = now;
            uint8_t frame[SPI_FRAME_SIZE], rx_frame[SPI_FRAME_SIZE];
            cfg_tx_next_frame(&cfg_session, frame);
            if (cfg_radio_exchange(frame, rx_frame)) {
                uint8_t tid = 0;
                if (cfg_tx_accept_request(&cfg_session, rx_frame,
                                          cfg_request, &tid)) {
                    cfg_monitor_refresh(cfg_micros());
                    if (cfg_command_allowed(cfg_request[0])) {
                        hid_request(cfg_request, CFG_MESSAGE_SIZE, &cfg_live);
                        memcpy(cfg_response, response, CFG_MESSAGE_SIZE);
                    } else {
                        cfg_reject_response(cfg_request, cfg_response);
                    }
                    cfg_tx_respond(&cfg_session, tid, cfg_request, cfg_response);
                    last_command = cfg_micros();
                }
            }
            uint32_t after = cfg_micros();
            next_cycle = cycle_start + CFG_TX_CYCLE_US;
            if ((int32_t)(after - next_cycle) >= 0) next_cycle = after + 200u;
        }
    }
    cfg_radio_stop();
    NRF_TIMER1->TASKS_STOP = 1;
    return usb;
}
#endif

static void run(void)
{
#ifdef TX_UNIVERSAL
    universal_usb_init();
    board_safe_isolate();
    // VBUS already present: service USB before loading configuration or
    // waiting for LFCLK. USB enumeration cannot depend on a valid profile or
    // on a wireless clock source that may be unavailable on this board.
    if(universal_usb_present())configure_usb();
    if(!universal_cfg_load()){
        NRF_CLOCK->LFCLKSRC=CLOCK_LFCLKSRC_SRC_RC;
        NRF_CLOCK->TASKS_LFCLKSTART=1;
        // Keep USB reachable if VBUS arrives while LFCLK is still starting.
        while(!(NRF_CLOCK->LFCLKSTAT&CLOCK_LFCLKSTAT_STATE_Msk) &&
              !universal_usb_present()){}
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
#ifdef TX_UNIVERSAL
    uint32_t chord_since=0;
    bool chord_held=false;
#endif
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
#ifdef TX_UNIVERSAL
        bool chord_now = selector.stable==NORMAL && raw==CFG_CHORD_MASK &&
            stable==CFG_CHORD_MASK && !universal_usb_requested && !universal_usb_present();
        if(chord_now){
            if(!chord_held){chord_held=true;chord_since=now;}
            else if(now-chord_since>=CFG_HOLD_US){
                chord_held=false;
                cancel_game_burst();
                pair_requested=false;
                layer.suppressed|=board_keys();
                ui_sleep();
                bool usb=cfg_window_run();
                if(usb){
                    universal_usb_requested=true;
                    continue;
                }
                NVIC_SystemReset();
            }
        }else chord_held=false;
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
