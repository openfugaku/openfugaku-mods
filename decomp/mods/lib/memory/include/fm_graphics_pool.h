/* X-T3 5.11 graphics pool: the mods' large memory.
 *
 * Stock keeps a 10 MiB pool for its GL and VG objects (uncached, identity mapped, initialized
 * once at task bring-up). FM_graphics_pool_ready() takes ONE contiguous block from it through
 * stock's own allocator and keeps it for the life of the mod: stock can never hand the block to
 * anyone else. The block is sub-allocated here; nothing else of the mods' large state lives in
 * DRAM that stock owns.
 *
 * Nothing is available before FM_graphics_pool_ready() returns 1. Every consumer calls it (or a
 * function of its own that does) before it touches pool memory, and treats 0 as "not yet": the
 * pool is live from task bring-up on, so 0 only means the stock allocator lock was busy or the
 * caller is not in a task context, and a later call succeeds. */
#ifndef FM_GRAPHICS_POOL_H
#define FM_GRAPHICS_POOL_H

/* Bytes of the reserved block: the lifetime heap's large blocks (the Focal runtime's four
 * buffers and the OSD staging frame) and the zeroed tables below. Sized in pool.c. */
unsigned int FM_graphics_pool_bytes(void);

/* Reserves the block on the first successful call. 1 when it exists, 0 when it could not be
 * taken yet (never blocks, never reports a stock error). Safe from any task, any number of times. */
int FM_graphics_pool_ready(void);

/* A 16-byte aligned block of the reservation, not cleared; NULL when the reservation cannot be
 * taken yet (FM_graphics_pool_ready is tried first) or is full. */
void *FM_graphics_pool_allocate(unsigned int bytes);

/* A zero-filled block that is never released (a mod's static tables, moved off the bulk region);
 * NULL as above. */
void *FM_graphics_pool_data(unsigned int bytes);

/* 1 on a body that maps the pool inner non-cacheable (target fact): a table that is read often belongs
 * elsewhere, and a large read should go through a cached copy. */
#ifndef FM_GRAPHICS_POOL_UNCACHED
#define FM_GRAPHICS_POOL_UNCACHED 0
#endif

/* Returns a block from FM_graphics_pool_allocate to the reservation. 0, or -1 for a pointer that
 * is not a live block of it. */
int FM_graphics_pool_free(void *block);

/* True when block lies inside the reservation. */
int FM_graphics_pool_contains(const void *block);

#endif
