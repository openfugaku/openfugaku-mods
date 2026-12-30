#include "fm_memory_range.h"

int FM_memoryRange(const void *pointer, size_t bytes,
                   uintptr_t *start, uintptr_t *end)
{
    uintptr_t address = (uintptr_t)pointer;
    if (!pointer || !bytes || bytes > (uintptr_t)-1 - address)
        return 0;
    *start = address;
    *end = address + bytes;
    return 1;
}

int FM_memoryRangesOverlap(uintptr_t first_start, uintptr_t first_end,
                           uintptr_t second_start, uintptr_t second_end)
{
    return first_start < second_end && second_start < first_end;
}
