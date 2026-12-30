/* The one lender of stock's X-Processor 5 graphics pool 0: uncached blocks,
 * for task context. memory/xp5 lends them as leases, and spare-memory/xp5
 * under its own interface. A body's wiring gives memory/xp5 the graphics-pool
 * part where its ledger locates the pool, and the no-graphics-pool part
 * otherwise. */
#ifndef FM_XP5_GRAPHICS_POOL_H
#define FM_XP5_GRAPHICS_POOL_H

/* Every lease starts at a multiple of this; `alignment` may ask for more. */
#define FM_XP5_GRAPHICS_POOL_ALIGNMENT 128u

/* Null when the lock is busy, the pool is not as expected, the lease and the
 * room kept for stock do not fit, or the body has no pool. `alignment` is a
 * power of two. */
void *FM_Xp5GraphicsPool_lease(unsigned int bytes, unsigned int alignment);
/* Returns `address` to the pool and 1, or 0 when it is not the pool's. */
int FM_Xp5GraphicsPool_release(void *address);
/* Whether start..start+bytes is identity-mapped Normal non-cacheable memory,
 * the mapping every lease has. */
int FM_Xp5GraphicsPool_isUncached(const void *start, unsigned int bytes);

#endif
