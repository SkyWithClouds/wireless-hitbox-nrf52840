#pragma once
#include "layers.h"
#include "nrf52840.h"
#include "nrf52840_bitfields.h"

enum { BATTERY_SRC_NONE=0, BATTERY_SRC_INTERNAL_VDDH=1, BATTERY_SRC_EXTERNAL_AIN=2 };
typedef struct {
    uint16_t raw_mv;
    uint32_t mv;
    uint8_t source;
    uint8_t percent;
} board_battery_sample_t;
bool board_init(void);
void board_safe_isolate(void);
void board_probe(bool enable);
uint32_t board_keys(void);
void board_arm_wakeup(uint32_t raw,unsigned switches);
unsigned board_switches(void);
enum tx_mode board_sample_mode(void);
bool board_battery_measure(board_battery_sample_t *sample);
bool board_battery(uint8_t *percent);
static inline NRF_GPIO_Type *gpio_port(int pin){return pin<32?NRF_P0:NRF_P1;}
void gpio_isolate(int pin);
void gpio_output(int pin,bool high);
void ui_update(bool oled,bool rgb,enum tx_mode mode,unsigned battery);
void ui_sleep(void);
