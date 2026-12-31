#include "universal_cfg_runtime.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
#include "usb_config_hid.h"
#include "network.h"

network_t game_network;
static uint32_t generation;
bool network_configure(network_t net){game_network=net;generation++;return true;}
uint32_t network_generation(void){return generation;}


uint32_t __config_a[1024],__config_b[1024];
static int budget;
static uint8_t data[4064],check[4064];

bool erase_page(volatile uint32_t *dst)
{
    if(budget--<=0)return false;
    for(unsigned i=0;i<1024;i++)dst[i]=UINT32_MAX;
    return true;
}
bool program(volatile uint32_t *dst,uint32_t word)
{
    if(budget--<=0)return false;
    *dst &= word;
    return true;
}
static uint8_t commit(unsigned len,uint32_t crc)
{
    assert(universal_cfg_write_begin(len,crc));
    for(unsigned i=0;i<len;i+=54){
        unsigned n=len-i>54?54:len-i;
        assert(universal_cfg_write_chunk(i,data+i,n));
    }
    return universal_cfg_write_commit(NULL);
}
int main(int argc,char **argv)
{
    if(argc>=2 && !strcmp(argv[1],"--hid")){
        static uint8_t frame[64];
        bool legacy=argc>=3 && !strcmp(argv[2],"--legacy");
        monitor_t live={.reset=1ull<<18,.keys=1<<18,.p0=0xffffffff,.p1=65535,.battery=87,
            .telemetry={
                .caps=TELEMETRY_CAP_MV|TELEMETRY_CAP_AGE|TELEMETRY_CAP_USB|
                      TELEMETRY_CAP_CELL_SOURCE|TELEMETRY_CAP_CONFIG_WRITE,
                .validity=TELEMETRY_VALID_SAMPLE|TELEMETRY_VALID_FRESH|
                          TELEMETRY_VALID_CELL|TELEMETRY_VALID_ESTIMATE,
                .source=TELEMETRY_SOURCE_EXTERNAL_AIN,.usb_present=1,.percent=65,
                .raw_mv=1905,.mv=3810,.seq=7,.age_ms=1234}};
        budget=100000;
        game_network=network_default;
        assert(!universal_cfg_load());
        while(fread(frame,1,64,stdin)==64){
            if(legacy && frame[0]==0x08){
                memset(response,0,64);
                response[0]=frame[0]|0x80;response[1]=frame[1];response[2]=5;
            }else hid_request(frame,64,&live);
            if(universal_cfg_take_apply_pending())universal_cfg_load();
            assert(fwrite(response,1,64,stdout)==64 && fflush(stdout)==0);
        }
        return 0;
    }
    static universal_config_t a;
    universal_hw_cfg_t h={.pull=1,.normal_mask=1,.debounce_ms=5,.rgb_pixel_bytes=3,
        .sda_pin=-1,.scl_pin=-1,.rgb_pin=-1,.extvcc_en_pin=-1,.mode_ain_pin=-1,
        .lock_pin=-1,.special_pin=-1,.battery_pin=-1};
    memset(h.keys,255,23);
    h.keys[0]=45;
    assert(universal_config_build(&a,&h,NULL,0,UINT32_MAX));
    memcpy(__config_a,&a,4096);
    h.debounce_ms=8;
    memcpy(data,&h,256);
    for(unsigned i=256;i<sizeof(data);i++)data[i]=(uint8_t)i;
    assert(universal_cfg_load() && tx_board.keys[0]==45);
    assert(!universal_cfg_write_begin(4065,0));
    assert(universal_cfg_write_begin(256,0));
    assert(!universal_cfg_write_chunk(255,data,2));
    assert(universal_cfg_write_chunk(255,data,1));
    assert(universal_cfg_write_commit(NULL)!=0);
    assert(commit(256,universal_crc32(data,256)^1)==2);
    uint32_t crc=universal_crc32(data,sizeof(data));
    for(int cut=0;cut<=1024;cut++){
        budget=cut;
        assert(commit(sizeof(data),crc)==4);
        assert(!memcmp(&a,__config_a,4096));
        assert(universal_cfg_load() && universal_cfg_generation()==UINT32_MAX);
    }
    budget=1025;
    assert(commit(sizeof(data),crc)==0);
    assert(universal_cfg_load() && universal_cfg_generation()==0 && tx_board.debounce_ms==8);
    assert(universal_cfg_is_active() && universal_cfg_read(0,check,sizeof(check)));
    assert(!memcmp(check,data,sizeof(data)));
    budget=10000;
    for(unsigned n=256;n<=260;n++){
        assert(commit(n,universal_crc32(data,n))==0);
        assert(universal_cfg_load() && universal_cfg_read(0,check,n));
        assert(!memcmp(check,data,n) && !universal_cfg_read(n,check,1));
    }
    assert(universal_cfg_erase() && !universal_cfg_is_active());
    assert(!universal_cfg_load() && !universal_cfg_read(0,check,1));
    puts("1025 interrupted commits, wrap, partial words and erase passed");
    return 0;
}
