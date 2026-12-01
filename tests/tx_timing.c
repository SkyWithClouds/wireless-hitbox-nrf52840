#include "air.h"
#include "board.h"
#include "battery.h"
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdbool.h>

// Relative to first TXEN. Expand both ends of each on-air interval to
// cover TXEN->preamble 35..50 us, including fractional-us phase rounding.
// Give RX 70 us blind at entry (RU, disable/rearm and software margin).
static unsigned hit(unsigned channel, int begin, int end)
{
    for (unsigned i=0; i<RF_COPIES; ++i) {
        int tx = i * RF_SLOT_US;
        if (i % RF_CHANNELS == channel && tx + 35 > begin + 70 &&
            tx + 50 + RF_AIR_US < end) return i+1;
    }
    return 0;
}

int main(void)
{
    unsigned worst=0;
    // The current partial dwell can end on ANY us between 0 and 885.
    // Pretend its first 70 us are blind even when already listening.
    // The next dwell uses its minimum; any SOF extension only helps.
    for (unsigned ch=0; ch<RF_CHANNELS; ++ch) {
        for (int hop=0; hop<=RF_DWELL_US+RF_SOF_EXTENSION_US+10; ++hop) {
            unsigned n=hit(ch,0,hop);
            if (!n) n=hit((ch+1)%RF_CHANNELS,hop,hop+RF_DWELL_US-2);
            assert(n);
            if (n>worst) worst=n;
        }
    }
    printf("All %u hops x %u channels covered; latest guaranteed copy %u\n",
           RF_DWELL_US+RF_SOF_EXTENSION_US+11, RF_CHANNELS, worst);
    uint64_t used = (UINT64_C(1)<<SDA_PIN) | (UINT64_C(1)<<SCL_PIN) |
        (UINT64_C(1)<<INT_AIN_PIN) | (UINT64_C(1)<<13) | (UINT64_C(1)<<18);
    for(unsigned i=0; i<18; ++i) {
        uint64_t bit=UINT64_C(1)<<key_pin[i];
        assert(!(used & bit));
        used |= bit;
    }
    assert(battery_percent(-1)==0 && battery_percent(4095)==100);
    assert(battery_percent(2134)==40);
    for(int i=1;i<4096;i++) assert(battery_percent(i)>=battery_percent(i-1));
    return 0;
}
