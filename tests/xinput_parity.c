/* Compare every possible 23-switch snapshot against the actual peer mapper. */
#include "wired_usb.h"
#include "buttons.h"
#include <stdio.h>
#include <string.h>
#define xusb_report receiver_xusb_report
#include "xinput_report.h"
#undef xusb_report

int main(void)
{
    uint8_t pad[WIRED_GAMEPAD_REPORT_LEN], direct[XUSB_REPORT_LEN], rf[20];
    for (unsigned locked = 0; locked < 2; ++locked) {
        for (uint32_t buttons = 0; buttons < (1u << 23); ++buttons) {
            wired_gamepad_report(buttons, locked, pad);
            xusb_report(pad, direct);
            receiver_xusb_report(rf, hitbox_report_buttons(buttons, locked));
            if (memcmp(rf, direct, sizeof(rf))) {
                fprintf(stderr, "XUSB mismatch on %#x, lock=%u\n", buttons, locked);
                return 1;
            }
        }
    }
    puts("16,777,216 wired and wireless XUSB reports match");
    return 0;
}
