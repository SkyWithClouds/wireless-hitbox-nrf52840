#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct { uint8_t functions, battery; bool locked; } expansion_t;
void board_init(void);
uint32_t board_keys(void);
bool interrupt_low(void);
void board_arm_wakeup(uint32_t raw, bool expander_irq);
bool board_expansion(expansion_t *state, bool sample_battery);
