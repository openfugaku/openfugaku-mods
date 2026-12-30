#ifndef X70_EFFECT_ARENA_H
#define X70_EFFECT_ARENA_H
/* One working arena for the per-shot buffers of the still passes, held only
 * during a still run that takes it. lib/still-passes runs the passes one
 * after another on the metadata task, each to completion, so no two passes
 * hold working memory at once: each pass takes a fixed slice of this arena
 * for the length of its run. Anything a pass keeps between shots (tables, noise patterns) stays
 * in the pass's own storage, never here.
 *
 * Layout. Each body's adapter (lib/effect-arena/<target>) lays out the slices
 * of the passes it builds (x70_effect_arena_layout.h) and reserves the arena
 * (x70_effect_arena_reserve).
 *
 * Core 1. A pass's core-1 job writes only its private buffers in its slice.
 * A job that latches stalled (lib/core1-job) may still write them at any time
 * later, so the pass quarantines that range: a later take of any slice
 * overlapping it is refused for the rest of the session, the refusal is
 * counted and logged, and the pass skips its effect for that shot (the plane
 * is unchanged). The stalled pass itself keeps its slice: a stalled core-1
 * state sends every later shot of that pass to CPU0 alone, which never
 * touches the quarantined buffers. Passes whose slices are clear keep
 * running. A quarantine lasts only while the owner's core-1 state is
 * quarantined (lib/core1-job): once core 1 has returned from the abandoned
 * job, the next take drops the entry and the range is free again.
 *
 * Caches. take() cleans and invalidates the slice in CPU0's cache, so no
 * dirty line left by the slice's previous user can reach memory under a
 * core-1 write, and every core-1 job cleans what it wrote before it finishes
 * (the existing rule), so core 1 never leaves dirty lines here. The arena is
 * ordinary cached memory, 32-byte aligned; no device reads or writes it. */

#include "fm_core_jobs.h"
#include "x70_effect_arena_reserve.h"

/* The body's slices and X70_EFFECT_ARENA_BYTES (lib/effect-arena/<target>):
 * the passes it builds and its shot width. */
#include "x70_effect_arena_layout.h"

/* Holding. The first take() of a still run reserves the whole arena
 * (x70_effect_arena_reserve); x70_effect_arena_run_ended, which lib/still-passes
 * sends after the passes and before stock compresses the shot, returns it
 * (x70_effect_arena_unreserve), as do a camera mode change and TEARDOWN; a
 * burst frame's run keeps it for the next frame until a single shot's run
 * or leaving REC returns it. A
 * return is refused while a stalled core-1 job may still write the arena (a
 * quarantine below) and is retried at the next of those. */
/* The return those events run; exposed for tests. */
void x70_effect_arena_return(void);

/* The arena base while held: X70_EFFECT_ARENA_BYTES, 32-byte aligned, or 0.
 * A failed reservation is logged once and counted in x70_effect_arena_failed; take() then returns 0, so each pass skips with
 * its "no working memory" status. Read it only after a successful take(),
 * within the same still run. x70_effect_arena_acquired and
 * x70_effect_arena_returned count reservations and returns. */
extern unsigned char *x70_effect_arena;
extern unsigned int x70_effect_arena_failed, x70_effect_arena_acquired, x70_effect_arena_returned;

/* Owners, for the refusal record. */
enum { X70_EFFECT_COLOR = 1, X70_EFFECT_CLARITY, X70_EFFECT_GRAIN, X70_EFFECT_HALATION, X70_EFFECT_NEGATIVE,
       X70_EFFECT_FUSED, X70_EFFECT_SMOOTH_SKIN, X70_EFFECT_COLOR_SPACE };

/* CPU0, from a still pass. The slice at offset (bytes long), cleaned and
 * invalidated in this core's cache, or 0 when it overlaps a range another
 * owner quarantined (counted in x70_effect_arena_refusals, logged). offset
 * and bytes are whole lines (X70_EFFECT_ARENA_LINE), else 0: a caller rounds
 * its size up inside its own slice. */
void *x70_effect_arena_take(unsigned int owner, unsigned int offset, unsigned int bytes);
/* CPU0, after a pass's core-1 job latched stalled: storage..storage+bytes
 * (inside the arena) may still be written by that job, until
 * FM_CoreJobs_quarantined(core1) releases it. */
void x70_effect_arena_quarantine(unsigned int owner, const void *storage, unsigned int bytes,
                                 struct FM_CoreJob *core1);
/* CPU0, from the still chain: around every run. A burst frame keeps the arena
 * for the next one. */
void x70_effect_arena_run_begins(void);
void x70_effect_arena_run_ended(int burst);

#endif
