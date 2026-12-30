/* X-Processor 4 spare memory: cached leases from the body's spare DRAM.
 *
 * One allocator for every X-Processor 4 body. The ranges are the body's
 * target field spare_memory_ranges, physical start/end pairs; each body's
 * target file states the evidence behind them (spare_memory_basis). A range
 * may hold a card region the image links into (its code region, text region
 * or bulk region): the allocator skips the linked extent through the image's
 * own start and end symbols, so a lease never lands on linked code or data.
 * The X-Processor 4 card link script defines all six symbols, as an empty
 * range when the image has no text or bulk region, and has no spill range.
 * Every other card region lies outside the ranges. tests/test_xp4_spare_ranges.py
 * checks both for each body that selects this file.
 *
 * X-Processor 4 has no qualified uncached alias (the target's uncached_alias
 * is 0), so uncached storage is refused: callers use
 * x70_spare_memory_reserve_cached and maintain the cache around DMA.
 *
 * tests/spare_check.c runs this file on the host (tests/c-tests.json) with
 * fake ranges and link bounds; the host build has no interrupt mask. */
#include <stdint.h>
#include "x70mod.h"
#include "fm_caches.h"
#include "x70_core1_caches.h"
#include "../include/fm_memory_plan.h"
#include "memory_xp4_target.generated.h"

/* The lib/spare-memory interface (x70_spare_memory.h), which selects this file for the body. */
void *x70_spare_memory_reserve(unsigned int bytes, unsigned int alignment);
void *x70_spare_memory_reserve_cached(unsigned int bytes, unsigned int alignment);
void x70_spare_memory_release(void *storage);
void *x70_spare_memory_reserve_planned(struct fm_memory_place *places, unsigned int count, unsigned int bytes,
                                       unsigned int alignment, unsigned int view);
void *x70_spare_memory_borrow_stock(unsigned int bytes, unsigned int alignment);
void x70_spare_memory_return_stock(void *storage);

#define RANGES (MEMORY_XP4_SPARE_MEMORY_RANGES_COUNT / 2u)
_Static_assert(MEMORY_XP4_SPARE_MEMORY_RANGES_COUNT % 2u == 0, "spare_memory_ranges holds start/end pairs");
static const unsigned int *const ranges = MEMORY_XP4_SPARE_MEMORY_RANGES;

#define RESERVATIONS 16
/* The image's code region. */
extern char __x70mod_region_start[], __x70mod_region_end[];
/* The code an image build links into a second executable region; an empty range otherwise. */
extern char __x70mod_text_region_start[], __x70mod_text_region_end[];
/* The zero-initialized buffers an image build links into its bulk region; an empty range otherwise. */
extern char __x70mod_bulk_region_start[], __x70mod_bulk_region_end[];
static X70_SHARED struct { unsigned int start, end, cached; } reserved[RESERVATIONS];
static X70_SHARED volatile unsigned int busy;

/* Tasks on either core: IRQs off on this core, then a spinlock. */
static unsigned int enter(void)
{
    unsigned int cpsr = 0;
#if defined(__arm__)
    __asm__ volatile("mrs %0, cpsr\n\tcpsid i" : "=r"(cpsr) :: "memory");
#endif
    while (__sync_lock_test_and_set(&busy, 1)) {}
    return cpsr;
}
static void leave(unsigned int cpsr)
{
    __sync_lock_release(&busy);
#if defined(__arm__)
    __asm__ volatile("msr cpsr_c, %0" :: "r"(cpsr) : "memory");
#else
    (void)cpsr;
#endif
}

static unsigned int physical(uintptr_t address) { return (unsigned int)address & 0x3fffffffU; }
/* The linked image's ranges: the mod region, its text region and its bulk region. */
#define LINKED 3
struct span { unsigned int start, end; };
static void linked_spans(struct span spans[LINKED])
{
    spans[0].start = physical((uintptr_t)__x70mod_region_start);
    spans[0].end = physical((uintptr_t)__x70mod_region_end);
    spans[1].start = physical((uintptr_t)__x70mod_text_region_start);
    spans[1].end = physical((uintptr_t)__x70mod_text_region_end);
    spans[2].start = physical((uintptr_t)__x70mod_bulk_region_start);
    spans[2].end = physical((uintptr_t)__x70mod_bulk_region_end);
}
/* First address >= at where [at, at+bytes) avoids the linked image and every
 * reservation, or 0 when the range has no room. */
static unsigned int fit(const struct span linked[LINKED], unsigned int at, unsigned int end,
                        unsigned int bytes, unsigned int mask)
{
    unsigned int i, moved;
    do {
        moved = 0;
        at = (at + mask) & ~mask;
        if (at > end || bytes > end - at) return 0;
        for (i = 0; i < LINKED; ++i)
            if (at < linked[i].end && linked[i].start < at + bytes) {
                at = linked[i].end;
                moved = 1;
                break;
            }
        if (moved) continue;
        for (i = 0; i < RESERVATIONS; ++i)
            if (reserved[i].end && at < reserved[i].end && reserved[i].start < at + bytes) {
                at = reserved[i].end;
                moved = 1;
                break;
            }
    } while (moved);
    return at;
}
static void *reserve(unsigned int bytes, unsigned int alignment)
{
    unsigned int r, i, at = 0, cpsr, best_waste = ~0u;
    struct span linked[LINKED];
    if (!bytes || alignment < 4 || (alignment & (alignment - 1))) return 0;
    linked_spans(linked);
    cpsr = enter();
    for (i = 0; i < RESERVATIONS && reserved[i].end; ++i) {}
    /* Use the smallest fitting gap. Small persistent caches otherwise split
     * the only range large enough for a native display-sized framebuffer. */
    for (r = 0; i < RESERVATIONS && r < RANGES; ++r) {
        unsigned int cursor = ranges[2 * r], end = ranges[2 * r + 1], candidate;
        while ((candidate = fit(linked, cursor, end, bytes, alignment - 1))) {
            unsigned int gap_end = end, index, waste;
            for (index = 0; index < LINKED; ++index)
                if (linked[index].end > linked[index].start && linked[index].start > candidate &&
                    linked[index].start < gap_end) gap_end = linked[index].start;
            for (index = 0; index < RESERVATIONS; ++index)
                if (reserved[index].end && reserved[index].start > candidate &&
                    reserved[index].start < gap_end) gap_end = reserved[index].start;
            waste = gap_end - candidate - bytes;
            if (waste < best_waste) { at = candidate; best_waste = waste; }
            if (gap_end == end) break;
            cursor = gap_end;
        }
    }
    if (at) {
        reserved[i].start = at;
        reserved[i].end = at + bytes;
        reserved[i].cached = 1;
    }
    leave(cpsr);
    if (!at) return 0;
    /* Core 1 retires its copies of a cached lease when it claims a job (lib/core1-caches). */
    if (!x70_core1_caches_register((void *)(uintptr_t)at, bytes)) {
        cpsr = enter();
        reserved[i].start = reserved[i].end = reserved[i].cached = 0;
        leave(cpsr);
        return 0;
    }
    /* By line, never the stock whole-cache routine: that one writes back stock's dirty lines too, runs on every
     * core, and on an X-Pro3 left a written plane out of the JPEG (targets/xpro3-200-xp4.h). */
    return FM_Caches_claim((void *)(uintptr_t)at, bytes, FM_CACHES_NONE);
}
void *x70_spare_memory_reserve(unsigned int bytes, unsigned int alignment)
{
    (void)bytes;
    (void)alignment;
    return 0;
}
void *x70_spare_memory_reserve_cached(unsigned int bytes, unsigned int alignment)
{
    /* A cached lease owns whole Cortex-A7 data-cache lines (64 bytes), so
     * maintenance on it never reaches a neighbor's bytes. */
    if (!bytes || bytes > ~63u || alignment < 4 || (alignment & (alignment - 1)))
        return 0;
    return reserve((bytes + 63u) & ~63u, alignment < 64 ? 64 : alignment);
}
void x70_spare_memory_release(void *storage)
{
    unsigned int i, at = physical((uintptr_t)storage), cpsr;
    if (!storage) return;
    cpsr = enter();
    for (i = 0; i < RESERVATIONS; ++i)
        if (reserved[i].end && reserved[i].start == at) {
            /* Retire this core's dirty or stale lines before another owner
             * can use the bytes. */
            if (reserved[i].cached) {
                x70_core1_caches_unregister((void *)(uintptr_t)at);
                FM_Caches_transfer((void *)(uintptr_t)at, reserved[i].end - at, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
            }
            reserved[i].start = reserved[i].end = reserved[i].cached = 0;
        }
    leave(cpsr);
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
