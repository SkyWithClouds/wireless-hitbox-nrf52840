#include "usb_diag_report.h"
#include "input.h"
#include "board.h"
#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <string.h>

static void check_report(uint32_t keys, uint32_t normal_mask, uint8_t b0, uint8_t b1, uint8_t b2,
                         uint8_t b3)
{
    uint8_t report[USB_DIAG_REPORT_BYTES] = {0xAA, 0xAA, 0xAA, 0xAA};
    usb_diag_pack_report(report, keys, normal_mask);
    assert(report[0] == b0);
    assert(report[1] == b1);
    assert(report[2] == b2);
    assert(report[3] == b3);
}

static void check_report_zero(uint32_t keys, uint32_t normal_mask)
{
    check_report(keys, normal_mask, 0x00, 0x00, 0x00, 0x00);
}

/* 1. Exact 27-byte HID Gamepad report descriptor and its structure. */
static void test_hid_report_descriptor(void)
{
    static const uint8_t expected[USB_DIAG_REPORT_DESC_LEN] = {
        0x05, 0x01, 0x09, 0x05, 0xA1, 0x01, 0x05, 0x09, 0x19,
        0x01, 0x29, 0x17, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01,
        0x95, 0x17, 0x81, 0x02, 0x95, 0x09, 0x81, 0x03, 0xC0
    };
    const uint8_t *d = usb_diag_hid_report_desc;

    assert(USB_DIAG_REPORT_DESC_LEN == 27);
    assert(USB_DIAG_REPORT_BYTES == 4);
    assert(USB_DIAG_BUTTON_COUNT == 23);
    assert(sizeof(usb_diag_hid_report_desc) == (size_t)USB_DIAG_REPORT_DESC_LEN);
    assert(sizeof(expected) == (size_t)USB_DIAG_REPORT_DESC_LEN);
    assert(memcmp(d, expected, sizeof(expected)) == 0);

    /* Usage Page (Generic Desktop), Usage (Game Pad), Collection (Application). */
    assert(d[0] == 0x05 && d[1] == 0x01);
    assert(d[2] == 0x09 && d[3] == 0x05);
    assert(d[4] == 0xA1 && d[5] == 0x01);

    /* Usage Page (Button), Usage Minimum 1, Usage Maximum 23. */
    assert(d[6] == 0x05 && d[7] == 0x09);
    assert(d[8] == 0x19 && d[9] == 0x01);
    assert(d[10] == 0x29 && d[11] == 0x17 && d[11] == USB_DIAG_BUTTON_COUNT);

    /* Logical 0..1, Report Size 1, Report Count 23, Input (Data,Var,Abs). */
    assert(d[12] == 0x15 && d[13] == 0x00);
    assert(d[14] == 0x25 && d[15] == 0x01);
    assert(d[16] == 0x75 && d[17] == 0x01);
    assert(d[18] == 0x95 && d[19] == 0x17);
    assert(d[20] == 0x81 && d[21] == 0x02);

    /* Report Count 9 padding bits, Input (Const,Var,Abs), End Collection. */
    assert(d[22] == 0x95 && d[23] == 0x09);
    assert(d[24] == 0x81 && d[25] == 0x03);
    assert(d[26] == 0xC0);

    /* 23 button bits + 9 padding bits fill the 32-bit report exactly. */
    assert(USB_DIAG_BUTTON_COUNT + 9 == 32);
    assert(USB_DIAG_BUTTON_COUNT + 9 == USB_DIAG_REPORT_BYTES * 8);
}

/* 2. Every one of the 19 physical keys: press and release, little-endian 4 bytes. */
static void test_physical_keys(void)
{
    static const unsigned physical[] = {
        0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 18, 19, 20
    };
    const unsigned count = (unsigned)(sizeof(physical) / sizeof(physical[0]));
    assert(count == 19u);

    for (unsigned n = 0; n < count; ++n) {
        const unsigned bit = physical[n];
        const uint32_t mask = UINT32_C(1) << bit;
        assert((tx_board.normal_mask & mask) == mask);

        /* Press: only this button bit appears, in little-endian byte order. */
        check_report(mask, tx_board.normal_mask, (uint8_t)((mask >> 0) & 0xffu),
                     (uint8_t)((mask >> 8) & 0xffu), (uint8_t)((mask >> 16) & 0xffu),
                     (uint8_t)((mask >> 24) & 0xffu));
        assert(((mask >> 24) & 0xffu) == 0u);

        /* Release: the report returns to all zeros. */
        check_report_zero(UINT32_C(0), tx_board.normal_mask);
    }
}

/* 3. Unwired bits 16/17/21/22 and the 9 padding bits 23..31 are forced to zero. */
static void test_unused_and_padding_bits(void)
{
    static const unsigned unused[] = {16, 17, 21, 22};

    /* All 32 bits set still yields only the 19 wired keys: {ff, ff, 1c, 00}. */
    check_report(UINT32_MAX, tx_board.normal_mask, 0xff, 0xff, 0x1c, 0x00);

    for (unsigned n = 0; n < sizeof(unused) / sizeof(unused[0]); ++n) {
        const uint32_t bit = UINT32_C(1) << unused[n];
        assert((tx_board.normal_mask & bit) == 0u);
        /* Unwired bits are removed by the board normal_mask used by the firmware. */
        check_report_zero(bit, tx_board.normal_mask);
        /* pack_report only clamps bits 23..31, so an all-ones mask would pass them. */
        check_report(bit, UINT32_MAX, (uint8_t)((bit >> 0) & 0xffu),
                     (uint8_t)((bit >> 8) & 0xffu), (uint8_t)((bit >> 16) & 0xffu), 0x00);
        /* Setting an unwired bit never disturbs the wired ones. */
        check_report(UINT32_C(0x1CFFFF) | bit, tx_board.normal_mask, 0xff, 0xff, 0x1c, 0x00);
    }

    /* Bits 23..31 are padding: always zero, even through an all-ones mask. */
    for (unsigned bit = 23; bit < 32; ++bit) {
        const uint32_t one = UINT32_C(1) << bit;
        check_report_zero(one, UINT32_MAX);
        check_report_zero(one, tx_board.normal_mask);
        check_report(UINT32_C(0x1CFFFF) | one, UINT32_MAX, 0xff, 0xff, 0x1c, 0x00);
    }
}

/* 4. No SOCD cancellation, plus 5 ms eager debounce feeding the report across wrap. */
static void test_no_socd_and_debounce(void)
{
    static const struct {
        uint32_t keys;
        uint8_t bytes[USB_DIAG_REPORT_BYTES];
    } cases[] = {
        {UINT32_C(0x000003), {0x03, 0x00, 0x00, 0x00}}, /* U+D */
        {UINT32_C(0x00000C), {0x0C, 0x00, 0x00, 0x00}}, /* L+R */
        {UINT32_C(0x00000F), {0x0F, 0x00, 0x00, 0x00}}, /* U+D+L+R */
        {UINT32_C(0x1CFFFF), {0xFF, 0xFF, 0x1C, 0x00}} /* all 19 keys */
    };
    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        check_report(cases[i].keys, tx_board.normal_mask, cases[i].bytes[0], cases[i].bytes[1],
                     cases[i].bytes[2], cases[i].bytes[3]);
    }

    /* The runtime SOCD filter cancels opposite pairs; the diagnostic report must not. */
    assert(hitbox_report_buttons(UINT32_C(0x3), false) == 0u);
    assert(hitbox_report_buttons(UINT32_C(0xC), false) == 0u);
    assert(hitbox_report_buttons(UINT32_C(0xF), false) == 0u);

    /* 5 ms eager debounce on the same snapshot path, crossing the uint32_t wrap. */
    hb_keys_t k = {0};
    const uint32_t t0 = UINT32_MAX - UINT32_C(2000);
    assert(t0 + UINT32_C(5000) < t0); /* timestamps below really do wrap */

    uint32_t state = hb_sample(&k, UINT32_C(0x3), t0);
    assert(state == UINT32_C(0x3));
    check_report(state, tx_board.normal_mask, 0x03, 0x00, 0x00, 0x00);

    /* A release inside the 5 ms lockout is rejected. */
    state = hb_sample(&k, UINT32_C(0x0), t0 + UINT32_C(4999));
    assert(state == UINT32_C(0x3));
    check_report(state, tx_board.normal_mask, 0x03, 0x00, 0x00, 0x00);

    /* Exactly 5 ms later the release is accepted, raw and unfiltered. */
    state = hb_sample(&k, UINT32_C(0x0), t0 + UINT32_C(5000));
    assert(state == UINT32_C(0x0));
    assert(k.blocked == UINT32_C(0x3)); /* the release edge arms its own lockout */
    check_report_zero(state, tx_board.normal_mask);

    /* A bounce 1 us before the new lockout expires is ignored. */
    state = hb_sample(&k, UINT32_C(0x3), t0 + UINT32_C(9999));
    assert(state == UINT32_C(0x0));

    /* Once the lockout expires, all 19 keys pressed together pass through untouched. */
    state = hb_sample(&k, UINT32_C(0x1CFFFF), t0 + UINT32_C(10000));
    assert(state == UINT32_C(0x1CFFFF));
    check_report(state, tx_board.normal_mask, 0xFF, 0xFF, 0x1C, 0x00);
}

/* 5. 20cm_nrf board profile: normal_mask and wired pins agree on 0x1cffff. */
static void test_20cm_board_config(void)
{
    uint64_t used = 0;
    uint32_t wired = 0;

    assert(board_valid(&tx_board, &used));
    assert(used != 0u);
    assert(tx_board.normal_mask == UINT32_C(0x1CFFFF));
    assert(tx_board.selector == NO_SELECTOR);
    assert(tx_board.keys[16] == PIN_NONE && tx_board.keys[17] == PIN_NONE);
    assert(tx_board.keys[21] == PIN_NONE && tx_board.keys[22] == PIN_NONE);

    for (unsigned i = 0; i < KEY_COUNT; ++i) {
        if (tx_board.keys[i] != PIN_NONE) {
            wired |= UINT32_C(1) << i;
        }
    }
    assert(KEY_COUNT == USB_DIAG_BUTTON_COUNT);
    assert(wired == UINT32_C(0x1CFFFF));
    assert(wired == tx_board.normal_mask);
}

int main(void)
{
    test_hid_report_descriptor();
    test_physical_keys();
    test_unused_and_padding_bits();
    test_no_socd_and_debounce();
    test_20cm_board_config();
    return 0;
}
