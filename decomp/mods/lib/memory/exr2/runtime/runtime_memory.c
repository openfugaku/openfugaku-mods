/* A caller-owned block from the graphics pool, then the stock heap. */
#include "x70mod.h"
#include "x70_lifetime.h"
#include "fm_caches.h"
#include "fm_memory_runtime.h"
#include "runtime_memory_target_facts.generated.h"

/* graphics/backend/graphics_memory.c: whole-pool allocation and release. */
extern unsigned int graphics_allocate_locked(unsigned int bytes, unsigned int mask);
extern void graphics_release_heap_address(unsigned int address);

/* The pool hands out its uncached alias. A body's facts give the pool's
 * cached alias range, inside DRAM its MPU maps write-back (an empty range
 * without facts). A pool block belongs to its allocator's caller alone (the
 * GPU users touch only blocks they took), so while we hold it the cached
 * alias is ours; its lines are whole, shared with no other block. */
#define CACHED (RUNTIME_MEMORY_CACHED_HIGH > RUNTIME_MEMORY_CACHED_LOW)
#define LINE 32u

static int cacheable(unsigned int address, unsigned int bytes)
{
    unsigned int cached = address & ~RUNTIME_MEMORY_UNCACHED_ALIAS;
    return CACHED && (address & RUNTIME_MEMORY_UNCACHED_ALIAS) && cached >= RUNTIME_MEMORY_CACHED_LOW &&
           cached < RUNTIME_MEMORY_CACHED_HIGH && bytes <= RUNTIME_MEMORY_CACHED_HIGH - cached;
}

void *FM_MemoryRuntime_acquire(struct FM_MemoryRuntime *memory,
                               unsigned int bytes, unsigned int alignment)
{
    unsigned int mask;
    void *heap;
    if (!memory || !bytes || !alignment || (alignment & (alignment - 1)))
        return 0;
    if (memory->block)
        return 0;
    mask = ~(alignment - 1);
    if (CACHED) {
        mask &= ~(LINE - 1);
        bytes = (bytes + LINE - 1) & ~(LINE - 1);
    }
    memory->graphics = graphics_allocate_locked(bytes, mask);
    if (memory->graphics) {
        memory->block = (void *)memory->graphics;
        if (cacheable(memory->graphics, bytes)) {
            memory->lines = bytes;
            memory->block = FM_Caches_claim((void *)(memory->graphics & ~RUNTIME_MEMORY_UNCACHED_ALIAS), bytes, FM_CACHES_NONE);
        }
        return memory->block;
    }
    heap = x70_malloc(bytes + alignment - 1);
    if (!heap)
        return 0;
    memory->heap = heap;
    memory->block = (void *)(((unsigned int)heap + alignment - 1) & ~(alignment - 1));
    return memory->block;
}

void FM_MemoryRuntime_release(struct FM_MemoryRuntime *memory, void *block)
{
    if (!memory || !block || block != memory->block)
        return;
    if (memory->graphics && (block == (void *)memory->graphics || (CACHED && memory->lines))) {
        /* What CPU0 wrote reaches memory and no line of it outlives the
         * block: the pool's next user reads and writes it uncached. */
        if (CACHED && memory->lines) {
            FM_Caches_transfer(block, memory->lines, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
            memory->lines = 0;
        }
        graphics_release_heap_address(memory->graphics);
        memory->graphics = 0;
        memory->block = 0;
        return;
    }
    if (memory->heap) {
        x70_free(memory->heap);
        memory->heap = 0;
        memory->block = 0;
    }
}
