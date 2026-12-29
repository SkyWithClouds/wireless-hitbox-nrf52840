#include "universal_cfg_runtime.h"
#ifndef HOST_JOURNAL
#include "tx_io.h"
#endif
#include <string.h>

extern uint32_t __config_a[], __config_b[];
tx_board_t tx_board;
static volatile uint32_t *const flash_pages[2] = {__config_a, __config_b};
static universal_config_t pages[2] __attribute__((aligned(4)));
static universal_config_t pending __attribute__((aligned(4)));
static uint8_t staging[CONFIG_PAGE_SIZE];
static uint8_t staging_seen[(CONFIG_HW_LEN + CONFIG_LAYOUT_MAX + 7u) / 8u];
static uint32_t expected_crc;
static uint16_t expected_length, received_high;
static bool write_open, active_valid, apply_pending;
static int active_page = -1;
#ifdef HOST_JOURNAL
extern bool erase_page(volatile uint32_t *);
extern bool program(volatile uint32_t *,uint32_t);
#else
static void mode(uint32_t value)
{
    NRF_NVMC->CONFIG=value;
    while(!NRF_NVMC->READY){}
    __DSB();
}
static bool erase_page(volatile uint32_t *dst)
{
    mode(NVMC_CONFIG_WEN_Een);
    NRF_NVMC->ERASEPAGE=(uintptr_t)dst;
    while(!NRF_NVMC->READY){}
    mode(NVMC_CONFIG_WEN_Ren);
    for(unsigned i=0;i<1024;i++)if(dst[i]!=UINT32_MAX)return false;
    return true;
}
static bool program(volatile uint32_t *dst,uint32_t word)
{
    *dst=word;
    while(!NRF_NVMC->READY){}
    return *dst==word;
}
#endif

static uint64_t reset_mask(void)
{
    uint64_t mask = 0;
#ifndef HOST_JOURNAL
    for (unsigned i = 0; i < 2; ++i)
        if (NRF_UICR->PSELRESET[i] < GPIO_COUNT) mask |= UINT64_C(1) << NRF_UICR->PSELRESET[i];
#endif
    return mask;
}

static void snapshot(unsigned page, universal_config_t *dst)
{
    volatile uint32_t *src = flash_pages[page];
    for (unsigned i=0;i<sizeof(*dst)/4;i++){
        uint32_t word=src[i];
        memcpy((uint8_t *)dst+i*4,&word,4);
    }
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

bool universal_cfg_is_active(void){return active_valid;}
bool universal_cfg_take_apply_pending(void){bool pending=apply_pending;apply_pending=false;return pending;}

bool universal_cfg_read(uint16_t offset, uint8_t *out, uint16_t length)
{
    if (!active_valid || (uint32_t)offset + length > CONFIG_HW_LEN + pages[active_page].header.layout_len)
        return false;
    memcpy(out, (const uint8_t *)&pages[active_page] + 32 + offset, length);
    return true;
}

bool universal_cfg_write_begin(uint16_t length, uint32_t crc)
{
    write_open=false;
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

static bool verified_words(volatile uint32_t *dst,unsigned start,unsigned end)
{
    for(unsigned i=start;i<end;i++){
        uint32_t word;
        memcpy(&word,(uint8_t *)&pending+4*i,4);
        if(!program(dst+i,word)||dst[i]!=word)return false;
    }
    return true;
}

static bool store(volatile uint32_t *dst)
{
    if(!erase_page(dst))return false;
#ifndef HOST_JOURNAL
    mode(NVMC_CONFIG_WEN_Wen);
#endif
    unsigned end=(32+CONFIG_HW_LEN+pending.header.layout_len+3)/4;
    // The final word makes a fully verified payload and header visible.
    bool ok=verified_words(dst,8,end) && verified_words(dst,1,8) && verified_words(dst,0,1);
#ifndef HOST_JOURNAL
    mode(NVMC_CONFIG_WEN_Ren);
#endif
    return ok;
}

uint8_t universal_cfg_write_commit(uint32_t *generation)
{
    if (!write_open) return 6;
    if (received_high != expected_length) return 1;
    if (universal_crc32(staging, expected_length) != expected_crc) return 2;
    for (unsigned i = 0; i < expected_length; ++i)
        if (!(staging_seen[i >> 3] & (uint8_t)(1u << (i & 7)))) return 1;
    static universal_hw_cfg_t hw;
    memcpy(&hw,staging,sizeof(hw));
    if (!universal_hw_valid(&hw, reset_mask(), NULL, 0)) return 3;
    unsigned layout_len = expected_length - CONFIG_HW_LEN;
    uint32_t next = active_valid ? pages[active_page].header.generation + 1u : 1u;
    if (!universal_config_build(&pending, &hw, staging + CONFIG_HW_LEN, layout_len, next)) return 3;
    unsigned dst_index = active_page == 0 ? 1u : 0u;
    write_open=false;
    if(!store(flash_pages[dst_index]))return 4;
    snapshot(dst_index, &pages[dst_index]);
    if(memcmp(&pending,&pages[dst_index],sizeof(pending)))return 4;
    if (!universal_config_validate(&pages[dst_index], sizeof(pages[dst_index]), reset_mask(), NULL, 0)) return 4;
    active_page = (int)dst_index;
    active_valid = true;
    apply_pending = true;
    if (generation) *generation = next;
    return 0;
}

bool universal_cfg_erase(void)
{
    write_open=false;
    unsigned last=active_page==1;
    bool ok=erase_page(flash_pages[1-last]) && erase_page(flash_pages[last]);
    universal_cfg_load();
    apply_pending=true;
    return ok && !active_valid;
}

uint32_t universal_cfg_generation(void)
{ return active_valid ? pages[active_page].header.generation : 0; }
uint16_t universal_cfg_layout_length(void)
{ return active_valid ? pages[active_page].header.layout_len : 0; }
const uint8_t *universal_cfg_layout(void)
{ return active_valid ? pages[active_page].layout : NULL; }
