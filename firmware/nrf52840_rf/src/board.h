#pragma once
#include <stdbool.h>
#include <stdint.h>

enum { KEY_COUNT=23, PIN_NONE=-1, GPIO_COUNT=48, MAX_PIXELS=48 };
#define P0(n) ((n)>=0 && (n)<32 ? (n) : GPIO_COUNT)
#define P1(n) ((n)>=0 && (n)<16 ? 32+(n) : GPIO_COUNT)
enum key_pull { EXTERNAL_PULLUP, INTERNAL_PULLUP };
enum selector { NO_SELECTOR, ANALOG_SELECTOR, GPIO_SELECTOR };
enum battery_source { INTERNAL_VDDH, EXTERNAL_AIN };
enum panel { SSD1306, SH1106 };
enum binding { UNMAPPED, OPTIONS, SHARE, HOME, TOUCHPAD, CAPTURE, PAIR, RGB_TOGGLE, OLED_TOGGLE };
typedef struct {
    int keys[KEY_COUNT], sda_pin, scl_pin, rgb_pin, extvcc_en_pin;
    enum key_pull pull;
    bool lf_xtal; // select internal RC when absent or XL1/XL2 are claimed
    enum panel panel;
    unsigned oled_address, led_count, pixel_bytes; // GRB=3, GRBW=4
    enum selector selector;
    int mode_ain_pin, lock_pin, special_pin; // digital switches active low, lock wins
    unsigned normal_max, special_min, special_max, lock_min, valid_max; // mV
    enum battery_source battery;
    int battery_pin;
    unsigned divider_num, divider_den; // external source voltage / pin voltage
    uint32_t normal_mask;
    enum binding layer[KEY_COUNT]; // one action per physical input
    uint32_t outputs[KEY_COUNT]; // per physical slot logical action bitmask
    bool outputs_mapped; // true only when the config extension is present
    bool xinput; // USB output mode: false=HID, true=XInput
#ifdef TX_UNIVERSAL
    uint8_t rgb_max_ma, debounce_ms, deep_sleep_min;
#endif
} tx_board_t;
#ifdef TX_UNIVERSAL
extern tx_board_t tx_board;
#else
extern const tx_board_t tx_board;
#endif
bool board_valid(const tx_board_t *b,uint64_t *pins);
int ain_index(int pin);
