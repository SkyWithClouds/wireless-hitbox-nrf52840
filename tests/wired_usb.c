#include "wired_usb.h"
#include "input.h"
#include "layers.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint16_t u16(const uint8_t *p) { return (uint16_t)(p[0] | ((uint16_t)p[1] << 8)); }

typedef struct {
    unsigned input_bits, output_bits;
    unsigned buttons, hat_bits, report_bits;
    uint32_t top_usage_page, top_usage;
    uint32_t input_logical_max;
    unsigned collections;
    int top_collection_seen;
} report_info_t;

static void parse_report_descriptor(const uint8_t *desc, size_t len, report_info_t *info)
{
    memset(info, 0, sizeof(*info));
    size_t i = 0;
    uint32_t usage_page = 0, usage = 0, usage_min = 0, usage_max = 0;
    int32_t logical_min = 0, logical_max = 0;
    uint32_t report_size = 0, report_count = 0;
    bool have_usage = false, have_usage_range = false;
    while (i < len) {
        uint8_t prefix = desc[i++];
        assert(prefix != 0x00 && prefix != 0xFF);
        if (prefix == 0xFE) { // long item: skip
            assert(i + 2 <= len);
            uint8_t dsize = desc[i];
            i += 2 + dsize;
            assert(i <= len);
            continue;
        }
        unsigned size = prefix & 3u;
        if (size == 3u) size = 4u;
        assert(i + size <= len);
        uint32_t value = 0;
        for (unsigned k = 0; k < size; ++k) value |= (uint32_t)desc[i + k] << (8 * k);
        i += size;
        bool is_global = (prefix & 0x0C) == 0x04;
        bool is_local = (prefix & 0x0C) == 0x08;
        bool is_main = (prefix & 0x0C) == 0x00;
        uint8_t tag = prefix & 0xFC;
        if (is_global) {
            switch (tag) {
                case 0x04: usage_page = value; break;
                case 0x14: logical_min = (size == 1 && value >= 0x80) ? (int32_t)value - 256 : (int32_t)value; break;
                case 0x24: logical_max = (int32_t)value; break;
                case 0x74: report_size = value; break;
                case 0x94: report_count = value; break;
                default: break; // physical min/max/unit not needed here
            }
        } else if (is_local) {
            switch (tag) {
                case 0x08: usage = value; have_usage = true; break;
                case 0x18: usage_min = value; have_usage_range = true; break;
                case 0x28: usage_max = value; have_usage_range = true; break;
                default: break;
            }
        } else if (is_main) {
            switch (tag) {
                case 0xA0:
                    ++info->collections;
                    if (value == 0x01 && info->collections == 1) {
                        info->top_collection_seen = 1;
                        info->top_usage_page = usage_page;
                        info->top_usage = usage;
                    }
                    break;
                case 0xC0:
                    assert(info->collections > 0);
                    --info->collections;
                    break;
                case 0x80: // Input
                case 0x90: // Output
                {
                    unsigned bits = report_size * report_count;
                    bool constant = (value & 1u) != 0;
                    if (is_main && tag == 0x90) info->output_bits += bits;
                    else info->input_bits += bits;
                    if (tag == 0x80 && !constant) {
                        if (usage_page == 0x09 && have_usage_range && usage_min == 1 && usage_max == 19) {
                            assert(report_size == 1 && report_count == 19);
                            info->buttons += report_count;
                            info->report_bits = bits;
                            info->input_logical_max = (uint32_t)logical_max;
                        } else if (usage_page == 0x01 && have_usage && usage == 0x39) {
                            assert(report_size == 4 && report_count == 1);
                            assert(logical_min == 0 && logical_max == 7);
                            info->hat_bits += bits;
                        }
                    }
                    break;
                }
                case 0xB0: break; // Feature
                default: break;
            }
            // Local items are cleared after each main item.
            usage = usage_min = usage_max = 0;
            have_usage = have_usage_range = false;
        } else {
            assert(is_global || is_local || is_main);
        }
    }
    assert(i == len);
    assert(info->collections == 0);
}

static void test_device_and_config_descriptors(void)
{
    assert(wired_device_desc_len == 18);
    assert(wired_device_desc[0] == 18 && wired_device_desc[1] == 0x01);
    assert(u16(wired_device_desc + 2) == 0x0200);
    assert(wired_device_desc[7] == 64);
    assert(u16(wired_device_desc + 8) == WIRED_USB_VID);
    assert(u16(wired_device_desc + 10) == WIRED_USB_PID_COMPOSITE);
    assert(u16(wired_device_desc + 12) == 0x0300);
    assert(u16(wired_device_desc + 10) != WIRED_USB_PID_LEGACY);
    assert(wired_device_desc[17] == 1);

    assert(wired_config_desc_len == 66);
    assert(u16(wired_config_desc + 2) == 66);
    assert(wired_config_desc[1] == 0x02);
    assert(wired_config_desc[4] == 2); // two interfaces

    const uint8_t *p = wired_config_desc + 9; // interface 0
    assert(p[0] == 9 && p[1] == 0x04);
    assert(p[2] == WIRED_ITF_VENDOR && p[3] == 0 && p[4] == 2);
    assert(p[5] == 0x03 && p[6] == 0 && p[7] == 0 && p[8] == 4);
    p += 9;
    assert(p[0] == 9 && p[1] == 0x21);
    assert(p[5] == 1 && p[6] == 0x22 && u16(p + 7) == wired_vendor_report_desc_len);
    assert(wired_vendor_report_desc_len == 27);
    p += 9;
    assert(p[0] == 7 && p[1] == 0x05 && p[2] == 0x81 && p[3] == 0x03);
    assert(u16(p + 4) == 64 && p[6] == 1); // 1 ms interrupt IN
    p += 7;
    assert(p[0] == 7 && p[1] == 0x05 && p[2] == 0x01 && p[3] == 0x03);
    assert(u16(p + 4) == 64 && p[6] == 1);
    p += 7;

    assert(p[0] == 9 && p[1] == 0x04);
    assert(p[2] == WIRED_ITF_GAMEPAD && p[3] == 0 && p[4] == 1);
    assert(p[5] == 0x03 && p[6] == 0 && p[7] == 0);
    p += 9;
    assert(p[0] == 9 && p[1] == 0x21);
    assert(p[5] == 1 && p[6] == 0x22 && u16(p + 7) == wired_gamepad_report_desc_len);
    p += 9;
    assert(p[0] == 7 && p[1] == 0x05 && p[2] == 0x82 && p[3] == 0x03);
    assert(u16(p + 4) == 8 && p[6] == 1); // 1 ms interrupt IN
    p += 7;
    assert((size_t)(p - wired_config_desc) == wired_config_desc_len);
}

static void test_report_descriptors(void)
{
    report_info_t v;
    parse_report_descriptor(wired_vendor_report_desc, wired_vendor_report_desc_len, &v);
    assert(v.top_collection_seen && v.top_usage_page == 0xFF00 && v.top_usage == 1);
    assert(v.input_bits == 64 * 8);
    assert(v.output_bits == 64 * 8);

    report_info_t g;
    parse_report_descriptor(wired_gamepad_report_desc, wired_gamepad_report_desc_len, &g);
    assert(g.top_collection_seen && g.top_usage_page == 0x01 && g.top_usage == 0x05);
    assert(g.buttons == 19 && g.hat_bits == 4);
    assert(g.input_bits == WIRED_GAMEPAD_REPORT_LEN * 8);
    assert(g.output_bits == 0);
    assert(g.input_logical_max == 1);
}

static void expect_hat(uint32_t logical, uint8_t expected)
{
    uint8_t r[WIRED_GAMEPAD_REPORT_LEN];
    wired_gamepad_report(logical, false, r);
    assert((r[5] & 0x0F) == expected);
    assert((r[5] & 0xF0) == 0);
    for (unsigned i = 0; i < 2; ++i) assert(r[i] == 0);
}

static unsigned game_button(const uint8_t r[WIRED_GAMEPAD_REPORT_LEN], unsigned n)
{
    assert(n < 19);
    return (r[2u + n / 8u] >> (n % 8u)) & 1u;
}

static void test_gamepad_mapping_socd_lock(void)
{
    expect_hat(0, WIRED_GAMEPAD_HAT_NULL);
    expect_hat(1u << 0, 0); // Up
    expect_hat(1u << 3, 2); // Right
    expect_hat(1u << 1, 4); // Down
    expect_hat(1u << 2, 6); // Left
    expect_hat((1u << 0) | (1u << 3), 1); // Up+Right
    expect_hat((1u << 3) | (1u << 1), 3); // Right+Down
    expect_hat((1u << 1) | (1u << 2), 5); // Down+Left
    expect_hat((1u << 2) | (1u << 0), 7); // Left+Up
    // Neutral SOCD: opposing directions cancel before hat encoding.
    expect_hat((1u << 0) | (1u << 1), WIRED_GAMEPAD_HAT_NULL);
    expect_hat((1u << 2) | (1u << 3), WIRED_GAMEPAD_HAT_NULL);
    expect_hat(0x0Fu, WIRED_GAMEPAD_HAT_NULL);
    expect_hat((1u << 0) | (1u << 1) | (1u << 2) | (1u << 3), WIRED_GAMEPAD_HAT_NULL);

    uint8_t r[WIRED_GAMEPAD_REPORT_LEN];
    for (unsigned i = 0; i < 14; ++i) { // A1..A14 -> buttons 1..14
        uint32_t logical = 1u << (4 + i);
        wired_gamepad_report(logical, false, r);
        for (unsigned j = 0; j < 19; ++j)
            assert(game_button(r, j) == (j == i));
    }
    for (unsigned i = 0; i < 5; ++i) { // F1..F5 -> buttons 15..19
        uint32_t logical = 1u << (18 + i);
        wired_gamepad_report(logical, false, r);
        for (unsigned j = 0; j < 19; ++j)
            assert(game_button(r, j) == (j == 14 + i));
    }
    // All 23 logical actions are covered: 4 directions on hat + 19 buttons.
    wired_gamepad_report(0x7fffffu, false, r);
    assert((r[5] & 0x0F) == WIRED_GAMEPAD_HAT_NULL);
    assert(r[2] == 0xff && r[3] == 0xff && (r[4] & 0x07) == 0x07);
    // Tournament lock clears F1..F5 (system function buttons): only A1..A14
    // remain (14 bits => bytes 2..3 with byte 3 low 6 bits).
    wired_gamepad_report(0x7fffffu, true, r);
    assert(r[2] == 0xff && r[3] == 0x3f && r[4] == 0x00);
    wired_gamepad_report((1u << 18) | (1u << 4), true, r);
    assert(r[2] == 0x01 && r[3] == 0 && r[4] == 0);
}

static uint32_t feed_game_layer(layer_state_t *layer, hb_keys_t *keys, const tx_board_t *b,
                                enum tx_mode mode, uint32_t raw, uint32_t now)
{
    uint32_t stable = hb_sample_for(keys, raw, now, 5000);
    return map_layer(layer, b, mode, raw, stable, keys->blocked).buttons;
}

static void test_layer_layer_lock_semantics_feed_gamepad(void)
{
    tx_board_t b = {0};
    b.normal_mask = 0x7fffffu;
    for (unsigned i = 0; i < KEY_COUNT; ++i) b.layer[i] = UNMAPPED;
    b.layer[4] = OPTIONS; // key A1 becomes F1 on SPECIAL layer

    hb_keys_t keys = {0};
    layer_state_t layer = {.mode = LOCKED};
    uint32_t now = 1000, out;
    out = feed_game_layer(&layer, &keys, &b, NORMAL, 1u << 4, now);
    assert(out == 0); // layer change suppresses held key
    out = feed_game_layer(&layer, &keys, &b, NORMAL, 1u << 4, now);
    assert(out == 0); // still suppressed until release
    now += 6000;
    out = feed_game_layer(&layer, &keys, &b, NORMAL, 0, now);
    assert(out == 0);
    now += 6000;
    out = feed_game_layer(&layer, &keys, &b, NORMAL, 0, now);
    assert(out == 0); // release debounce/lockout clears suppression
    out = feed_game_layer(&layer, &keys, &b, NORMAL, 1u << 4, now);
    assert(out == (1u << 4));
    uint8_t report[WIRED_GAMEPAD_REPORT_LEN];
    wired_gamepad_report(out, false, report);
    assert(report[2] == 1 && report[3] == 0 && report[4] == 0);

    // Neutral SOCD in normal game layer.
    now += 6000;
    (void)feed_game_layer(&layer, &keys, &b, NORMAL, 0, now);
    now += 6000;
    out = feed_game_layer(&layer, &keys, &b, NORMAL, (1u << 0) | (1u << 1), now);
    assert(out == 0);
    wired_gamepad_report(out, false, report);
    assert((report[5] & 0x0F) == WIRED_GAMEPAD_HAT_NULL);

    // Tournament lock keeps game buttons but clears function buttons.
    now += 6000;
    (void)feed_game_layer(&layer, &keys, &b, LOCKED, 0, now);
    (void)feed_game_layer(&layer, &keys, &b, LOCKED, 0, now);
    now += 6000;
    out = feed_game_layer(&layer, &keys, &b, LOCKED, (1u << 4) | (1u << 18), now);
    assert(out == (1u << 4));
    wired_gamepad_report(out, true, report);
    assert(report[2] == 0x01 && report[4] == 0);

    // SPECIAL maps physical key 4 to F1 logical bit 18 -> gamepad button 15.
    now += 6000;
    (void)feed_game_layer(&layer, &keys, &b, SPECIAL, 0, now);
    (void)feed_game_layer(&layer, &keys, &b, SPECIAL, 0, now);
    now += 6000;
    out = feed_game_layer(&layer, &keys, &b, SPECIAL, 1u << 4, now);
    assert(out == (1u << HB_F1));
    wired_gamepad_report(out, false, report);
    assert(game_button(report, 14) == 1 && report[2] == 0 && report[3] == 0x40 && report[4] == 0);
}

static void test_hid_command_isolation(void)
{
    assert(wired_hid_accepts_vendor_request(0, 0, WIRED_HID_REPORT_OUTPUT, 64));
    assert(wired_hid_accepts_vendor_request(0, 0, WIRED_HID_REPORT_OUTPUT, 2));
    assert(!wired_hid_accepts_vendor_request(1, 0, WIRED_HID_REPORT_OUTPUT, 64));
    assert(!wired_hid_accepts_vendor_request(2, 0, WIRED_HID_REPORT_OUTPUT, 64));
    assert(!wired_hid_accepts_vendor_request(0, 1, WIRED_HID_REPORT_OUTPUT, 64));
    assert(!wired_hid_accepts_vendor_request(0, 0, WIRED_HID_REPORT_INPUT, 64));
    assert(!wired_hid_accepts_vendor_request(0, 0, WIRED_HID_REPORT_FEATURE, 64));
    assert(!wired_hid_accepts_vendor_request(0, 0, WIRED_HID_REPORT_OUTPUT, 1));
}

static void test_gamepad_tx_release_not_lost(void)
{
    uint8_t neutral[WIRED_GAMEPAD_REPORT_LEN], press[WIRED_GAMEPAD_REPORT_LEN];
    uint8_t press2[WIRED_GAMEPAD_REPORT_LEN], zero[WIRED_GAMEPAD_REPORT_LEN] = {0};
    wired_gamepad_report(0, false, neutral);
    wired_gamepad_report(1u << 4, false, press);
    wired_gamepad_report(1u << 5, false, press2);

    wired_gamepad_tx_t tx;
    wired_gamepad_tx_reset(&tx);
    assert(tx.pending && !tx.inflight && !tx.have_last);
    assert(memcmp(tx.desired, neutral, sizeof(neutral)) == 0);
    assert(memcmp(tx.last, zero, sizeof(zero)) == 0);

    wired_gamepad_tx_update(&tx, press);
    assert(tx.pending);
    // tud_hid_n_report() queued the transfer: not yet delivered, so last stays
    // unchanged until TinyUSB reports completion.
    wired_gamepad_tx_submitted(&tx);
    assert(!tx.pending && tx.inflight && !tx.have_last);
    assert(memcmp(tx.last, zero, sizeof(zero)) == 0);
    wired_gamepad_tx_completed(&tx);
    assert(!tx.inflight && tx.have_last && !tx.pending);
    assert(memcmp(tx.last, press, sizeof(press)) == 0);

    // Change while an older report is in flight keeps latest desired; the
    // completion acknowledges the in-flight report and schedules the release.
    wired_gamepad_tx_update(&tx, press2);
    wired_gamepad_tx_submitted(&tx);
    assert(!tx.pending && tx.inflight);
    wired_gamepad_tx_update(&tx, neutral);
    assert(tx.pending); // desired differs from host-acknowledged last
    wired_gamepad_tx_completed(&tx);
    assert(memcmp(tx.last, press2, sizeof(press2)) == 0);
    assert(tx.pending && !tx.inflight);
    wired_gamepad_tx_submitted(&tx);
    assert(!tx.pending && tx.inflight);

    // TinyUSB reports the transfer failed: the release must stay pending and
    // be retried instead of being dropped as if n_report() == true was ACKed.
    wired_gamepad_tx_failed(&tx);
    assert(!tx.inflight && tx.pending);
    assert(memcmp(tx.last, press2, sizeof(press2)) == 0);
    assert(memcmp(tx.desired, neutral, sizeof(neutral)) == 0);
    wired_gamepad_tx_submitted(&tx);
    assert(!tx.pending && tx.inflight);
    wired_gamepad_tx_completed(&tx);
    assert(!tx.inflight && !tx.pending);
    assert(memcmp(tx.last, neutral, sizeof(neutral)) == 0);

    // Press -> release while press transfer is in flight, then failure:
    // retry the neutral release (never resurrect the stale press).
    wired_gamepad_tx_update(&tx, press);
    assert(tx.pending);
    wired_gamepad_tx_submitted(&tx);
    assert(!tx.pending && tx.inflight);
    wired_gamepad_tx_update(&tx, neutral);
    // Desired equals the last acknowledged neutral, and the press is still
    // in flight; failure below must force the release retry.
    assert(!tx.pending && tx.inflight);
    wired_gamepad_tx_failed(&tx);
    assert(!tx.inflight && tx.pending);
    assert(memcmp(tx.desired, neutral, sizeof(neutral)) == 0);
    wired_gamepad_tx_submitted(&tx);
    assert(!tx.pending && tx.inflight);
    wired_gamepad_tx_completed(&tx);
    assert(!tx.inflight && !tx.pending);
    assert(memcmp(tx.last, neutral, sizeof(neutral)) == 0);

    // A press never submitted followed by release returns to last-acked
    // neutral without a redundant frame.
    wired_gamepad_tx_update(&tx, press);
    assert(tx.pending);
    wired_gamepad_tx_update(&tx, neutral);
    assert(!tx.pending);

    // Disconnect/re-enumeration reset drops the old in-flight transfer and
    // host acknowledgement; late complete/failed callbacks are ignored and
    // the fresh session starts by forcing a neutral report.
    wired_gamepad_tx_update(&tx, press);
    wired_gamepad_tx_submitted(&tx);
    assert(tx.inflight);
    wired_gamepad_tx_reset(&tx);
    assert(tx.pending && !tx.inflight && !tx.have_last);
    assert(memcmp(tx.desired, neutral, sizeof(neutral)) == 0);
    assert(memcmp(tx.last, zero, sizeof(zero)) == 0);
    wired_gamepad_tx_completed(&tx);
    wired_gamepad_tx_failed(&tx);
    assert(tx.pending && !tx.inflight && !tx.have_last);
    assert(memcmp(tx.last, zero, sizeof(zero)) == 0);
    wired_gamepad_tx_submitted(&tx);
    assert(!tx.pending && tx.inflight);
    wired_gamepad_tx_completed(&tx);
    assert(!tx.inflight && !tx.pending);
    assert(memcmp(tx.last, neutral, sizeof(neutral)) == 0);
}

static void test_hid_event_isolation_and_session_reset(void)
{
    assert(wired_hid_is_gamepad_input_event(WIRED_ITF_GAMEPAD, WIRED_HID_REPORT_INPUT));
    assert(!wired_hid_is_gamepad_input_event(WIRED_ITF_VENDOR, WIRED_HID_REPORT_INPUT));
    assert(!wired_hid_is_gamepad_input_event(WIRED_ITF_GAMEPAD, WIRED_HID_REPORT_OUTPUT));
    assert(!wired_hid_is_gamepad_input_event(WIRED_ITF_GAMEPAD, WIRED_HID_REPORT_FEATURE));
    assert(!wired_hid_is_gamepad_input_event(2, WIRED_HID_REPORT_INPUT));

    wired_usb_session_t session = {
        .response_pending = true,
        .reboot_pending = true,
        .probing = true,
    };
    wired_usb_session_reset(&session);
    assert(!session.response_pending && !session.reboot_pending && !session.probing);
}

static wired_usb_boot_inputs_t boot_in(bool present, bool hw, uint32_t now_ms)
{
    wired_usb_boot_inputs_t in = {0};
    in.present = present;
    in.output_ready = hw;
    in.usbd_ready = hw;
    in.hfclk_ready = hw;
    in.now_ms = now_ms;
    return in;
}

static void test_usb_boot_state_machine(void)
{
    // Battery/no Vbus: no action, no timer, no session state.
    {
        wired_usb_boot_t b = {0};
        wired_usb_boot_inputs_t in = boot_in(false, true, 0);
        assert(wired_usb_boot_step(&b, &in) == WIRED_USB_BOOT_NONE);
        assert(b.phase == WIRED_USB_PHASE_IDLE && !b.timer_active && !b.started);
        in.now_ms = 99999;
        assert(wired_usb_boot_step(&b, &in) == WIRED_USB_BOOT_NONE);
        assert(!b.timer_active);
    }

    // Takeover: explicit detach window of 250 ms before INIT; hardware ready
    // flags are ignored until after INIT; mount stops the timer and blocks
    // recovery even past the recovery deadline.
    {
        wired_usb_boot_t b = {0};
        wired_usb_boot_inputs_t in = boot_in(true, true, 1000);
        assert(wired_usb_boot_step(&b, &in) == WIRED_USB_BOOT_TAKEOVER);
        assert(b.timer_active && b.phase == WIRED_USB_PHASE_DETACH);
        in.now_ms = 1249;
        assert(wired_usb_boot_step(&b, &in) == WIRED_USB_BOOT_NONE);
        in.now_ms = 1250;
        assert(wired_usb_boot_step(&b, &in) == WIRED_USB_BOOT_INIT);
        assert(b.started && !b.ready && b.timer_active);
        in = boot_in(true, false, 1251);
        assert(wired_usb_boot_step(&b, &in) == WIRED_USB_BOOT_NONE);
        in.output_ready = true;
        assert(wired_usb_boot_step(&b, &in) == WIRED_USB_BOOT_NONE);
        in.usbd_ready = true;
        assert(wired_usb_boot_step(&b, &in) == WIRED_USB_BOOT_NONE);
        in = boot_in(true, true, 1300);
        assert(wired_usb_boot_step(&b, &in) == WIRED_USB_BOOT_READY);
        assert(b.ready);
        wired_usb_boot_note_mounted(&b);
        assert(b.mounted && !b.timer_active);
        in = boot_in(true, true, 5000); // exactly session_start + RECOVERY_MS
        assert(wired_usb_boot_step(&b, &in) == WIRED_USB_BOOT_NONE);
        assert(!b.recovered && !b.timer_active);
    }

    // Recovery when hardware READY never arrives: only after the full timeout,
    // disconnect -> 250 ms physical gap -> reconnect, no second INIT/recovery.
    {
        wired_usb_boot_t b = {0};
        wired_usb_boot_inputs_t in = boot_in(true, false, 0);
        assert(wired_usb_boot_step(&b, &in) == WIRED_USB_BOOT_TAKEOVER);
        in.now_ms = 250;
        assert(wired_usb_boot_step(&b, &in) == WIRED_USB_BOOT_INIT);
        assert(b.started);
        in.now_ms = WIRED_USB_RECOVERY_MS - 1;
        assert(wired_usb_boot_step(&b, &in) == WIRED_USB_BOOT_NONE);
        assert(!b.recovered);
        in.now_ms = WIRED_USB_RECOVERY_MS;
        assert(wired_usb_boot_step(&b, &in) == WIRED_USB_BOOT_RECOVER_OFF);
        assert(b.recovered && b.started && !b.ready && b.timer_active);
        in.now_ms = WIRED_USB_RECOVERY_MS + WIRED_USB_DETACH_MS - 1;
        assert(wired_usb_boot_step(&b, &in) == WIRED_USB_BOOT_NONE);
        in.now_ms = WIRED_USB_RECOVERY_MS + WIRED_USB_DETACH_MS;
        assert(wired_usb_boot_step(&b, &in) == WIRED_USB_BOOT_RECOVER_ON);
        assert(!b.ready && !b.timer_active && b.started);
        in.now_ms += 1;
        assert(wired_usb_boot_step(&b, &in) == WIRED_USB_BOOT_NONE);
        in = boot_in(true, true, in.now_ms + 10);
        assert(wired_usb_boot_step(&b, &in) == WIRED_USB_BOOT_READY);
        assert(b.ready);
        // Never mounted: still no second recovery and no repeated INIT.
        in.now_ms = 60000;
        assert(wired_usb_boot_step(&b, &in) == WIRED_USB_BOOT_NONE);
        assert(b.recovered && !b.timer_active);
    }

    // Hardware READY arrived but host never mounted: recovery still runs once.
    {
        wired_usb_boot_t b = {0};
        wired_usb_boot_inputs_t in = boot_in(true, false, 0);
        assert(wired_usb_boot_step(&b, &in) == WIRED_USB_BOOT_TAKEOVER);
        in.now_ms = 250;
        assert(wired_usb_boot_step(&b, &in) == WIRED_USB_BOOT_INIT);
        in = boot_in(true, true, 260);
        assert(wired_usb_boot_step(&b, &in) == WIRED_USB_BOOT_READY);
        in.now_ms = WIRED_USB_RECOVERY_MS - 1;
        assert(wired_usb_boot_step(&b, &in) == WIRED_USB_BOOT_NONE);
        in.now_ms = WIRED_USB_RECOVERY_MS;
        assert(wired_usb_boot_step(&b, &in) == WIRED_USB_BOOT_RECOVER_OFF);
        assert(!b.ready && b.timer_active);
        in.now_ms = WIRED_USB_RECOVERY_MS + WIRED_USB_DETACH_MS;
        assert(wired_usb_boot_step(&b, &in) == WIRED_USB_BOOT_RECOVER_ON);
        in = boot_in(true, true, in.now_ms + 1);
        assert(wired_usb_boot_step(&b, &in) == WIRED_USB_BOOT_READY);
    }

    // Mount/suspend latch before the deadline forbids recovery; unplug resets
    // everything for a fresh session, including during the recovery gap.
    {
        wired_usb_boot_t b = {0};
        wired_usb_boot_inputs_t in = boot_in(true, false, 0);
        assert(wired_usb_boot_step(&b, &in) == WIRED_USB_BOOT_TAKEOVER);
        in.now_ms = 250;
        assert(wired_usb_boot_step(&b, &in) == WIRED_USB_BOOT_INIT);
        in = boot_in(true, true, 260);
        assert(wired_usb_boot_step(&b, &in) == WIRED_USB_BOOT_READY);
        wired_usb_boot_note_mounted(&b);
        assert(!b.timer_active && b.mounted);
        in = boot_in(true, true, WIRED_USB_RECOVERY_MS);
        assert(wired_usb_boot_step(&b, &in) == WIRED_USB_BOOT_NONE);
        assert(!b.recovered);
        // Unplug during a recovery gap.
        wired_usb_boot_t r = {0};
        in = boot_in(true, false, 0);
        assert(wired_usb_boot_step(&r, &in) == WIRED_USB_BOOT_TAKEOVER);
        in.now_ms = 250;
        assert(wired_usb_boot_step(&r, &in) == WIRED_USB_BOOT_INIT);
        in.now_ms = WIRED_USB_RECOVERY_MS;
        assert(wired_usb_boot_step(&r, &in) == WIRED_USB_BOOT_RECOVER_OFF);
        in = boot_in(false, false, WIRED_USB_RECOVERY_MS + 50);
        assert(wired_usb_boot_step(&r, &in) == WIRED_USB_BOOT_NONE);
        assert(r.phase == WIRED_USB_PHASE_IDLE && !r.timer_active &&
               !r.recovered && !r.mounted && !r.started && !r.ready);
        in = boot_in(true, false, 10000);
        assert(wired_usb_boot_step(&r, &in) == WIRED_USB_BOOT_TAKEOVER);
        assert(r.timer_active && !r.recovered);
        in.now_ms = 10250;
        assert(wired_usb_boot_step(&r, &in) == WIRED_USB_BOOT_INIT);
    }

    // tusb_init failure returns to detach wait without consuming the recovery.
    {
        wired_usb_boot_t b = {0};
        wired_usb_boot_inputs_t in = boot_in(true, false, 0);
        assert(wired_usb_boot_step(&b, &in) == WIRED_USB_BOOT_TAKEOVER);
        in.now_ms = 250;
        assert(wired_usb_boot_step(&b, &in) == WIRED_USB_BOOT_INIT);
        wired_usb_boot_init_failed(&b, 260);
        assert(!b.started && !b.ready && !b.recovered && b.timer_active &&
               b.phase == WIRED_USB_PHASE_DETACH);
        in.now_ms = 509;
        assert(wired_usb_boot_step(&b, &in) == WIRED_USB_BOOT_NONE);
        in.now_ms = 510;
        assert(wired_usb_boot_step(&b, &in) == WIRED_USB_BOOT_INIT);
    }
}

static void test_telemetry_gating_and_finalize(void)
{
    assert(!wired_telemetry_should_sample(false, true, false, 0, 0));
    assert(!wired_telemetry_should_sample(true, false, false, 0, 0));
    assert(wired_telemetry_should_sample(true, true, false, 0, 0));
    assert(!wired_telemetry_should_sample(true, true, true, 4999999, 0));
    assert(wired_telemetry_should_sample(true, true, true, 5000000, 0));
    assert(wired_telemetry_should_sample(true, true, true, 0x00000000u, 0xFFB1E100u));

    telemetry_t t = {0};
    t.source = TELEMETRY_SOURCE_EXTERNAL_AIN;
    t.raw_mv = 1234; t.mv = 2468; t.seq = 1;
    wired_telemetry_finalize(&t, 77, true, false, true, true, true, 1000);
    assert(t.caps & TELEMETRY_CAP_MV && t.caps & TELEMETRY_CAP_AGE);
    assert(t.caps & TELEMETRY_CAP_CELL_SOURCE && !(t.caps & TELEMETRY_CAP_RAIL_SOURCE));
    assert(t.usb_present == 1 && t.age_ms == 1000);
    assert(t.validity == (TELEMETRY_VALID_SAMPLE | TELEMETRY_VALID_FRESH |
                          TELEMETRY_VALID_CELL | TELEMETRY_VALID_ESTIMATE));
    assert(t.percent == 77);
    // Failed sample keeps USB present and clears validity/percent.
    t.source = TELEMETRY_SOURCE_NONE;
    wired_telemetry_finalize(&t, 77, true, false, true, false, true, 2000);
    assert(t.validity == 0 && t.percent == TELEMETRY_PERCENT_INVALID);
    assert(t.usb_present == 1 && t.age_ms == 2000);
    // Internal VDDH/5 on USB is a rail sample, never estimated as a cell.
    t.source = TELEMETRY_SOURCE_INTERNAL_VDDH;
    wired_telemetry_finalize(&t, 55, true, true, true, true, true, 3000);
    assert(t.caps & TELEMETRY_CAP_RAIL_SOURCE && !(t.caps & TELEMETRY_CAP_CELL_SOURCE));
    assert((t.validity & (TELEMETRY_VALID_SAMPLE | TELEMETRY_VALID_FRESH)) ==
           (TELEMETRY_VALID_SAMPLE | TELEMETRY_VALID_FRESH));
    assert(!(t.validity & TELEMETRY_VALID_CELL) && !(t.validity & TELEMETRY_VALID_ESTIMATE));
    assert(t.percent == TELEMETRY_PERCENT_INVALID);
    // Same source on battery is a cell sample.
    wired_telemetry_finalize(&t, 55, true, true, false, true, true, 3000);
    assert(t.validity & TELEMETRY_VALID_CELL && t.validity & TELEMETRY_VALID_ESTIMATE);
    assert(t.percent == 55);
    // Stale sample stays marked sample+cell but is not estimated fresh.
    wired_telemetry_finalize(&t, 55, true, true, false, true, true, TELEMETRY_FRESH_MS + 1);
    assert((t.validity & TELEMETRY_VALID_SAMPLE) && (t.validity & TELEMETRY_VALID_CELL));
    assert(!(t.validity & TELEMETRY_VALID_FRESH) && !(t.validity & TELEMETRY_VALID_ESTIMATE));
    assert(t.percent == TELEMETRY_PERCENT_INVALID);
    // Never sampled: unknown age, invalid percent, no cell capability if config invalid.
    wired_telemetry_finalize(&t, 0, false, false, false, false, false, 0);
    assert(t.age_ms == TELEMETRY_AGE_UNKNOWN && t.percent == TELEMETRY_PERCENT_INVALID);
    assert(!(t.caps & (TELEMETRY_CAP_CELL_SOURCE | TELEMETRY_CAP_RAIL_SOURCE)));
}

static void test_xusb(void)
{
    assert(u16(xusb_device_desc+10)==0x5286);
    assert(u16(xusb_config_desc+2)==sizeof(xusb_config_desc));
    assert(xusb_config_desc[4]==2 && xusb_config_desc[14]==0xff);
    assert(xusb_config_desc[49]==9 && xusb_config_desc[54]==3);
    assert(xusb_compat_id[16]==0 && !memcmp(xusb_compat_id+18,"XUSB10",6));
    static const uint16_t buttons[23]={1,2,4,8,0x1000,0x2000,0x4000,0x8000,
        0x100,0x200,0,0,0x40,0x80,0,0,0,0,0x10,0x20,0x400,0,0};
    uint8_t pad[6], r[20];
    for(unsigned i=0;i<23;i++){
        wired_gamepad_report(1u<<i,false,pad);
        xusb_report(pad,r);
        assert(!r[0] && r[1]==20 && u16(r+2)==buttons[i]);
        assert(r[4]==(i==10?255:0) && r[5]==(i==11?255:0));
        for(unsigned j=0;j<4;j++)assert(u16(r+6+j*2)==(i==14+j?32767:0));
    }
    wired_gamepad_report(15u|(1u<<4)|(1u<<6)|(1u<<20),true,pad);
    xusb_report(pad,r);
    assert(u16(r+2)==0x5000);
    wired_gamepad_report(0,false,pad);
    xusb_report(pad,r);
    for(unsigned i=2;i<20;i++)assert(!r[i]);
}

int main(void)
{
    test_device_and_config_descriptors();
    test_report_descriptors();
    test_gamepad_mapping_socd_lock();
    test_layer_layer_lock_semantics_feed_gamepad();
    test_hid_command_isolation();
    test_gamepad_tx_release_not_lost();
    test_hid_event_isolation_and_session_reset();
    test_usb_boot_state_machine();
    test_xusb();
    test_telemetry_gating_and_finalize();
    puts("wired_usb: ok");
    return 0;
}
