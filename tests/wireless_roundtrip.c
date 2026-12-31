/* Software-only link. Production AT32, nRF SPI/RF codecs, HID and journal.
 * Use the journal test's flash model, with independent transmission faults. */
#include "config_channel.h"
#include "wireless_config.h"
#define main journal_test_main
#include "journal.c"
#undef main

static wc_transport_t host;
static cfg_bridge_t bridge;
static cfg_tx_session_t keyboard;
static uint32_t now;
static uint8_t seq;
static uint8_t reply[64];
static void exchange(uint8_t cmd, const uint8_t *body, unsigned len)
{
    uint8_t msg[64] = {cmd, seq++, 0, 0, len};
    if (len) memcpy(msg+6,body,len);
    assert(wc_host_submit(&host,msg,now));
    unsigned executions = 0;
    for (int step=1; step<500; step++) {
        uint8_t mosi[12], miso[12], up[12], down[12], request[64], tid;
        ++now;
        wc_spi_prepare(&host,mosi);
        cfg_bridge_next_spi_frame(&bridge,miso);
        if (step%11==1) mosi[4] ^= 1;
        if (step%7==3) miso[3] ^= 1;
        cfg_bridge_on_spi_frame(&bridge,mosi);
        wc_spi_complete(&host,miso,now);
        cfg_tx_next_frame(&keyboard,up);
        if (step%5 && cfg_bridge_on_rf_frame(&bridge,up) &&
            cfg_bridge_next_rf_request(&bridge,down) && step%7 &&
            cfg_tx_accept_request(&keyboard,down,request,&tid)) {
            assert(++executions == 1);
            assert(!memcmp(request,msg,64) && cfg_command_allowed(request[0]));
            monitor_t live = {.battery=80};
            hid_request(request,64,&live);
            cfg_tx_respond(&keyboard,tid,request,response);
        }
        wc_tick(&host,now);
        if (wc_take_response(&host,reply)) {
            assert(executions == 1);
            assert(!memcmp(response,reply,64) && reply[2]==0);
            return;
        }
    }
    assert(0 && "response timed out");
}

int main(void)
{
    uint8_t poll[12];
    cfg_bridge_reset(&bridge);
    cfg_tx_reset(&keyboard);
    wc_init(&host);
    wc_usb_reset(&host,now);
    cfg_frame_poll(poll);
    wc_spi_complete(&host,poll,now);
    assert(wc_session_active(&host));
    budget=100000;
    game_network=network_default;
    assert(!universal_cfg_load());
    for(unsigned i=0;i<270;i++) exchange(1,NULL,0);
    universal_hw_cfg_t hw={.pull=1,.normal_mask=1,.debounce_ms=5,.rgb_pixel_bytes=3,
        .sda_pin=-1,.scl_pin=-1,.rgb_pin=-1,.extvcc_en_pin=-1,.mode_ain_pin=-1,
        .lock_pin=-1,.special_pin=-1,.battery_pin=-1};
    memset(hw.keys,255,23);
    hw.keys[0]=45;
    memcpy(data,&hw,256);
    for(unsigned i=256;i<sizeof(data);i++)data[i]=(uint8_t)i;
    uint32_t crc=universal_crc32(data,sizeof(data));
    uint8_t begin[7]={0,sizeof(data)&255,sizeof(data)>>8,crc,crc>>8,crc>>16,crc>>24};
    exchange(3,begin,7);
    for(unsigned i=0;i<sizeof(data);i+=54){
        unsigned n=sizeof(data)-i>54?54:sizeof(data)-i;
        uint8_t chunk[58]={1,i,i>>8,n};
        memcpy(chunk+4,data+i,n);
        exchange(3,chunk,4+n);
    }
    exchange(3,(uint8_t[]){2},1);
    assert(universal_cfg_generation()==1);
    for(unsigned i=0;i<sizeof(data);i+=58){
        unsigned n=sizeof(data)-i>58?58:sizeof(data)-i;
        exchange(2,(uint8_t[]){i,i>>8,n,0},4);
        assert(reply[4]==n && !memcmp(reply+6,data+i,n));
    }
    assert(universal_cfg_load() && tx_board.keys[0]==45);
    puts("AT32 to nRF bridge to keyboard: 4064-byte write and readback with packet loss passed");
    return 0;
}
