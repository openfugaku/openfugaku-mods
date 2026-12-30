/* lib/effect-arena harness entry points: takes and quarantines by owner,
 * with two owners' lib/core1-job states the harness sets. */
#include "x70mod.h"
#include "fm_core_jobs.h"
#include "x70_effect_arena.h"

#define ENTRY __attribute__((section(".text.x70mod_runtime")))   /* kept: called by the harness */

X70_SHARED struct FM_CoreJob fixture_core1[2];

/* `running` marks a still run in progress; the still run's end returns the
 * arena (lib/effect-arena, x70_effect_arena_run_ended). */
ENTRY void fixture_finish(unsigned int running)
{
    if (running)
        x70_effect_arena_run_begins();
    x70_effect_arena_return();
}

ENTRY unsigned int fixture_take(unsigned int owner, unsigned int offset, unsigned int bytes)
{
    return (unsigned int)x70_effect_arena_take(owner, offset, bytes);
}

/* Owner `owner` abandons a job (index `state` of fixture_core1, stalled
 * with its completion outstanding) that may still write offset..+bytes;
 * state 2 records no core-1 state (never released). */
ENTRY void fixture_quarantine(unsigned int owner, unsigned int offset, unsigned int bytes, unsigned int state)
{
    struct FM_CoreJob *c = state < 2 ? &fixture_core1[state] : 0;
    if (c) {
        c->stalled = 1;
        c->outstanding = 7;
    }
    x70_effect_arena_quarantine(owner, x70_effect_arena + offset, bytes, c);
}

/* Core 1 runs the abandoned job's completion. */
ENTRY void fixture_returned(unsigned int state)
{
    fixture_core1[state].outstanding = 0;
}

ENTRY unsigned int fixture_stalled(unsigned int state)
{
    return fixture_core1[state].stalled;
}

/* A still run ends; `burst` marks a frame shot
 * in continuous drive. */
ENTRY void fixture_run_finished(unsigned int burst)
{
    x70_effect_arena_run_ended(burst != 0);
}
