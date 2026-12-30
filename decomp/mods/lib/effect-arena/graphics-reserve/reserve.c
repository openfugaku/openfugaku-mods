/* The arena is one display-sized block, held only while a pass's settings
 * want it. Bodies with a checked spare-memory reservation use that first;
 * the EXR II memory implementation tries the graphics pool first, using its
 * cached alias where the body's facts prove it, then falls back to the stock
 * heap. The block is freed on return. */
#include "x70mod.h"
#include "fm_memory_runtime.h"
#include "../include/x70_effect_arena_reserve.h"

static struct FM_MemoryRuntime memory;

unsigned char *x70_effect_arena_reserve(unsigned int bytes)
{
    if (!bytes)
        return 0;
    return FM_MemoryRuntime_acquire(&memory, bytes, X70_EFFECT_ARENA_LINE);
}

void x70_effect_arena_unreserve(unsigned char *arena)
{
    FM_MemoryRuntime_release(&memory, arena);
}
