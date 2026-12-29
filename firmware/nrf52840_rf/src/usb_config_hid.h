#pragma once
#include <stdint.h>
enum { HID_SIZE=64, FRAME_DATA=58 };
typedef struct {
    uint64_t reset;
    uint32_t keys,p0;
    uint16_t p1;
    uint8_t selector,battery;
} monitor_t;
extern uint8_t response[HID_SIZE];
void hid_request(const uint8_t *request,uint16_t size,const monitor_t *live);
