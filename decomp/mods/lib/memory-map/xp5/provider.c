/* X-Processor 5: the MMU itself is asked, one 4 KiB page at a time, for a
 * privileged load and a privileged store. Its answer is the translation in
 * force now, whatever the size of the descriptor behind it; describe joins
 * the pages to runs. */
#include "../include/target/fm_memory_map_provider.h"
#include "include/xp5/fm_translation.h"

enum { PAGE = 0x1000 };

#define FAULT 1ull
#define OUTPUT_PAGE 0x0000fffffffff000ull

/* One half of PAR_EL1's attribute byte (MAIR's encoding) for Normal memory:
 * 4 is Non-cacheable. */
static uint8_t cached(uint32_t half)
{
    return half != 0u && half != 4u;
}

int FM_MemoryMap_providerGranule(const void *address, struct FM_MemoryMapRun *out)
{
    const uint64_t at = (uint64_t)(uintptr_t)address, inside = at & (PAGE - 1u);
    const uint64_t load = FM_MemoryMapXp5_translate(at, 0), store = FM_MemoryMapXp5_translate(at, 1);
    const uint64_t found = load & FAULT ? store : load;
    const uint32_t attribute = (uint32_t)(found >> 56);

    *out = (struct FM_MemoryMapRun){.bytes = (unsigned int)(PAGE - inside)};
    if (found & FAULT) return 1;
    out->mapped = 1;
    out->physical = (found & OUTPUT_PAGE) | inside;
    out->readable = !(load & FAULT);
    out->writable = !(store & FAULT);
    /* An outer half of 0 is Device memory, and the inner half then says which. */
    out->normal = attribute >> 4 != 0u;
    out->inner_cached = out->normal && cached(attribute & 15u);
    out->outer_cached = out->normal && cached(attribute >> 4);
    return 1;
}

int FM_MemoryMap_providerAvailable(void)
{
    return 1;
}
