#if defined(__arm__) && !defined(__SOFTFP__)
#pragma GCC target("general-regs-only")
#endif
#include "../include/xpp_still_memory.h"

#ifndef XPP_STILL_ARENA_BYTES
#define XPP_STILL_ARENA_BYTES XPP_STILL_CACHED_ARENA_BYTES
#endif
const struct FM_XppStillArenaPlan FM_XppStillArena_plan = {XPP_EFFECT_ARENA_BYTES, XPP_STILL_ARENA_BYTES};

int FM_XppStillMemory_layout(const FM_StillFeature *const *passes,
    unsigned int count, unsigned int active, unsigned int scratch_bytes,
    struct FM_XppStillMemory *memory)
{
    unsigned int k, bytes = scratch_bytes;
    memory->bytes = 0;
    if (count > FM_XPP_STILL_MEMORY_PASSES) return -22;
    for (k = 0; k < count; ++k) {
        const FM_StillFeature *pass = passes[k];
        memory->offsets[k] = 0;
        if (!(active >> k & 1u)) continue;
        if (!pass || (!!pass->table_bytes != !!pass->lend_tables)) return -22;
        if (!pass->table_bytes) continue;
        if (bytes > ~0u - 63u) return -22;
        bytes = (bytes + 63u) & ~63u;
        memory->offsets[k] = bytes;
        if (pass->table_bytes > ~0u - bytes) return -22;
        bytes += pass->table_bytes;
    }
    memory->bytes = bytes;
    return 0;
}

void FM_XppStillMemory_bind(const FM_StillFeature *const *passes,
    unsigned int count, unsigned int active,
    const struct FM_XppStillMemory *memory, unsigned char *base)
{
    unsigned int k;
    for (k = 0; k < count; ++k)
        if ((active >> k & 1u) && passes[k]->lend_tables)
            passes[k]->lend_tables(base ? base + memory->offsets[k] : 0);
}
