#include "fm_memory_map.h"
#include "target/fm_memory_map_provider.h"

/* Whether next carries on run: both unmapped, or next maps the following
 * physical bytes with the same attributes. */
static int continues(const struct FM_MemoryMapRun *run, const struct FM_MemoryMapRun *next)
{
    if (run->mapped != next->mapped) return 0;
    if (!run->mapped) return 1;
    return next->physical == run->physical + run->bytes && next->normal == run->normal &&
           next->inner_cached == run->inner_cached && next->outer_cached == run->outer_cached &&
           next->readable == run->readable && next->writable == run->writable;
}

int FM_MemoryMap_describe(const void *start, unsigned int bytes, struct FM_MemoryMapRun *out)
{
    uintptr_t at = (uintptr_t)start;
    struct FM_MemoryMapRun run, next;
    if (!out || !bytes || bytes - 1u > UINTPTR_MAX - at) return 0;
    if (!FM_MemoryMap_providerGranule(start, &run) || !run.bytes) return 0;
    while (run.bytes < bytes) {
        unsigned int left = bytes - run.bytes;
        if (!FM_MemoryMap_providerGranule((const void *)(at + run.bytes), &next) || !next.bytes) return 0;
        if (!continues(&run, &next)) break;
        run.bytes += next.bytes < left ? next.bytes : left;
    }
    if (run.bytes > bytes) run.bytes = bytes;
    *out = run;
    return 1;
}

int FM_MemoryMap_available(void)
{
    return FM_MemoryMap_providerAvailable();
}
