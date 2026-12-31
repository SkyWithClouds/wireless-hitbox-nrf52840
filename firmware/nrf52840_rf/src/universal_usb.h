#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "usb_config_hid.h"
void universal_usb_init(void);
void universal_usb_service(void);
extern volatile bool universal_usb_requested;
bool universal_usb_present(void);
void universal_usb_stop(void);
void universal_usb_snapshot(uint32_t keys, uint8_t selector, uint8_t battery,
                           const telemetry_t *telemetry);
void universal_usb_power_irq(void);
void universal_usb_irq(void);
