/* X-T3 5.11 graphics-pool reservation (see include/fm_graphics_pool.h).
 *
 * Stock layouts (X-T3 5.11, corpus 0x01275e84 init, 0x01276038 raw allocator, 0x01276420
 * release; read from a camera in REC stills): 4096 allocation descriptors of 20 bytes and 1024
 * extent descriptors of 32 bytes, three intrusive lists whose empty state points at their
 * sentinel. The raw allocator needs its caller to hold semaphore 0x6c; mode 0 is first fit. */
#include "../../include/fm_graphics_pool.h"
#include "fm_arena.h"
#include "arena_lock.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#if defined(__arm__)
#include "memory_xp4_graphics_target.generated.h"
#define FM_POOL_BASE MEMORY_XP4_GRAPHICS_POOL_BASE
#define FM_POOL_SEMAPHORE MEMORY_XP4_GRAPHICS_POOL_SEMAPHORE
#define FM_POOL_RESERVATION MEMORY_XP4_GRAPHICS_POOL_RESERVATION
#endif
#define FM_POOL_BYTES 0x00a00000u
#define FM_POOL_EXTENT_LIMIT 1024u
#define FM_POOL_ALIGNMENT 128u
#define FM_POOL_LOCK_TRIES 64u

/* The reservation is the target's pool_reservation: 3 MiB (0x300000) on most bodies, 0x340000 on the
 * X-T3. Breakdown on the X-T3, in bytes (every block adds a 16-byte tag):
 *   Focal runtime buffers 0x243a0 + 0x4bbc0 + 0x37a98 + 0x82120   1,219,352
 *   Focal host stacks (40,960 + input stack), cached heap when it has room   45,056
 *   OSD staging frame, 720 x 480 x 4 (freed and taken again as Focal opens and closes)  1,382,400
 *   GL session stack                                                  65,536
 *   JSON workspace (tokens and layer buffer)                          24,576
 *   icon raster scratch, while stock's heap has no room for it       106,200
 *   menu tables                                                       19,784
 *   film icon scratch (not where the pool is uncached)                27,848
 *   the last film icon drawn, where that scratch is lent               13,500
 *   keyboard                                                           1,040
 *   Q menu tables                                                      3,404
 *   memory check summaries                                             9,509
 *   bug report buffers (write chunk, manifest, state, tasks, tar layout)  40,640
 *   custom setting token workspace                                    22,528
 *   glyph rasterizer buffers (stock request 40,064, coverage plane 10,000)  50,064
 *   total (without the lent scratch's icon, which the X-T3 does not keep)  3,017,937
 * What is left (389,935 bytes of the X-T3's 0x340000) keeps the staging frame's hole whole when a
 * table is taken while the frame is out: the tables (371,129 bytes in all, with the report buffers,
 * the custom setting tokens and the glyph buffers) can never take more than that margin from it.
 * The X-T3's 256 KiB over the others hold the host stacks, the report buffers, the custom setting
 * tokens and the glyph buffers, so the margin stays the sum of the tables or more. */

struct FM_pool_link { struct FM_pool_link *previous, *next; };
struct FM_pool_extent {
    struct FM_pool_link link, allocations;
    unsigned int translated, start, bytes;
    unsigned char free;
    unsigned char padding[3];
};
#if __SIZEOF_POINTER__ == 4
_Static_assert(sizeof(struct FM_pool_extent) == 32, "stock extent stride");
_Static_assert(offsetof(struct FM_pool_extent, start) == 20, "stock extent start");
_Static_assert(offsetof(struct FM_pool_extent, free) == 28, "stock extent flag");
#endif

extern struct FM_pool_link graphics_free_allocations;
extern struct FM_pool_link graphics_free_extents;
extern struct FM_pool_link graphics_extents;
extern volatile unsigned int graphics_pool_base, graphics_pool_bytes, graphics_cpu_base;
extern int graphics_semaphore_take(unsigned int id, int timeout);
extern int graphics_semaphore_give(unsigned int id);
extern void *graphics_pool_allocate_raw(unsigned int bytes, unsigned int negative_alignment, unsigned int mode);

extern int graphics_pool_release(void *block);

/* Exclusive-access self-test of the reserved block, run once before anything else uses it. The
 * pool is mapped Normal, inner non-cacheable, outer write-through, shareable; whether LDREX/STREX
 * can ever succeed there is unknown, and Focal's atomics live in this block. Every loop is capped,
 * so a monitor that never grants the store costs bounded time and leaves the counts below. */
#define FM_SELFTEST_MAGIC 0x54535047u /* "GPST" */
#define FM_SELFTEST_COUNT 1000u
#define FM_SELFTEST_TRIES 16u

struct FM_pool_selftest {
    unsigned int magic, pool_ok, pool_successes, pool_strex_failures;
    unsigned int ctrl_successes, ctrl_strex_failures, pool_word_addr;
    unsigned int stage;           /* 0 not run, 1 pool inc, 2 pool or, 3 pool cas, 4 control, 5 done */
    unsigned int pool_final, ctrl_final;
    unsigned int or_successes, or_strex_failures, or_final;
    unsigned int cas_successes, cas_strex_failures, cas_final;
    unsigned int ctrl_or_ok, ctrl_cas_ok;
};
struct FM_pool_selftest FM_graphics_pool_selftest;
static volatile unsigned int FM_selftest_control[3];

#if defined(__arm__)
/* One bounded exclusive read-modify-write; returns 1 on success and adds failed STREX to *failures. */
#define FM_EXCLUSIVE(name, body) \
    static int name(volatile unsigned int *word, unsigned int arg, unsigned int *failures) \
    { \
        unsigned int tries; \
        for (tries = 0; tries < FM_SELFTEST_TRIES; ++tries) { \
            unsigned int value, status; \
            body \
            if (status == 0) return 1; \
            ++*failures; \
        } \
        return 0; \
    }
FM_EXCLUSIVE(FM_ex_increment, __asm__ volatile("ldrex %0, [%2]\n\tadd %0, %0, #1\n\tstrex %1, %0, [%2]"
    : "=&r"(value), "=&r"(status) : "r"(word) : "memory", "cc"); (void)arg;)
FM_EXCLUSIVE(FM_ex_or, __asm__ volatile("ldrex %0, [%2]\n\torr %0, %0, %3\n\tstrex %1, %0, [%2]"
    : "=&r"(value), "=&r"(status) : "r"(word), "r"(arg) : "memory", "cc");)
/* Compare and swap loop as __atomic_compare_exchange_n makes it: arg is the increment, applied by
 * reading the word plainly, then storing exclusively only while it still holds that value. */
FM_EXCLUSIVE(FM_ex_cas, unsigned int expected = *word; __asm__ volatile(
    "ldrex %0, [%2]\n\tmov %1, #1\n\tcmp %0, %3\n\tbne 1f\n\tadd %0, %0, %4\n\tstrex %1, %0, [%2]\n1:"
    : "=&r"(value), "=&r"(status) : "r"(word), "r"(expected), "r"(arg) : "memory", "cc");)
#else
int FM_host_strex_fail_all;
static int FM_ex_increment(volatile unsigned int *word, unsigned int arg, unsigned int *failures)
{ (void)arg; if (FM_host_strex_fail_all) { *failures += FM_SELFTEST_TRIES; return 0; } ++*word; return 1; }
static int FM_ex_or(volatile unsigned int *word, unsigned int arg, unsigned int *failures)
{ if (FM_host_strex_fail_all) { *failures += FM_SELFTEST_TRIES; return 0; } *word |= arg; return 1; }
static int FM_ex_cas(volatile unsigned int *word, unsigned int arg, unsigned int *failures)
{ if (FM_host_strex_fail_all) { *failures += FM_SELFTEST_TRIES; return 0; } *word += arg; return 1; }
#endif

/* The three tests on three words; true when every operation succeeded and every final value is right. */
static int FM_selftest_words(volatile unsigned int *words, unsigned int *increments, unsigned int *increment_failures,
    unsigned int *or_ok, unsigned int *or_failures, unsigned int *cas_ok, unsigned int *cas_failures, int pool)
{
    unsigned int i, ok = 1;
    struct FM_pool_selftest *t = &FM_graphics_pool_selftest;
    words[0] = words[1] = words[2] = 0;
    if (pool) t->stage = 1;
    for (i = 0; i < FM_SELFTEST_COUNT; ++i) *increments += (unsigned int)FM_ex_increment(&words[0], 0, increment_failures);
    if (pool) t->stage = 2;
    for (i = 0; i < 32u; ++i) *or_ok += (unsigned int)FM_ex_or(&words[1], 1u << i, or_failures);
    if (pool) t->stage = 3;
    for (i = 0; i < FM_SELFTEST_COUNT; ++i) *cas_ok += (unsigned int)FM_ex_cas(&words[2], 1, cas_failures);
    if (*increments != FM_SELFTEST_COUNT || words[0] != FM_SELFTEST_COUNT) ok = 0;
    if (*or_ok != 32u || words[1] != 0xffffffffu) ok = 0;
    if (*cas_ok != FM_SELFTEST_COUNT || words[2] != FM_SELFTEST_COUNT) ok = 0;
    return (int)ok;
}

/* Runs on the freshly reserved block. 1 when exclusives work there. */
static int FM_pool_selftest_run(void *block)
{
    struct FM_pool_selftest *t = &FM_graphics_pool_selftest;
    volatile unsigned int *word = (volatile unsigned int *)((unsigned char *)block + FM_POOL_RESERVATION / 2u);
    unsigned int ctrl_or_ok = 0, ctrl_or_failures = 0, ctrl_cas_ok = 0, ctrl_cas_failures = 0, ok;
    t->pool_word_addr = (unsigned int)(uintptr_t)word;
    ok = (unsigned int)FM_selftest_words(word, &t->pool_successes, &t->pool_strex_failures, &t->or_successes,
        &t->or_strex_failures, &t->cas_successes, &t->cas_strex_failures, 1);
    t->pool_final = word[0];
    t->or_final = word[1];
    t->cas_final = word[2];
    t->stage = 4;
    (void)FM_selftest_words(FM_selftest_control, &t->ctrl_successes, &t->ctrl_strex_failures, &ctrl_or_ok,
        &ctrl_or_failures, &ctrl_cas_ok, &ctrl_cas_failures, 0);
    t->ctrl_final = FM_selftest_control[0];
    t->ctrl_or_ok = ctrl_or_ok;
    t->ctrl_cas_ok = ctrl_cas_ok;
    t->pool_ok = ok;
    t->stage = 5;
    t->magic = FM_SELFTEST_MAGIC;
    return (int)ok;
}

/* 0 not taken, 1 being taken, 2 taken, 3 refused (the self-test failed; never retried). */
static unsigned int FM_pool_state;
static struct fm_arena FM_pool_arena;
static struct fm_arena_lock FM_pool_lock;

unsigned int FM_graphics_pool_bytes(void) { return FM_POOL_RESERVATION; }

static int FM_pool_live(void)
{
    return graphics_pool_base == FM_POOL_BASE && graphics_cpu_base == FM_POOL_BASE &&
        graphics_pool_bytes == FM_POOL_BYTES;
}

/* The allocator runs from a task (supervisor or system mode), never from an interrupt handler.
 * Stock's own semaphore request also refuses the contexts it cannot serve. */
static int FM_pool_context(void)
{
#if defined(__arm__)
    unsigned int cpsr;
    __asm__ volatile("mrs %0, cpsr" : "=r"(cpsr));
    return (cpsr & 31u) == 0x13u || (cpsr & 31u) == 0x1fu;
#else
    return 1;
#endif
}

/* Admission under the lock, as for the X-T20 leases: raw allocation consumes one allocation
 * descriptor and at most one extent descriptor, and a later release of a middle allocation two,
 * so insist on two free extent descriptors, one free allocation descriptor and a free extent
 * that holds the aligned request. */
static int FM_pool_fits(unsigned int bytes, unsigned int alignment)
{
    struct FM_pool_link *at = graphics_free_extents.next;
    unsigned int count = 0;
    if (!at || at == &graphics_free_extents || !at->next || at->next == &graphics_free_extents ||
        at->next == at) return 0;
    if (!graphics_free_allocations.next || graphics_free_allocations.next == &graphics_free_allocations)
        return 0;
    for (at = graphics_extents.next; at && at != &graphics_extents; at = at->next) {
        const struct FM_pool_extent *extent = (const struct FM_pool_extent *)at;
        unsigned int aligned, end;
        if (++count > FM_POOL_EXTENT_LIMIT) return 0;
        if (!extent->free) continue;
        if (extent->start < FM_POOL_BASE || extent->start > FM_POOL_BASE + FM_POOL_BYTES ||
            extent->bytes > FM_POOL_BASE + FM_POOL_BYTES - extent->start) return 0;
        end = extent->start + extent->bytes;
        aligned = (extent->start + alignment - 1u) & ~(alignment - 1u);
        if (aligned <= end && bytes <= end - aligned) return 1;
    }
    return 0;
}

static void *FM_pool_take_block(unsigned int bytes)
{
    void *block = 0;
    unsigned int tries;
    if (!FM_pool_context() || !FM_pool_live()) return 0;
    /* No wait inside the stock call (it blocks the whole task): stock holds the lock for the
     * microseconds of one allocation, so retry briefly, then leave a busy lock to a later call. The
     * public wrapper is not used: it waits forever and raises a stock error when nothing fits. */
    for (tries = 0; graphics_semaphore_take(FM_POOL_SEMAPHORE, 0) != 0; ++tries) {
        unsigned int spin;
        if (tries == FM_POOL_LOCK_TRIES) return 0;
        for (spin = 0; spin < 256u; ++spin) __asm__ volatile("" ::: "memory");
    }
    if (FM_pool_live() && FM_pool_fits(bytes, FM_POOL_ALIGNMENT))
        block = graphics_pool_allocate_raw(bytes, 0u - FM_POOL_ALIGNMENT, 0);
    (void)graphics_semaphore_give(FM_POOL_SEMAPHORE);
    return block;
}

int FM_graphics_pool_ready(void)
{
    unsigned int expected = 0;
    void *block;
    if (__atomic_load_n(&FM_pool_state, __ATOMIC_ACQUIRE) == 2u) return 1;
    if (!__atomic_compare_exchange_n(&FM_pool_state, &expected, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
        return 0;
    block = FM_pool_take_block(FM_POOL_RESERVATION);
    if (block && !FM_pool_selftest_run(block)) {
        (void)graphics_pool_release(block);
        __atomic_store_n(&FM_pool_state, 3u, __ATOMIC_RELEASE);
        return 0;
    }
    if (block && FM_arena_init(&FM_pool_arena, block, FM_POOL_RESERVATION) == 0) {
        __atomic_store_n(&FM_pool_state, 2u, __ATOMIC_RELEASE);
        return 1;
    }
    __atomic_store_n(&FM_pool_state, 0u, __ATOMIC_RELEASE);
    return 0;
}

static int FM_pool_taken(void) { return __atomic_load_n(&FM_pool_state, __ATOMIC_ACQUIRE) == 2u; }

void *FM_graphics_pool_allocate(unsigned int bytes)
{
    void *block;
    unsigned int saved;
    /* Every consumer asks for the reservation first: whichever comes first takes it. */
    if (!FM_graphics_pool_ready()) return 0;
    saved = FM_arena_lock_acquire(&FM_pool_lock);
    block = FM_arena_allocate(&FM_pool_arena, bytes);
    FM_arena_lock_release(&FM_pool_lock, saved);
    return block;
}

void *FM_graphics_pool_data(unsigned int bytes)
{
    void *block = FM_graphics_pool_allocate(bytes);
    if (block) memset(block, 0, bytes);
    return block;
}

int FM_graphics_pool_free(void *block)
{
    unsigned int saved;
    int result;
    if (!FM_pool_taken()) return -1;
    saved = FM_arena_lock_acquire(&FM_pool_lock);
    result = FM_arena_release(&FM_pool_arena, block);
    FM_arena_lock_release(&FM_pool_lock, saved);
    return result;
}

int FM_graphics_pool_contains(const void *block)
{
    return FM_pool_taken() && FM_arena_contains(&FM_pool_arena, block);
}
