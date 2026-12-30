/* The REC path takes an exclusive lease on a checked block of cached DRAM.
 * The target defines the range and its usable size. Stock may use the range
 * in another mode, so invalidate the used span on admission and clean and
 * invalidate it before dropping ownership. A7 by-VA maintenance reaches both
 * cores and L2. No device uses the cached block while the lease is held.
 *
 * RAW conversion leases an uncached stock graphics-pool extent. It does not
 * use the REC block, which may overlap stock's playback decoder workspace.
 * The contents of either reservation are undefined on admission. */
#if defined(__arm__)
#pragma GCC target("general-regs-only")
#endif

#include <stdint.h>
#include "../include/xpp_still_arena.h"
#include "../include/xpp_still.h"
#include "../include/xpp_conversion_cache.h"
#include "fm_caches.h"
#include "fm_xpp_conversion_lease.h"
#include "fm_xpp_graphics_lease.h"

extern unsigned char xpp_still_cached_arena[];

/* The A7's data-cache line: a lease is whole lines of the block (64-byte aligned, whole lines long), so its
 * maintenance never reaches past it (lib/caches refuses part of a line). */
#define LINE 64u
_Static_assert(XPP_STILL_CACHED_ARENA_BYTES % LINE == 0, "the block is whole lines");

/* One owner at a time across both sources: a REC run and a RAW conversion
 * never overlap in the chain's shared stages. */
enum { FREE, OWNED, LENT };
static unsigned int owned;
/* A REC run is waiting for the lent block. */
static unsigned int recalled;
#define RECALL_MS 1000u
#define RECALL_POLL_MS 10u
/* As in chain.c: 0 = yield, else a delay in ms; ticks x 10. */
extern int dispatch_delay_request(unsigned int milliseconds);
extern unsigned int dispatch_elapsed_milliseconds(unsigned int since);
static unsigned int cached_bytes;
static unsigned char *conversion_lease;
static unsigned int conversion_epoch;       /* the graphics pool the lease is from */

/* Free -> state. Otherwise the state that is in the way. */
static unsigned int take(unsigned int state)
{
    unsigned int expected = FREE;
    (void)__atomic_compare_exchange_n(&owned, &expected, state, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
    return expected;
}

static int take_recalling(void)
{
    unsigned int holder = take(OWNED);
    if (holder == LENT) {
        const unsigned int since = dispatch_elapsed_milliseconds(0);
        __atomic_store_n(&recalled, 1u, __ATOMIC_RELEASE);
        do {
            (void)dispatch_delay_request(RECALL_POLL_MS);
            holder = take(OWNED);
        } while (holder == LENT && dispatch_elapsed_milliseconds(0) - since < RECALL_MS);
        __atomic_store_n(&recalled, 0u, __ATOMIC_RELEASE);
    }
    return holder == FREE;
}

static unsigned char *reserve_cached(unsigned int bytes, unsigned int state)
{
    if (!bytes || bytes > XPP_STILL_CACHED_ARENA_BYTES)
        return 0;
    if (state == LENT ? take(LENT) != FREE : !take_recalling())
        return 0;
    cached_bytes = (bytes + LINE - 1) & ~(LINE - 1);
    /* Retire any line of the span a previous owner left valid. */
    FM_Caches_transfer(xpp_still_cached_arena, cached_bytes, FM_CACHES_INVALIDATE, FM_CACHES_NONE);
    return xpp_still_cached_arena;
}

#ifdef XPP_STILL_RAW_EDITOR
/* The conversion lease's cached sections (xpp_conversion_cache.h), switched back on release. */
static unsigned int conversion_first, conversion_cached;

static unsigned char *offered;
static unsigned int offered_bytes;

void FM_XppStillArena_offer(unsigned char *arena, unsigned int bytes)
{
    offered = arena;
    offered_bytes = arena ? bytes : 0;
}
#endif

static unsigned char *reserve_conversion(unsigned int bytes)
{
    unsigned char *lease;
    /* Stock reset the pool since: the lease ended with it. */
    if (conversion_lease && conversion_epoch != FM_XppGraphics_poolEpoch())
        conversion_lease = 0;
    if (!bytes || bytes > XPP_STILL_CACHED_ARENA_BYTES || conversion_lease)
        return 0;
#ifdef XPP_STILL_RAW_EDITOR
    unsigned int rounded;
    if (offered && bytes <= offered_bytes)
        return offered;           /* the draft's lease, already mapped by its owner */
    lease = FM_XppConversionCache_reserve(bytes, &rounded, &conversion_epoch);
    if (lease)
        conversion_cached = FM_XppConversionCache_on((unsigned int)(uintptr_t)lease, rounded, &conversion_first);
    else
#endif
        lease = FM_XppGraphics_reserveLease(bytes, 64u, 1u, &conversion_epoch);
    return lease;
}

unsigned char *FM_XppStillArena_reserve(unsigned int bytes, unsigned int converting_raw)
{
    unsigned int expected = 0;
    if (converting_raw) {
        unsigned char *lease;
        if (!__atomic_compare_exchange_n(&owned, &expected, 1u, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
            return 0;
        lease = reserve_conversion(bytes);
        if (!lease)
            __atomic_store_n(&owned, 0u, __ATOMIC_RELEASE);
        else
            conversion_lease = lease;
        return lease;
    }
    return reserve_cached(bytes, OWNED);
}

unsigned char *FM_XppStillArena_lend(unsigned int bytes)
{
    return FM_XppStillArena_recalled() ? 0 : reserve_cached(bytes, LENT);
}

int FM_XppStillArena_recalled(void)
{
    return __atomic_load_n(&recalled, __ATOMIC_ACQUIRE) != 0;
}

void FM_XppStillArena_release(unsigned char *arena, unsigned int converting_raw)
{
    if (converting_raw) {
#ifdef XPP_STILL_RAW_EDITOR
        if (arena && arena == conversion_lease && arena == offered) {
            conversion_lease = 0;
            __atomic_store_n(&owned, 0u, __ATOMIC_RELEASE);
            return;
        }
        if (arena && arena == conversion_lease) {
            FM_XppConversionCache_off(conversion_first, conversion_cached);
            conversion_cached = 0;
        }
#endif
        if (arena && arena == conversion_lease) {
            /* A refused release keeps the handle, never reused or retried, until stock resets the pool.
             * After a reset the address is someone else's. */
            if (conversion_epoch != FM_XppGraphics_poolEpoch() || !FM_XppGraphics_releaseConversion(arena))
                conversion_lease = 0;
            __atomic_store_n(&owned, 0u, __ATOMIC_RELEASE);
        }
        return;
    }
    if (arena == xpp_still_cached_arena) {
        /* Publish the last mod writes, then drop every line of the span: stock
         * may take the range through DMA or an uncached mapping next. */
        FM_Caches_transfer(xpp_still_cached_arena,
                                       cached_bytes ? cached_bytes : XPP_STILL_CACHED_ARENA_BYTES, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
        cached_bytes = 0;
        __atomic_store_n(&owned, 0u, __ATOMIC_RELEASE);
    }
}

/* Every run reserves and releases its own memory: there is nothing to resize. */
void xpp_still_arena_changed(void) {}
