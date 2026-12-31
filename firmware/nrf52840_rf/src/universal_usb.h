#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "usb_config_hid.h"
#include "wired_usb.h"
void universal_usb_init(void);
void universal_usb_service(void);
extern volatile bool universal_usb_requested;
bool universal_usb_present(void);
bool universal_usb_active(void);
bool universal_usb_probing(void);
void universal_usb_stop(void);
void universal_usb_snapshot(uint32_t keys, uint8_t selector, uint8_t battery,
                           const telemetry_t *telemetry);
void universal_usb_gamepad_set(const uint8_t report[WIRED_GAMEPAD_REPORT_LEN]);
void universal_usb_gamepad_neutral(void);
void universal_usb_power_irq(void);
void universal_usb_irq(void);

void universal_usb_select_mode(bool xinput);
