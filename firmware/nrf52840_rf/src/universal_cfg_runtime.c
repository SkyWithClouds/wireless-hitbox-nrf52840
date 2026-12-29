#include "universal_cfg_runtime.h"
#include "nrf52840.h"
#include "nrf52840_bitfields.h"
#include <string.h>

extern uint32_t __config_a[], __config_b[];
tx_board_t tx_board;
static volatile uint32_t *const flash_pages[2] = {__config_a, __config_b};
static universal_config_t pages[2] __attribute__((aligned(4)));
static universal_config_t pending __attribute__((aligned(4)));
static uint8_t staging[CONFIG_HW_LEN + CONFIG_LAYOUT_MAX] __attribute__((aligned(4)));
static uint8_t staging_seen[(CONFIG_HW_LEN + CONFIG_LAYOUT_MAX + 7u) / 8u];
static uint32_t expected_crc;
static uint16_t expected_length, received_high;
static bool write_open, active_valid;
static int active_page = -1;

static uint64_t reset_mask(void)
{
    uint64_t mask = 0;
    for (unsigned i = 0; i < 2; ++i)
        if (NRF_UICR->PSELRESET[i] < GPIO_COUNT) mask |= UINT64_C(1) << NRF_UICR->PSELRESET[i];
    return mask;
}

static void snapshot(unsigned page, universal_config_t *dst)
{
    volatile uint32_t *src = flash_pages[page];
    uint32_t *words = (uint32_t *)dst;
    for (unsigned i = 0; i < sizeof(*dst) / 4; ++i) words[i] = src[i];
}

bool universal_cfg_load(void)
{
    snapshot(0, &pages[0]);
    snapshot(1, &pages[1]);
    active_page = universal_config_newest(&pages[0], &pages[1], reset_mask());
    active_valid = active_page >= 0;
    if (!active_valid) {
        memset(&tx_board, 0, sizeof(tx_board));
        for (unsigned i = 0; i < KEY_COUNT; ++i) {
            tx_board.keys[i] = PIN_NONE;
            tx_board.layer[i] = UNMAPPED;
        }
        tx_board.sda_pin = tx_board.scl_pin = tx_board.rgb_pin = tx_board.extvcc_en_pin = PIN_NONE;
        tx_board.mode_ain_pin = tx_board.lock_pin = tx_board.special_pin = tx_board.battery_pin = PIN_NONE;
        tx_board.battery = INTERNAL_VDDH;
        return false;
    }
    universal_config_t *cfg = &pages[active_page];
    universal_hw_to_tx(&cfg->hw, &tx_board);
    return true;
}

bool universal_cfg_read(uint16_t offset, uint8_t *out, uint16_t length)
{
    if (!active_valid || (uint32_t)offset + length > CONFIG_HW_LEN + pages[active_page].header.layout_len)
        return false;
    memcpy(out, (const uint8_t *)&pages[active_page].hw + offset, length);
    return true;
}

bool universal_cfg_write_begin(uint16_t length, uint32_t crc)
{
    if (length < CONFIG_HW_LEN || length > CONFIG_HW_LEN + CONFIG_LAYOUT_MAX) return false;
    memset(staging, 0, sizeof(staging));
    memset(staging_seen, 0, sizeof(staging_seen));
    expected_length = length;
    expected_crc = crc;
    received_high = 0;
    write_open = true;
    return true;
}

bool universal_cfg_write_chunk(uint16_t offset, const uint8_t *data, uint8_t length)
{
    if (!write_open || !length || (uint32_t)offset + length > expected_length) return false;
    memcpy(staging + offset, data, length);
    for (unsigned i = 0; i < length; ++i) staging_seen[(offset + i) >> 3] |= (uint8_t)(1u << ((offset + i) & 7));
    if ((uint16_t)(offset + length) > received_high) received_high = (uint16_t)(offset + length);
    return true;
}

static bool flash_ready(void)
{
    while (!NRF_NVMC->READY) {}
    return true;
}

bool universal_cfg_write_commit(uint32_t *generation)
{
    if (!write_open || received_high != expected_length || universal_crc32(staging, expected_length) != expected_crc)
        return false;
    for (unsigned i = 0; i < expected_length; ++i)
        if (!(staging_seen[i >> 3] & (uint8_t)(1u << (i & 7)))) return false;
    universal_hw_cfg_t *hw = (universal_hw_cfg_t *)staging;
    if (!universal_hw_valid(hw, reset_mask(), NULL, 0)) return false;
    unsigned layout_len = expected_length - CONFIG_HW_LEN;
    uint32_t next = active_valid ? pages[active_page].header.generation + 1u : 1u;
    if (!universal_config_build(&pending, hw, staging + CONFIG_HW_LEN, layout_len, next)) return false;
    unsigned dst_index = active_page == 0 ? 1u : 0u;
    volatile uint32_t *dst = flash_pages[dst_index];
    NRF_NVMC->CONFIG = NVMC_CONFIG_WEN_Een;
    flash_ready(); NRF_NVMC->ERASEPAGE = (uintptr_t)dst; flash_ready();
    NRF_NVMC->CONFIG = NVMC_CONFIG_WEN_Wen; flash_ready();
    const uint32_t *src = (const uint32_t *)&pending;
    // Payload is written first. Header word zero is the commit marker and is last.
    for (unsigned i = 8; i < (CONFIG_PAYLOAD_OFFSET + CONFIG_HW_LEN + layout_len) / 4; ++i) {
        dst[i] = src[i]; flash_ready();
    }
    for (unsigned i = 1; i < 8; ++i) { dst[i] = src[i]; flash_ready(); }
    dst[0] = src[0]; flash_ready();
    NRF_NVMC->CONFIG = NVMC_CONFIG_WEN_Ren; flash_ready(); __DSB();
    snapshot(dst_index, &pages[dst_index]);
    if (!universal_config_validate(&pages[dst_index], sizeof(pages[dst_index]), reset_mask(), NULL, 0)) return false;
    active_page = (int)dst_index;
    active_valid = true;
    universal_hw_to_tx(&pages[dst_index].hw, &tx_board);
    write_open = false;
    if (generation) *generation = next;
    return true;
}

void universal_cfg_erase(void)
{
    NRF_NVMC->CONFIG = NVMC_CONFIG_WEN_Een; flash_ready();
    NRF_NVMC->ERASEPAGE = (uintptr_t)flash_pages[0]; flash_ready();
    NRF_NVMC->ERASEPAGE = (uintptr_t)flash_pages[1]; flash_ready();
    NRF_NVMC->CONFIG = NVMC_CONFIG_WEN_Ren; flash_ready(); __DSB();
    active_page = -1;
    active_valid = false;
    (void)universal_cfg_load();
}

uint32_t universal_cfg_generation(void)
{ return active_valid ? pages[active_page].header.generation : 0; }
uint16_t universal_cfg_layout_length(void)
{ return active_valid ? pages[active_page].header.layout_len : 0; }
const uint8_t *universal_cfg_layout(void)
{ return active_valid ? pages[active_page].layout : NULL; }
