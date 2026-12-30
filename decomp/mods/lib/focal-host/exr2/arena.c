/* Focal's budget in the fixed arena (plan phase 6).
 *
 * Every permanent Focal buffer is one part of this table, laid out once in
 * table order from FM_fixedArena(). The two allocator instances Focal's GL
 * context uses are created over the graphics heap and native memory parts. */
#include "include/fm_focal_arena.h"
#include "../include/target/fm_focal_host_provider.h"
#include "focal_host_target_facts.generated.h"
#include "gen/focal_host_exr2_target.generated.h"
#include "fm_allocators.h"
#include "fm_fixed_memory.h"
#include "x70_glyphs.h"

FM_EVENT_DEFINE(FM_FocalArenaPlanned);

#define GRAPHICS_HEAP_MINIMUM 4000000u
#define NATIVE_MEMORY_BYTES   (1024u * 1024u)
#define GRAPHICS_HEAP_ALLOCATIONS 1024u
#define PIXEL_BAND_ROWS 16u
#define SCREEN_CACHE_BYTES 61408u

struct FM_FocalArenaPartSpec FM_FocalArena_budget[FM_FOCAL_ARENA_PARTS];
static unsigned int part_offset[FM_FOCAL_ARENA_PARTS];
static unsigned int initialized;
static uintptr_t heap_base;
static unsigned int heap_bytes;

static struct FM_OffsetAllocator graphics_heap;
static struct FM_TLSF native_memory;

static unsigned int align_up(unsigned int value, unsigned int alignment)
{
    return (value + alignment - 1u) & ~(alignment - 1u);
}

int FM_FocalArena_init(unsigned int width, unsigned int height)
{
    const struct FM_FixedArena *fixed = FM_fixedArena();
    unsigned int offset = 0, index, storage, observer_stack_bytes = 0;
    if (initialized) return 0;
    if (!fixed || !fixed->bytes || !width || !height) return -1;
    {
        const struct FM_FocalArenaPlanned plan = {.observer_stack_bytes = &observer_stack_bytes};
        FM_FocalArenaPlanned_emit(&plan);
    }
    FM_FocalArena_budget[FM_FOCAL_ARENA_MODEL_VIEW] =
        (struct FM_FocalArenaPartSpec){FM_FocalHost__bufferBytes(FM_FOCAL_BUFFER_TOOLKIT), 8, 0};
    FM_FocalArena_budget[FM_FOCAL_ARENA_GLYPH_CACHE] =
        (struct FM_FocalArenaPartSpec){FM_FocalHost__bufferBytes(FM_FOCAL_BUFFER_GLYPH_CACHE), 8, 0};
    FM_FocalArena_budget[FM_FOCAL_ARENA_RENDER_STORAGE] =
        (struct FM_FocalArenaPartSpec){FM_FocalHost__bufferBytes(FM_FOCAL_BUFFER_RENDER_STORAGE), 8, 0};
    FM_FocalArena_budget[FM_FOCAL_ARENA_LAYOUT] =
        (struct FM_FocalArenaPartSpec){FM_FocalHost__bufferBytes(FM_FOCAL_BUFFER_LAYOUT), 8, 0};
    FM_FocalArena_budget[FM_FOCAL_ARENA_HOST_STACKS] =
        (struct FM_FocalArenaPartSpec){FM_FocalHost__bufferBytes(FM_FOCAL_BUFFER_HOST_STACKS), 8, 0};
    FM_FocalArena_budget[FM_FOCAL_ARENA_OBSERVER_STACK] =
        (struct FM_FocalArenaPartSpec){observer_stack_bytes, 8, 0};
    FM_FocalArena_budget[FM_FOCAL_ARENA_RENDER_STACK] =
        (struct FM_FocalArenaPartSpec){FM_GLDisplay_renderStackBytes(), 32, 0};
    FM_FocalArena_budget[FM_FOCAL_ARENA_GLYPH_SCRATCH] =
        (struct FM_FocalArenaPartSpec){X70_GLYPHS_SCRATCH_BYTES, 4, 1};
    storage = FM_OffsetAllocator_storageBytes(GRAPHICS_HEAP_ALLOCATIONS);
    FM_FocalArena_budget[FM_FOCAL_ARENA_GRAPHICS_HEAP_STORAGE] =
        (struct FM_FocalArenaPartSpec){storage, 8, 0};
    FM_FocalArena_budget[FM_FOCAL_ARENA_NATIVE_MEMORY] =
        (struct FM_FocalArenaPartSpec){NATIVE_MEMORY_BYTES, 32, 0};
    FM_FocalArena_budget[FM_FOCAL_ARENA_RETAINED] =
        (struct FM_FocalArenaPartSpec){width * height * 4u, 4096, 1};
    FM_FocalArena_budget[FM_FOCAL_ARENA_PIXEL_BAND] =
        (struct FM_FocalArenaPartSpec){width * PIXEL_BAND_ROWS * 4u, 128, 1};
    FM_FocalArena_budget[FM_FOCAL_ARENA_SCREEN_CACHE] =
        (struct FM_FocalArenaPartSpec){SCREEN_CACHE_BYTES, 8, 0};
    for (index = 0; index < FM_FOCAL_ARENA_GRAPHICS_HEAP; ++index) {
        const struct FM_FocalArenaPartSpec *part = &FM_FocalArena_budget[index];
        /* Without a menu observer in the image there is no such stack. */
        if (index == FM_FOCAL_ARENA_OBSERVER_STACK && !part->bytes) continue;
        if (!part->bytes || !part->alignment) return -1;
        /* The arena base is not itself aligned to every part: align the
         * physical address, not the offset from the base. */
        offset = align_up(fixed->physical + offset, part->alignment) - fixed->physical;
        part_offset[index] = offset;
        offset += part->bytes;
    }
    offset = align_up(fixed->physical + offset, 4096) - fixed->physical;
    if (offset > fixed->bytes || fixed->bytes - offset < GRAPHICS_HEAP_MINIMUM)
        return -1;
    part_offset[FM_FOCAL_ARENA_GRAPHICS_HEAP] = offset;
    heap_base = fixed->physical + offset;
    heap_bytes = fixed->bytes - offset;
    FM_FocalArena_budget[FM_FOCAL_ARENA_GRAPHICS_HEAP] =
        (struct FM_FocalArenaPartSpec){heap_bytes, 4096, 1};
    initialized = 1;
    if (FM_OffsetAllocator_create(&graphics_heap,
                                  FM_FocalArena_part(FM_FOCAL_ARENA_GRAPHICS_HEAP_STORAGE),
                                  GRAPHICS_HEAP_ALLOCATIONS, heap_base, heap_bytes, 8) < 0)
        goto fail;
    if (FM_TLSF_create(&native_memory,
                       (uintptr_t)FM_FocalArena_part(FM_FOCAL_ARENA_NATIVE_MEMORY),
                       NATIVE_MEMORY_BYTES) < 0)
        goto fail;
    x70_glyphs_setScratch(FM_FocalArena_part(FM_FOCAL_ARENA_GLYPH_SCRATCH));
    return 0;
fail:
    initialized = 0;
    return -1;
}

/* Stock's display buffers do not exist when the session registers, so the boot
 * layout comes from the target's display facts instead. */
int FM_FocalArena_ensureBoot(void)
{
    const unsigned int width = FM_FOCAL_OUTPUT_WIDTH;
    const unsigned int height = FM_FOCAL_OUTPUT_BYTES / (width * 4u);
    if (initialized) return 0;
    return FM_FocalArena_init(width, height);
}

void *FM_FocalArena_part(enum FM_FocalArenaPart part)
{
    const struct FM_FixedArena *fixed = FM_fixedArena();
    unsigned int address;
    if (!initialized || part >= FM_FOCAL_ARENA_PARTS || !fixed || !FM_FocalArena_budget[part].bytes) return 0;
    address = fixed->physical + part_offset[part];
    return (void *)(address | (FM_FocalArena_budget[part].uncached ? FOCAL_HOST_EXR2_UNCACHED_ALIAS : 0u));
}

unsigned int FM_FocalArena_partBytes(enum FM_FocalArenaPart part)
{
    if (!initialized || part >= FM_FOCAL_ARENA_PARTS) return 0;
    return FM_FocalArena_budget[part].bytes;
}

uintptr_t FM_FocalArena_graphicsHeapBase(void) { return heap_base; }
unsigned int FM_FocalArena_graphicsHeapBytes(void) { return heap_bytes; }
struct FM_OffsetAllocator *FM_FocalArena_graphicsHeap(void) { return &graphics_heap; }
struct FM_TLSF *FM_FocalArena_nativeMemory(void) { return &native_memory; }


int FM_FocalArena_displayStorage(struct FM_GLContextConfig *config,
                              struct FM_GLDisplayStorage *storage)
{
    if (FM_FocalArena_ensureBoot() < 0) return -1;
    config->command_bytes = 0x50000;
    config->allocators.graphics_heap = &graphics_heap;
    config->allocators.native_memory = &native_memory;
    storage->retained = FM_FocalArena_part(FM_FOCAL_ARENA_RETAINED);
    storage->retained_bytes = FM_FocalArena_partBytes(FM_FOCAL_ARENA_RETAINED);
    storage->pixel_band = FM_FocalArena_part(FM_FOCAL_ARENA_PIXEL_BAND);
    storage->pixel_band_bytes = FM_FocalArena_partBytes(FM_FOCAL_ARENA_PIXEL_BAND);
    storage->render_stack = FM_FocalArena_part(FM_FOCAL_ARENA_RENDER_STACK);
    storage->render_stack_bytes = FM_FocalArena_partBytes(FM_FOCAL_ARENA_RENDER_STACK);
    return 0;
}
