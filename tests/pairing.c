#include "pair_protocol.h"
#undef NDEBUG
#include <assert.h>
#include <string.h>

static void pair(uint32_t token,uint32_t id)
{
    pair_session_t tx={.token=token},rx={0};
    pair_frame_t hello={HELLO,token,0};
    assert(rx_step(&rx,hello,id)==OFFER && rx_step(&rx,hello,id+1)==OFFER && rx.id==id);
    assert(!rx_step(&rx,(pair_frame_t){HELLO,token+1,0},id));
    assert(tx_step(&tx,(pair_frame_t){OFFER,token,id})==ACCEPT);
    assert(!tx_step(&tx,(pair_frame_t){STORED,token,id+1}));
    assert(rx_step(&rx,(pair_frame_t){ACCEPT,token,id},id)==STORED);
    rx.committed=true;
    assert(rx_step(&rx,(pair_frame_t){ACCEPT,token,id},id)==STORED);
    assert(tx_step(&tx,(pair_frame_t){STORED,token,id})==FINISH);
    assert(rx_step(&rx,(pair_frame_t){FINISH,token,id},id)==FINISH);
}
int main(void)
{
    assert(!pairing_strobe(true,100,101) && !pairing_strobe(true,110,100));
    assert(pairing_strobe(true,4999,UINT32_MAX-1) && !pairing_strobe(false,5001,0));
    pair(11,0x12345678);pair(12,0x89abcdef);
    assert(net_crc("123456789",9)==0xcbf43926u);
    slot_t old=make_slot(network_for(0x12345678),UINT32_MAX);
    slot_t next=make_slot(network_for(0x89abcdef),0), torn;
    memset(&torn,255,sizeof(torn));
    assert(newest_slot(&torn,&torn)<0 && network_default.base==DEFAULT_BASE);
    for(unsigned i=1;i<sizeof(slot_t)/4;i++){
        memcpy((char *)&torn+4*i,(char *)&next+4*i,4);
        assert(newest_slot(&old,&torn)==0);
    }
    torn.magic=next.magic;
    assert(newest_slot(&old,&torn)==1);
    torn.net.prefix^=1;assert(newest_slot(&old,&torn)==0);
    old.crc^=1;assert(newest_slot(&old,&torn)==-1);
}
