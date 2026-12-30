/* X-Processor 5 spare memory, a client of memory/xp5/graphics-pool, the one
 * lender of stock's graphics pool 0. Task context only. */
#include "../include/x70_spare_memory.h"
#include "target/fm_xp5_graphics_pool.h"

void *x70_spare_memory_reserve(unsigned int bytes, unsigned int alignment)
{
    if (alignment < 4) return 0;
    return FM_Xp5GraphicsPool_lease(bytes, alignment);
}

void x70_spare_memory_release(void *storage)
{
    if (storage) (void)FM_Xp5GraphicsPool_release(storage);
}

int FM_spare_memory_is_uncached(const void *storage, unsigned int bytes)
{
    return FM_Xp5GraphicsPool_isUncached(storage, bytes);
}

/* The build places nothing on this body: a planned buffer is a lease like any other. */
void *x70_spare_memory_reserve_planned(struct fm_memory_place *places, unsigned int count, unsigned int bytes,
                                       unsigned int alignment, unsigned int view)
{
    (void)places;
    (void)count;
    /* No qualified cache maintenance here, so no cached view (x70_spare_memory_reserve_cached). */
    return view == FM_PLAN_CACHED ? 0 : x70_spare_memory_reserve(bytes, alignment);
}

/* No planned spare ranges on this body yet: a memory stock lend comes from
 * the same source as every lease here, as FM_PLAN_RESERVE's did before. */
void *x70_spare_memory_borrow_stock(unsigned int bytes, unsigned int alignment)
{
    return x70_spare_memory_reserve(bytes, alignment);
}

void x70_spare_memory_return_stock(void *storage)
{
    x70_spare_memory_release(storage);
}
