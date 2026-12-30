/* What the mods may hold of stock's 2 MiB C heap on X-Processor 4.
 *
 * Both long-lived takers run here against a model of that heap: lib/lifetime's x70_malloc_stock provider, which leaves
 * stock FM_STOCK_HEAP_RESERVE (fm_stock_heap_reserve.h), and the still passes' effect arena, which costs that heap nothing in a
 * bulk region and leaves only ARENA_LEAVES where a target has none. Sizes are the X-S10's (3.11): what stock holds at
 * REC, what it still needs for its largest measured screen (CUSTOM white balance), and Focalized UI's four blocks. */
#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include "fm_stock_heap_reserve.h"
#include "xpp_still.h"

#ifdef XPP_STILL_ARENA_BULK
#define BACKING_HEAP 0
#else
#define BACKING_HEAP 1
#endif
#define HEAP_BYTES 0x200000u
#define STOCK_AT_REC 115988u
#define STOCK_GROWTH 720896u
#define SHOT_BLOCK 121092u           /* the largest a mod takes for one shot: SMOOTH SKIN */
#define HALATION_TABLES 69632u       /* held while HALATION is on without XPP_STILL_PASSES_BULK, no reserve of their own */
#define BLOCKS 512
#define ARENA_LEAVES 65536u

void *FM_lifetime_heap_allocate_stock(unsigned int bytes);
void FM_lifetime_heap_free(void *block);

/* The model: one run of free bytes above everything held (dlmalloc's chunk size, no reuse of holes). */
static struct { unsigned char tag; unsigned int size; } held[BLOCKS];
static unsigned int used, calls;
static void *model_take(unsigned int bytes)
{
    unsigned int size = (bytes + 11u) & ~7u, i;
    ++calls;
    if (bytes > HEAP_BYTES || size > HEAP_BYTES - used)
        return NULL;
    for (i = 0; i < BLOCKS && held[i].size; ++i) {}
    assert(i < BLOCKS);
    held[i].size = size;
    used += size;
    return &held[i].tag;
}
static void model_give(void *block)
{
    unsigned int i;
    for (i = 0; i < BLOCKS && block != &held[i].tag; ++i) {}
    assert(i < BLOCKS && held[i].size);
    used -= held[i].size;
    held[i].size = 0;
}
void *xpp_native_heap_allocate(unsigned int bytes) { return model_take(bytes); }
void xpp_native_heap_release(void *block) { model_give(block); }
void *stock_malloc(unsigned int bytes) { return model_take(bytes); }
void stock_free(void *block) { model_give(block); }
/* The pool is the caller's fallback, never this path's. */
void *FM_graphics_pool_allocate(unsigned int bytes) { (void)bytes; return NULL; }
int FM_graphics_pool_contains(const void *block) { (void)block; return 0; }
int FM_graphics_pool_free(void *block) { (void)block; return -1; }

static void reset(void)
{
    unsigned int i;
    for (i = 0; i < BLOCKS; ++i)
        held[i].size = 0;
    used = STOCK_AT_REC;
    calls = 0;
}

int main(void)
{
    static const unsigned int focalized[] = {246064u, 151184u, 475592u, 65544u};
    const unsigned int arena = XPP_EFFECT_ARENA_BYTES + 63u;    /* what arena.c asks for */
    unsigned int i, bytes;
    void *block;

    _Static_assert(FM_STOCK_HEAP_RESERVE >= STOCK_GROWTH + SHOT_BLOCK, "stock's largest screen plus a shot's block");

    /* The X-S10's card, booted with HALATION saved on: Focalized UI's blocks still fit after its tables, and stock's
     * largest screen still does after them all. */
    reset();
#ifndef XPP_STILL_PASSES_BULK
    assert(model_take(HALATION_TABLES));
#endif
    for (i = 0; i < sizeof focalized / sizeof *focalized; ++i)
        assert(FM_lifetime_heap_allocate_stock(focalized[i]));
    assert(HEAP_BYTES - used >= FM_STOCK_HEAP_RESERVE);

#ifdef XPP_STILL_ARENA_BULK
    /* The arena costs stock's heap nothing, and a resize (the new block taken before the old goes back) is safe. */
    calls = 0;
    block = xpp_still_arena_backing_take(arena);
    assert(!BACKING_HEAP && block && !((size_t)block & 63u));
    assert(xpp_still_arena_backing_take(arena) == block);
    xpp_still_arena_backing_give(block);
    assert(xpp_still_arena_backing_take(arena) == block);
    assert(!xpp_still_arena_backing_take(arena + 1u) && !xpp_still_arena_backing_take(0));
    assert(!calls);
#else
    /* On stock's heap it still goes in beside them, and then stock's largest screen does not fit any more: the open risk
     * of such a target (lib/memory/xpp/native-heap/README.md, "Bodies still at risk"). */
    block = xpp_still_arena_backing_take(arena);
    assert(BACKING_HEAP && block && HEAP_BYTES - used < STOCK_GROWTH);
    bytes = used;
    xpp_still_arena_backing_give(block);
    assert(used == bytes - ((arena + 11u) & ~7u));
    assert(!xpp_still_arena_backing_take(0) && !xpp_still_arena_backing_take(0xffffffffu));
#endif

    /* Whatever the size and the order, no admission leaves stock less than its rule. */
    for (bytes = 4096u; bytes < HEAP_BYTES; bytes += 4096u) {
        reset();
        while ((block = FM_lifetime_heap_allocate_stock(bytes)))
            assert(HEAP_BYTES - used >= FM_STOCK_HEAP_RESERVE);
        if (!BACKING_HEAP)
            continue;
        reset();
        while ((block = xpp_still_arena_backing_take(bytes)))
            assert(HEAP_BYTES - used >= ARENA_LEAVES);
    }
    assert(!FM_lifetime_heap_allocate_stock(0) && !FM_lifetime_heap_allocate_stock(0xffffffffu));
    puts("stock heap reserve ok");
    return 0;
}
