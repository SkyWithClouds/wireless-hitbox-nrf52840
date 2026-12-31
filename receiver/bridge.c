#include "nrf52840.h"
#include "nrf52840_bitfields.h"
#include "protocol.h"
#include "sequence.h"
#include "config_channel.h"
#include <string.h>

enum { CS = 17, SCK = 20, MISO = 22, MOSI = 24, SOF = 11, IRQ_MASK = 1 };
enum {
    CFG_SPI_POLL_US = 1000u,
    CFG_BRIDGE_LOST_US = 300000u,
    CFG_BRIDGE_TURNAROUND_US = 80u,
    CFG_BRIDGE_TX_TIMEOUT_US = 500u,
};
#include "radio_config.h"
#include "pair_protocol.h"
static uint8_t radio_frame[12] __attribute__((aligned(4)));
static uint8_t radio_tx_frame[12] __attribute__((aligned(4)));
static uint8_t dma_frame[12] __attribute__((aligned(4)));
static uint8_t rx_frame[12] __attribute__((aligned(4)));
static uint8_t pending[12];
static bool waiting, advertised;
static rf_sequence_t sequence;
static cfg_bridge_t bridge;
static bool cfg_mode;
static uint32_t cfg_last_rf_us, cfg_next_poll_us;

static uint32_t micros(void)
{
    NRF_TIMER2->TASKS_CAPTURE[0] = 1;
    return NRF_TIMER2->CC[0];
}

static void init_bridge(void)
{
    /* ME6217 enable: input disconnected, no pull, never write this pin again. */
    NRF_P0->PIN_CNF[13] = GPIO_PIN_CNF_INPUT_Disconnect << GPIO_PIN_CNF_INPUT_Pos;
    NRF_P1->OUTCLR = IRQ_MASK;
    NRF_P1->DIRSET = IRQ_MASK;
    NRF_P0->PIN_CNF[CS] = GPIO_PIN_CNF_PULL_Pullup << GPIO_PIN_CNF_PULL_Pos;
    NRF_P0->PIN_CNF[SCK] = 0;
    NRF_P0->PIN_CNF[MOSI] = 0;
    NRF_P0->DIRSET = 1u << MISO;
    NRF_SPIS1->PSEL.CSN = CS;
    NRF_SPIS1->PSEL.SCK = SCK;
    NRF_SPIS1->PSEL.MISO = MISO;
    NRF_SPIS1->PSEL.MOSI = MOSI;
    NRF_SPIS1->CONFIG = 0; /* MSB first, CPOL=0, CPHA=0 */
    NRF_SPIS1->SHORTS = SPIS_SHORTS_END_ACQUIRE_Msk;
    NRF_SPIS1->ENABLE = SPIS_ENABLE_ENABLE_Enabled;
    NRF_SPIS1->TASKS_ACQUIRE = 1;

    NRF_TIMER2->BITMODE = TIMER_BITMODE_BITMODE_32Bit;
    NRF_TIMER2->PRESCALER = 4;
    NRF_TIMER2->TASKS_START = 1;
    NRF_P0->PIN_CNF[SOF] = 0;
    NRF_GPIOTE->CONFIG[0] = (GPIOTE_CONFIG_MODE_Event << GPIOTE_CONFIG_MODE_Pos) |
        (SOF << GPIOTE_CONFIG_PSEL_Pos) |
        (GPIOTE_CONFIG_POLARITY_LoToHi << GPIOTE_CONFIG_POLARITY_Pos);
    /* SOF hardware timestamp in CC[1], independent of polling and SPI traffic. */
    NRF_PPI->CH[0].EEP = (uintptr_t)&NRF_GPIOTE->EVENTS_IN[0];
    NRF_PPI->CH[0].TEP = (uintptr_t)&NRF_TIMER2->TASKS_CAPTURE[1];
    NRF_PPI->CHENSET = 1;
}

static void spis_prepare(void)
{
    NRF_SPIS1->TXD.PTR = (uintptr_t)dma_frame;
    NRF_SPIS1->TXD.MAXCNT = sizeof(dma_frame);
    NRF_SPIS1->RXD.PTR = (uintptr_t)rx_frame;
    NRF_SPIS1->RXD.MAXCNT = sizeof(rx_frame);
    __DMB();
    NRF_SPIS1->TASKS_RELEASE = 1;
    __DSB();
    advertised = true;
    NRF_P1->OUTSET = IRQ_MASK;
}

static void spis_reset_transfer(void)
{
    NRF_P1->OUTCLR = IRQ_MASK;
    advertised = false;
    waiting = false;
    NRF_SPIS1->ENABLE = SPIS_ENABLE_ENABLE_Disabled;
    NRF_SPIS1->EVENTS_END = 0;
    NRF_SPIS1->ENABLE = SPIS_ENABLE_ENABLE_Enabled;
    NRF_SPIS1->TASKS_ACQUIRE = 1;
}

static void service_spi(void)
{
    if (NRF_SPIS1->EVENTS_END) {
        NRF_SPIS1->EVENTS_END = 0;
        NRF_P1->OUTCLR = IRQ_MASK;
        __DMB();
        uint32_t rx_amount = NRF_SPIS1->RXD.AMOUNT;
        uint32_t tx_amount = NRF_SPIS1->TXD.AMOUNT;
        if (cfg_mode) {
            advertised = false;
            if (rx_amount == sizeof(rx_frame))
                cfg_bridge_on_spi_frame(&bridge, rx_frame);
            cfg_next_poll_us = micros() + CFG_SPI_POLL_US;
        } else {
            if (tx_amount != sizeof(dma_frame) && !waiting) {
                memcpy(pending, dma_frame, sizeof(pending));
                waiting = true;
            }
            advertised = false;
        }
    }
    if (NRF_SPIS1->SEMSTAT != SPIS_SEMSTAT_SEMSTAT_CPU || advertised) return;
    uint32_t now = micros();
    if (cfg_mode) {
        if ((int32_t)(now - cfg_next_poll_us) < 0) return;
        cfg_bridge_next_spi_frame(&bridge, dma_frame);
        spis_prepare();
    } else {
        if (!waiting) return;
        memcpy(dma_frame, pending, sizeof(pending));
        waiting = false;
        spis_prepare();
    }
}

static void radio_arm_rx(uint8_t frequency)
{
    NRF_RADIO->PACKETPTR = (uintptr_t)radio_frame;
    NRF_RADIO->FREQUENCY = frequency;
    NRF_RADIO->EVENTS_END = 0;
    NRF_RADIO->EVENTS_DISABLED = 0;
    __DMB();
    NRF_RADIO->TASKS_RXEN = 1;
}

static void enter_config(uint32_t now)
{
    cfg_mode = true;
    cfg_bridge_reset(&bridge);
    cfg_last_rf_us = now;
    cfg_next_poll_us = micros();
    spis_reset_transfer();
    sequence = (rf_sequence_t){0};
    NRF_RADIO->FREQUENCY = game_network.channel[0];
    NRF_RADIO->PACKETPTR = (uintptr_t)radio_frame;
    NRF_RADIO->TXADDRESS = 0;
}

static void leave_config_session(void)
{
    if (NRF_RADIO->STATE != RADIO_STATE_STATE_Disabled) {
        NRF_RADIO->TASKS_DISABLE = 1;
        uint32_t wait = micros();
        while (NRF_RADIO->STATE != RADIO_STATE_STATE_Disabled && micros() - wait < 200u) {}
    }
    cfg_mode = false;
    cfg_bridge_reset(&bridge);
    spis_reset_transfer();
    sequence = (rf_sequence_t){0};
    NRF_RADIO->EVENTS_END = 0;
    NRF_RADIO->EVENTS_DISABLED = 0;
}

/* Send one 0xC1 request fragment after a received TX beacon/response, then
 * immediately return to RX on the locked frequency. */
static void send_config_request(const uint8_t frame[12])
{
    uint32_t start = micros();
    while (micros() - start < CFG_BRIDGE_TURNAROUND_US) service_spi();
    memcpy(radio_tx_frame, frame, sizeof(radio_tx_frame));
    NRF_RADIO->PACKETPTR = (uintptr_t)radio_tx_frame;
    NRF_RADIO->FREQUENCY = game_network.channel[0];
    NRF_RADIO->TXADDRESS = 0;
    NRF_RADIO->EVENTS_END = 0;
    NRF_RADIO->EVENTS_DISABLED = 0;
    __DMB();
    NRF_RADIO->TASKS_TXEN = 1;
    uint32_t t = micros();
    while (!NRF_RADIO->EVENTS_DISABLED &&
           micros() - t < CFG_BRIDGE_TX_TIMEOUT_US) service_spi();
    if (NRF_RADIO->STATE != RADIO_STATE_STATE_Disabled) {
        NRF_RADIO->EVENTS_DISABLED = 0;
        NRF_RADIO->TASKS_DISABLE = 1;
        uint32_t d = micros();
        while (NRF_RADIO->STATE != RADIO_STATE_STATE_Disabled &&
               micros() - d < 200u) service_spi();
    }
    NRF_RADIO->EVENTS_END = 0;
    NRF_RADIO->EVENTS_DISABLED = 0;
    NRF_RADIO->PACKETPTR = (uintptr_t)radio_frame;
    NRF_RADIO->TASKS_RXEN = 1;
}

static void service_config_radio(uint32_t now)
{
    if (now - cfg_last_rf_us >= CFG_BRIDGE_LOST_US) {
        leave_config_session();
        return;
    }
    if (!NRF_RADIO->EVENTS_END) return;
    NRF_RADIO->EVENTS_END = 0;
    bool crc_ok = NRF_RADIO->CRCSTATUS != 0;
    bool send_request = false;
    if (crc_ok) {
        cfg_fragment_t fragment;
        cfg_frame_kind_t kind = cfg_frame_parse(radio_frame, &fragment);
        if (kind == CFG_FRAME_POLL || kind == CFG_FRAME_RESPONSE) {
            cfg_last_rf_us = now;
            send_request = cfg_bridge_on_rf_frame(&bridge, radio_frame);
        }
    }
    uint32_t d = micros();
    while (NRF_RADIO->STATE != RADIO_STATE_STATE_Disabled &&
           micros() - d < 200u) service_spi();
    NRF_RADIO->EVENTS_DISABLED = 0;
    if (send_request) {
        uint8_t frame[12];
        if (cfg_bridge_next_rf_request(&bridge, frame)) {
            send_config_request(frame);
            return;
        }
    }
    NRF_RADIO->PACKETPTR = (uintptr_t)radio_frame;
    NRF_RADIO->EVENTS_END = 0;
    NRF_RADIO->TASKS_RXEN = 1;
}

static void receive(uint32_t now)
{
    if (!NRF_RADIO->CRCSTATUS) return;
    cfg_fragment_t fragment;
    cfg_frame_kind_t kind = cfg_frame_parse(radio_frame, &fragment);
    if (kind == CFG_FRAME_POLL || kind == CFG_FRAME_RESPONSE) {
        enter_config(now);
        return;
    }
    hitbox_packet_t packet;
    if (!hitbox_packet_decode(&packet, radio_frame)) return;
    if (!accept_sequence(&sequence, packet.seq_id, now)) return;
    memcpy(pending, radio_frame, sizeof(pending));
    waiting = true;
    service_spi();
}

static void run(void)
{
    init_bridge();
    NRF_CLOCK->EVENTS_HFCLKSTARTED = 0;
    NRF_CLOCK->TASKS_HFCLKSTART = 1;
    while (!(NRF_CLOCK->HFCLKSTAT & CLOCK_HFCLKSTAT_SRC_Msk)) {}
    network_load();
    configure_radio();
    NRF_RADIO->BASE0 = game_network.base;
    NRF_RADIO->PREFIX0 = game_network.prefix;
    NRF_RADIO->TXADDRESS = 0;
    NRF_RADIO->RXADDRESSES = 1;
    NRF_RADIO->PACKETPTR = (uintptr_t)radio_frame;
    unsigned channel = 0;
    uint32_t started = micros();
    NRF_RADIO->FREQUENCY = game_network.channel[channel];
    NRF_RADIO->EVENTS_END = 0;
    NRF_RADIO->EVENTS_DISABLED = 0;
    NRF_RADIO->TASKS_RXEN = 1;
    bool pulse_handled = false;
    for (;;) {
        service_spi();
        uint32_t now = micros();
        // A 20 ms high command on SYNC_SOF is distinct from a USB microframe pulse.
        bool high = (NRF_P0->IN & (1u << SOF)) != 0;
        if (!high) pulse_handled = false;
        if (!pulse_handled && pairing_strobe(high, now, NRF_TIMER2->CC[1])) {
            pulse_handled = true;
            if (cfg_mode) leave_config_session();
            pair_window(false);
            sequence = (rf_sequence_t){0};
            channel = 0;
            started = micros();
            NRF_RADIO->BASE0 = game_network.base;
            NRF_RADIO->PREFIX0 = game_network.prefix;
            NRF_RADIO->TXADDRESS = 0;
            NRF_RADIO->RXADDRESSES = 1;
            radio_arm_rx(game_network.channel[0]);
            continue;
        }
        if (cfg_mode) {
            service_config_radio(now);
            if (cfg_mode) continue;
            channel = 0;
            started = micros();
            radio_arm_rx(game_network.channel[0]);
            continue;
        }
        bool hop = now - started >= RF_DWELL_US;
        /* Prefer switching just after SOF, but free-run if J1 is absent. */
        if (hop && now - started < RF_DWELL_US + RF_SOF_EXTENSION_US &&
            now - NRF_TIMER2->CC[1] < 125 && now - NRF_TIMER2->CC[1] > 16)
            hop = false;
        if (!NRF_RADIO->EVENTS_DISABLED && !hop) continue;
        if (!NRF_RADIO->EVENTS_DISABLED) {
            NRF_RADIO->TASKS_DISABLE = 1;
            while (!NRF_RADIO->EVENTS_DISABLED) service_spi();
        }
        if (NRF_RADIO->EVENTS_END) receive(now);
        NRF_RADIO->EVENTS_END = 0;
        NRF_RADIO->EVENTS_DISABLED = 0;
        if (cfg_mode) {
            radio_arm_rx(game_network.channel[0]);
            continue;
        }
        if (hop) {
            channel = (channel + 1) % RF_CHANNELS;
            NRF_RADIO->FREQUENCY = game_network.channel[channel];
            started = now;
        }
        NRF_RADIO->TASKS_RXEN = 1;
    }
}

extern uint32_t _estack, _sidata, _sdata, _edata, _sbss, _ebss;
void Reset_Handler(void);
static void fault(void) { NVIC_SystemReset(); }
__attribute__((section(".isr_vector"), used))
static const uintptr_t vectors[64] = {
    [0] = (uintptr_t)&_estack, [1] = (uintptr_t)Reset_Handler,
    [2 ... 63] = (uintptr_t)fault
};
void Reset_Handler(void)
{
    __disable_irq(); /* All RX events are polled or captured by PPI. */
    SysTick->CTRL = 0;
    SCB->VTOR = (uintptr_t)vectors;
    const uint32_t *src = &_sidata;
    for (uint32_t *dst = &_sdata; dst < &_edata;) *dst++ = *src++;
    for (uint32_t *dst = &_sbss; dst < &_ebss;) *dst++ = 0;
    run();
}
