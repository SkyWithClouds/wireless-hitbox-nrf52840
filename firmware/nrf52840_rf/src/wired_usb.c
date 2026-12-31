#include "wired_usb.h"
#include "buttons.h"
#include <string.h>

// Descriptor ordering matters for Windows' cached single-interface problem:
// the composite device uses a new PID (0x5285). Interface 0 keeps the exact
// legacy vendor collection/report layout so existing WebHID code and commands
// remain byte-for-byte compatible.

const uint8_t wired_device_desc[] = {
    18, 0x01,                 // bLength, DEVICE
    0x00, 0x02,               // bcdUSB 2.00
    0x00, 0x00, 0x00,         // class/subclass/protocol defined per interface
    64,                       // bMaxPacketSize0
    0xFE, 0xCA,               // idVendor 0xCafe
    0x85, 0x52,               // idProduct 0x5285 (composite: vendor + gamepad)
    0x00, 0x03,               // bcdDevice 3.00
    1, 2, 3,                  // manufacturer/product/serial string indexes
    1                         // bNumConfigurations
};
const uint16_t wired_device_desc_len = sizeof(wired_device_desc);

const uint8_t wired_vendor_report_desc[] = {
    0x06,0x00,0xff, 0x09,0x01, 0xa1,0x01,
    0x15,0x00, 0x26,0xff,0x00, 0x75,0x08, 0x95,0x40,
    0x09,0x01, 0x81,0x02, 0x95,0x40, 0x09,0x02, 0x91,0x02, 0xc0
};
const uint16_t wired_vendor_report_desc_len = sizeof(wired_vendor_report_desc);

const uint8_t wired_gamepad_report_desc[] = {
    0x05,0x01,                // Usage Page (Generic Desktop)
    0x09,0x05,                // Usage (Game Pad)
    0xA1,0x01,                // Collection (Application)
    0x09,0x30,                //   Usage (X)
    0x09,0x31,                //   Usage (Y)
    0x15,0x81,                //   Logical Minimum (-127)
    0x25,0x7F,                //   Logical Maximum (127)
    0x75,0x08,                //   Report Size (8)
    0x95,0x02,                //   Report Count (2)
    0x81,0x02,                //   Input (Data,Var,Abs)
    0x05,0x09,                //   Usage Page (Button)
    0x19,0x01,                //   Usage Minimum (1)
    0x29,0x13,                //   Usage Maximum (19)
    0x15,0x00,                //   Logical Minimum (0)
    0x25,0x01,                //   Logical Maximum (1)
    0x75,0x01,                //   Report Size (1)
    0x95,0x13,                //   Report Count (19)
    0x81,0x02,                //   Input (Data,Var,Abs)
    0x75,0x01,                //   Report Size (1)
    0x95,0x05,                //   Report Count (5) padding to byte boundary
    0x81,0x03,                //   Input (Const,Var,Abs)
    0x05,0x01,                //   Usage Page (Generic Desktop)
    0x09,0x39,                //   Usage (Hat switch)
    0x15,0x00,                //   Logical Minimum (0)
    0x25,0x07,                //   Logical Maximum (7)
    0x35,0x00,                //   Physical Minimum (0)
    0x46,0x3B,0x01,          //   Physical Maximum (315 degrees)
    0x65,0x14,                //   Unit (Eng Rot:Angular Pos)
    0x75,0x04,                //   Report Size (4)
    0x95,0x01,                //   Report Count (1)
    0x81,0x42,                //   Input (Data,Var,Abs,Null State)
    0x75,0x04,                //   Report Size (4) padding to byte boundary
    0x95,0x01,                //   Report Count (1)
    0x81,0x03,                //   Input (Const,Var,Abs)
    0xC0                      // End Collection
};
const uint16_t wired_gamepad_report_desc_len = sizeof(wired_gamepad_report_desc);

const uint8_t wired_config_desc[] = {
    9, 0x02, 66, 0, 2, 1, 0, 0x80, 50,
    // Interface 0: legacy 64-byte vendor WebHID (0xFF00/usage 1), IN+OUT.
    9, 0x04, 0, 0, 2, 3, 0, 0, 4,
    9, 0x21, 0x11, 0x01, 0, 1, 0x22,
        (uint8_t)sizeof(wired_vendor_report_desc),
        (uint8_t)(sizeof(wired_vendor_report_desc) >> 8),
    7, 0x05, 0x81, 3, 64, 0, 1,
    7, 0x05, 0x01, 3, 64, 0, 1,
    // Interface 1: independent standard HID Game Pad, 1 ms interrupt IN.
    9, 0x04, 1, 0, 1, 3, 0, 0, 0,
    9, 0x21, 0x11, 0x01, 0, 1, 0x22,
        (uint8_t)sizeof(wired_gamepad_report_desc),
        (uint8_t)(sizeof(wired_gamepad_report_desc) >> 8),
    7, 0x05, 0x82, 3, 8, 0, 1
};
const uint16_t wired_config_desc_len = sizeof(wired_config_desc);

bool wired_hid_accepts_vendor_request(uint8_t instance, uint8_t report_id,
                                      uint8_t report_type, uint16_t bufsize)
{
    return instance==WIRED_ITF_VENDOR && report_id==0 &&
           report_type==WIRED_HID_REPORT_OUTPUT && bufsize>=2;
}

bool wired_hid_is_gamepad_input_event(uint8_t instance, uint8_t report_type)
{
    return instance==WIRED_ITF_GAMEPAD && report_type==WIRED_HID_REPORT_INPUT;
}

void wired_usb_session_reset(wired_usb_session_t *session)
{
    memset(session,0,sizeof(*session));
}

void wired_gamepad_report(uint32_t logical_buttons, bool locked,
                          uint8_t out[WIRED_GAMEPAD_REPORT_LEN])
{
    // Apply the same neutral SOCD/lock cleaning as the wireless game path even
    // if a caller passes an unclean mask; applying it twice is idempotent.
    uint32_t b=hitbox_report_buttons(logical_buttons,locked);
    bool up=(b&(1u<<0))!=0, down=(b&(1u<<1))!=0;
    bool left=(b&(1u<<2))!=0, right=(b&(1u<<3))!=0;
    uint8_t hat=WIRED_GAMEPAD_HAT_NULL;
    if(up && right)hat=1;
    else if(right && down)hat=3;
    else if(down && left)hat=5;
    else if(left && up)hat=7;
    else if(up)hat=0;
    else if(right)hat=2;
    else if(down)hat=4;
    else if(left)hat=6;

    // Bits 4..22 are A1..A14 then F1..F5, in the same order as the web fixed
    // table. Shifting by four packs them into standard buttons 1..19.
    uint32_t buttons=(b>>4)&0x7ffffu;
    out[0]=0; // X axis centered
    out[1]=0; // Y axis centered
    out[2]=(uint8_t)(buttons & 0xffu);
    out[3]=(uint8_t)((buttons>>8) & 0xffu);
    out[4]=(uint8_t)((buttons>>16) & 0xffu);
    out[5]=(uint8_t)(hat & 0x0fu);
}

void wired_gamepad_tx_reset(wired_gamepad_tx_t *tx)
{
    memset(tx,0,sizeof(*tx));
    wired_gamepad_report(0,false,tx->desired);
    tx->pending=true;
}

void wired_gamepad_tx_update(wired_gamepad_tx_t *tx,
                             const uint8_t report[WIRED_GAMEPAD_REPORT_LEN])
{
    memcpy(tx->desired,report,WIRED_GAMEPAD_REPORT_LEN);
    tx->pending=!tx->have_last ||
        memcmp(tx->desired,tx->last,WIRED_GAMEPAD_REPORT_LEN)!=0;
}

void wired_gamepad_tx_submitted(wired_gamepad_tx_t *tx)
{
    // tud_hid_n_report() only queues the transfer; wait for TinyUSB's
    // complete callback before treating it as delivered to the host.
    memcpy(tx->inflight_report,tx->desired,WIRED_GAMEPAD_REPORT_LEN);
    tx->inflight=true;
    tx->pending=false;
}

void wired_gamepad_tx_completed(wired_gamepad_tx_t *tx)
{
    if(!tx->inflight)return;
    memcpy(tx->last,tx->inflight_report,WIRED_GAMEPAD_REPORT_LEN);
    tx->have_last=true;
    tx->inflight=false;
    tx->pending=memcmp(tx->desired,tx->last,WIRED_GAMEPAD_REPORT_LEN)!=0;
}

void wired_gamepad_tx_failed(wired_gamepad_tx_t *tx)
{
    if(!tx->inflight)return;
    tx->inflight=false;
    // Keep desired/last untouched and force a retry, including release edges.
    tx->pending=true;
}

bool wired_gamepad_tx_pending(const wired_gamepad_tx_t *tx)
{
    return tx->pending;
}

static uint32_t usb_elapsed(uint32_t now, uint32_t start)
{
    return now-start;
}

wired_usb_boot_action_t wired_usb_boot_step(wired_usb_boot_t *boot,
                                            const wired_usb_boot_inputs_t *in)
{
    if(!in->present){
        *boot=(wired_usb_boot_t){0};
        return WIRED_USB_BOOT_NONE;
    }
    if(boot->phase==WIRED_USB_PHASE_IDLE){
        boot->phase=WIRED_USB_PHASE_DETACH;
        boot->phase_start=in->now_ms;
        boot->session_start=in->now_ms;
        boot->timer_active=true;
        return WIRED_USB_BOOT_TAKEOVER;
    }
    if(boot->mounted)boot->timer_active=false;
    if(boot->phase==WIRED_USB_PHASE_DETACH){
        if(usb_elapsed(in->now_ms,boot->phase_start)<WIRED_USB_DETACH_MS)
            return WIRED_USB_BOOT_NONE;
        boot->started=true;
        boot->phase=WIRED_USB_PHASE_ACTIVE;
        return WIRED_USB_BOOT_INIT;
    }
    if(boot->phase==WIRED_USB_PHASE_RECOVER_DETACH){
        if(usb_elapsed(in->now_ms,boot->phase_start)<WIRED_USB_DETACH_MS)
            return WIRED_USB_BOOT_NONE;
        boot->phase=WIRED_USB_PHASE_ACTIVE;
        boot->ready=false;
        boot->timer_active=false;
        return WIRED_USB_BOOT_RECOVER_ON;
    }
    if(!boot->ready && in->output_ready && in->usbd_ready && in->hfclk_ready){
        boot->ready=true;
        return WIRED_USB_BOOT_READY;
    }
    if(!boot->recovered && !boot->mounted &&
       usb_elapsed(in->now_ms,boot->session_start)>=WIRED_USB_RECOVERY_MS){
        boot->recovered=true;
        boot->ready=false;
        boot->phase=WIRED_USB_PHASE_RECOVER_DETACH;
        boot->phase_start=in->now_ms;
        return WIRED_USB_BOOT_RECOVER_OFF;
    }
    return WIRED_USB_BOOT_NONE;
}

void wired_usb_boot_note_mounted(wired_usb_boot_t *boot)
{
    boot->mounted=true;
    boot->timer_active=false;
}

void wired_usb_boot_init_failed(wired_usb_boot_t *boot, uint32_t now_ms)
{
    boot->started=false;
    boot->ready=false;
    boot->phase=WIRED_USB_PHASE_DETACH;
    boot->phase_start=now_ms;
    boot->timer_active=true;
}

bool wired_telemetry_should_sample(bool usb_active, bool config_valid, bool have_sample,
                                   uint32_t now_us, uint32_t sampled_us)
{
    if(!usb_active || !config_valid)return false;
    return !have_sample || (uint32_t)(now_us-sampled_us)>=5000000u;
}

void wired_telemetry_finalize(telemetry_t *t, uint8_t battery, bool config_valid,
                              bool internal_vddh, bool usb_present, bool sample_valid,
                              bool have_sample, uint32_t age_ms)
{
    uint8_t caps=TELEMETRY_CAP_MV|TELEMETRY_CAP_AGE|TELEMETRY_CAP_USB|TELEMETRY_CAP_CONFIG_WRITE;
    if(config_valid)caps|=internal_vddh?TELEMETRY_CAP_RAIL_SOURCE:TELEMETRY_CAP_CELL_SOURCE;
    t->caps=caps;
    t->usb_present=usb_present?1:0;
    t->age_ms=have_sample?age_ms:TELEMETRY_AGE_UNKNOWN;
    t->validity=0;
    t->percent=TELEMETRY_PERCENT_INVALID;
    if(sample_valid){
        if(age_ms<=TELEMETRY_FRESH_MS)t->validity|=TELEMETRY_VALID_FRESH;
        t->validity|=TELEMETRY_VALID_SAMPLE;
        // Internal VDDH/5 follows the USB supply rail when VBUS is present,
        // so it must never be reported or estimated as a battery cell.
        bool cell=t->source==TELEMETRY_SOURCE_EXTERNAL_AIN ||
            (t->source==TELEMETRY_SOURCE_INTERNAL_VDDH && !usb_present);
        if(cell){
            t->validity|=TELEMETRY_VALID_CELL;
            if(t->validity&TELEMETRY_VALID_FRESH){
                t->validity|=TELEMETRY_VALID_ESTIMATE;
                t->percent=battery;
            }
        }
    }
}

// Interface 0 uses Microsoft's wired controller class. Interface 1 is the
// only HID instance in this configuration and carries the configuration API.
const uint8_t xusb_device_desc[18]={
    18,1,0,2,0,0,0,64,0xfe,0xca,0x86,0x52,0,3,1,2,3,1
};
const uint8_t xusb_config_desc[81]={
    9,2,81,0,2,1,0,0x80,50,
    9,4,0,0,2,0xff,0x5d,1,0,
    17,0x21,0,1,1,0x25,0x81,20,0,0,0,0,0x13,1,8,0,0,
    7,5,0x81,3,32,0,1,
    7,5,0x01,3,32,0,8,
    9,4,1,0,2,3,0,0,4,
    9,0x21,0x11,1,0,1,0x22,sizeof(wired_vendor_report_desc),0,
    7,5,0x82,3,64,0,1,
    7,5,0x02,3,64,0,1
};
// MS OS 1.0 Extended Compat ID: only the first interface uses xusb22.sys.
const uint8_t xusb_compat_id[40]={
    40,0,0,0,0,1,4,0,1,0,0,0,0,0,0,0,
    0,1,'X','U','S','B','1','0',0,0
};

void xusb_report(const uint8_t pad[WIRED_GAMEPAD_REPORT_LEN], uint8_t out[XUSB_REPORT_LEN])
{
    // Use the same post-SOCD, post-lock snapshot as HID. Button 1 is A1.
    static const uint8_t dpad[]={1,9,8,10,2,6,4,5};
    unsigned hat=pad[5]&15u;
    uint32_t b=pad[2]|((uint32_t)pad[3]<<8)|((uint32_t)pad[4]<<16);
    memset(out,0,XUSB_REPORT_LEN);
    out[1]=XUSB_REPORT_LEN;
    out[2]=(hat<8?dpad[hat]:0) | ((b>>10)&0x30) | ((b>>2)&0xc0);
    out[3]=((b&15)<<4) | ((b>>4)&3) | ((b>>14)&4);
    out[4]=(b&(1u<<6))?255:0;
    out[5]=(b&(1u<<7))?255:0;
    for(unsigned axis=0;axis<4;axis++)if(b&(1u<<(10+axis))){
        out[6+2*axis]=0xff;
        out[7+2*axis]=0x7f;
    }
}
