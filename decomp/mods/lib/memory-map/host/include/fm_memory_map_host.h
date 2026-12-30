#ifndef FM_MEMORY_MAP_HOST_H
#define FM_MEMORY_MAP_HOST_H

/* A synthetic ARMv7 short-descriptor mapping for contract tests: the
 * registers a walk reads and the physical memory that holds its tables. */

#include <stdint.h>

#include "fm_short_descriptor.h"

struct FM_MemoryMapHost {
    struct FM_ShortDescriptorRegisters registers;
    const uint32_t *memory;     /* the words of physical memory from base */
    uint32_t base;
    uint32_t words;
};

/* The mapping describe reads from now on, kept by pointer; 0 makes the
 * tables unreadable. */
void FM_MemoryMapHost_use(const struct FM_MemoryMapHost *mapping);

#endif
