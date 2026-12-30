/* lib/still-passes/xpp: the effect arena's backing on X-Processor 4 (include/xpp_still_cached.h "The arena's backing").
 *
 * XPP_STILL_ARENA_BULK (a target fact): the target has a bulk region for it, and the arena is a buffer the
 * linker places there: cached DRAM, as stock's heap is, that costs stock nothing. arena.c holds at most one block at a
 * time, except while it resizes, when it takes the new size before giving the old back: both are this buffer, so a take
 * hands it out whatever is held and a give does nothing. Its contents are undefined at every take.
 *
 * Any other target: stock's 2 MiB heap, while XPP_ARENA_RESERVE contiguous bytes stay free after the take (probed with
 * one larger request given straight back). That is less than stock's largest screens need (FM_STOCK_HEAP_RESERVE,
 * x70_lifetime.h): with this block and Focalized UI's held, such a screen can hang the camera. The larger reserve would
 * refuse the arena on every such body, so HALATION and SMOOTH SKIN would not run: it needs a bulk region instead. */
#include "../../include/xpp_still.h"

#if defined(__arm__) && !defined(__SOFTFP__)
#pragma GCC target("general-regs-only")
#endif

#ifdef XPP_STILL_ARENA_BULK
#include "x70mod.h"

/* arena.c asks for the size it wants plus 63 bytes and aligns the block itself. No X-Processor 4 build links MIST
 * FILTER, the one pass that asks for more (XPP_EFFECT_ARENA_WIDE_BYTES); a larger request is refused. */
#define ARENA_BYTES (XPP_EFFECT_ARENA_BYTES + 63u)
static unsigned char xpp_still_bulk_arena[ARENA_BYTES] X70_DATA_REGION_BULK(xpp_still_bulk_arena)
    __attribute__((aligned(64)));


void *xpp_still_arena_backing_take(unsigned int bytes)
{
    return bytes && bytes <= sizeof xpp_still_bulk_arena ? xpp_still_bulk_arena : 0;
}

void xpp_still_arena_backing_give(void *block)
{
    (void)block;
}

int xpp_still_arena_backing_placed(void) { return 1; }
#else
#ifndef XPP_ARENA_RESERVE
#define XPP_ARENA_RESERVE 65536u
#endif

extern void *malloc(unsigned int bytes);    /* stock dlmalloc, task context */
extern void free(void *block);


void *xpp_still_arena_backing_take(unsigned int bytes)
{
    void *probe;
    if (!bytes || bytes > 0x7fffffffu - XPP_ARENA_RESERVE)
        return 0;
    probe = malloc(bytes + XPP_ARENA_RESERVE);
    if (!probe)
        return 0;
    free(probe);
    return malloc(bytes);
}

void xpp_still_arena_backing_give(void *block)
{
    free(block);
}

int xpp_still_arena_backing_placed(void) { return 0; }
#endif

int xpp_still_arena_backing_shot_window(void) { return 0; }
