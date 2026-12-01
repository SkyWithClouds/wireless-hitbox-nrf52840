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
    assert(board_valid(&tx_board,NULL));
    assert(battery_percent_mv(-1)==0 && battery_percent_mv(5000)==100);
    assert(battery_percent_mv(3750)==40);
    for(int i=1;i<5000;i++)assert(battery_percent_mv(i)>=battery_percent_mv(i-1));
    return 0;
}
