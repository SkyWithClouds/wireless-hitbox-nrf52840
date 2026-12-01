#include "nrf52840.h"
#include "nrf52840_bitfields.h"
#include "protocol.h"
#include <string.h>

enum { CS = 17, SCK = 20, MISO = 22, MOSI = 24, SOF = 11, IRQ_MASK = 1 };
static const uint8_t frequencies[] = { 3, 41, 79 };
static uint8_t radio_frame[12] __attribute__((aligned(4)));
static uint8_t dma_frame[12] __attribute__((aligned(4)));
static uint8_t pending[12];
static bool waiting, advertised, have_sequence;
static uint8_t previous;
static uint32_t last_valid;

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

static void service_spi(void)
{
    if (NRF_SPIS1->EVENTS_END) {
        NRF_SPIS1->EVENTS_END = 0;
        NRF_P1->OUTCLR = IRQ_MASK;
        if (NRF_SPIS1->TXD.AMOUNT != sizeof(dma_frame) && !waiting) {
            memcpy(pending, dma_frame, sizeof(pending));
            waiting = true;
        }
        advertised = false;
    }
    if (!waiting || advertised || NRF_SPIS1->SEMSTAT != SPIS_SEMSTAT_SEMSTAT_CPU) return;
    memcpy(dma_frame, pending, sizeof(pending));
    waiting = false;
    NRF_SPIS1->TXD.PTR = (uintptr_t)dma_frame;
    NRF_SPIS1->TXD.MAXCNT = sizeof(dma_frame);
    __DMB();
    NRF_SPIS1->TASKS_RELEASE = 1;
    __DSB();
    advertised = true;
    NRF_P1->OUTSET = IRQ_MASK;
}

static void receive(uint32_t now)
{
    hitbox_packet_t packet;
    if (!NRF_RADIO->CRCSTATUS || !hitbox_packet_decode(&packet, radio_frame)) return;
    uint8_t delta = packet.seq_id - previous;
    if (have_sequence && now-last_valid < 100000 && (delta == 0 || delta >= 128)) return;
    last_valid = now;
    previous = packet.seq_id;
    have_sequence = true;
    memcpy(pending, radio_frame, sizeof(pending));
    waiting = true;
    service_spi();
}

static void run(void)
{
    init_bridge();
    NRF_CLOCK->EVENTS_HFCLKSTARTED = 0;
    NRF_CLOCK->TASKS_HFCLKSTART = 1;
    while (!NRF_CLOCK->EVENTS_HFCLKSTARTED) {}
    NRF_RADIO->POWER = 1;
    NRF_RADIO->MODE = RADIO_MODE_MODE_Nrf_2Mbit;
    NRF_RADIO->MODECNF0 = RADIO_MODECNF0_RU_Fast << RADIO_MODECNF0_RU_Pos;
    NRF_RADIO->PCNF0 = RADIO_PCNF0_PLEN_16bit << RADIO_PCNF0_PLEN_Pos;
    NRF_RADIO->PCNF1 = 12 | (12 << RADIO_PCNF1_STATLEN_Pos) | (4 << RADIO_PCNF1_BALEN_Pos);
    NRF_RADIO->BASE0 = 0x42485832;
    NRF_RADIO->PREFIX0 = 0xc7;
    NRF_RADIO->RXADDRESSES = 1;
    NRF_RADIO->CRCCNF = 2;
    NRF_RADIO->CRCPOLY = 0x11021;
    NRF_RADIO->CRCINIT = 0xffff;
    NRF_RADIO->SHORTS = RADIO_SHORTS_READY_START_Msk | RADIO_SHORTS_END_DISABLE_Msk;
    NRF_RADIO->PACKETPTR = (uintptr_t)radio_frame;
    unsigned channel = 0;
    uint32_t started = micros();
    NRF_RADIO->FREQUENCY = frequencies[channel];
    NRF_RADIO->TASKS_RXEN = 1;
    for (;;) {
        service_spi();
        uint32_t now = micros();
        bool hop = now-started >= 750;
        /* Prefer switching just after SOF, but free-run if J1 is absent. */
        if (hop && now-started < 875 && now-NRF_TIMER2->CC[1] < 125 &&
            now-NRF_TIMER2->CC[1] > 16) hop = false;
        if (!NRF_RADIO->EVENTS_DISABLED && !hop) continue;
        if (!NRF_RADIO->EVENTS_DISABLED) {
            NRF_RADIO->TASKS_DISABLE = 1;
            while (!NRF_RADIO->EVENTS_DISABLED) service_spi();
        }
        if (NRF_RADIO->EVENTS_END) receive(now);
        NRF_RADIO->EVENTS_END = 0;
        NRF_RADIO->EVENTS_DISABLED = 0;
        if (hop) {
            channel = (channel + 1) % sizeof(frequencies);
            NRF_RADIO->FREQUENCY = frequencies[channel];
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
