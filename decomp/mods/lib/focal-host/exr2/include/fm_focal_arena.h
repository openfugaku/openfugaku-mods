#ifndef FM_FOCAL_ARENA_H
#define FM_FOCAL_ARENA_H

#include "fm_event.h"
#include <stdint.h>

/* Focal's one table of permanent buffers, laid out in the fixed arena. */
enum FM_FocalArenaPart {
    FM_FOCAL_ARENA_MODEL_VIEW, FM_FOCAL_ARENA_GLYPH_CACHE, FM_FOCAL_ARENA_RENDER_STORAGE,
    FM_FOCAL_ARENA_LAYOUT, FM_FOCAL_ARENA_HOST_STACKS, FM_FOCAL_ARENA_OBSERVER_STACK,
    FM_FOCAL_ARENA_RENDER_STACK, FM_FOCAL_ARENA_GLYPH_SCRATCH, FM_FOCAL_ARENA_GRAPHICS_HEAP_STORAGE,
    FM_FOCAL_ARENA_NATIVE_MEMORY,                  /* cached parts end here */
    FM_FOCAL_ARENA_RETAINED, FM_FOCAL_ARENA_PIXEL_BAND, FM_FOCAL_ARENA_SCREEN_CACHE,
    FM_FOCAL_ARENA_GRAPHICS_HEAP,                  /* the remainder */
    FM_FOCAL_ARENA_PARTS
};
struct FM_FocalArenaPartSpec { unsigned int bytes, alignment; unsigned char uncached; };

struct FM_OffsetAllocator;
struct FM_TLSF;
struct FM_GLContextConfig;
struct FM_GLDisplayStorage;

/* The arena is about to be laid out, once, before the first buffer or display
 * needs it: a feature whose observer runs on a stack of its own says how many
 * bytes it needs. No answer reserves none. */
struct FM_FocalArenaPlanned {
    unsigned int *observer_stack_bytes;
};
FM_EVENT(FM_FocalArenaPlanned, FM_EVENT_TASK, "none", 0, 0);

/* The budget, computed once from the display size and the host's own
 * sizeofs. The plan declares this const; Clay's arena and the OffsetAllocator
 * record count are runtime functions, so the table is filled by
 * FM_FocalArena_init before first use. */
extern struct FM_FocalArenaPartSpec FM_FocalArena_budget[FM_FOCAL_ARENA_PARTS];
/* Lay the table out once in table order from FM_fixedArena(). 0, or < 0 when
 * the arena is smaller than the table. */
int FM_FocalArena_init(unsigned int width, unsigned int height);
/* Lay out the arena at boot, before the renderer exists. */
int FM_FocalArena_ensureBoot(void);
/* Cached or uncached pointer to a part; 0 before init or when the part is
 * empty. */
void *FM_FocalArena_part(enum FM_FocalArenaPart part);
unsigned int FM_FocalArena_partBytes(enum FM_FocalArenaPart part);
/* The graphics heap range and the allocator instances Focal creates over its
 * parts. */
uintptr_t FM_FocalArena_graphicsHeapBase(void);
unsigned int FM_FocalArena_graphicsHeapBytes(void);
struct FM_OffsetAllocator *FM_FocalArena_graphicsHeap(void);
struct FM_TLSF *FM_FocalArena_nativeMemory(void);
/* A GL display's allocators and storage in the arena's parts. One display
 * uses them at a time: Focal's, or one shown before Focal opens (the boot
 * screen). Lays the arena out first; < 0 when it cannot. */
int FM_FocalArena_displayStorage(struct FM_GLContextConfig *config,
                              struct FM_GLDisplayStorage *storage);

#endif

