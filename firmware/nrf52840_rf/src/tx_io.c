#include "tx_io.h"
#include "board.h"
#include "battery.h"
#include "nrf52840.h"
#include "nrf52840_bitfields.h"

static NRF_GPIO_Type *port(unsigned pin) { return pin < 32 ? NRF_P0 : NRF_P1; }
static bool configured;
static bool expired(uint32_t start)
{
    return ((NRF_RTC2->COUNTER - start) & 0xffffff) >= 24; // 732 us
}

void board_init(void)
{
    NRF_P0->PIN_CNF[13] = GPIO_PIN_CNF_INPUT_Disconnect << GPIO_PIN_CNF_INPUT_Pos;
    if (NRF_UICR->NFCPINS & UICR_NFCPINS_PROTECT_Msk) {
        NRF_NVMC->CONFIG = NVMC_CONFIG_WEN_Wen;
        while (!NRF_NVMC->READY) {}
        NRF_UICR->NFCPINS &= ~UICR_NFCPINS_PROTECT_Msk;
        while (!NRF_NVMC->READY) {}
        NRF_NVMC->CONFIG = NVMC_CONFIG_WEN_Ren;
        NVIC_SystemReset();
    }
    for (unsigned i=0; i<18; ++i)
        port(key_pin[i])->PIN_CNF[key_pin[i] % 32] = 0;
    NRF_P0->PIN_CNF[INT_AIN_PIN] = 0;
    NRF_P0->PIN_CNF[SDA_PIN] = GPIO_PIN_CNF_DRIVE_S0D1 << GPIO_PIN_CNF_DRIVE_Pos;
    NRF_P0->PIN_CNF[SCL_PIN] = GPIO_PIN_CNF_DRIVE_S0D1 << GPIO_PIN_CNF_DRIVE_Pos;
    NRF_TWIM0->PSEL.SDA = SDA_PIN;
    NRF_TWIM0->PSEL.SCL = SCL_PIN;
    NRF_TWIM0->FREQUENCY = TWIM_FREQUENCY_FREQUENCY_K400;
    NRF_TWIM0->ADDRESS = TCA_ADDR;
}

uint32_t board_keys(void)
{
    uint32_t levels[2] = {NRF_P0->IN, NRF_P1->IN}, keys = 0;
    for (unsigned i=0; i<18; ++i)
        if (!(levels[key_pin[i] / 32] & (1u << (key_pin[i] % 32)))) keys |= 1u << i;
    return keys;
}

bool interrupt_low(void) { return !(NRF_P0->IN & (1u << INT_AIN_PIN)); }

void board_arm_wakeup(uint32_t raw, bool expander_irq)
{
    for (unsigned i=0; i<18; ++i) {
        unsigned sense = (raw & (1u<<i)) ? GPIO_PIN_CNF_SENSE_High : GPIO_PIN_CNF_SENSE_Low;
        port(key_pin[i])->PIN_CNF[key_pin[i] % 32] = sense << GPIO_PIN_CNF_SENSE_Pos;
    }
    NRF_P0->PIN_CNF[INT_AIN_PIN] = expander_irq ?
        GPIO_PIN_CNF_SENSE_Low << GPIO_PIN_CNF_SENSE_Pos : 0;
}

static bool transfer(uint8_t reg, uint8_t *value, bool read)
{
    uint8_t tx[2] = {reg, *value};
    NRF_TWIM0->ENABLE = TWIM_ENABLE_ENABLE_Enabled;
    NRF_TWIM0->TXD.PTR = (uintptr_t)tx;
    NRF_TWIM0->TXD.MAXCNT = read ? 1 : 2;
    NRF_TWIM0->RXD.PTR = (uintptr_t)value;
    NRF_TWIM0->RXD.MAXCNT = 1;
    NRF_TWIM0->ERRORSRC = NRF_TWIM0->ERRORSRC;
    NRF_TWIM0->EVENTS_ERROR = NRF_TWIM0->EVENTS_STOPPED = 0;
    NRF_TWIM0->SHORTS = read ? TWIM_SHORTS_LASTTX_STARTRX_Msk | TWIM_SHORTS_LASTRX_STOP_Msk :
                                TWIM_SHORTS_LASTTX_STOP_Msk;
    __DMB();
    NRF_TWIM0->TASKS_STARTTX = 1;
    uint32_t start = NRF_RTC2->COUNTER;
    while (!NRF_TWIM0->EVENTS_STOPPED && !NRF_TWIM0->EVENTS_ERROR && !expired(start)) {}
    bool ok = !NRF_TWIM0->EVENTS_ERROR && NRF_TWIM0->EVENTS_STOPPED &&
        NRF_TWIM0->TXD.AMOUNT == (read ? 1u : 2u) && (!read || NRF_TWIM0->RXD.AMOUNT == 1);
    if (!ok) {
        NRF_TWIM0->TASKS_STOP = 1;
        start = NRF_RTC2->COUNTER;
        while (!NRF_TWIM0->EVENTS_STOPPED && !expired(start)) {}
    }
    NRF_TWIM0->ENABLE = 0;
    __DMB();
    return ok;
}
static bool write_reg(uint8_t reg, uint8_t value) { return transfer(reg,&value,false); }

static bool read_adc(uint8_t *percent)
{
    static int16_t result __attribute__((aligned(4)));
    NRF_SAADC->ENABLE = 1;
    NRF_SAADC->RESOLUTION = SAADC_RESOLUTION_VAL_12bit;
    NRF_SAADC->CH[0].PSELP = SAADC_CH_PSELP_PSELP_AnalogInput7;
    NRF_SAADC->CH[0].CONFIG = (SAADC_CH_CONFIG_TACQ_40us << SAADC_CH_CONFIG_TACQ_Pos) |
        (SAADC_CH_CONFIG_GAIN_Gain1_6 << SAADC_CH_CONFIG_GAIN_Pos);
    NRF_SAADC->RESULT.PTR = (uintptr_t)&result;
    NRF_SAADC->RESULT.MAXCNT = 1;
    NRF_SAADC->EVENTS_STARTED = NRF_SAADC->EVENTS_END = NRF_SAADC->EVENTS_STOPPED = 0;
    NRF_SAADC->TASKS_START = 1;
    uint32_t start = NRF_RTC2->COUNTER;
    while (!NRF_SAADC->EVENTS_STARTED && !expired(start)) {}
    NRF_SAADC->TASKS_SAMPLE = 1;
    while (!NRF_SAADC->EVENTS_END && !expired(start)) {}
    bool ok = NRF_SAADC->EVENTS_END && NRF_SAADC->RESULT.AMOUNT == 1;
    NRF_SAADC->TASKS_STOP = 1;
    start = NRF_RTC2->COUNTER;
    while (!NRF_SAADC->EVENTS_STOPPED && !expired(start)) {}
    NRF_SAADC->ENABLE = 0;
    if (ok) *percent = battery_percent(result);
    return ok;
}

bool board_expansion(expansion_t *state, bool sample_battery)
{
    bool ok = configured;
    if (!ok) ok = write_reg(1,0) && write_reg(2,0) && write_reg(3,0xbf);
    if (ok && sample_battery) {
        NRF_P0->PIN_CNF[INT_AIN_PIN] = GPIO_PIN_CNF_INPUT_Disconnect << GPIO_PIN_CNF_INPUT_Pos;
        ok = write_reg(1,0x40);
        if (ok) read_adc(&state->battery);
        ok = write_reg(1,0) && ok;
        NRF_P0->PIN_CNF[INT_AIN_PIN] = 0;
    }
    uint8_t inputs = 0;
    ok = ok && transfer(0,&inputs,true);
    state->functions = ok ? (~inputs & 31u) : 0;
    state->locked = !ok || (inputs & 32u);
    configured = ok;
    return ok;
}
