#pragma once

#include "board.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define CONFIG_PAGE_SIZE 4096u
#define CONFIG_MAGIC UINT32_C(0x31434248)
#define CONFIG_SCHEMA_VER 1u
#define CONFIG_HW_LEN 256u
#define CONFIG_LAYOUT_MAX 3808u
#define CONFIG_PAYLOAD_OFFSET 32u
#define CONFIG_EXT_MAGIC 0x58u
#define CONFIG_EXT_VERSION 1u
#define CONFIG_USB_MODE_HID 0u
#define CONFIG_USB_MODE_XINPUT 1u
#define CONFIG_OUTPUT_ACTION_MASK UINT32_C(0x7fffff)

typedef struct {
    uint32_t magic;
    uint16_t schema_ver;
    uint16_t hw_len;
    uint32_t generation;
    uint16_t layout_len;
    uint16_t flags;
    uint32_t crc32_payload;
    uint8_t reserved[12];
} config_hdr_t;
_Static_assert(sizeof(config_hdr_t) == 32, "config header must be 32 bytes");

typedef struct {
    int8_t keys[23];
    uint8_t layer[23];
    uint8_t pull, lf_xtal;
    uint32_t normal_mask;
    int8_t sda_pin, scl_pin;
    uint8_t oled_panel, oled_addr;
    int8_t rgb_pin;
    uint8_t rgb_count, rgb_pixel_bytes, rgb_max_ma;
    int8_t extvcc_en_pin;
    uint8_t selector_mode;
    int8_t mode_ain_pin, lock_pin, special_pin;
    uint8_t battery_mode;
    int8_t battery_pin;
    uint8_t socd_mode;
    uint16_t normal_max_mv, special_min_mv, special_max_mv;
    uint16_t lock_min_mv, valid_max_mv, battery_div_num, battery_div_den;
    uint8_t debounce_ms, deep_sleep_min;
    uint8_t ext_magic; // 0x54: 0x58 marks the output-map/usb-mode extension
    uint8_t ext_version; // 0x55: 1
    uint8_t usb_mode; // 0x56: 0=HID, 1=XInput
    uint8_t ext_reserved; // 0x57: must be zero
    uint32_t output_masks[KEY_COUNT]; // 0x58..0xB3: little-endian logical action masks
    uint8_t reserved[76]; // 0xB4..0xFF: must be zero
} universal_hw_cfg_t;
_Static_assert(sizeof(universal_hw_cfg_t) == CONFIG_HW_LEN, "hardware block must be 256 bytes");
_Static_assert(offsetof(universal_hw_cfg_t, normal_mask) == 0x30, "normal mask offset");
_Static_assert(offsetof(universal_hw_cfg_t, debounce_ms) == 0x52, "debounce offset");
_Static_assert(offsetof(universal_hw_cfg_t, keys) == 0x00, "keys offset");
_Static_assert(offsetof(universal_hw_cfg_t, layer) == 0x17, "layers offset");
_Static_assert(offsetof(universal_hw_cfg_t, sda_pin) == 0x34, "OLED pins offset");
_Static_assert(offsetof(universal_hw_cfg_t, rgb_pin) == 0x38, "RGB offset");
_Static_assert(offsetof(universal_hw_cfg_t, extvcc_en_pin) == 0x3c, "EXTVCC offset");
_Static_assert(offsetof(universal_hw_cfg_t, battery_mode) == 0x41, "battery mode offset");
_Static_assert(offsetof(universal_hw_cfg_t, ext_magic) == 0x54, "extension magic offset");
_Static_assert(offsetof(universal_hw_cfg_t, ext_version) == 0x55, "extension version offset");
_Static_assert(offsetof(universal_hw_cfg_t, usb_mode) == 0x56, "USB mode offset");
_Static_assert(offsetof(universal_hw_cfg_t, ext_reserved) == 0x57, "extension reserved offset");
_Static_assert(offsetof(universal_hw_cfg_t, output_masks) == 0x58, "output masks offset");
_Static_assert(offsetof(universal_hw_cfg_t, reserved) == 0xB4, "hardware reserved offset");

typedef struct {
    config_hdr_t header;
    universal_hw_cfg_t hw;
    uint8_t layout[CONFIG_LAYOUT_MAX];
} universal_config_t;
_Static_assert(sizeof(universal_config_t) == CONFIG_PAGE_SIZE, "config page must be 4096 bytes");

uint32_t universal_crc32(const void *data, size_t length);
void universal_hw_from_tx(universal_hw_cfg_t *dst, const tx_board_t *src,
                          uint8_t socd_mode, uint8_t debounce_ms, uint8_t deep_sleep_min,
                          uint8_t rgb_max_ma);
bool universal_hw_to_tx(const universal_hw_cfg_t *src, tx_board_t *dst);
bool universal_hw_valid(const universal_hw_cfg_t *hw, uint64_t pselreset_mask,
                        char *error, size_t error_capacity);
bool universal_config_build(universal_config_t *dst, const universal_hw_cfg_t *hw,
                            const uint8_t *layout, size_t layout_len,
                            uint32_t generation);
bool universal_config_validate(const universal_config_t *cfg, size_t available,
                               uint64_t pselreset_mask, char *error,
                               size_t error_capacity);
int universal_config_newest(const universal_config_t *a, const universal_config_t *b,
                            uint64_t pselreset_mask);

