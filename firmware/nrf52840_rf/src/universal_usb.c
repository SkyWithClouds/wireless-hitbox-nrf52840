#include "universal_usb.h"
#include "wired_usb.h"
#include "tx_io.h"
#include "universal_cfg_runtime.h"
#include "network.h"
#include "tusb.h"
#include "device/usbd_pvt.h"
#include "nrf52840.h"
#include "nrf52840_bitfields.h"
#include <string.h>

#include "usb_config_hid.h"
static monitor_t live;
static const char *strings[] = {"\x09\x04","Hitbox","Universal Hitbox TX","","Configuration"};
extern void tusb_hal_nrf_power_event(uint32_t event);
static bool usb_started, usb_ready, usb_inited, timer_on;
volatile bool universal_usb_requested;
static uint32_t reboot_deadline, probe_start;
static wired_usb_session_t session;
static wired_usb_boot_t boot;
static wired_gamepad_tx_t gamepad_tx;
static uint8_t gamepad_current[WIRED_GAMEPAD_REPORT_LEN];

// Dedicated free-running 1 MHz 32-bit timer for USB attach/recovery timing.
// TIMER4 is idle elsewhere; it is started only while a Vbus USB session is
// actually being serviced, never on battery/wireless operation, and stopped
// on mount or Vbus loss. RTC/LFCLK/config validity are not required.
static void usb_timer_start(void)
{
    NRF_TIMER4->TASKS_STOP=1;
    NRF_TIMER4->SHORTS=0;
    NRF_TIMER4->MODE=TIMER_MODE_MODE_Timer;
    NRF_TIMER4->TASKS_CLEAR=1;
    NRF_TIMER4->PRESCALER=4;
    NRF_TIMER4->BITMODE=TIMER_BITMODE_BITMODE_32Bit;
    NRF_TIMER4->TASKS_START=1;
}
static void usb_timer_stop(void){NRF_TIMER4->TASKS_STOP=1;}
static uint32_t usb_timer_now_ms(void)
{
    NRF_TIMER4->TASKS_CAPTURE[0]=1;
    return NRF_TIMER4->CC[0]/1000u;
}
static void usb_timer_sync(void)
{
    if(boot.timer_active && !timer_on){usb_timer_start();timer_on=true;}
    else if(!boot.timer_active && timer_on){usb_timer_stop();timer_on=false;}
}

// Explicit physical detach and residue cleanup. Only defined USBD registers
// are touched (never a struct memset over reserved holes); EVENTCAUSE is W1C.
static void usb_hw_detach_cleanup(void)
{
    NVIC_DisableIRQ(USBD_IRQn);
    NRF_USBD->USBPULLUP=0;
    NRF_USBD->INTENCLR=UINT32_MAX;
    NRF_USBD->ENABLE=0;
    // Clear only the event bits actually raised (W1C), no reserved-bit noise.
    uint32_t cause=NRF_USBD->EVENTCAUSE;
    NRF_USBD->EVENTCAUSE=cause;
    NRF_USBD->EVENTS_USBRESET=0;
    NRF_USBD->EVENTS_USBEVENT=0;
    NRF_USBD->EVENTS_EP0SETUP=0;
    NRF_USBD->EVENTS_EP0DATADONE=0;
    NRF_USBD->EVENTS_SOF=0;
    NRF_USBD->EVENTS_EPDATA=0;
    NRF_USBD->EVENTS_STARTED=0;
    for(unsigned i=0;i<8;i++){
        NRF_USBD->EVENTS_ENDEPIN[i]=0;
        NRF_USBD->EVENTS_ENDEPOUT[i]=0;
    }
    __DSB();
    NVIC_ClearPendingIRQ(USBD_IRQn);
}

static bool xinput_mode, xusb_opened;
static uint8_t xusb_in[XUSB_REPORT_LEN] __attribute__((aligned(4)));
static uint8_t xusb_out[32] __attribute__((aligned(4)));

// Freeze the descriptor set before attaching D+. A saved mode change takes
// effect on the next physical reattach, after configuration readback.
void universal_usb_select_mode(bool xinput)
{
    if(!usb_inited)xinput_mode=xinput;
}

static void xusb_reset(uint8_t port){(void)port;xusb_opened=false;}
static void xusb_init(void){xusb_reset(0);}
static uint16_t xusb_open(uint8_t port,const tusb_desc_interface_t *itf,uint16_t len)
{
    const uint8_t *p=(const uint8_t *)itf;
    if(!xinput_mode || len<40 || itf->bInterfaceNumber!=0 ||
       itf->bInterfaceClass!=0xff || itf->bInterfaceSubClass!=0x5d ||
       itf->bInterfaceProtocol!=1)return 0;
    if(!usbd_edpt_open(port,(const tusb_desc_endpoint_t *)(p+26)) ||
       !usbd_edpt_open(port,(const tusb_desc_endpoint_t *)(p+33)))return 0;
    xusb_opened=true;
    return 40;
}
static bool xusb_control(uint8_t port,uint8_t stage,const tusb_control_request_t *req)
{
    (void)port;(void)stage;(void)req;
    return false; // TinyUSB handles standard interface requests.
}
static bool xusb_complete(uint8_t port,uint8_t ep,xfer_result_t result,uint32_t count)
{
    (void)port;
    if(ep==0x81){
        if(result==XFER_RESULT_SUCCESS && count==sizeof(xusb_in))
            wired_gamepad_tx_completed(&gamepad_tx);
        else wired_gamepad_tx_failed(&gamepad_tx);
    }
    // LED and rumble OUT packets have no physical actuator on this board.
    return true;
}
static const usbd_class_driver_t xusb_driver={
    .name="XUSB",.init=xusb_init,.reset=xusb_reset,.open=xusb_open,
    .control_xfer_cb=xusb_control,.xfer_cb=xusb_complete
};
usbd_class_driver_t const *usbd_app_driver_get_cb(uint8_t *count)
{
    *count=xinput_mode?1:0;
    return &xusb_driver;
}

bool tud_vendor_control_xfer_cb(uint8_t port,uint8_t stage,const tusb_control_request_t *r)
{
    if(!xinput_mode)return false;
    if(stage!=CONTROL_STAGE_SETUP)return true;
    if(r->bmRequestType==0xc0 && r->bRequest==0x20 && r->wIndex==4)
        return tud_control_xfer(port,r,(void *)xusb_compat_id,sizeof(xusb_compat_id));
    if(r->bmRequestType!=0xc1 || r->bRequest!=1 || r->wIndex!=0)return false;
    static const uint8_t caps[20]={0,20,0xff,0xf7,0xff,0xff,0xff,0x7f,0xff,0x7f,
                                   0xff,0x7f,0xff,0x7f};
    static const uint8_t motors[8]={0,8};
    if(r->wValue==0x0100)return tud_control_xfer(port,r,(void *)caps,sizeof(caps));
    if(r->wValue==0x0000)return tud_control_xfer(port,r,(void *)motors,sizeof(motors));
    return false;
}

static void xusb_service(void)
{
    if(!xusb_opened || !universal_usb_active())return;
    if(!usbd_edpt_busy(0,1))usbd_edpt_xfer(0,1,xusb_out,sizeof(xusb_out));
    if(usbd_edpt_busy(0,0x81))return;
    xusb_report(gamepad_tx.desired,xusb_in);
    if(usbd_edpt_xfer(0,0x81,xusb_in,sizeof(xusb_in)))
        wired_gamepad_tx_submitted(&gamepad_tx);
}

uint8_t const *tud_hid_descriptor_report_cb(uint8_t instance)
{
    if(instance==WIRED_ITF_VENDOR)return wired_vendor_report_desc;
    if(instance==WIRED_ITF_GAMEPAD)return wired_gamepad_report_desc;
    return NULL;
}
uint8_t const *tud_descriptor_device_cb(void) { return xinput_mode?xusb_device_desc:wired_device_desc; }
uint8_t const *tud_descriptor_configuration_cb(uint8_t index)
{ (void)index; return xinput_mode?xusb_config_desc:wired_config_desc; }
uint16_t const *tud_descriptor_string_cb(uint8_t index, uint16_t langid)
{
    (void)langid;
    static uint16_t buffer[32];
    static const uint16_t os_string[]={0x0312,'M','S','F','T','1','0','0',0x20};
    if(xinput_mode && index==0xee)return os_string;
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

bool universal_usb_active(void)
{ return usb_ready && tud_mounted() && !tud_suspended(); }

bool universal_usb_probing(void){ return session.probing; }

void universal_usb_init(void)
{
    for(unsigned i=0;i<2;i++){
        unsigned pin=NRF_UICR->PSELRESET[i];
        if(pin<GPIO_COUNT)live.reset|=UINT64_C(1)<<pin;
    }
    usb_timer_stop();
    timer_on=false;
    usb_hw_detach_cleanup();
    // UF2 can jump directly into the application. Mask inherited sources
    // on the shared POWER/CLOCK IRQ before enabling our two VBUS events.
    NRF_POWER->INTENCLR=NRF_POWER->INTENSET;
    NRF_CLOCK->INTENCLR=NRF_CLOCK->INTENSET;
    NRF_POWER->EVENTS_USBPWRRDY=0;
    NRF_POWER->EVENTS_USBDETECTED=0;
    NRF_POWER->EVENTS_USBREMOVED=0;
    __DSB();
    NVIC_ClearPendingIRQ(POWER_CLOCK_IRQn);
    NRF_POWER->INTENSET=POWER_INTENSET_USBDETECTED_Msk|POWER_INTENSET_USBREMOVED_Msk;
    NVIC_SetPriority(POWER_CLOCK_IRQn,2);
    NVIC_SetPriority(USBD_IRQn,3);
    NVIC_EnableIRQ(POWER_CLOCK_IRQn);
    universal_usb_requested=universal_usb_present();
    wired_usb_session_reset(&session);
    boot=(wired_usb_boot_t){0};
    wired_gamepad_tx_reset(&gamepad_tx);
    wired_gamepad_report(0,false,gamepad_current);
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

void universal_usb_gamepad_set(const uint8_t report[WIRED_GAMEPAD_REPORT_LEN])
{
    memcpy(gamepad_current,report,WIRED_GAMEPAD_REPORT_LEN);
    wired_gamepad_tx_update(&gamepad_tx,report);
}
void universal_usb_gamepad_neutral(void)
{
    uint8_t neutral[WIRED_GAMEPAD_REPORT_LEN];
    wired_gamepad_report(0,false,neutral);
    universal_usb_gamepad_set(neutral);
}

static void reset_usb_session_state(void)
{
    bool was_probing=session.probing;
    wired_usb_session_reset(&session);
    reboot_deadline=0;
    probe_start=0;
    if(was_probing)board_probe(false);
    wired_gamepad_tx_reset(&gamepad_tx);
    wired_gamepad_report(0,false,gamepad_current);
}

void tud_mount_cb(void)
{
    wired_usb_boot_note_mounted(&boot);
    reset_usb_session_state();
}
void tud_umount_cb(void)
{
    reset_usb_session_state();
}
void tud_suspend_cb(bool remote_wakeup_en)
{
    (void)remote_wakeup_en;
    reset_usb_session_state();
}
void tud_resume_cb(void)
{
    reset_usb_session_state();
}

void tud_hid_set_report_cb(uint8_t instance,uint8_t report_id,hid_report_type_t report_type,
                           uint8_t const *buffer,uint16_t bufsize)
{
    if(!wired_hid_accepts_vendor_request(instance,report_id,(uint8_t)report_type,bufsize) ||
       session.response_pending || session.reboot_pending)return;
    hid_request(buffer,bufsize,&live);
    session.response_pending=true;
    if(response[2])return;
    if(buffer[0]==4){
        session.probing=buffer[6]!=0;
        board_probe(session.probing);
        probe_start=NRF_RTC2->COUNTER;
    }
    if(buffer[0]==5)session.reboot_pending=true;
}
uint16_t tud_hid_get_report_cb(uint8_t instance,uint8_t report_id,hid_report_type_t report_type,
                               uint8_t *buffer,uint16_t reqlen)
{
    if(instance!=WIRED_ITF_GAMEPAD || report_id!=0 ||
       report_type!=HID_REPORT_TYPE_INPUT)return 0;
    uint16_t n=reqlen<WIRED_GAMEPAD_REPORT_LEN?reqlen:WIRED_GAMEPAD_REPORT_LEN;
    memcpy(buffer,gamepad_current,n);
    return n;
}
void tud_hid_report_complete_cb(uint8_t instance,uint8_t const *report,uint16_t len)
{
    (void)report;
    (void)len;
    // Interface isolation: only the gamepad input interface may acknowledge
    // the gamepad queue; vendor interface reports are handled separately.
    if(instance==WIRED_ITF_GAMEPAD)wired_gamepad_tx_completed(&gamepad_tx);
}
void tud_hid_report_failed_cb(uint8_t instance,hid_report_type_t report_type,
                              uint8_t const *report,uint16_t xferred_bytes)
{
    (void)report;
    (void)xferred_bytes;
    if(wired_hid_is_gamepad_input_event(instance,(uint8_t)report_type))
        wired_gamepad_tx_failed(&gamepad_tx);
}

void universal_usb_service(void)
{
    bool present=universal_usb_present();
    // Start the dedicated timer before the first timestamp of a new session.
    if(present && !timer_on && boot.phase==WIRED_USB_PHASE_IDLE){
        usb_timer_start();
        timer_on=true;
    }
    uint32_t now_ms=timer_on?usb_timer_now_ms():0;
    wired_usb_boot_inputs_t inputs={
        .present=present,
        .output_ready=(NRF_POWER->USBREGSTATUS&POWER_USBREGSTATUS_OUTPUTRDY_Msk)!=0,
        .usbd_ready=(NRF_USBD->EVENTCAUSE&USBD_EVENTCAUSE_READY_Msk)!=0,
        .hfclk_ready=(NRF_CLOCK->HFCLKSTAT&(CLOCK_HFCLKSTAT_STATE_Msk|CLOCK_HFCLKSTAT_SRC_Msk))
            ==(CLOCK_HFCLKSTAT_STATE_Msk|CLOCK_HFCLKSTAT_SRC_Msk),
        .now_ms=now_ms
    };
    wired_usb_boot_action_t action=wired_usb_boot_step(&boot,&inputs);
    usb_timer_sync();
    if(action==WIRED_USB_BOOT_TAKEOVER){
        // Bootloader/app handover may leave D+ pulled up or USBD half alive.
        usb_ready=false;
        if(!usb_inited)usb_hw_detach_cleanup();
        else NRF_USBD->USBPULLUP=0;
        return;
    }
    if(action==WIRED_USB_BOOT_INIT){
        if(!usb_inited){
            if(!tusb_init()){
                wired_usb_boot_init_failed(&boot,now_ms);
                usb_timer_sync();
                return;
            }
            usb_inited=true;
        }
        usb_started=true;
        tusb_hal_nrf_power_event(0);
        return;
    }
    if(action==WIRED_USB_BOOT_READY){
        tusb_hal_nrf_power_event(2);
        usb_ready=true;
    }else if(action==WIRED_USB_BOOT_RECOVER_OFF){
        // One-shot clean disconnect; stack stays initialised (no tusb_init).
        tusb_hal_nrf_power_event(1);
        NRF_USBD->USBPULLUP=0;
        usb_ready=false;
    }else if(action==WIRED_USB_BOOT_RECOVER_ON){
        tusb_hal_nrf_power_event(0);
    }
    // During recovery TinyUSB must still consume its disconnect/unplug events;
    // tud_task_ext clears them, so keep polling instead of stalling.
    if(!usb_ready && !boot.recovered)return;
    tud_task_ext(0,false);
    usb_timer_sync();
    if(!usb_ready)return;
    // Stop weak pulls even if the browser closes without a STOP report.
    if(session.probing && ((NRF_RTC2->COUNTER-probe_start)&0xffffffu)>32768u){
        session.probing=false;
        board_probe(false);
    }
    if(session.response_pending && tud_hid_n_ready(WIRED_ITF_VENDOR) &&
       tud_hid_n_report(WIRED_ITF_VENDOR,0,response,sizeof(response))){
        session.response_pending=false;
        if(session.reboot_pending)reboot_deadline=(NRF_RTC2->COUNTER+656u)&0xffffffu;
    }
    if(session.reboot_pending && !session.response_pending && tud_hid_n_ready(WIRED_ITF_VENDOR) &&
       ((NRF_RTC2->COUNTER-reboot_deadline)&0xffffffu)<0x800000u){
        NRF_POWER->GPREGRET=0x57;
        NVIC_SystemReset();
    }
    if(xinput_mode){xusb_service();return;}
    if(universal_usb_active() && wired_gamepad_tx_pending(&gamepad_tx) &&
       tud_hid_n_ready(WIRED_ITF_GAMEPAD)){
        if(tud_hid_n_report(WIRED_ITF_GAMEPAD,0,gamepad_tx.desired,WIRED_GAMEPAD_REPORT_LEN))
            wired_gamepad_tx_submitted(&gamepad_tx);
    }
}
void universal_usb_stop(void)
{
    usb_timer_stop();
    timer_on=false;
    if(usb_started)tusb_hal_nrf_power_event(1);
    NRF_USBD->USBPULLUP=0;
    NVIC_DisableIRQ(USBD_IRQn);
    NRF_USBD->ENABLE=0;
    usb_ready=false;
}
