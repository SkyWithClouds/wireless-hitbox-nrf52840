#include "universal_cfg.h"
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
    puts("universal config layout, CRC, validation and generation tests passed");
    return 0;
}
