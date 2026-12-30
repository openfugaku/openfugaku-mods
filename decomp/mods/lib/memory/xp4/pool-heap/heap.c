/* X-T3 provider for lib/lifetime. Allocations of FM_HEAP_POOL_THRESHOLD bytes or more come from
 * the mods' reserved block of the stock graphics pool (lib/memory/xp4/graphics: one block taken once
 * and held for life, never DRAM that stock owns); smaller ones use the stock 2 MiB heap, which
 * is shared with the camera and too small for Focal's frame, atlas and layout buffers.
 * Consumers use x70_malloc/calloc/free; never call these provider functions directly.
 *
 * A large request returns NULL until the reservation exists. The Focal runtime does not start
 * until it does (FM_FocalHost_outputSize), so a NULL here is not reached in practice. */
#include "../../include/fm_graphics_pool.h"
#include "fm_stock_heap_reserve.h"

#define FM_HEAP_POOL_THRESHOLD 4096u

/* Stock malloc/free: small blocks only, task context. */
extern void *xpp_native_heap_allocate(unsigned int bytes);
extern void xpp_native_heap_release(void *block);

static void *allocate(unsigned int bytes)
{
    if (bytes < FM_HEAP_POOL_THRESHOLD)
        return xpp_native_heap_allocate(bytes);
    return FM_graphics_pool_allocate(bytes);
}

/* Admission for a long-lived block from the stock heap (x70_malloc_stock): the stock heap is a
 * fixed 2 MiB shared with the camera, so a block is taken only while a contiguous run of the
 * block plus FM_STOCK_HEAP_RESERVE (fm_stock_heap_reserve.h) is free. The probe is a trial allocation of
 * that size, freed at once; stock's allocator answers NULL (errno ENOMEM) when it does not fit,
 * so no internal state of the heap is read. Stock malloc and free hold stock's heap mutex and
 * need a task context; callers are tasks. NULL means the caller falls back to the graphics pool. */
void *FM_lifetime_heap_allocate_stock(unsigned int bytes)
{
    void *probe;
    if (!bytes || bytes > 0x7fffffffu - FM_STOCK_HEAP_RESERVE) return 0;
    probe = xpp_native_heap_allocate(bytes + FM_STOCK_HEAP_RESERVE);
    if (!probe) return 0;
    xpp_native_heap_release(probe);
    return xpp_native_heap_allocate(bytes);
}

void *FM_lifetime_heap_allocate(unsigned int bytes)
{
    return allocate(bytes);
}

void FM_lifetime_heap_free(void *block)
{
    if (!block)
        return;
    if (FM_graphics_pool_contains(block)) {
        (void)FM_graphics_pool_free(block);
        return;
    }
    xpp_native_heap_release(block);
}
