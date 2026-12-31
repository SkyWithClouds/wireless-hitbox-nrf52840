#include "usb_config_hid.h"
#include "universal_cfg_runtime.h"
#include "network.h"
#include <string.h>

enum { ST_OK, ST_ERR_LEN, ST_ERR_CRC, ST_ERR_BOARD, ST_ERR_FLASH, ST_ERR_CMD, ST_ERR_BUSY };
static uint8_t out[FRAME_DATA];
uint8_t response[HID_SIZE] __attribute__((aligned(4)));

static void send_response(uint8_t cmd,uint8_t seq,uint8_t status,const uint8_t *data,uint16_t length)
{
    memset(response,0,sizeof(response));response[0]=cmd|0x80;response[1]=seq;response[2]=status;
    if(length>FRAME_DATA)length=FRAME_DATA;
    response[4]=(uint8_t)length;response[5]=(uint8_t)(length>>8);
    if(length&&data)memcpy(response+6,data,length);

}
static uint32_t get32(const uint8_t *p)
{ return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24); }
static void put16(uint8_t *p,uint16_t x){p[0]=(uint8_t)x;p[1]=(uint8_t)(x>>8);}
static void put32(uint8_t *p,uint32_t x){p[0]=(uint8_t)x;p[1]=(uint8_t)(x>>8);p[2]=(uint8_t)(x>>16);p[3]=(uint8_t)(x>>24);}

void hid_request(const uint8_t *request,uint16_t size,const monitor_t *live)
{
    if(size<2)return;
    if(size!=HID_SIZE){send_response(request[0],request[1],ST_ERR_LEN,NULL,0);return;}
    uint8_t cmd=request[0],seq=request[1];
    uint16_t len=(uint16_t)(request[4]|(request[5]<<8));
    const uint8_t *p=request+6;
    if(request[2] || request[3] || len>FRAME_DATA){send_response(cmd,seq,ST_ERR_LEN,NULL,0);return;}
    uint16_t n=0;
    switch(cmd){
    case 0x01:{
        if(len){send_response(cmd,seq,ST_ERR_LEN,NULL,0);break;}
        out[n++]=1;out[n++]=0;out[n++]=0;put16(out+n,CONFIG_SCHEMA_VER);n+=2;
        out[n++]=universal_cfg_is_active()?1:0;put32(out+n,universal_cfg_generation());n+=4;
        put16(out+n,CONFIG_HW_LEN);n+=2;put16(out+n,universal_cfg_layout_length());n+=2;
        put16(out+n,CONFIG_PAGE_SIZE);n+=2;put32(out+n,game_network.base);n+=4;
        out[n++]=game_network.prefix;memcpy(out+n,game_network.channel,3);n+=3;
        out[n++]=live->battery;uint64_t mask=live->reset;
        put32(out+n,(uint32_t)mask);n+=4;put32(out+n,(uint32_t)(mask>>32));n+=4;
        send_response(cmd,seq,ST_OK,out,n);break;
    }
    case 0x02:{
        if(len!=4){send_response(cmd,seq,ST_ERR_LEN,NULL,0);break;}
        uint16_t offset=(uint16_t)(p[0]|(p[1]<<8)),want=(uint16_t)(p[2]|(p[3]<<8));
        if(!want || want>FRAME_DATA){send_response(cmd,seq,ST_ERR_LEN,NULL,0);break;}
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
        put32(out,live->keys);put32(out+4,live->p0);put16(out+8,(uint16_t)live->p1);out[10]=live->selector;out[11]=live->battery;
        send_response(cmd,seq,ST_OK,out,12);break;
    case 0x05:
        if(len!=4||get32(p)!=UINT32_C(0x57424842)){send_response(cmd,seq,ST_ERR_LEN,NULL,0);break;}
        send_response(cmd,seq,ST_OK,NULL,0);break;
    case 0x06:
        if(len!=4||get32(p)!=UINT32_C(0x45524153)){send_response(cmd,seq,ST_ERR_LEN,NULL,0);break;}
        send_response(cmd,seq,universal_cfg_erase()?ST_OK:ST_ERR_FLASH,NULL,0);break;
    case 0x07:
        if((len==5||len==9)&&p[0]==1){
            network_t net=network_for(get32(p+1));
            if(len==9)memcpy((uint8_t *)&net+4,p+5,4);
            slot_t test=make_slot(net,1);
            if(!valid_slot(&test)){send_response(cmd,seq,ST_ERR_BOARD,NULL,0);break;}
            if(!network_configure(net)){send_response(cmd,seq,ST_ERR_FLASH,NULL,0);break;}
        }else if(len!=1||p[0]!=0){send_response(cmd,seq,ST_ERR_LEN,NULL,0);break;}
        memcpy(out,&game_network,8);put32(out+8,network_generation());
        send_response(cmd,seq,ST_OK,out,12);
        break;
    case 0x08:{
        if(len){send_response(cmd,seq,ST_ERR_LEN,NULL,0);break;}
        const telemetry_t *t=&live->telemetry;
        out[n++]=TELEMETRY_VERSION;
        out[n++]=t->caps;
        out[n++]=t->validity;
        out[n++]=t->source;
        out[n++]=t->usb_present?1:0;
        out[n++]=t->percent;
        put16(out+n,t->raw_mv);n+=2;
        put16(out+n,t->mv);n+=2;
        put16(out+n,t->seq);n+=2;
        put32(out+n,t->age_ms);n+=4;
        send_response(cmd,seq,ST_OK,out,n);break;
    }
    default:send_response(cmd,seq,ST_ERR_CMD,NULL,0);break;
    }
}
