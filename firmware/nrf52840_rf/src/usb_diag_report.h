#pragma once
#include <stddef.h>
#include <stdint.h>

enum { USB_DIAG_REPORT_DESC_LEN = 27, USB_DIAG_REPORT_BYTES = 4, USB_DIAG_BUTTON_COUNT = 23 };

/* HID Gamepad report descriptor, identical to
 * wireless-hitbox-at32f405/receiver/device.c: 23 button bits + 9 padding bits. */
static const uint8_t usb_diag_hid_report_desc[USB_DIAG_REPORT_DESC_LEN] = {
    0x05, 0x01, /* Usage Page (Generic Desktop) */
    0x09, 0x05, /* Usage (Game Pad) */
    0xA1, 0x01, /* Collection (Application) */
    0x05, 0x09, /* Usage Page (Button) */
    0x19, 0x01, /* Usage Minimum (1) */
    0x29, 0x17, /* Usage Maximum (23) */
    0x15, 0x00, /* Logical Minimum (0) */
    0x25, 0x01, /* Logical Maximum (1) */
    0x75, 0x01, /* Report Size (1) */
    0x95, 0x17, /* Report Count (23) */
    0x81, 0x02, /* Input (Data,Var,Abs) */
    0x95, 0x09, /* Report Count (9) */
    0x81, 0x03, /* Input (Const,Var,Abs) */
    0xC0        /* End Collection */
};

_Static_assert(sizeof(usb_diag_hid_report_desc) == 27u, "HID report descriptor must be 27 bytes");
_Static_assert(USB_DIAG_REPORT_BYTES == 4, "HID report must be 4 bytes");
_Static_assert(USB_DIAG_BUTTON_COUNT + 9 == USB_DIAG_REPORT_BYTES * 8,
               "23 button bits plus 9 padding bits must fill the 32-bit report");

/* Pack the debounced key bitmap for the diagnostic HID interface.
 * Deliberately performs no SOCD cleaning so the host sees raw debounced keys. */
static inline void usb_diag_pack_report(uint8_t out[USB_DIAG_REPORT_BYTES],
                                        uint32_t debounced_keys,
                                        uint32_t normal_mask)
{
    uint32_t bits = debounced_keys & normal_mask & UINT32_C(0x7fffff);
    out[0] = (uint8_t)(bits & 0xffu);
    out[1] = (uint8_t)((bits >> 8) & 0xffu);
    out[2] = (uint8_t)((bits >> 16) & 0xffu);
    out[3] = (uint8_t)((bits >> 24) & 0xffu);
}
