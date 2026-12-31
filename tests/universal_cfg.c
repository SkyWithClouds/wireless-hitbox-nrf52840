#include "universal_cfg.h"
#include "layers.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static universal_hw_cfg_t valid_hw(void)
{
    universal_hw_cfg_t h = {0};
    for (unsigned i = 0; i < KEY_COUNT; ++i) {
        h.keys[i] = PIN_NONE;
        h.layer[i] = UNMAPPED;
    }
    h.sda_pin = h.scl_pin = h.rgb_pin = h.extvcc_en_pin = PIN_NONE;
    h.mode_ain_pin = h.lock_pin = h.special_pin = h.battery_pin = PIN_NONE;
    h.pull = INTERNAL_PULLUP;
    h.battery_mode = INTERNAL_VDDH;
    h.rgb_pixel_bytes = 3;
    h.debounce_ms = 5;
    h.socd_mode = 0;
    return h;
}

static universal_hw_cfg_t legacy_hw(void)
{
    universal_hw_cfg_t h = valid_hw();
    h.keys[0] = 0;
    h.keys[1] = 1;
    h.keys[4] = 4;
    h.normal_mask = (1u << 0) | (1u << 1) | (1u << 4);
    return h;
}

static universal_hw_cfg_t ext_hw(void)
{
    universal_hw_cfg_t h = valid_hw();
    h.keys[4] = 4;
    h.keys[5] = 5;
    h.keys[6] = 6;
    h.normal_mask = (1u << 4) | (1u << 5) | (1u << 6);
    h.ext_magic = CONFIG_EXT_MAGIC;
    h.ext_version = CONFIG_EXT_VERSION;
    h.usb_mode = CONFIG_USB_MODE_XINPUT;
    h.ext_reserved = 0;
    h.output_masks[4] = (1u << 0) | (1u << 4); // UP + A1
    h.output_masks[5] = (1u << 1) | (1u << 4); // DOWN + shared A1
    h.output_masks[6] = 0; // disabled
    return h;
}

static tx_board_t blank_board(void)
{
    tx_board_t b;
    memset(&b, 0, sizeof(b));
    for (unsigned i = 0; i < KEY_COUNT; ++i) {
        b.keys[i] = PIN_NONE;
        b.layer[i] = UNMAPPED;
    }
    b.sda_pin = b.scl_pin = b.rgb_pin = b.extvcc_en_pin = PIN_NONE;
    b.mode_ain_pin = b.lock_pin = b.special_pin = b.battery_pin = PIN_NONE;
    b.pull = INTERNAL_PULLUP;
    b.battery = INTERNAL_VDDH;
    b.pixel_bytes = 3;
    return b;
}

int main(int argc, char **argv)
{
    static universal_config_t a, b, empty;
    assert(sizeof(config_hdr_t) == 32 && sizeof(universal_hw_cfg_t) == 256);
    assert(sizeof(universal_config_t) == 4096);
    assert(universal_crc32("123456789", 9) == UINT32_C(0xcbf43926));
    universal_hw_cfg_t hw = valid_hw();
    const uint8_t layout[] = "{\"meta\":{},\"layout\":{},\"keys\":[]}";
    assert(universal_hw_valid(&hw, 0, NULL, 0));
    assert(universal_config_build(&a, &hw, layout, sizeof(layout)-1, UINT32_MAX));
    assert(universal_config_validate(&a, sizeof(a), 0, NULL, 0));
    if (argc > 1) {
        FILE *file = fopen(argv[1], "wb");
        assert(file && fwrite(&a, 1, sizeof(a), file) == sizeof(a));
        assert(fclose(file) == 0);
    }
    assert(!memcmp(a.layout, layout, sizeof(layout)-1));
    // The legacy hardware block keeps every reserved byte zero for old tools.
    for (unsigned i = 84; i < 256; ++i)
        assert(((const uint8_t *)&a.hw)[i] == 0);

    b = a;
    b.header.generation = 0;
    b.header.crc32_payload = universal_crc32(&b.hw, sizeof(b.hw) + b.header.layout_len);
    assert(universal_config_newest(&a, &b, 0) == 1); // generation wraps
    b.header.magic = 0; // interrupted commit: keep previous page
    assert(universal_config_newest(&a, &b, 0) == 0);
    memset(&empty, 0xff, sizeof(empty));
    assert(universal_config_newest(&empty, &empty, 0) == -1); // SAFE_UNCONFIGURED
    b = a;
    b.hw.keys[1] = b.hw.keys[0] = 4;
    b.header.crc32_payload = universal_crc32(&b.hw, sizeof(b.hw) + b.header.layout_len);
    assert(!universal_config_validate(&b, sizeof(b), 0, NULL, 0));
    b = a;
    b.hw.keys[0] = 48;
    b.header.crc32_payload = universal_crc32(&b.hw, sizeof(b.hw) + b.header.layout_len);
    assert(!universal_config_validate(&b, sizeof(b), 0, NULL, 0));
    b = a;
    b.hw.mode_ain_pin = 6;
    b.hw.selector_mode = ANALOG_SELECTOR;
    b.header.crc32_payload = universal_crc32(&b.hw, sizeof(b.hw) + b.header.layout_len);
    assert(!universal_config_validate(&b, sizeof(b), 0, NULL, 0));
    b = a;
    b.hw.keys[0] = 18;
    b.header.crc32_payload = universal_crc32(&b.hw, sizeof(b.hw) + b.header.layout_len);
    assert(!universal_config_validate(&b, sizeof(b), UINT64_C(1) << 18, NULL, 0));
    b = a;
    b.layout[0] ^= 1;
    assert(!universal_config_validate(&b, sizeof(b), 0, NULL, 0));
    assert(!universal_config_validate(&a, 287, 0, NULL, 0));

    // Legacy reserved-all-zero block: HID, identity mapping, old SOCD behavior.
    universal_hw_cfg_t legacy = legacy_hw();
    tx_board_t tb;
    assert(universal_hw_valid(&legacy, 0, NULL, 0));
    assert(universal_hw_to_tx(&legacy, &tb));
    assert(!tb.outputs_mapped && !tb.xinput);
    assert(tb.outputs[4] == (1u << 4));
    layer_state_t ls = {.mode = NORMAL};
    assert(map_layer(&ls, &tb, NORMAL, 1u << 4, 1u << 4, 0).buttons == (1u << 4));
    assert(map_layer(&ls, &tb, NORMAL, 3u, 3u, 0).buttons == 0);

    // Extension: XInput flag plus output masks survive encryption-free storage.
    universal_hw_cfg_t ext = ext_hw();
    assert(universal_hw_valid(&ext, 0, NULL, 0));
    assert(universal_config_build(&b, &ext, layout, sizeof(layout)-1, 7));
    assert(universal_config_validate(&b, sizeof(b), 0, NULL, 0));
    assert(universal_hw_to_tx(&ext, &tb) && tb.outputs_mapped && tb.xinput);
    assert(tb.outputs[4] == ((1u << 0) | (1u << 4)));
    assert(tb.outputs[5] == ((1u << 1) | (1u << 4)));
    assert(tb.outputs[6] == 0);
    ls = (layer_state_t){.mode = NORMAL};
    uint32_t both = (1u << 4) | (1u << 5);
    assert(map_layer(&ls, &tb, NORMAL, both, both, 0).buttons == (1u << 4));
    assert(map_layer(&ls, &tb, NORMAL, 1u << 4, 1u << 4, 0).buttons ==
           ((1u << 0) | (1u << 4)));
    assert(map_layer(&ls, &tb, NORMAL, 0, 0, 0).buttons == 0);
    assert(map_layer(&ls, &tb, NORMAL, 1u << 6, 1u << 6, 0).buttons == 0);

    universal_hw_cfg_t hid = ext_hw();
    hid.usb_mode = CONFIG_USB_MODE_HID;
    assert(universal_hw_valid(&hid, 0, NULL, 0));
    assert(universal_hw_to_tx(&hid, &tb) && tb.outputs_mapped && !tb.xinput);

    universal_hw_cfg_t ident = legacy_hw();
    ident.ext_magic = CONFIG_EXT_MAGIC;
    ident.ext_version = CONFIG_EXT_VERSION;
    ident.usb_mode = CONFIG_USB_MODE_HID;
    ident.output_masks[0] = 1u << 0;
    ident.output_masks[1] = 1u << 1;
    ident.output_masks[4] = 1u << 4;
    assert(universal_hw_valid(&ident, 0, NULL, 0));
    assert(universal_hw_to_tx(&ident, &tb) && tb.outputs_mapped && !tb.xinput);

    // Malformed extension blocks are rejected.
    universal_hw_cfg_t bad = ext_hw();
    bad.output_masks[4] |= 1u << 23;
    assert(!universal_hw_valid(&bad, 0, NULL, 0));
    bad = ext_hw();
    bad.output_masks[7] = 1u << 4; // unassigned slot
    assert(!universal_hw_valid(&bad, 0, NULL, 0));
    bad = ext_hw();
    bad.output_masks[4] = 1u << 4;
    bad.normal_mask &= ~(1u << 4);
    assert(!universal_hw_valid(&bad, 0, NULL, 0));
    bad = ext_hw();
    bad.ext_magic = 0x57;
    assert(!universal_hw_valid(&bad, 0, NULL, 0));
    bad = ext_hw();
    bad.ext_version = 2;
    assert(!universal_hw_valid(&bad, 0, NULL, 0));
    bad = ext_hw();
    bad.ext_reserved = 1;
    assert(!universal_hw_valid(&bad, 0, NULL, 0));
    bad = ext_hw();
    bad.usb_mode = 2;
    assert(!universal_hw_valid(&bad, 0, NULL, 0));
    bad = ext_hw();
    bad.reserved[0] = 1;
    assert(!universal_hw_valid(&bad, 0, NULL, 0));
    bad = legacy_hw();
    bad.output_masks[4] = 1u << 4; // masks without the extension marker
    assert(!universal_hw_valid(&bad, 0, NULL, 0));
    bad = ext_hw();
    bad.ext_magic = 0;
    bad.ext_version = 0;
    bad.usb_mode = 0;
    bad.output_masks[4] = 0;
    bad.output_masks[5] = 0;
    assert(universal_hw_valid(&bad, 0, NULL, 0)); // all-zero tail = legacy identity

    // Encoding: legacy/identity HID stays byte-compatible with old firmware.
    tx_board_t src = blank_board();
    src.keys[0] = 0;
    src.keys[1] = 1;
    src.keys[4] = 4;
    src.normal_mask = (1u << 0) | (1u << 1) | (1u << 4);
    universal_hw_cfg_t out;
    universal_hw_from_tx(&out, &src, 0, 5, 0, 0);
    const uint8_t *raw = (const uint8_t *)&out;
    for (unsigned i = 84; i < 256; ++i) assert(raw[i] == 0);
    assert(universal_hw_valid(&out, 0, NULL, 0));
    src.outputs_mapped = true;
    src.outputs[0] = 1u << 0;
    src.outputs[1] = 1u << 1;
    src.outputs[4] = 1u << 4;
    universal_hw_from_tx(&out, &src, 0, 5, 0, 0);
    for (unsigned i = 84; i < 256; ++i) assert(raw[i] == 0);

    // XInput alone, or a non-identity HID map, emits the extension block.
    src.outputs_mapped = false;
    src.xinput = true;
    universal_hw_from_tx(&out, &src, 0, 5, 0, 0);
    assert(out.ext_magic == 0x58 && out.ext_version == 1);
    assert(out.usb_mode == CONFIG_USB_MODE_XINPUT && out.ext_reserved == 0);
    assert(out.output_masks[0] == (1u << 0) && out.output_masks[1] == (1u << 1));
    assert(out.output_masks[4] == (1u << 4) && out.output_masks[2] == 0);
    assert(universal_hw_valid(&out, 0, NULL, 0));
    src.xinput = false;
    src.outputs_mapped = true;
    src.outputs[4] = 0; // disabled slot is non-identity
    universal_hw_from_tx(&out, &src, 0, 5, 0, 0);
    assert(out.ext_magic == 0x58 && out.usb_mode == CONFIG_USB_MODE_HID);
    assert(out.output_masks[4] == 0 && out.output_masks[0] == (1u << 0));
    assert(universal_hw_valid(&out, 0, NULL, 0));

    // Full extension round trip reproduces the shared wire layout exactly.
    src = blank_board();
    src.keys[4] = 4;
    src.keys[5] = 5;
    src.keys[6] = 6;
    src.normal_mask = (1u << 4) | (1u << 5) | (1u << 6);
    src.outputs_mapped = true;
    src.outputs[4] = (1u << 0) | (1u << 4);
    src.outputs[5] = (1u << 1) | (1u << 4);
    src.xinput = true;
    universal_hw_from_tx(&out, &src, 0, 5, 0, 0);
    universal_hw_cfg_t expected = ext_hw();
    assert(!memcmp(&out, &expected, sizeof(out)));
    raw = (const uint8_t *)&out;
    assert(raw[84] == 0x58 && raw[85] == 1 && raw[86] == 1 && raw[87] == 0);
    assert(raw[88 + 4 * 4] == 0x11 && raw[88 + 4 * 4 + 1] == 0);
    assert(raw[88 + 4 * 4 + 2] == 0 && raw[88 + 4 * 4 + 3] == 0);
    for (unsigned i = 0; i < sizeof(out.reserved); ++i) assert(out.reserved[i] == 0);
    assert(universal_hw_valid(&out, 0, NULL, 0));

    puts("universal config layout, CRC, validation and generation tests passed");
    return 0;
}
