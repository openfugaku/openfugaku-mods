#include "fm_memory_map_host.h"
#include "../include/target/fm_memory_map_provider.h"

static const struct FM_MemoryMapHost *current;

void FM_MemoryMapHost_use(const struct FM_MemoryMapHost *mapping)
{
    current = mapping;
}

static int readWord(void *context, uint32_t physical, uint32_t *word)
{
    const struct FM_MemoryMapHost *mapping = context;
    uint32_t index;
    if (physical < mapping->base || (physical & 3u)) return 0;
    index = (physical - mapping->base) / 4u;
    if (index >= mapping->words) return 0;
    *word = mapping->memory[index];
    return 1;
}

/* The format's addresses are 32 bits wide: a host address above them has no
 * translation. */
int FM_MemoryMap_providerGranule(const void *address, struct FM_MemoryMapRun *out)
{
    struct FM_ShortDescriptorGranule granule;
    uintptr_t at = (uintptr_t)address;
    if (!current) return 0;
    if ((uint64_t)at >> 32) {
        *out = (struct FM_MemoryMapRun){.bytes = 0x00100000u};
        return 1;
    }
    if (!FM_ShortDescriptor_granule(&current->registers, (uint32_t)at, readWord, (void *)current, &granule))
        return 0;
    *out = (struct FM_MemoryMapRun){
        .physical = granule.physical,
        .bytes = granule.bytes,
        .mapped = granule.mapped,
        .normal = granule.normal,
        .inner_cached = granule.inner_cached,
        .outer_cached = granule.outer_cached,
        .readable = granule.readable,
        .writable = granule.writable,
    };
    return 1;
}

int FM_MemoryMap_providerAvailable(void)
{
    return current && !(current->registers.ttbcr & (1u << 31));
}
