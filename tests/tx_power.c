#include "power.h"
#undef NDEBUG
#include <assert.h>
int main(void)
{
    uint32_t base=UINT32_MAX-1000000u;
    assert(tx_power_state(base+1999999u,base,0,0,0)==TX_ACTIVE);
    assert(tx_power_state(base+2000000u,base,0,0,0)==TX_LIGHT);
    assert(tx_power_state(base+299999999u,base,0,0,0)==TX_LIGHT);
    uint32_t t=base+300000000u;
    assert(tx_power_state(t,base,0,0,0)==TX_DEEP);
    assert(tx_power_state(t,base,1,0,0)==TX_LIGHT);
    assert(tx_power_state(t,base,0,0,1)==TX_LIGHT);
    assert(tx_power_state(t,base,0,1,0)==TX_ACTIVE);
    assert(tx_power_state(t,t,1,0,0)==TX_ACTIVE);
}
