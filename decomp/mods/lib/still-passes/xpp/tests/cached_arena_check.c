#include <assert.h>
#include "../include/xpp_still_arena.h"
#include "../include/xpp_conversion_cache.h"
#include "fm_caches.h"

unsigned char xpp_still_cached_arena[XPP_STILL_CACHED_ARENA_BYTES] __attribute__((aligned(64)));

/* Recording stand-ins for the maintenance and the conversion lease. */
static unsigned int invalidated_bytes, cleaned_bytes, invalidations, cleans;
static unsigned char lease[4096];
static unsigned int conversion_reservations, conversion_releases;
static int refuse_conversion;

int (FM_Caches_transfer)(const void *storage, unsigned int bytes, enum FM_CachesKind kind,
                        enum FM_CachesFlags flags)
{
    (void)flags;
    assert(storage == xpp_still_cached_arena);
    if (kind == FM_CACHES_INVALIDATE) {
        invalidated_bytes = bytes;
        ++invalidations;
    } else {
        assert(kind == FM_CACHES_CLEAN_INVALIDATE);
        cleaned_bytes = bytes;
        ++cleans;
    }
    return 1;
}
static unsigned int epoch;
unsigned int FM_XppGraphics_poolEpoch(void) { return epoch; }
void *FM_XppGraphics_reserveLease(unsigned int bytes, unsigned int alignment, unsigned int converting_raw,
                                  unsigned int *lease_epoch)
{
    assert(alignment == 64 && converting_raw);
    *lease_epoch = epoch;
    ++conversion_reservations;
    assert(bytes == 338688);
    return lease;
}
/* xpp_conversion_cache.h: off unless a case offers a section lease. */
static int offer_sections;
static unsigned int cache_on, cache_off, cache_off_bytes;
void *FM_XppConversionCache_reserve(unsigned int bytes, unsigned int *rounded, unsigned int *lease_epoch)
{
    *lease_epoch = epoch;
    *rounded = (bytes + 0xfffffu) & ~0xfffffu;
    return offer_sections ? lease : 0;
}
unsigned int FM_XppConversionCache_on(unsigned int start, unsigned int bytes, unsigned int *first)
{
    (void)start;
    ++cache_on;
    *first = 0x100000u;
    return bytes;
}
void FM_XppConversionCache_off(unsigned int first, unsigned int bytes)
{
    assert(!bytes || first == 0x100000u);
    ++cache_off;
    cache_off_bytes = bytes;
}
int FM_XppGraphics_releaseConversion(void *storage)
{
    assert(storage == lease);
    ++conversion_releases;
    return refuse_conversion ? -16 : 0;
}

/* chain.c's clock and delay: the holder gives the block back during the given poll. */
static unsigned int clock_ms, delays, give_back_at;
unsigned int dispatch_elapsed_milliseconds(unsigned int since) { return clock_ms - since; }
int dispatch_delay_request(unsigned int milliseconds)
{
    clock_ms += milliseconds;
    assert(FM_XppStillArena_recalled());
    assert(!FM_XppStillArena_lend(16));             /* not lent again while a photo waits */
    if (++delays == give_back_at)
        FM_XppStillArena_release(xpp_still_cached_arena, 0);
    return 0;
}

static void photo_recalls_a_lent_block(void)
{
    unsigned char *arena = FM_XppStillArena_lend(460800);
    assert(arena == xpp_still_cached_arena && !FM_XppStillArena_recalled());
    assert(!FM_XppStillArena_lend(16));
    assert(!FM_XppStillArena_reserve(338688, 1) && !delays);    /* a conversion never waits */
    give_back_at = 3;
    assert(FM_XppStillArena_reserve(474448, 0) == arena && delays == 3);
    assert(!FM_XppStillArena_recalled());
    /* Its own run holds the block now: refused at once, and not lent. */
    assert(!FM_XppStillArena_reserve(16, 0) && !FM_XppStillArena_lend(16) && delays == 3);
    FM_XppStillArena_release(arena, 0);
    /* A holder that never answers costs one second and the photo's effects. */
    assert(FM_XppStillArena_lend(460800) == arena);
    delays = give_back_at = 0;
    assert(!FM_XppStillArena_reserve(474448, 0) && delays == 100);
    assert(!FM_XppStillArena_recalled() && !FM_XppStillArena_lend(16));
    FM_XppStillArena_release(arena, 0);
}

int main(void)
{
    unsigned char *arena;
    /* Empty and oversized requests never take either source. */
    assert(!FM_XppStillArena_reserve(0, 0));
    assert(!FM_XppStillArena_reserve(XPP_STILL_CACHED_ARENA_BYTES + 1u, 0));
    assert(!FM_XppStillArena_reserve(0, 1));
    assert(!FM_XppStillArena_reserve(XPP_STILL_CACHED_ARENA_BYTES + 1u, 1));
    /* A REC run takes the cached block and invalidates its used span, in whole 64-byte lines. */
    arena = FM_XppStillArena_reserve(474448, 0);
    assert(arena == xpp_still_cached_arena && ((unsigned long)arena & 63u) == 0);
    assert(invalidations == 1 && invalidated_bytes == 474496);
    /* One owner: a conversion (or a second REC run) is refused while it is held. */
    assert(!FM_XppStillArena_reserve(338688, 1) && conversion_reservations == 0);
    assert(!FM_XppStillArena_reserve(16, 0));
    /* A foreign pointer does not release it; the owner's does, after the clean. */
    FM_XppStillArena_release(arena + 64, 0);
    FM_XppStillArena_release(0, 0);
    assert(cleans == 0);
    assert(!FM_XppStillArena_reserve(16, 0));
    FM_XppStillArena_release(arena, 0);
    assert(cleans == 1 && cleaned_bytes == 474496);
    /* A RAW CONVERSION leases the stock graphics pool (uncached) instead. */
    assert(FM_XppStillArena_reserve(338688, 1) == lease);
    assert(conversion_reservations == 1 && invalidations == 1);
    assert(!FM_XppStillArena_reserve(16, 0) && !FM_XppStillArena_reserve(16, 1));
    FM_XppStillArena_release(lease + 1, 1);          /* not the held handle */
    assert(conversion_releases == 0);
    FM_XppStillArena_release(lease, 1);
    assert(conversion_releases == 1 && cleans == 1);
    assert(cache_on == 0 && cache_off == 1 && cache_off_bytes == 0);
    /* A whole-section lease runs cached and goes back to the PLAY mapping before it is released. */
    offer_sections = 1;
    assert(FM_XppStillArena_reserve(338688, 1) == lease);
    assert(conversion_reservations == 1 && cache_on == 1);
    FM_XppStillArena_release(lease, 1);
    assert(cache_off == 2 && cache_off_bytes == 0x100000u && conversion_releases == 2);
    offer_sections = 0;
    conversion_releases = 1;
    /* A draft's offered tail serves the arena without a lease of its own and is not released here. */
    FM_XppStillArena_offer(lease + 64, 0x120000u);
    assert(FM_XppStillArena_reserve(338688, 1) == lease + 64);
    assert(conversion_reservations == 1 && cache_on == 1);
    FM_XppStillArena_release(lease + 64, 1);
    assert(conversion_releases == 1 && cache_off == 2);
    FM_XppStillArena_offer(0, 0);
    /* A refused release quarantines the lease; the cached block stays usable. */
    assert(FM_XppStillArena_reserve(338688, 1) == lease);
    refuse_conversion = 1;
    FM_XppStillArena_release(lease, 1);
    assert(conversion_releases == 2);
    assert(!FM_XppStillArena_reserve(338688, 1) && conversion_reservations == 2);
    refuse_conversion = 0;
    arena = FM_XppStillArena_reserve(338688, 0);
    assert(arena == xpp_still_cached_arena && invalidated_bytes == 338688 && invalidations == 2);
    FM_XppStillArena_release(arena, 0);
    assert(cleaned_bytes == 338688 && cleans == 2);
    /* A pool reset ends the quarantined lease: the next conversion has its memory again. */
    ++epoch;
    assert(FM_XppStillArena_reserve(338688, 1) == lease && conversion_reservations == 3);
    /* A reset during a conversion: the address is not released, and the next one leases again. */
    ++epoch;
    FM_XppStillArena_release(lease, 1);
    assert(conversion_releases == 2);
    assert(FM_XppStillArena_reserve(338688, 1) == lease && conversion_reservations == 4);
    FM_XppStillArena_release(lease, 1);
    assert(conversion_releases == 3);
    photo_recalls_a_lent_block();
    return 0;
}
