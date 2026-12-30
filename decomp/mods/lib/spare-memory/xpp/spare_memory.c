#include <stddef.h>
#include "x70mod.h"
#include "../include/x70_spare_memory.h"
#include "fm_memory_plan.h"
#include "x70_lifetime.h"
#include "fm_xpp_context.h"
#include "allocator.h"
#include "../include/fm_xpp_graphics_lease.h"
#include "../include/fm_xpp_conversion_lease.h"

#define FM_LEASES 16
#define FM_CLAIMED 1u
#define FM_RELEASING 2u
/* Each slot is claimed atomically. No private lock spans a stock wait. */
static unsigned int FM_leases[FM_LEASES];
static unsigned int FM_registered, FM_admission;
#define FM_CLOSED (1u << 31)
/* Headroom flag: count free extents of at least FM_SPARE_HOLE bytes together. */
#define FM_SPARE_TOTAL (1u << 31)
/* Place a long-lived page lease out of the low end of the main free extent
 * (best-fit smaller hole, or the high end of the largest extent) so shrinking
 * a lower texture never strands the lease across the middle of the pool. */
#define FM_SPARE_HIGH (1u << 30)
#define FM_SPARE_HOLE 16384u
static unsigned int FM_pool_epoch;
unsigned int FM_XppGraphics_writers, FM_XppGraphics_resetOverruns;
/* About 5 ms of polling on this CPU: one bracket is a 6 KiB copy. */
#define FM_WRITER_WAIT 100000u
unsigned int FM_XppGraphics_poolEpoch(void)
{
    return __atomic_load_n(&FM_pool_epoch, __ATOMIC_ACQUIRE);
}
void FM_XppGraphics_poolWasReset(void)
{
    unsigned int i, spins = 0;
    __atomic_fetch_add(&FM_pool_epoch, 1u, __ATOMIC_SEQ_CST);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    while (__atomic_load_n(&FM_XppGraphics_writers, __ATOMIC_SEQ_CST)) {
        if (++spins == FM_WRITER_WAIT) {
            __atomic_fetch_add(&FM_XppGraphics_resetOverruns, 1u, __ATOMIC_RELAXED);
            break;
        }
    }
    /* Leases of the retired pool are void. Their owners forget the handles
     * by epoch, so the slots would otherwise stay taken. A reservation in
     * flight still holds FM_CLAIMED and retires its own slot below. */
    for (i = 0; i < FM_LEASES; ++i) {
        unsigned int held = __atomic_load_n(&FM_leases[i], __ATOMIC_SEQ_CST);
        if (held > FM_RELEASING)
            (void)__atomic_compare_exchange_n(&FM_leases[i], &held, 0u, 0,
                                              __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    }
}

static int FM_allowed(unsigned int allow_play)
{
    struct FM_xpp_context context;
    unsigned int saved, mode = ui_mode;
    int valid;
    if (mode != XPP_UI_MODE_REC && mode != XPP_UI_MODE_SETUP_REC &&
        mode != XPP_UI_MODE_SETUP_PLAY && !(allow_play && mode == XPP_UI_MODE_PLAY)) return 0;
    __asm__ volatile("mrs %0, cpsr" : "=r"(saved));
    if ((saved & 0x80u) || ((saved & 31u) != 0x13 && (saved & 31u) != 0x1f)) return 0;
    /* Keep core identity and its TCB/system-state reads in one scheduling
     * context. Restore interrupts before any stock semaphore operation. */
    __asm__ volatile("cpsid if" ::: "memory");
    valid = FM_xpp_context_current(&context);
    __asm__ volatile("msr cpsr_c, %0" :: "r"(saved) : "memory");
    if (!valid || !context.thread || context.thread == (const void *)graphics_forbidden_timer_task || context.interrupts ||
        (context.mode != 0x13 && context.mode != 0x1f)) return 0;
    /* Stock's no-wait task semaphore request also rejects its internal timer
     * thread and system context. No allocator call precedes that request. */
    return 1;
}
static int FM_drain(void *unused)
{
    unsigned int i;
    (void)unused;
    if (!FM_allowed(0)) return X70_LIFETIME_BUSY;
    if (__atomic_fetch_or(&FM_admission, FM_CLOSED, __ATOMIC_ACQ_REL) & ~FM_CLOSED)
        return X70_LIFETIME_BUSY;
    /* Consumers must drain native/DMA users and release their leases. Never
     * free a consumer's storage behind it during runtime teardown. */
    for (i = 0; i < FM_LEASES; ++i)
        if (__atomic_load_n(&FM_leases[i], __ATOMIC_ACQUIRE)) return X70_LIFETIME_BUSY;
    return 0;
}
static struct x70_lifetime_drain FM_lifetime = {0, FM_drain, 0};

static int FM_live(void)
{
    return graphics_pool_base == FM_SPARE_POOL_BASE &&
        graphics_cpu_base == FM_SPARE_POOL_BASE && graphics_pool_bytes == FM_SPARE_POOL_BYTES;
}
/* A sentinel result selects the ordinary stock entry. A real extent selects
 * the same stock scan starting there, with the original list intact. */
static struct FM_graphics_link *FM_fit(unsigned int bytes, unsigned int alignment,
                                      unsigned int headroom)
{
    struct FM_graphics_link *at, *first = NULL, *second = NULL;
    struct FM_graphics_link *largest = NULL, *best_small = NULL;
    struct FM_graphics_link *previous = &graphics_extents;
    unsigned int start = FM_SPARE_POOL_BASE;
    unsigned int count = 0, total = 0, largest_avail = 0, best_small_avail = ~0u;
    int keeps_headroom = 0, first_has_headroom = 0;
    /* Conservative metadata budget: allocation may need one extent;
     * release of a middle allocation may need two. */
    at = graphics_free_extents.next;
    if (!at || at == &graphics_free_extents || !at->next ||
        at->next == &graphics_free_extents || at->next == at) return 0;
    if (!graphics_free_allocations.next ||
        graphics_free_allocations.next == &graphics_free_allocations) return 0;
    for (at = graphics_extents.next; at != &graphics_extents; at = at->next) {
        struct FM_graphics_extent *extent = (struct FM_graphics_extent *)at;
        unsigned int descriptor = (unsigned int)extent - (unsigned int)graphics_extent_descriptors;
        unsigned int aligned, end, available;
        if (descriptor >= sizeof graphics_extent_descriptors || descriptor % sizeof *extent ||
            ++count > FM_SPARE_EXTENT_COUNT || at->previous != previous || extent->start != start ||
            !extent->bytes || extent->bytes > FM_SPARE_POOL_BASE + FM_SPARE_POOL_BYTES - start)
            return NULL;
        previous = at;
        end = start + extent->bytes;
        start = end;
        if (extent->free != 1) continue;
        aligned = (extent->start + alignment - 1) & ~(alignment - 1);
        if (aligned > end) continue;
        available = end - aligned;
        /* Stock mode 0 uses the first extent that fits. Reserve contiguous
         * headroom in its remaining space or in any untouched extent. */
        if (bytes <= available) {
            if (headroom == FM_SPARE_HIGH) {
                if (available > largest_avail) {
                    if (largest && largest_avail < best_small_avail) {
                        best_small = largest;
                        best_small_avail = largest_avail;
                    }
                    largest = at;
                    largest_avail = available;
                } else if (available < best_small_avail) {
                    best_small = at;
                    best_small_avail = available;
                }
            }
            if (!first) {
                first = at;
                first_has_headroom = available >= headroom;
                available -= bytes;
            } else if (!second) {
                second = at;
            }
        }
        if (available >= headroom) keeps_headroom = 1;
        if (available >= FM_SPARE_HOLE) total += available;
    }
    if (previous != graphics_extents.previous) return NULL;
    if (headroom == FM_SPARE_HIGH) return best_small ? best_small : largest;
    if (headroom & FM_SPARE_TOTAL)
        return first && total >= (headroom & ~FM_SPARE_TOTAL) ? &graphics_extents : NULL;
    if (first && keeps_headroom) return &graphics_extents;
    return first_has_headroom ? second : NULL;
}
static void *FM_reserve(unsigned int bytes, unsigned int alignment, unsigned int converting_raw,
                        unsigned int headroom, unsigned int *lease_epoch)
{
    unsigned int i, expected, epoch = 0;
    void *address = 0, *spacer_tmp = 0;
    if (!FM_allowed(converting_raw) || !FM_live() || !bytes || bytes > ~3u || alignment < 4 ||
        (alignment & (alignment - 1)) || (__atomic_load_n(&FM_admission, __ATOMIC_ACQUIRE) & FM_CLOSED)) return 0;
    bytes = (bytes + 3) & ~3u;
    /* Register once, in allowed task context. Other callers refuse while the
     * registration is in progress. The drain prevents unloading live leases. */
    expected = 0;
    if (__atomic_compare_exchange_n(&FM_registered, &expected, 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        if (x70_lifetime_drain_register(&FM_lifetime)) {
            __atomic_store_n(&FM_registered, 0u, __ATOMIC_RELEASE);
            return 0;
        }
        __atomic_store_n(&FM_registered, 2u, __ATOMIC_RELEASE);
    }
    if (__atomic_load_n(&FM_registered, __ATOMIC_ACQUIRE) != 2) return 0;
    /* Closing admission and counting calls share one atomic word: teardown
     * cannot scan an empty registry while a late reservation claims a slot. */
    expected = __atomic_load_n(&FM_admission, __ATOMIC_ACQUIRE);
    do {
        if (expected & FM_CLOSED) return 0;
    } while (!__atomic_compare_exchange_n(&FM_admission, &expected, expected + 1u, 0,
                                         __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE));
    for (i = 0; i < FM_LEASES; ++i) {
        expected = 0;
        if (__atomic_compare_exchange_n(&FM_leases[i], &expected, FM_CLAIMED, 0,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) break;
    }
    if (i == FM_LEASES) {
        __atomic_fetch_sub(&FM_admission, 1u, __ATOMIC_RELEASE);
        return 0;
    }
    if (!(__atomic_load_n(&FM_admission, __ATOMIC_ACQUIRE) & FM_CLOSED) &&
        graphics_semaphore_take(FM_SPARE_SEMAPHORE, 0) == 0) {
        if (FM_allowed(converting_raw) && FM_live()) {
            struct FM_graphics_link *fit = FM_fit(bytes, alignment, headroom);
            epoch = __atomic_load_n(&FM_pool_epoch, __ATOMIC_SEQ_CST);
            if (fit == &graphics_extents)
                address = graphics_allocate_raw(bytes, 0u - alignment, 0);
            else if (fit && headroom == FM_SPARE_HIGH) {
                struct FM_graphics_extent *ext = (struct FM_graphics_extent *)fit;
                const unsigned int end = ext->start + ext->bytes;
                const unsigned int top = (end - bytes) & ~(alignment - 1u);
                const unsigned int spacer = top > ext->start ? (top - ext->start) & ~3u : 0u;
                struct FM_graphics_link *fe = graphics_free_extents.next;
                struct FM_graphics_link *fa = graphics_free_allocations.next;
                const int extra = fe && fe != &graphics_free_extents && fe->next &&
                    fe->next != &graphics_free_extents && fe->next->next &&
                    fe->next->next != &graphics_free_extents && fa &&
                    fa != &graphics_free_allocations && fa->next &&
                    fa->next != &graphics_free_allocations;
                if (spacer >= 64u && extra) {
                    spacer_tmp = FM_XppGraphics_allocateFrom(fit, 0u - 4u, spacer);
                    if (spacer_tmp) {
                        struct FM_graphics_link *at;
                        for (at = graphics_extents.next; at != &graphics_extents; at = at->next) {
                            struct FM_graphics_extent *e = (struct FM_graphics_extent *)at;
                            if (e->free == 1 && e->start <= top && e->start + e->bytes >= top + bytes) {
                                address = FM_XppGraphics_allocateFrom(at, 0u - alignment, bytes);
                                break;
                            }
                        }
                    }
                }
                if (!address && !spacer_tmp)
                    address = FM_XppGraphics_allocateFrom(fit, 0u - alignment, bytes);
            } else if (fit)
                address = FM_XppGraphics_allocateFrom(fit, 0u - alignment, bytes);
        }
        graphics_semaphore_give(FM_SPARE_SEMAPHORE);
        if (spacer_tmp && FM_allowed(converting_raw) && FM_live() &&
            __atomic_load_n(&FM_pool_epoch, __ATOMIC_SEQ_CST) == epoch)
            graphics_release(spacer_tmp);
    }
    __atomic_store_n(&FM_leases[i], (unsigned int)address, __ATOMIC_SEQ_CST);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    if (address && __atomic_load_n(&FM_pool_epoch, __ATOMIC_SEQ_CST) != epoch) {
        /* The pool was reset under this allocation: there is no lease. */
        expected = (unsigned int)address;
        (void)__atomic_compare_exchange_n(&FM_leases[i], &expected, 0u, 0,
                                          __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
        address = 0;
    }
    __atomic_fetch_sub(&FM_admission, 1u, __ATOMIC_RELEASE);
    if (address && lease_epoch) *lease_epoch = epoch;
    return address;
}
void *FM_XppGraphics_reserveLease(unsigned int bytes, unsigned int alignment,
                                  unsigned int converting_raw, unsigned int *lease_epoch)
{
    if (converting_raw && ui_mode != XPP_UI_MODE_PLAY) return 0;
    return FM_reserve(bytes, alignment, converting_raw, 0, lease_epoch);
}
void *x70_spare_memory_reserve(unsigned int bytes, unsigned int alignment)
{
    return FM_reserve(bytes, alignment, 0, 0, 0);
}
void *FM_XppGraphics_reserveWithHeadroom(unsigned int bytes, unsigned int alignment,
                                         unsigned int headroom)
{
    return FM_reserve(bytes, alignment, 0, headroom, 0);
}
void *FM_XppGraphics_reserveWithSpare(unsigned int bytes, unsigned int alignment,
                                      unsigned int spare)
{
    return FM_reserve(bytes, alignment, 0, (spare & ~FM_SPARE_TOTAL) | FM_SPARE_TOTAL, 0);
}
void *FM_XppGraphics_reserveConversion(unsigned int bytes, unsigned int alignment)
{
    if (ui_mode != XPP_UI_MODE_PLAY)
        return 0;
    return FM_reserve(bytes, alignment, 1, 0, 0);
}
void *FM_XppGraphics_reservePage(unsigned int bytes, unsigned int alignment)
{
    return FM_reserve(bytes, alignment, 1, 0, 0);
}
void *FM_XppGraphics_reservePageHigh(unsigned int bytes, unsigned int alignment)
{
    return FM_reserve(bytes, alignment, 1, FM_SPARE_HIGH, 0);
}
void *x70_spare_memory_reserve_cached(unsigned int bytes, unsigned int alignment)
{
    (void)bytes; (void)alignment;
    return 0;
}
static int FM_release(void *storage, unsigned int allow_play)
{
    unsigned int i, expected, address = (unsigned int)storage;
    if (!storage || (address & 3)) return -22;
    if (!FM_allowed(allow_play) || !FM_live()) return -16;
    for (i = 0; i < FM_LEASES; ++i) {
        expected = address;
        if (__atomic_compare_exchange_n(&FM_leases[i], &expected, FM_RELEASING, 0,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            /* This stock routine takes and gives the semaphore itself. */
            graphics_release(storage);
            __atomic_store_n(&FM_leases[i], 0u, __ATOMIC_RELEASE);
            return 0;
        }
    }
    return -22;
}
int FM_XppGraphics_releaseLease(void *storage)
{
    return FM_release(storage, 0);
}
int FM_XppGraphics_releaseScanout(void *storage, unsigned int epoch)
{
    if (epoch != FM_XppGraphics_poolEpoch()) return -16;
    return FM_release(storage, 1);
}
int FM_XppGraphics_releaseConversion(void *storage)
{
    return FM_release(storage, 1);
}
int FM_XppGraphics_releasePage(void *storage)
{
    return FM_release(storage, 1);
}
void x70_spare_memory_release(void *storage)
{
    (void)FM_XppGraphics_releaseLease(storage);
}

/* The build places nothing on this body: a planned buffer is a lease like any other. */
void *x70_spare_memory_reserve_planned(struct fm_memory_place *places, unsigned int count, unsigned int bytes,
                                       unsigned int alignment, unsigned int view)
{
    (void)places;
    (void)count;
    return view == FM_PLAN_CACHED ? x70_spare_memory_reserve_cached(bytes, alignment)
                                  : x70_spare_memory_reserve(bytes, alignment);
}

/* No planned spare ranges on this body yet: a memory stock lend comes from
 * the same source as every lease here, as FM_PLAN_RESERVE's did before. */
void *x70_spare_memory_borrow_stock(unsigned int bytes, unsigned int alignment)
{
    return x70_spare_memory_reserve(bytes, alignment);
}

void x70_spare_memory_return_stock(void *storage)
{
    x70_spare_memory_release(storage);
}
