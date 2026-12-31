#include "universal_cfg.h"

#include <string.h>

uint32_t universal_crc32(const void *data, size_t length)
{
    const uint8_t *p = data;
    uint32_t crc = UINT32_MAX;
    while (length--) {
        crc ^= *p++;
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ ((0u - (crc & 1u)) & UINT32_C(0xedb88320));
    }
    return ~crc;
}

void universal_hw_from_tx(universal_hw_cfg_t *d, const tx_board_t *s,
                          uint8_t socd, uint8_t debounce, uint8_t deep_sleep,
                          uint8_t rgb_max_ma)
{
    memset(d, 0, sizeof(*d));
    for (unsigned i = 0; i < KEY_COUNT; ++i) {
        d->keys[i] = (int8_t)s->keys[i];
        d->layer[i] = (uint8_t)s->layer[i];
    }
    d->pull = (uint8_t)s->pull;
    d->lf_xtal = s->lf_xtal;
    d->normal_mask = s->normal_mask;
    d->sda_pin = (int8_t)s->sda_pin;
    d->scl_pin = (int8_t)s->scl_pin;
    d->oled_panel = (uint8_t)s->panel;
    d->oled_addr = (uint8_t)s->oled_address;
    d->rgb_pin = (int8_t)s->rgb_pin;
    d->rgb_count = (uint8_t)s->led_count;
    d->rgb_pixel_bytes = (uint8_t)s->pixel_bytes;
    d->rgb_max_ma = rgb_max_ma;
    d->extvcc_en_pin = (int8_t)s->extvcc_en_pin;
    d->selector_mode = (uint8_t)s->selector;
    d->mode_ain_pin = (int8_t)s->mode_ain_pin;
    d->lock_pin = (int8_t)s->lock_pin;
    d->special_pin = (int8_t)s->special_pin;
    d->battery_mode = (uint8_t)s->battery;
    d->battery_pin = (int8_t)s->battery_pin;
    d->normal_max_mv = (uint16_t)s->normal_max;
    d->special_min_mv = (uint16_t)s->special_min;
    d->special_max_mv = (uint16_t)s->special_max;
    d->lock_min_mv = (uint16_t)s->lock_min;
    d->valid_max_mv = (uint16_t)s->valid_max;
    d->battery_div_num = (uint16_t)s->divider_num;
    d->battery_div_den = (uint16_t)s->divider_den;
    d->socd_mode = socd;
    d->debounce_ms = debounce;
    d->deep_sleep_min = deep_sleep;
    uint32_t masks[KEY_COUNT];
    bool extend = s->xinput;
    for (unsigned i = 0; i < KEY_COUNT; ++i) {
        bool assigned = s->keys[i] != PIN_NONE && (s->normal_mask & (1u << i));
        uint32_t identity = assigned ? (1u << i) : 0u;
        uint32_t mask = s->outputs_mapped && assigned
            ? (s->outputs[i] & CONFIG_OUTPUT_ACTION_MASK) : identity;
        masks[i] = mask;
        if (mask != identity) extend = true;
    }
    if (extend) {
        d->ext_magic = CONFIG_EXT_MAGIC;
        d->ext_version = CONFIG_EXT_VERSION;
        d->usb_mode = s->xinput ? CONFIG_USB_MODE_XINPUT : CONFIG_USB_MODE_HID;
        for (unsigned i = 0; i < KEY_COUNT; ++i) d->output_masks[i] = masks[i];
    }
}

bool universal_hw_to_tx(const universal_hw_cfg_t *s, tx_board_t *d)
{
    memset(d, 0, sizeof(*d));
    for (unsigned i = 0; i < KEY_COUNT; ++i) {
        d->keys[i] = s->keys[i];
        d->layer[i] = (enum binding)s->layer[i];
    }
    d->pull = (enum key_pull)s->pull;
    d->lf_xtal = s->lf_xtal != 0;
    d->normal_mask = s->normal_mask;
    d->sda_pin = s->sda_pin;
    d->scl_pin = s->scl_pin;
    d->panel = (enum panel)s->oled_panel;
    d->oled_address = s->oled_addr;
    d->rgb_pin = s->rgb_pin;
    d->led_count = s->rgb_count;
    d->pixel_bytes = s->rgb_pixel_bytes;
    d->extvcc_en_pin = s->extvcc_en_pin;
    d->selector = (enum selector)s->selector_mode;
    d->mode_ain_pin = s->mode_ain_pin;
    d->lock_pin = s->lock_pin;
    d->special_pin = s->special_pin;
    d->normal_max = s->normal_max_mv;
    d->special_min = s->special_min_mv;
    d->special_max = s->special_max_mv;
    d->lock_min = s->lock_min_mv;
    d->valid_max = s->valid_max_mv;
    d->battery = (enum battery_source)s->battery_mode;
    d->battery_pin = s->battery_pin;
    d->divider_num = s->battery_div_num;
    d->divider_den = s->battery_div_den;
    bool ext = s->ext_magic == CONFIG_EXT_MAGIC &&
               s->ext_version == CONFIG_EXT_VERSION &&
               s->ext_reserved == 0 &&
               s->usb_mode <= CONFIG_USB_MODE_XINPUT;
    d->outputs_mapped = ext;
    d->xinput = ext && s->usb_mode == CONFIG_USB_MODE_XINPUT;
    for (unsigned i = 0; i < KEY_COUNT; ++i) {
        if (ext) d->outputs[i] = s->output_masks[i] & CONFIG_OUTPUT_ACTION_MASK;
        else if (s->keys[i] != PIN_NONE && (s->normal_mask & (1u << i)))
            d->outputs[i] = 1u << i;
    }
#ifdef TX_UNIVERSAL
    d->rgb_max_ma = s->rgb_max_ma;
    d->debounce_ms = s->debounce_ms;
    d->deep_sleep_min = s->deep_sleep_min;
#endif
    return true;
}

static bool fail(char *error, size_t cap, const char *message)
{
    if (error && cap) {
        size_t n = strlen(message);
        if(n >= cap)n=cap-1;
        memcpy(error,message,n);error[n]=0;
    }
    return false;
}

bool universal_hw_valid(const universal_hw_cfg_t *hw, uint64_t reset_mask,
                        char *error, size_t cap)
{
    tx_board_t board;
    universal_hw_to_tx(hw, &board);
    uint64_t pins = 0;
    if (!board_valid(&board, &pins)) return fail(error, cap, "invalid or conflicting GPIO configuration");
    if(hw->lf_xtal>1 || hw->deep_sleep_min>120 || hw->oled_panel>1 ||
       (hw->sda_pin<0 && hw->oled_addr) ||
       (hw->rgb_max_ma && hw->rgb_max_ma<2*hw->rgb_count) ||
       (hw->selector_mode==ANALOG_SELECTOR && !hw->normal_max_mv))
        return fail(error,cap,"invalid peripheral parameters");
    if((pins & (1ull<<13)) && hw->extvcc_en_pin!=13)
        return fail(error,cap,"P0.13 is reserved for EXTVCC");
    if (pins & (reset_mask | (1ull<<18))) return fail(error, cap, "GPIO conflicts with active PSELRESET");
    if (hw->lf_xtal && (pins & UINT64_C(3))) return fail(error, cap, "P0.00/P0.01 conflict with LF crystal");
    if (hw->socd_mode != 0) return fail(error, cap, "invalid SOCD mode");
    if (hw->debounce_ms < 1 || hw->debounce_ms > 10) return fail(error, cap, "debounce_ms must be 1..10");
    if (hw->rgb_max_ma > 120) return fail(error, cap, "rgb_max_ma must be <=120");
    if (hw->rgb_pixel_bytes != 3 && hw->rgb_pixel_bytes != 4)
        return fail(error, cap, "rgb_pixel_bytes must be 3 or 4");
    for (unsigned i = 0; i < sizeof(hw->reserved); ++i)
        if (hw->reserved[i]) return fail(error, cap, "reserved hardware bytes must be zero");
    bool marked = hw->ext_magic || hw->ext_version || hw->usb_mode || hw->ext_reserved;
    bool mapped = false;
    for (unsigned i = 0; i < KEY_COUNT; ++i)
        if (hw->output_masks[i]) mapped = true;
    if (!marked) {
        if (mapped) return fail(error, cap, "hardware extension marker is missing");
    } else {
        if (hw->ext_magic != CONFIG_EXT_MAGIC || hw->ext_version != CONFIG_EXT_VERSION)
            return fail(error, cap, "unsupported hardware extension");
        if (hw->ext_reserved) return fail(error, cap, "reserved hardware bytes must be zero");
        if (hw->usb_mode > CONFIG_USB_MODE_XINPUT)
            return fail(error, cap, "invalid USB output mode");
        for (unsigned i = 0; i < KEY_COUNT; ++i) {
            uint32_t mask = hw->output_masks[i];
            if (mask & ~CONFIG_OUTPUT_ACTION_MASK)
                return fail(error, cap, "invalid output mapping mask");
            if (mask && (hw->keys[i] == PIN_NONE || !(hw->normal_mask & (1u << i))))
                return fail(error, cap, "output mapping on an unassigned slot");
        }
    }
    if (error && cap) error[0] = '\0';
    return true;
}

bool universal_config_build(universal_config_t *dst, const universal_hw_cfg_t *hw,
                            const uint8_t *layout, size_t length, uint32_t generation)
{
    if (length > CONFIG_LAYOUT_MAX || (!layout && length)) return false;
    memset(dst, 0xff, sizeof(*dst));
    dst->header = (config_hdr_t){0};
    dst->header.schema_ver = CONFIG_SCHEMA_VER;
    dst->header.hw_len = CONFIG_HW_LEN;
    dst->header.generation = generation;
    dst->header.layout_len = (uint16_t)length;
    dst->header.flags = 0;
    dst->header.magic = CONFIG_MAGIC;
    memcpy(&dst->hw, hw, sizeof(*hw));
    if (length) memcpy(dst->layout, layout, length);
    dst->header.crc32_payload = universal_crc32((uint8_t *)dst+32, sizeof(dst->hw) + length);
    return true;
}

bool universal_config_validate(const universal_config_t *cfg, size_t available,
                               uint64_t reset_mask, char *error, size_t cap)
{
    if (available < CONFIG_PAGE_SIZE) return fail(error, cap, "truncated config header");
    const config_hdr_t *h = &cfg->header;
    if (h->magic != CONFIG_MAGIC || h->schema_ver != CONFIG_SCHEMA_VER ||
        h->hw_len != CONFIG_HW_LEN || h->flags != 0)
        return fail(error, cap, "unsupported config header");
    if (h->layout_len > CONFIG_LAYOUT_MAX || available < CONFIG_PAYLOAD_OFFSET + CONFIG_HW_LEN + h->layout_len)
        return fail(error, cap, "invalid layout length");
    for (unsigned i = 0; i < sizeof(h->reserved); ++i)
        if (h->reserved[i]) return fail(error, cap, "reserved header bytes must be zero");
    if (h->crc32_payload != universal_crc32((const uint8_t *)cfg+32, CONFIG_HW_LEN + h->layout_len))
        return fail(error, cap, "config CRC-32 mismatch");
    const uint8_t *page = (const uint8_t *)cfg;
    for (size_t i = CONFIG_PAYLOAD_OFFSET + CONFIG_HW_LEN + h->layout_len; i < CONFIG_PAGE_SIZE; ++i)
        if (page[i] != 0xff) return fail(error, cap, "unused config tail must remain erased");
    return universal_hw_valid(&cfg->hw, reset_mask, error, cap);
}

int universal_config_newest(const universal_config_t *a, const universal_config_t *b,
                            uint64_t reset_mask)
{
    bool va = universal_config_validate(a, sizeof(*a), reset_mask, NULL, 0);
    bool vb = universal_config_validate(b, sizeof(*b), reset_mask, NULL, 0);
    if (!va) return vb ? 1 : -1;
    if (!vb) return 0;
    uint32_t delta = b->header.generation - a->header.generation;
    return delta && delta < UINT32_C(0x80000000) ? 1 : 0;
}
