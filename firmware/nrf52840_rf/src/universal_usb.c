#include "universal_usb.h"
#include "tx_io.h"
#include "universal_cfg_runtime.h"
#include "network.h"
#include "tusb.h"
#include "nrf52840.h"
#include "nrf52840_bitfields.h"
#include <string.h>

#include "usb_config_hid.h"
static monitor_t live;
static const uint8_t report_desc[] = {
    0x06,0x00,0xff, 0x09,0x01, 0xa1,0x01,
    0x15,0x00, 0x26,0xff,0x00, 0x75,0x08, 0x95,0x40,
    0x09,0x01, 0x81,0x02, 0x95,0x40, 0x09,0x02, 0x91,0x02, 0xc0
};
static const tusb_desc_device_t device_desc = {
    .bLength=sizeof(tusb_desc_device_t), .bDescriptorType=TUSB_DESC_DEVICE,
    .bcdUSB=0x0200, .bDeviceClass=0, .bDeviceSubClass=0, .bDeviceProtocol=0,
    .bMaxPacketSize0=64, .idVendor=0xCafe, .idProduct=0x5284, .bcdDevice=0x0100,
    .iManufacturer=1, .iProduct=2, .iSerialNumber=3, .bNumConfigurations=1
};
static const uint8_t config_desc[] = {
    9,2,41,0,1,1,0,0x80,50,
    9,4,0,0,2,3,0,0,4,
    9,0x21,0x11,0x01,0,1,0x22,(uint8_t)sizeof(report_desc),(uint8_t)(sizeof(report_desc)>>8),
    7,5,0x81,3,64,0,1,
    7,5,0x01,3,64,0,1
};
static const char *strings[] = {"\x09\x04","Hitbox","Universal Hitbox TX","","Configuration"};
extern void tusb_hal_nrf_power_event(uint32_t event);
static bool response_pending, usb_started, usb_ready, reboot_pending;
volatile bool universal_usb_requested;
static uint32_t reboot_deadline, probe_start;
static bool probing;
uint8_t const *tud_hid_descriptor_report_cb(uint8_t instance)
{ (void)instance; return report_desc; }
uint8_t const *tud_descriptor_device_cb(void) { return (const uint8_t *)&device_desc; }
uint8_t const *tud_descriptor_configuration_cb(uint8_t index)
{ (void)index; return config_desc; }
uint16_t const *tud_descriptor_string_cb(uint8_t index, uint16_t langid)
{
    (void)langid;
    static uint16_t buffer[32];
    if(index>=sizeof(strings)/sizeof(strings[0]))return NULL;
    if(index==0){buffer[0]=(uint16_t)((TUSB_DESC_STRING<<8)|4);buffer[1]=0x0409;return buffer;}
    if(index==3){
        buffer[0]=(TUSB_DESC_STRING<<8)|34;
        for(unsigned i=0;i<16;i++){
            uint32_t word=NRF_FICR->DEVICEID[1-i/8];
            buffer[i+1]="0123456789ABCDEF"[(word>>(4*(7-i%8)))&15];
        }
        return buffer;
    }
    const char *s=strings[index];
    unsigned n=index==0?1u:(unsigned)strlen(s);
    if(n>31)n=31;
    buffer[0]=(uint16_t)((TUSB_DESC_STRING<<8)|(2+2*n));
    for(unsigned i=0;i<n;i++)buffer[i+1]=(uint8_t)s[i];
    return buffer;
}

bool universal_usb_present(void)
{ return (NRF_POWER->USBREGSTATUS&POWER_USBREGSTATUS_VBUSDETECT_Msk)!=0; }

void universal_usb_init(void)
{
    for(unsigned i=0;i<2;i++){
        unsigned pin=NRF_UICR->PSELRESET[i];
        if(pin<GPIO_COUNT)live.reset|=UINT64_C(1)<<pin;
    }
    NRF_USBD->INTENCLR=UINT32_MAX;
    NRF_USBD->ENABLE=0;
    NRF_POWER->EVENTS_USBDETECTED=0;
    NRF_POWER->EVENTS_USBREMOVED=0;
    NRF_POWER->INTENSET=POWER_INTENSET_USBDETECTED_Msk|POWER_INTENSET_USBREMOVED_Msk;
    NVIC_SetPriority(POWER_CLOCK_IRQn,2);
    NVIC_SetPriority(USBD_IRQn,3);
    NVIC_EnableIRQ(POWER_CLOCK_IRQn);
    universal_usb_requested=universal_usb_present();
}

void universal_usb_power_irq(void)
{
    NRF_POWER->EVENTS_USBDETECTED=0;
    NRF_POWER->EVENTS_USBREMOVED=0;
    universal_usb_requested=universal_usb_present();
    __DSB();
}
void universal_usb_irq(void){tud_int_handler(0);}
uint32_t tusb_time_millis_api(void){return (NRF_RTC2->COUNTER*125u)>>12;}

void universal_usb_snapshot(uint32_t keys,uint8_t selector,uint8_t battery,const telemetry_t *telemetry)
{
    live.keys=keys;live.selector=selector;live.battery=battery;
    live.p0=NRF_P0->IN;live.p1=(uint16_t)NRF_P1->IN;
    if(telemetry)live.telemetry=*telemetry;
    else live.telemetry=(telemetry_t){0};
}

void tud_hid_set_report_cb(uint8_t instance,uint8_t report_id,hid_report_type_t report_type,
                           uint8_t const *buffer,uint16_t bufsize)
{
    if(instance || report_id || report_type!=HID_REPORT_TYPE_OUTPUT ||
       bufsize<2 || response_pending || reboot_pending)return;
    hid_request(buffer,bufsize,&live);
    response_pending=true;
    if(response[2])return;
    if(buffer[0]==4){
        probing=buffer[6]!=0;
        board_probe(probing);
        probe_start=NRF_RTC2->COUNTER;
    }
    if(buffer[0]==5)reboot_pending=true;
}
uint16_t tud_hid_get_report_cb(uint8_t instance,uint8_t report_id,hid_report_type_t report_type,
                               uint8_t *buffer,uint16_t reqlen)
{ (void)instance;(void)report_id;(void)report_type;(void)buffer;(void)reqlen;return 0; }

void universal_usb_service(void)
{
    if(!usb_started){
        if(!universal_usb_present() || !tusb_init())return;
        usb_started=true;
        tusb_hal_nrf_power_event(0);
    }
    if(!usb_ready && (NRF_POWER->USBREGSTATUS & POWER_USBREGSTATUS_OUTPUTRDY_Msk) &&
       (NRF_USBD->EVENTCAUSE & USBD_EVENTCAUSE_READY_Msk) &&
       (NRF_CLOCK->HFCLKSTAT & CLOCK_HFCLKSTAT_SRC_Msk)){
        tusb_hal_nrf_power_event(2);
        usb_ready=true;
    }
    if(!usb_ready)return;
    // Stop weak pulls even if the browser closes without a STOP report.
    if(probing && ((NRF_RTC2->COUNTER-probe_start)&0xffffffu)>32768u){
        probing=false;
        board_probe(false);
    }
    tud_task_ext(0,false);
    if(response_pending && tud_hid_ready() && tud_hid_report(0,response,sizeof(response))){
        response_pending=false;
        if(reboot_pending)reboot_deadline=(NRF_RTC2->COUNTER+656u)&0xffffffu;
    }
    if(reboot_pending && !response_pending && tud_hid_ready() &&
       ((NRF_RTC2->COUNTER-reboot_deadline)&0xffffffu)<0x800000u){
        NRF_POWER->GPREGRET=0x57;
        NVIC_SystemReset();
    }
}
void universal_usb_stop(void)
{
    if(usb_started)tusb_hal_nrf_power_event(1);
    NVIC_DisableIRQ(USBD_IRQn);
    NRF_USBD->ENABLE=0;
}
