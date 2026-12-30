/* Host check of the reservation: admission (pool identity, stock lock, descriptor budget, free
 * extent), the one block taken from stock's raw allocator, and the sub-allocation that follows.
 * pool.c is included so the check sees the stock layouts it declares; the 32-bit layout asserts
 * are skipped on a 64-bit host, where the descriptors are laid out with the host's pointers. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

#ifndef EXPECT_POOL_BASE
#define EXPECT_POOL_BASE 0x0555d000u
#endif
#ifndef EXPECT_POOL_SEMAPHORE
#define EXPECT_POOL_SEMAPHORE 0x6cu
#endif

#include "../pool.c"

struct FM_pool_link graphics_free_allocations, graphics_free_extents, graphics_extents;
volatile unsigned int graphics_pool_base, graphics_pool_bytes, graphics_cpu_base;

static struct FM_pool_extent extents[3];
static struct FM_pool_link free_descriptors[3];
static struct FM_pool_link free_allocation;
static unsigned char block[0x300000] __attribute__((aligned(128)));
static int released;
int graphics_pool_release(void *b) { ++released; return b == block ? 0 : -1; }
static int takes, gives, raw_calls, busy_takes, fail_raw;
static unsigned int raw_bytes, raw_alignment, raw_mode;

int graphics_semaphore_take(unsigned int id, int timeout)
{
    assert(id == EXPECT_POOL_SEMAPHORE && timeout == 0);
    ++takes;
    return busy_takes > 0 ? (--busy_takes, -0x32) : 0;
}
int graphics_semaphore_give(unsigned int id) { assert(id == EXPECT_POOL_SEMAPHORE); ++gives; return 0; }
void *graphics_pool_allocate_raw(unsigned int bytes, unsigned int negative_alignment, unsigned int mode)
{
    ++raw_calls;
    raw_bytes = bytes; raw_alignment = negative_alignment; raw_mode = mode;
    return fail_raw ? 0 : block;
}

static void stock_state(unsigned int free_extent_descriptors)
{
    unsigned int i;
    graphics_pool_base = graphics_cpu_base = EXPECT_POOL_BASE;
    graphics_pool_bytes = FM_POOL_BYTES;
    /* One occupied extent, then one free extent that runs to the end of the pool. */
    extents[0].free = 0; extents[0].start = EXPECT_POOL_BASE; extents[0].bytes = 0x100040;
    extents[1].free = 1; extents[1].start = EXPECT_POOL_BASE + 0x100040; extents[1].bytes = FM_POOL_BYTES - 0x100040;
    graphics_extents.next = &extents[0].link;
    extents[0].link.next = &extents[1].link;
    extents[1].link.next = &graphics_extents;
    for (i = 0; i < 3; ++i) free_descriptors[i].next = i < free_extent_descriptors ? &free_descriptors[i + 1] : &graphics_free_extents;
    if (free_extent_descriptors) {
        free_descriptors[free_extent_descriptors - 1].next = &graphics_free_extents;
        graphics_free_extents.next = &free_descriptors[0];
    } else graphics_free_extents.next = &graphics_free_extents;
    free_allocation.next = &graphics_free_allocations;
    graphics_free_allocations.next = &free_allocation;
}

#define CHECK(cond) do { if (!(cond)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

int main(void)
{
    void *a, *b;
    /* Before the pool exists: nothing is taken, nothing is called. */
    stock_state(2);
    graphics_pool_bytes = 0;
    CHECK(!FM_graphics_pool_ready() && takes == 0 && raw_calls == 0);
    CHECK(!FM_graphics_pool_allocate(64) && !FM_graphics_pool_contains(block));
    /* A stock lock that stays busy: bounded retries, no allocation, and a later call succeeds. */
    stock_state(2);
    busy_takes = 1000;
    CHECK(!FM_graphics_pool_ready() && takes == (int)FM_POOL_LOCK_TRIES + 1 && raw_calls == 0 && gives == 0);
    busy_takes = 3;
    CHECK(FM_graphics_pool_ready() && raw_calls == 1 && gives == 1);
    CHECK(raw_bytes == FM_POOL_RESERVATION && raw_alignment == 0u - FM_POOL_ALIGNMENT && raw_mode == 0);
    CHECK(FM_graphics_pool_selftest.magic == 0x54535047u && FM_graphics_pool_selftest.pool_ok == 1 && released == 0);
    CHECK(FM_graphics_pool_selftest.pool_successes == 1000 && FM_graphics_pool_selftest.pool_strex_failures == 0);
    CHECK(FM_graphics_pool_selftest.ctrl_successes == 1000 && FM_graphics_pool_selftest.stage == 5);
    CHECK(FM_graphics_pool_selftest.pool_word_addr >= (unsigned int)(uintptr_t)block &&
        FM_graphics_pool_selftest.pool_word_addr < (unsigned int)(uintptr_t)block + FM_POOL_RESERVATION);
    /* Once taken, never again. */
    CHECK(FM_graphics_pool_ready() && raw_calls == 1);
    /* Sub-allocation inside the block: aligned, owned, returned, zero-filled data. */
    a = FM_graphics_pool_allocate(0x243a0);
    CHECK(a && ((uintptr_t)a & 15u) == 0 && FM_graphics_pool_contains(a));
    CHECK((unsigned char *)a >= block && (unsigned char *)a + 0x243a0 <= block + sizeof block);
    b = FM_graphics_pool_data(0x1000);
    CHECK(b && FM_graphics_pool_contains(b) && ((unsigned char *)b)[0] == 0 && ((unsigned char *)b)[0xfff] == 0);
    CHECK(!FM_graphics_pool_allocate(FM_POOL_RESERVATION));
    CHECK(FM_graphics_pool_free(a) == 0 && FM_graphics_pool_free(a) == -1);
    CHECK(FM_graphics_pool_free((unsigned char *)b + 16) == -1 && FM_graphics_pool_free(&takes) == -1);
    CHECK(!FM_graphics_pool_contains(&takes));
    /* A monitor that never grants the store: block released, pool refused for good, results recorded. */
    FM_pool_state = 0; memset(&FM_graphics_pool_selftest, 0, sizeof FM_graphics_pool_selftest);
    stock_state(2); raw_calls = 0; FM_host_strex_fail_all = 1;
    CHECK(!FM_graphics_pool_ready() && raw_calls == 1 && released == 1);
    CHECK(FM_graphics_pool_selftest.magic == 0x54535047u && FM_graphics_pool_selftest.pool_ok == 0);
    CHECK(FM_graphics_pool_selftest.pool_successes == 0 && FM_graphics_pool_selftest.pool_strex_failures >= 16);
    CHECK(!FM_graphics_pool_ready() && raw_calls == 1 && !FM_graphics_pool_allocate(64));
    printf("graphics-pool ok\n");
    return 0;
}
