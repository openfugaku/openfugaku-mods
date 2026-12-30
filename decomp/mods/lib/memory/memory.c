#include <stdint.h>

#if FM_CAPTURE_PROGRESS
#include "fm_trace_format.h"
#else
#define FM_TRACE_OBSERVE(name, a, b) ((void)0)
#endif
#include "fm_memory.h"
#include "target/fm_memory_provider.h"

struct HeapBlock {
    struct HeapBlock *next;
};

static struct HeapBlock *heap_blocks;
static FM_MemoryHeapRelease heap_release;

static int alignmentValid(unsigned int alignment)
{
    return alignment >= 4 && (alignment & (alignment - 1)) == 0;
}

struct FM_MemoryBlock FM_Memory_reserveSession(unsigned int bytes,
                                               unsigned int alignment,
                                               enum FM_MemoryShare share)
{
    struct FM_MemoryBlock none = {0, 0, FM_MEMORY_UNCACHED};
    if (!bytes || !alignmentValid(alignment) || share > FM_MEMORY_DEVICE) return none;
    struct FM_MemoryBlock block = FM_Memory_providerReserve(bytes, alignment, share, 0);
    FM_TRACE_OBSERVE(allocation, (unsigned long)block.address != 0, bytes);
    return block;
}

struct FM_MemoryBlock FM_Memory_reservePlanned(struct fm_memory_place *places,
                                               unsigned int count,
                                               unsigned int bytes,
                                               unsigned int alignment,
                                               enum FM_MemoryShare share)
{
    struct FM_MemoryBlock none = {0, 0, FM_MEMORY_UNCACHED};
    if (!places || !count || !bytes || !alignmentValid(alignment) || share > FM_MEMORY_DEVICE) return none;
    struct FM_MemoryBlock block = FM_Memory_providerReservePlanned(places, count, bytes, alignment, share);
    FM_TRACE_OBSERVE(allocation, (unsigned long)block.address != 0, bytes);
    return block;
}

struct FM_MemoryBlock FM_Memory_plannedBlock(const void *storage)
{
    return FM_Memory_providerPlannedBlock(storage);
}

void FM_Memory_planFaults(struct FM_MemoryPlanFaults *out)
{
    if (out) FM_Memory_providerPlanFaults(out);
}

struct FM_MemoryBlock FM_Memory_reserveLease(unsigned int bytes,
                                             unsigned int alignment,
                                             enum FM_MemoryShare share)
{
    struct FM_MemoryBlock none = {0, 0, FM_MEMORY_UNCACHED};
    if (!bytes || !alignmentValid(alignment) || share > FM_MEMORY_DEVICE) return none;
    struct FM_MemoryBlock block = FM_Memory_providerReserve(bytes, alignment, share, 1);
    FM_TRACE_OBSERVE(allocation, (unsigned long)block.address != 0, bytes);
    return block;
}

void FM_Memory_release(struct FM_MemoryBlock block)
{
    if (!block.address) return;
    FM_TRACE_OBSERVE(release, block.view, block.bytes);
    FM_Memory_providerRelease(block);
}

int FM_Memory_holds(struct FM_MemoryBlock block, const void *start, unsigned int bytes)
{
    uintptr_t base = (uintptr_t)block.address, first = (uintptr_t)start;
    if (!block.address || !bytes || first < base || first - base > block.bytes ||
        bytes > block.bytes - (first - base)) return 0;
    return FM_Memory_providerHolds(block);
}

int FM_Memory_withhold(struct FM_MemoryBlock block)
{
    if (!block.address || !block.bytes) return 0;
    return FM_Memory_providerWithhold(block);
}

int FM_Memory_available(struct FM_MemoryAvailability *out)
{
    if (!out) return 0;
    return FM_Memory_providerAvailable(out);
}

int FM_Memory_guardFree(void)
{
    return FM_Memory_providerGuard();
}

int FM_Memory_checkFree(struct FM_MemoryGuard *out)
{
    if (!out) return 0;
    return FM_Memory_providerCheck(out);
}

const struct FM_MemoryCapabilities *FM_Memory_capabilities(void)
{
    return FM_Memory_providerCapabilities();
}

void FM_Memory_setHeapRelease(FM_MemoryHeapRelease release)
{
    unsigned int token = FM_Memory_providerEnter();
    heap_release = release;
    FM_Memory_providerLeave(token);
}

void *FM_Memory_heapAllocate(unsigned int bytes)
{
    unsigned int token;
    struct HeapBlock *block;
    if (!bytes || !heap_release || bytes > ~0u - (unsigned int)sizeof *block) return 0;
    block = FM_Memory_providerHeapAllocate(bytes + (unsigned int)sizeof *block);
    if (!block) return 0;
    token = FM_Memory_providerEnter();
    block->next = heap_blocks;
    heap_blocks = block;
    FM_Memory_providerLeave(token);
    return (void *)(block + 1);
}

void FM_Memory_heapFree(void *storage)
{
    unsigned int token;
    struct HeapBlock **link;
    struct HeapBlock *block;
    FM_MemoryHeapRelease release;
    if (!storage) return;
    block = (struct HeapBlock *)storage - 1;
    token = FM_Memory_providerEnter();
    for (link = &heap_blocks; *link; link = &(*link)->next)
        if (*link == block) break;
    if (!*link) {
        FM_Memory_providerLeave(token);
        return;
    }
    *link = block->next;
    release = heap_release;
    FM_Memory_providerLeave(token);
    if (release) release(block);
}

void FM_Memory_teardown(void)
{
    struct HeapBlock *block;
    FM_MemoryHeapRelease release;
    for (;;) {
        unsigned int token = FM_Memory_providerEnter();
        block = heap_blocks;
        if (block) heap_blocks = block->next;
        release = heap_release;
        FM_Memory_providerLeave(token);
        if (!block) return;
        if (release) release(block);
    }
}
