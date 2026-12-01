#include "input.h"
#undef NDEBUG
#include <assert.h>
int main(void)
{
    hb_keys_t k={0};
    assert(hb_sample(&k,1,UINT32_MAX-100)==1);
    assert(hb_sample(&k,2,50)==3 && hb_clean(3,false)==0);
    assert(hb_sample(&k,2,5000)==2);
    assert(hb_clean(0x4000f,true)==0 && hb_clean(0x40001,false)==0x40001);
    return 0;
}
