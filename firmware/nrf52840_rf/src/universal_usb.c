#include "universal_usb.h"
#include "tx_io.h"
#include "universal_cfg_runtime.h"
#include "network.h"
#include "tusb.h"
#include "nrf52840.h"
#include "nrf52840_bitfields.h"
#include <string.h>

enum { HID_SIZE = 64, FRAME_DATA = 58, HID_INTERVAL_TICKS = 328 };
enum { ST_OK, ST_ERR_LEN, ST_ERR_CRC, ST_ERR_BOARD, ST_ERR_FLASH, ST_ERR_CMD, ST_ERR_BUSY };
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
static const char *strings[] = {"\x09\x04","SkyWithClouds","Universal Hitbox TX","00000001","Configuration"};
extern void tusb_hal_nrf_power_event(uint32_t event);
static uint8_t out[FRAME_DATA];
static uint8_t response[HID_SIZE] __attribute__((aligned(4)));
static bool response_pending, usb_started, usb_ready, reboot_pending;
volatile bool universal_usb_requested;
static uint32_t latest_keys, latest_raw0, latest_raw1, reboot_deadline;
static uint8_t latest_selector, latest_battery;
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

void universal_usb_snapshot(uint32_t keys,uint8_t selector,uint8_t battery)
{
    latest_keys=keys;latest_selector=selector;latest_battery=battery;
    latest_raw0=NRF_P0->IN;latest_raw1=NRF_P1->IN&0xffffu;
}

static void send_response(uint8_t cmd,uint8_t seq,uint8_t status,const uint8_t *data,uint16_t length)
{
    memset(response,0,sizeof(response));response[0]=cmd|0x80;response[1]=seq;response[2]=status;
    if(length>FRAME_DATA)length=FRAME_DATA;
    response[4]=(uint8_t)length;response[5]=(uint8_t)(length>>8);
    if(length&&data)memcpy(response+6,data,length);
    response_pending=true;
}
static uint32_t get32(const uint8_t *p)
{ return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24); }
static void put16(uint8_t *p,uint16_t x){p[0]=(uint8_t)x;p[1]=(uint8_t)(x>>8);}
static void put32(uint8_t *p,uint32_t x){p[0]=(uint8_t)x;p[1]=(uint8_t)(x>>8);p[2]=(uint8_t)(x>>16);p[3]=(uint8_t)(x>>24);}

static void command(const uint8_t *request,uint16_t size)
{
    if(size<2 || response_pending || reboot_pending)return;
    if(size!=HID_SIZE){send_response(request[0],request[1],ST_ERR_LEN,NULL,0);return;}
    uint8_t cmd=request[0],seq=request[1];
    uint16_t len=(uint16_t)(request[4]|(request[5]<<8));
    const uint8_t *p=request+6;
    if(len>FRAME_DATA){send_response(cmd,seq,ST_ERR_LEN,NULL,0);return;}
    uint16_t n=0;
    switch(cmd){
    case 0x01:{
        if(len){send_response(cmd,seq,ST_ERR_LEN,NULL,0);break;}
        out[n++]=1;out[n++]=0;out[n++]=0;put16(out+n,CONFIG_SCHEMA_VER);n+=2;
        out[n++]=universal_cfg_is_active()?1:0;put32(out+n,universal_cfg_generation());n+=4;
        put16(out+n,CONFIG_HW_LEN);n+=2;put16(out+n,universal_cfg_layout_length());n+=2;
        put16(out+n,CONFIG_PAGE_SIZE);n+=2;put32(out+n,game_network.base);n+=4;
        out[n++]=game_network.prefix;memcpy(out+n,game_network.channel,3);n+=3;
        out[n++]=latest_battery;uint64_t mask=0;
        for(unsigned i=0;i<2;i++)if(NRF_UICR->PSELRESET[i]<GPIO_COUNT)mask|=UINT64_C(1)<<NRF_UICR->PSELRESET[i];
        put32(out+n,(uint32_t)mask);n+=4;put32(out+n,(uint32_t)(mask>>32));n+=4;
        send_response(cmd,seq,ST_OK,out,n);break;
    }
    case 0x02:{
        if(len!=4){send_response(cmd,seq,ST_ERR_LEN,NULL,0);break;}
        uint16_t offset=(uint16_t)(p[0]|(p[1]<<8)),want=(uint16_t)(p[2]|(p[3]<<8));
        if(want>FRAME_DATA){send_response(cmd,seq,ST_ERR_LEN,NULL,0);break;}
        if(!universal_cfg_read(offset,out,want)){send_response(cmd,seq,ST_ERR_BOARD,NULL,0);break;}
        send_response(cmd,seq,ST_OK,out,want);break;
    }
    case 0x03:
        if(!len){send_response(cmd,seq,ST_ERR_LEN,NULL,0);break;}
        if(p[0]==0){if(len!=7||!universal_cfg_write_begin((uint16_t)(p[1]|(p[2]<<8)),get32(p+3)))send_response(cmd,seq,ST_ERR_LEN,NULL,0);else send_response(cmd,seq,ST_OK,NULL,0);}
        else if(p[0]==1){if(len<5||p[3]+4u!=len||!universal_cfg_write_chunk((uint16_t)(p[1]|(p[2]<<8)),p+4,p[3]))send_response(cmd,seq,ST_ERR_LEN,NULL,0);else send_response(cmd,seq,ST_OK,NULL,0);}
        else if(p[0]==2){uint32_t generation;if(len!=1){send_response(cmd,seq,ST_ERR_LEN,NULL,0);break;}uint8_t result=universal_cfg_write_commit(&generation);if(result){send_response(cmd,seq,result,NULL,0);break;}put32(out,generation);send_response(cmd,seq,ST_OK,out,4);}
        else send_response(cmd,seq,ST_ERR_CMD,NULL,0);
        break;
    case 0x04:
        if(len!=1||p[0]>1){send_response(cmd,seq,ST_ERR_LEN,NULL,0);break;}
        board_probe(p[0]!=0);
        put32(out,latest_keys);put32(out+4,latest_raw0);put16(out+8,(uint16_t)latest_raw1);out[10]=latest_selector;out[11]=latest_battery;
        send_response(cmd,seq,ST_OK,out,12);break;
    case 0x05:
        if(len!=4||get32(p)!=UINT32_C(0x57424842)){send_response(cmd,seq,ST_ERR_LEN,NULL,0);break;}
        send_response(cmd,seq,ST_OK,NULL,0);reboot_pending=true;reboot_deadline=(NRF_RTC2->COUNTER+656u)&0xffffffu;break;
    case 0x06:
        if(len!=4||get32(p)!=UINT32_C(0x45524153)){send_response(cmd,seq,ST_ERR_LEN,NULL,0);break;}
        send_response(cmd,seq,universal_cfg_erase()?ST_OK:ST_ERR_FLASH,NULL,0);break;
    case 0x07:
        if((len==5||len==9)&&p[0]==1){
            network_t net=network_for(get32(p+1));
            if(len==9)memcpy(&net.prefix,p+5,4);
            slot_t test=make_slot(net,1);
            if(!valid_slot(&test)){send_response(cmd,seq,ST_ERR_BOARD,NULL,0);break;}
            if(!network_configure(net)){send_response(cmd,seq,ST_ERR_FLASH,NULL,0);break;}
        }else if(len!=1||p[0]!=0){send_response(cmd,seq,ST_ERR_LEN,NULL,0);break;}
        memcpy(out,&game_network,8);put32(out+8,network_generation());
        send_response(cmd,seq,ST_OK,out,12);
        break;
    default:send_response(cmd,seq,ST_ERR_CMD,NULL,0);break;
    }
}

void tud_hid_set_report_cb(uint8_t instance,uint8_t report_id,hid_report_type_t report_type,
                           uint8_t const *buffer,uint16_t bufsize)
{
    if(instance==0&&report_id==0&&report_type==HID_REPORT_TYPE_OUTPUT)command(buffer,bufsize);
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
