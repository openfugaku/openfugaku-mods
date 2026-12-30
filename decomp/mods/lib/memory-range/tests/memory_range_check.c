#include <assert.h>
#include <stdint.h>
#include "fm_memory_range.h"

int main(void)
{
    unsigned char bytes[16];
    uintptr_t start, end;
    assert(FM_memoryRange(bytes, 4, &start, &end));
    assert(start == (uintptr_t)bytes && end == start + 4);
    assert(!FM_memoryRange(0, 1, &start, &end));
    assert(!FM_memoryRange(bytes, 0, &start, &end));
    assert(!FM_memoryRange((const void *)(uintptr_t)-4, 8, &start, &end));
    assert(FM_memoryRangesOverlap(10, 20, 19, 30));
    assert(!FM_memoryRangesOverlap(10, 20, 20, 30));
    assert(!FM_memoryRangesOverlap(20, 30, 10, 20));
    assert(FM_memoryRangesOverlap(10, 20, 11, 12));
    return 0;
}
