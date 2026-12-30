#ifndef FM_MEMORY_RANGE_H
#define FM_MEMORY_RANGE_H

#include <stddef.h>
#include <stdint.h>

int FM_memoryRange(const void *pointer, size_t bytes,
                   uintptr_t *start, uintptr_t *end);
int FM_memoryRangesOverlap(uintptr_t first_start, uintptr_t first_end,
                           uintptr_t second_start, uintptr_t second_end);

#endif
