#pragma once
#include <stdint.h>
enum { HID_SIZE=64, FRAME_DATA=58 };
enum {
    TELEMETRY_VERSION=1,
    TELEMETRY_LEN=16,
    TELEMETRY_PERCENT_INVALID=0xff,
    TELEMETRY_FRESH_MS=15000,
};
#define TELEMETRY_AGE_UNKNOWN 0xffffffffu
enum {
    TELEMETRY_CAP_MV=1u<<0,
    TELEMETRY_CAP_AGE=1u<<1,
    TELEMETRY_CAP_USB=1u<<2,
    TELEMETRY_CAP_CELL_SOURCE=1u<<3,
    TELEMETRY_CAP_RAIL_SOURCE=1u<<4,
    TELEMETRY_CAP_CONFIG_WRITE=1u<<5,
};
enum {
    TELEMETRY_VALID_SAMPLE=1u<<0,
    TELEMETRY_VALID_FRESH=1u<<1,
    TELEMETRY_VALID_CELL=1u<<2,
    TELEMETRY_VALID_ESTIMATE=1u<<3,
};
enum {
    TELEMETRY_SOURCE_NONE=0,
    TELEMETRY_SOURCE_INTERNAL_VDDH=1,
    TELEMETRY_SOURCE_EXTERNAL_AIN=2,
};
typedef struct {
    uint8_t caps,validity,source,usb_present,percent;
    uint16_t raw_mv,mv,seq;
    uint32_t age_ms;
} telemetry_t;
typedef struct {
    uint64_t reset;
    uint32_t keys,p0;
    uint16_t p1;
    uint8_t selector,battery;
    telemetry_t telemetry;
} monitor_t;
extern uint8_t response[HID_SIZE];
void hid_request(const uint8_t *request,uint16_t size,const monitor_t *live);
