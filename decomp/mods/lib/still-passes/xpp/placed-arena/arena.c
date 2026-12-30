/* The still run's memory on a body without a cached block of its own (X-E3): a buffer the linker places, so a build it
 * does not fit fails and no shot can be refused it. RAW CONVERSION has no passes here. */
#if defined(__arm__) && !defined(__SOFTFP__)
#pragma GCC target("general-regs-only")
#endif
#include "x70mod.h"
#include "../include/xpp_still.h"
#include "../include/xpp_still_arena.h"

static unsigned char still_arena[XPP_STILL_ARENA_BYTES] X70_DATA_REGION_BULK(still_arena) __attribute__((aligned(64)));
static unsigned int owned;

/* Observed by the still-effect replay probes on the other core. */
volatile unsigned int xpp_placed_arena_leases, xpp_placed_arena_releases, xpp_placed_arena_refused,
    xpp_placed_arena_state, xpp_placed_arena_capacity;

/* There is nothing to resize. */
void xpp_still_arena_changed(void) {}

unsigned char *FM_XppStillArena_reserve(unsigned int bytes, unsigned int converting_raw)
{
    if (!bytes || bytes > sizeof still_arena || converting_raw || __atomic_exchange_n(&owned, 1u, __ATOMIC_ACQUIRE)) {
        ++xpp_placed_arena_refused;
        return 0;
    }
    xpp_placed_arena_capacity = bytes;
    xpp_placed_arena_state = 1;
    ++xpp_placed_arena_leases;
    return still_arena;
}

void FM_XppStillArena_release(unsigned char *arena, unsigned int converting_raw)
{
    if (arena != still_arena || converting_raw || !owned)
        return;
    xpp_placed_arena_capacity = 0;
    xpp_placed_arena_state = 0;
    ++xpp_placed_arena_releases;
    __atomic_store_n(&owned, 0u, __ATOMIC_RELEASE);
}
