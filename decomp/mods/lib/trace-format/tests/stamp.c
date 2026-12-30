#include <assert.h>
#include "fm_trace_format.h"

int main(void)
{
    unsigned side_effect = 0;
    FM_TRACE_OBSERVE(cache_begin, ++side_effect, ++side_effect);
    assert(!side_effect);
    struct FM_TraceStamp word = FM_Trace_stamp(123, 30000, 120,
                                              FM_TRACE_sd_write, 0xff000012u, ~0u);
    assert(word.tick == 123 && word.phase == 0x00787530u);
    assert(word.code == 0x09000012u && word.value == ~0u);
    return 0;
}
