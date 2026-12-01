#include "sequence.h"
#undef NDEBUG
#include <assert.h>
int main(void)
{
    rf_sequence_t s={0};
    assert(accept_sequence(&s,255,UINT32_MAX-5));
    assert(!accept_sequence(&s,255,1));
    assert(accept_sequence(&s,0,2));
    assert(!accept_sequence(&s,255,3));
    assert(accept_sequence(&s,3,20));
    assert(!accept_sequence(&s,131,21));
    assert(accept_sequence(&s,131,100020));
}
