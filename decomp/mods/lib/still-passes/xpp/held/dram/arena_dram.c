/* lib/still-passes/xpp: the effect arena's DRAM backing (include/xpp_still.h "The arena's backing"): the target's
 * xpp_still_cached_arena, XPP_STILL_CACHED_ARENA_BYTES of cached, shareable DRAM that stock never uses (the target's
 * symbol evidence). arena.c holds at most one block at a time, except while it resizes, when it takes the new size
 * before giving the old back: both are this block, so a take hands it out whatever is held and a give does nothing.
 * The end of the block is the passes' kept tables (target/xpp_still_kept.h).
 * Its contents are undefined at every take (include/xpp_still.h "The effect arena"). */
#if defined(__arm__) && !defined(__SOFTFP__)
#pragma GCC target("general-regs-only")
#endif
#include "../../include/xpp_still.h"
#include "include/target/xpp_still_kept.h"
#include "fm_cardio.h"

_Static_assert(XPP_EFFECT_ARENA_WIDE_BYTES + 63u <= XPP_STILL_ARENA_ROOM, "the wide arena fits before the kept tables");

void *xpp_still_arena_backing_take(unsigned int bytes)
{
    return bytes && bytes <= XPP_STILL_ARENA_ROOM ? xpp_still_cached_arena : 0;
}

void xpp_still_arena_backing_give(void *block)
{
    (void)block;
}

int xpp_still_arena_backing_placed(void) { return 1; }

/* cardio/xpp's own answer (fm_cardio_shot.h), until camera-state has the phase of a shot. */
int FM_Cardio_shotWindow(void);
int xpp_still_arena_backing_shot_window(void) { return FM_Cardio_shotWindow(); }
