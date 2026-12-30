/* X-T1 5.52: the effect arena (about 617 KiB) comes from the stock libc heap,
 * never from the graphics heap. graphics_allocate_locked's pool (5 MiB at
 * 0x42fbc800, heap init 0xb5c3bc/0xb5c4a4) also serves the OpenVG surfaces
 * that playback and an EVF/LCD switch create, so borrowing it for the 5-10 s
 * of a shot's passes competes with them; and with no cached-alias facts for
 * this body a pool block is used through its uncached alias, which lengthens
 * the passes. The heap block is ordinary cached DRAM, the path
 * lib/runtime-memory already falls back to. A failed reservation is the
 * arena's "no working memory, effects off" case (x70_effect_arena_failed).
 * On this body x70_malloc is the stock newlib malloc itself (x70_malloc_stock
 * exists only on X-Processor 4 bodies): its arena is the sbrk range
 * 0x00d7f120..0x00eff120 (1.5 MiB, _sbrk_r 0x90f204), of which stock uses
 * about 120 KiB in REC and menus. */
#include "x70mod.h"
#include "x70_lifetime.h"
#include "../include/x70_effect_arena_reserve.h"

static void *heap;

unsigned char *x70_effect_arena_reserve(unsigned int bytes)
{
    if (!bytes || heap)
        return 0;
    heap = x70_malloc(bytes + X70_EFFECT_ARENA_LINE - 1);
    if (!heap)
        return 0;
    return (unsigned char *)(((unsigned int)heap + X70_EFFECT_ARENA_LINE - 1) & ~(X70_EFFECT_ARENA_LINE - 1));
}

void x70_effect_arena_unreserve(unsigned char *arena)
{
    if (!heap || !arena)
        return;
    x70_free(heap);
    heap = 0;
}
