/* lib/memory/xp5/graphics-pool against fake stock pool records: a lease is asked of stock only when a
 * free extent holds it, stock keeps the headroom and the block is uncached, under the pool's lock; a block
 * other than the one found goes back. */
#include <assert.h>
#include <stdint.h>
#include <string.h>

#include "../../../include/target/fm_xp5_graphics_pool.h"
#include "memory_xp5_graphics_pool_target.generated.h"

#define POOL MEMORY_XP5_GRAPHICS_POOL_GRAPHICS_POOL_BYTES
#define MiB 0x100000u

_Alignas(128) uint8_t graphics_pool0_heap[POOL];
volatile uint8_t graphics_pool0_root[0x48], graphics_pool0_extents[0x38];
volatile uint8_t graphics_pool_extent_records[0x400][0x38], graphics_pool_bookkeeping_records[0x1000][0x28];

static int lock_result, unlock_result, uncached, locked, allocations, releases;
static unsigned last_lock, last_alignment, last_pool;
static uintptr_t next_address, released;

int fc_graphics_lock(unsigned lock, int wait)
{
    assert(!wait && !locked);
    last_lock = lock;
    if (lock_result) return lock_result;
    locked = 1;
    return 0;
}

int fc_graphics_unlock(unsigned lock)
{
    assert(locked && lock == last_lock);
    locked = 0;
    return unlock_result;
}

int FM_Xp5GraphicsPool_isUncached(const void *start, unsigned int bytes)
{
    assert(locked && start && bytes);
    return uncached;
}

uintptr_t fc_graphics_allocate(unsigned bytes, unsigned alignment, unsigned pool)
{
    assert(locked && bytes);
    ++allocations;
    last_alignment = alignment;
    last_pool = pool;
    return next_address;
}

void fc_graphics_release(uintptr_t address)
{
    ++releases;
    released = address;
}

static void put32(volatile uint8_t *at, uint32_t value) { memcpy((void *)at, &value, 4); }
static void put64(volatile uint8_t *at, uint64_t value) { memcpy((void *)at, &value, 8); }

/* One root and a list of `count` extents, the last linking back to the list head. */
static void pool(const uint32_t *sizes, const int *free, int count)
{
    memset((void *)graphics_pool0_root, 0, sizeof graphics_pool0_root);
    memset((void *)graphics_pool0_extents, 0, sizeof graphics_pool0_extents);
    put64(graphics_pool0_root + 0x30, (uintptr_t)graphics_pool0_heap);
    put64(graphics_pool0_root + 0x38, (uintptr_t)graphics_pool0_heap);
    put32(graphics_pool0_root + 0x44, POOL);
    put64(graphics_pool0_root + 8, (uintptr_t)graphics_pool_bookkeeping_records[2]);
    /* Stock's extent chain, apart from the free list: three rows that link in a ring. */
    put64(graphics_pool0_root + 0x20, (uintptr_t)graphics_pool_extent_records[0x3f0]);
    for (int i = 0; i < 3; ++i)
        put64(graphics_pool_extent_records[0x3f0 + i] + 8,
              (uintptr_t)graphics_pool_extent_records[0x3f0 + (i + 1) % 3]);
    put32(graphics_pool0_extents + 0x30, 1);
    uintptr_t start = (uintptr_t)graphics_pool0_heap;
    put64(graphics_pool0_extents + 8, count ? (uintptr_t)graphics_pool_extent_records[0]
                                            : (uintptr_t)graphics_pool0_extents);
    for (int i = 0; i < count; ++i) {
        volatile uint8_t *row = graphics_pool_extent_records[i];
        put64(row + 8, i + 1 < count ? (uintptr_t)graphics_pool_extent_records[i + 1]
                                     : (uintptr_t)graphics_pool0_extents);
        put64(row + 0x28, start);
        put32(row + 0x30, sizes[i]);
        put32(row + 0x34, (uint32_t)free[i]);
        start += sizes[i];
    }
    lock_result = unlock_result = locked = allocations = releases = 0;
    uncached = 1;
    next_address = (uintptr_t)graphics_pool0_heap + MiB;
}

int main(void)
{
    const uint32_t two[] = {MiB, 3 * MiB};
    const int used_then_free[] = {0, 1};

    /* A free extent with the headroom left: stock allocates in pool 0, 128-byte aligned, under the lock. */
    pool(two, used_then_free, 2);
    assert(FM_Xp5GraphicsPool_lease(0x10000, 4) == graphics_pool0_heap + MiB);
    assert(allocations == 1 && last_lock == 0x76u && last_pool == 0 && !locked);
    assert(last_alignment == ~(FM_XP5_GRAPHICS_POOL_ALIGNMENT - 1u));

    /* Exactly the 2 MiB headroom left is enough; a byte less, and stock is never asked. */
    pool(two, used_then_free, 2);
    assert(FM_Xp5GraphicsPool_lease(MiB, 4) == graphics_pool0_heap + MiB && allocations == 1);
    pool(two, used_then_free, 2);
    assert(!FM_Xp5GraphicsPool_lease(MiB + 1, 4) && !allocations && !locked);

    /* Only a used extent is big enough. */
    const int free_then_used[] = {1, 0};
    const uint32_t small_big[] = {MiB, 3 * MiB};
    pool(small_big, free_then_used, 2);
    assert(!FM_Xp5GraphicsPool_lease(0x10000, 4) && !allocations);

    /* A root that is not this pool, or a list in another state, refuses. */
    pool(two, used_then_free, 2);
    put32(graphics_pool0_root + 0x44, POOL / 2);
    assert(!FM_Xp5GraphicsPool_lease(0x10000, 4) && !allocations);
    pool(two, used_then_free, 2);
    put32(graphics_pool0_extents + 0x30, 0);
    assert(!FM_Xp5GraphicsPool_lease(0x10000, 4) && !allocations);

    /* A link outside the extent rows, or off a row's start, refuses. */
    pool(two, used_then_free, 2);
    put64(graphics_pool_extent_records[0] + 8, (uintptr_t)graphics_pool0_heap);
    assert(!FM_Xp5GraphicsPool_lease(0x10000, 4) && !allocations);
    pool(two, used_then_free, 2);
    put64(graphics_pool_extent_records[0] + 8, (uintptr_t)graphics_pool_extent_records[1] + 4);
    assert(!FM_Xp5GraphicsPool_lease(0x10000, 4) && !allocations);

    /* An extent reaching past the pool refuses. */
    const uint32_t past[] = {MiB, POOL};
    pool(past, used_then_free, 2);
    assert(!FM_Xp5GraphicsPool_lease(0x10000, 4) && !allocations);

    /* A list that never comes back to its head stops after its step limit. */
    pool(two, used_then_free, 2);
    put32(graphics_pool_extent_records[1] + 0x34, 0);
    put64(graphics_pool_extent_records[1] + 8, (uintptr_t)graphics_pool_extent_records[0]);
    assert(!FM_Xp5GraphicsPool_lease(0x10000, 4) && !allocations);

    /* The lock is busy: nothing is asked and nothing is unlocked. */
    pool(two, used_then_free, 2);
    lock_result = -1;
    assert(!FM_Xp5GraphicsPool_lease(0x10000, 4) && !allocations && !locked);

    /* Stock hands back another block than the one found: it goes straight back. */
    pool(two, used_then_free, 2);
    next_address = (uintptr_t)graphics_pool0_heap + 2 * MiB;
    assert(!FM_Xp5GraphicsPool_lease(0x10000, 4) && allocations == 1 && releases == 1 && released == next_address);

    /* The lock does not open again: the block goes back too. */
    pool(two, used_then_free, 2);
    unlock_result = -1;
    assert(!FM_Xp5GraphicsPool_lease(0x10000, 4) && allocations == 1 && releases == 1);

    /* The block is not mapped uncached: stock is never asked. */
    pool(two, used_then_free, 2);
    uncached = 0;
    assert(!FM_Xp5GraphicsPool_lease(0x10000, 4) && !allocations && !locked);

    /* A larger alignment is asked of stock as it is; one that is no power of two refuses. */
    pool(two, used_then_free, 2);
    next_address = ((uintptr_t)graphics_pool0_heap + MiB + 0xfff) & ~(uintptr_t)0xfff;
    assert(FM_Xp5GraphicsPool_lease(0x10000, 0x1000) == (void *)next_address && last_alignment == ~0xfffu);
    pool(two, used_then_free, 2);
    assert(!FM_Xp5GraphicsPool_lease(0x10000, 0x180) && !allocations && !locked);

    /* The first fit may be a small extent while another keeps the headroom. */
    const int both_free[] = {1, 1};
    pool(two, both_free, 2);
    next_address = (uintptr_t)graphics_pool0_heap;
    assert(FM_Xp5GraphicsPool_lease(MiB, 4) == graphics_pool0_heap && allocations == 1);

    /* The root names no bookkeeping row, or a broken extent chain. */
    pool(two, used_then_free, 2);
    put64(graphics_pool0_root + 8, 0);
    assert(!FM_Xp5GraphicsPool_lease(0x10000, 4) && !allocations);
    pool(two, used_then_free, 2);
    put64(graphics_pool_extent_records[0x3f1] + 8, 0);
    assert(!FM_Xp5GraphicsPool_lease(0x10000, 4) && !allocations);

    /* No bytes, or more than the pool. */
    pool(two, used_then_free, 2);
    assert(!FM_Xp5GraphicsPool_lease(0, 4) && !FM_Xp5GraphicsPool_lease(POOL + 1, 4) && !allocations);

    /* Only an address inside the pool goes back to stock. */
    assert(FM_Xp5GraphicsPool_release(graphics_pool0_heap + MiB) == 1 && releases == 1 &&
           released == (uintptr_t)graphics_pool0_heap + MiB);
    assert(FM_Xp5GraphicsPool_release(graphics_pool0_heap + POOL) == 0 && releases == 1);
    assert(FM_Xp5GraphicsPool_release(NULL) == 0 && releases == 1);
    return 0;
}
