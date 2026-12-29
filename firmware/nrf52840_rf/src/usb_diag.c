/* 20cm nRF52840 USB HID diagnostic firmware.
 *
 * Reports the raw debounced physical key state over USB HID without SOCD
 * cleaning, radio, display, RGB or Flash access. */
#include "board.h"
#include "tx_io.h"
#include "input.h"
#include "usb_diag_report.h"
#include "tusb.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

/* TinyUSB nRF5x USB power events: 0 = detected, 1 = removed, 2 = power ready. */
extern void tusb_hal_nrf_power_event(uint32_t event);

enum {
    RTC_MASK = 0xffffff,
    CONFIG_TOTAL_LEN = TUD_CONFIG_DESC_LEN + TUD_HID_DESC_LEN
};

/* All buffers live in .bss; no large arrays on the stack. */
static hb_keys_t keys;
static uint8_t current_report[USB_DIAG_REPORT_BYTES] __attribute__((aligned(4)));
static uint8_t last_sent_report[USB_DIAG_REPORT_BYTES];
static uint16_t desc_str[32];
static volatile bool rtc_tick;
static bool report_dirty;

static uint32_t elapsed_us, last_tick, fraction;

/* RTC2-based microsecond clock. Shared by the main loop and TinyUSB, so callers
 * must mask interrupts (PRIMASK) around it to serialize the clock state. */
static uint32_t now_us(void)
{
    uint32_t tick = NRF_RTC2->COUNTER;
    uint64_t scaled = (uint64_t)((tick - last_tick) & RTC_MASK) * 15625u + fraction;
    last_tick = tick;
    fraction = (uint32_t)(scaled & 511u);
    elapsed_us += (uint32_t)(scaled >> 9);
    return elapsed_us;
}

uint32_t tusb_time_millis_api(void)
{
    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    uint32_t us = now_us();
    __set_PRIMASK(primask);
    return us / 1000u;
}

/* ------------------------------------------------------------------------- */
/* USB descriptors                                                           */
/* ------------------------------------------------------------------------- */

static const tusb_desc_device_t desc_device = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,
    .bDeviceClass = 0,
    .bDeviceSubClass = 0,
    .bDeviceProtocol = 0,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = 0x1209,
    .idProduct = 0x484D, /* diagnostic-only PID; never the production 0x4841 */
    .bcdDevice = 0x0100,
    .iManufacturer = 1,
    .iProduct = 2,
    .iSerialNumber = 3,
    .bNumConfigurations = 1
};

static const uint8_t desc_configuration[] = {
    TUD_CONFIG_DESCRIPTOR(1, 1, 0, CONFIG_TOTAL_LEN, 0x00, 100),
    TUD_HID_DESCRIPTOR(0, 0, HID_ITF_PROTOCOL_NONE, USB_DIAG_REPORT_DESC_LEN, 0x81,
                       USB_DIAG_REPORT_BYTES, 1)
};

uint8_t const *tud_descriptor_device_cb(void)
{
    return (uint8_t const *)&desc_device;
}

uint8_t const *tud_descriptor_configuration_cb(uint8_t index)
{
    (void)index;
    return desc_configuration;
}

uint16_t const *tud_descriptor_string_cb(uint8_t index, uint16_t langid)
{
    (void)langid;
    uint8_t chr_count = 0;
    if (index == 0) {
        desc_str[1] = 0x0409;
        chr_count = 1;
    } else if (index == 1) {
        static const char text[] = "SkyWithClouds";
        chr_count = (uint8_t)(sizeof(text) - 1u);
        for (uint8_t i = 0; i < chr_count; ++i) {
            desc_str[1u + i] = (uint16_t)(uint8_t)text[i];
        }
    } else if (index == 2) {
        static const char text[] = "20cm nRF52840 USB Diag";
        chr_count = (uint8_t)(sizeof(text) - 1u);
        for (uint8_t i = 0; i < chr_count; ++i) {
            desc_str[1u + i] = (uint16_t)(uint8_t)text[i];
        }
    } else if (index == 3) {
        static const char digits[] = "0123456789ABCDEF";
        const uint32_t id[2] = {NRF_FICR->DEVICEID[0], NRF_FICR->DEVICEID[1]};
        for (unsigned word = 0; word < 2u; ++word) {
            for (unsigned nibble = 0; nibble < 8u; ++nibble) {
                unsigned shift = 28u - 4u * nibble;
                desc_str[1u + word * 8u + nibble] =
                    (uint16_t)(uint8_t)digits[(id[word] >> shift) & 0xfu];
            }
        }
        chr_count = 16;
    } else {
        return NULL;
    }
    desc_str[0] = (uint16_t)((TUSB_DESC_STRING << 8) | (2u * (unsigned)chr_count + 2u));
    return desc_str;
}

/* ------------------------------------------------------------------------- */
/* HID class callbacks                                                       */
/* ------------------------------------------------------------------------- */

uint8_t const *tud_hid_descriptor_report_cb(uint8_t instance)
{
    (void)instance;
    return usb_diag_hid_report_desc;
}

uint16_t tud_hid_get_report_cb(uint8_t instance, uint8_t report_id, hid_report_type_t report_type,
                               uint8_t *buffer, uint16_t reqlen)
{
    (void)instance;
    (void)report_id;
    if (report_type != HID_REPORT_TYPE_INPUT || reqlen == 0u) {
        return 0;
    }
    uint16_t count = reqlen < USB_DIAG_REPORT_BYTES ? reqlen : (uint16_t)USB_DIAG_REPORT_BYTES;
    memcpy(buffer, current_report, count);
    return count;
}

void tud_hid_set_report_cb(uint8_t instance, uint8_t report_id, hid_report_type_t report_type,
                           uint8_t const *buffer, uint16_t bufsize)
{
    (void)instance;
    (void)report_id;
    (void)report_type;
    (void)buffer;
    (void)bufsize;
}

void tud_mount_cb(void)
{
    report_dirty = true;
}

void tud_umount_cb(void)
{
    report_dirty = true;
}

void tud_suspend_cb(bool remote_wakeup_en)
{
    (void)remote_wakeup_en;
}

void tud_resume_cb(void)
{
    report_dirty = true;
}

/* ------------------------------------------------------------------------- */
/* Interrupt handlers and vector table                                       */
/* ------------------------------------------------------------------------- */

static void usbd_irq(void)
{
    tud_int_handler(0);
    __DSB();
}

static void power_clock_irq(void)
{
    if (NRF_POWER->EVENTS_USBDETECTED) {
        NRF_POWER->EVENTS_USBDETECTED = 0;
        (void)NRF_POWER->EVENTS_USBDETECTED;
        tusb_hal_nrf_power_event(0);
    }
    if (NRF_POWER->EVENTS_USBREMOVED) {
        NRF_POWER->EVENTS_USBREMOVED = 0;
        (void)NRF_POWER->EVENTS_USBREMOVED;
        tusb_hal_nrf_power_event(1);
    }
    if (NRF_POWER->EVENTS_USBPWRRDY) {
        NRF_POWER->EVENTS_USBPWRRDY = 0;
        (void)NRF_POWER->EVENTS_USBPWRRDY;
        tusb_hal_nrf_power_event(2);
    }
    __DSB();
}

static void rtc_irq(void)
{
    NRF_RTC2->EVENTS_COMPARE[0] = 0;
    (void)NRF_RTC2->EVENTS_COMPARE[0];
    rtc_tick = true;
    NRF_RTC2->CC[0] = (NRF_RTC2->COUNTER + 33u) & RTC_MASK;
    /* 33 cycles at 32.768 kHz ~= 1.007 ms tick for the main loop wake-up. */
    __DSB();
}

static void fault(void)
{
    NVIC_SystemReset();
}

extern uint32_t _estack, _sidata, _sdata, _edata, _sbss, _ebss;
void Reset_Handler(void);
static void run(void);

__attribute__((section(".isr_vector"), used))
static const uintptr_t vectors[64] = {
    [0] = (uintptr_t)&_estack,
    [1] = (uintptr_t)Reset_Handler,
    [2 ... 15] = (uintptr_t)fault,
    [16 + POWER_CLOCK_IRQn] = (uintptr_t)power_clock_irq,
    [16 + RTC2_IRQn] = (uintptr_t)rtc_irq,
    [16 + USBD_IRQn] = (uintptr_t)usbd_irq
};

void Reset_Handler(void)
{
    __disable_irq();
    SysTick->CTRL = 0;
    for (unsigned i = 0; i < 2; ++i) {
        NVIC->ICER[i] = UINT32_MAX;
        NVIC->ICPR[i] = UINT32_MAX;
    }
    SCB->VTOR = (uintptr_t)vectors;
    __DSB();
    __ISB();
    const uint32_t *src = &_sidata;
    for (uint32_t *dst = &_sdata; dst < &_edata;) {
        *dst++ = *src++;
    }
    for (uint32_t *dst = &_sbss; dst < &_ebss;) {
        *dst++ = 0;
    }
    run();
}

/* ------------------------------------------------------------------------- */
/* Application                                                               */
/* ------------------------------------------------------------------------- */

static void run(void)
{
    if (!board_init()) {
        for (;;) {
            __WFE();
        }
    }

    /* 32.768 kHz RTC2 tick used as the microsecond time base. */
    NRF_RTC2->PRESCALER = 0;
    NRF_RTC2->TASKS_CLEAR = 1;
    NRF_RTC2->CC[0] = 33u;
    NRF_RTC2->EVENTS_COMPARE[0] = 0;
    NRF_RTC2->INTENSET = RTC_INTENSET_COMPARE0_Msk;
    NRF_RTC2->TASKS_START = 1;

    /* Drop any USB state left behind by a previous firmware. */
    NRF_USBD->USBPULLUP = 0;
    NRF_USBD->INTENCLR = NRF_USBD->INTEN;
    NRF_USBD->ENABLE = 0;
    __DSB();

    NVIC_SetPriority(USBD_IRQn, 2);
    NVIC_SetPriority(POWER_CLOCK_IRQn, 2);
    NVIC_SetPriority(RTC2_IRQn, 3);

    tud_init(0);

    NRF_POWER->EVENTS_USBDETECTED = 0;
    NRF_POWER->EVENTS_USBREMOVED = 0;
    NRF_POWER->EVENTS_USBPWRRDY = 0;
    (void)NRF_POWER->EVENTS_USBDETECTED;
    (void)NRF_POWER->EVENTS_USBREMOVED;
    (void)NRF_POWER->EVENTS_USBPWRRDY;
    uint32_t usbreg = NRF_POWER->USBREGSTATUS;
    if (usbreg & POWER_USBREGSTATUS_VBUSDETECT_Msk) {
        tusb_hal_nrf_power_event(0);
    }
    if (usbreg & POWER_USBREGSTATUS_OUTPUTRDY_Msk) {
        tusb_hal_nrf_power_event(2);
    }
    NRF_POWER->INTENSET = POWER_INTENSET_USBDETECTED_Msk | POWER_INTENSET_USBREMOVED_Msk |
                          POWER_INTENSET_USBPWRRDY_Msk;
    NVIC_ClearPendingIRQ(POWER_CLOCK_IRQn);
    NVIC_EnableIRQ(POWER_CLOCK_IRQn);
    NVIC_EnableIRQ(RTC2_IRQn);
    __enable_irq();

    uint32_t last_scan_us = 0, last_report_us = 0;
    bool first_scan = true;
    for (;;) {
        tud_task();

        uint32_t primask = __get_PRIMASK();
        __disable_irq();
        uint32_t now = now_us();
        __set_PRIMASK(primask);

        if (first_scan || (uint32_t)(now - last_scan_us) >= 1000u) {
            last_scan_us = now;
            first_scan = false;
            uint32_t raw = board_keys();
            uint32_t debounced = hb_sample(&keys, raw, now);
            /* No SOCD cleaning: the host sees the raw debounced keys. */
            usb_diag_pack_report(current_report, debounced, tx_board.normal_mask);
            if (memcmp(current_report, last_sent_report, USB_DIAG_REPORT_BYTES) != 0) {
                report_dirty = true;
            }
        }

        if (tud_mounted() && tud_hid_ready() &&
            (report_dirty || (uint32_t)(now - last_report_us) >= 20000u)) {
            if (tud_hid_report(0, current_report, USB_DIAG_REPORT_BYTES)) {
                memcpy(last_sent_report, current_report, USB_DIAG_REPORT_BYTES);
                report_dirty = false;
                last_report_us = now;
            }
        }

        /* Race-free sleep: interrupts are masked across the event check and WFI. */
        __disable_irq();
        if (!tud_task_event_ready() && !rtc_tick) {
            __DSB();
            __WFI();
        }
        rtc_tick = false;
        __enable_irq();
    }
}
