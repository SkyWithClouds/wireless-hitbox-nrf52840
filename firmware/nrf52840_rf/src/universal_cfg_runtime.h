#pragma once
#include "universal_cfg.h"

bool universal_cfg_load(void);
bool universal_cfg_is_active(void);
bool universal_cfg_take_apply_pending(void);
bool universal_cfg_read(uint16_t offset, uint8_t *out, uint16_t length);
bool universal_cfg_write_begin(uint16_t payload_length, uint32_t crc32);
bool universal_cfg_write_chunk(uint16_t offset, const uint8_t *data, uint8_t length);
uint8_t universal_cfg_write_commit(uint32_t *generation);
bool universal_cfg_erase(void);
uint32_t universal_cfg_generation(void);
uint16_t universal_cfg_layout_length(void);
const uint8_t *universal_cfg_layout(void);
