#ifndef X70_SPARE_MEMORY_H
#define X70_SPARE_MEMORY_H

#include "fm_memory_plan.h"

/* Caller-owned uncached storage from the selected target backend. Fixed-range
 * targets exclude the mod region; X-T20 leases stock graphics memory only in
 * initialized REC/SETUP task context (see xt20-211/README.md).
 * Contents are undefined on reservation. Alignment is a power of
 * two (at least 4). Returns 0 when nothing fits. Any task on either core;
 * not for interrupt context. Release before the storage could be reused
 * by another build, at the latest when the session ends. X-T20 callers must
 * drain users and release before mode departure or graphics shutdown. */
void *x70_spare_memory_reserve(unsigned int bytes, unsigned int alignment);
/* CPU-owned storage on the calling core. Reserves whole data-cache lines (the
 * size rounded up and the start aligned to 32 bytes on EXR II, 64 on X-Processor 4),
 * retires stale aliases on acquisition and cleans/invalidates on release before
 * a later uncached/GPU owner can reuse them. Other cores require an explicit
 * cache ownership transfer. Use this pointer exclusively and release on the
 * owning core. Returns 0 on targets without qualified cache maintenance. */
void *x70_spare_memory_reserve_cached(unsigned int bytes, unsigned int alignment);
void x70_spare_memory_release(void *storage);
/* XP5 only: whether storage..storage+bytes is identity-mapped Normal non-cacheable memory,
 * the mapping every lease has. */
int FM_spare_memory_is_uncached(const void *storage, unsigned int bytes);

/* EXR II: uncached storage that stock lends for as long as the caller holds
 * it, from the graphics pool and then the stock heap (lib/memory/exr2/runtime).
 * It lies outside FujiMod's ranges and outside the build's memory plan, so
 * stock may have no room: a caller handles 0 by failing its feature visibly,
 * and asks again only after an event that can change the answer. Whole
 * 32-byte cache lines; alignment is a power of two. Task context only, never
 * with interrupts off. Return it with x70_spare_memory_return_stock. Bodies
 * without planned spare ranges yet (X-Processor Pro, 4 and 5) lend from the
 * source their x70_spare_memory_reserve uses. */
void *x70_spare_memory_borrow_stock(unsigned int bytes, unsigned int alignment);
void x70_spare_memory_return_stock(void *storage);

/* A planned buffer's storage, for FM_PLAN_RESERVE alone: on EXR II the first
 * free one of its places, whose addresses the build chose, so only a broken
 * declaration answers 0 (fm_memory_plan.h). Release it with
 * x70_spare_memory_release. A body the build places nothing for reserves it
 * from the source its x70_spare_memory_reserve uses. */
void *x70_spare_memory_reserve_planned(struct fm_memory_place *places, unsigned int count, unsigned int bytes,
                                       unsigned int alignment, unsigned int view);

/* The one way to borrow a planned buffer (fm_memory_plan.h): the view and
 * alignment are the declaration's, and nothing larger than it is lent. */
#define FM_PLAN_RESERVE(name, bytes)                                                       \
    (!FM_PLAN_FITS_(name, bytes) ? (void *)0 : FM_PLAN_RESERVE_ITEMS(name, bytes))

/* A buffer sized by the link (FM_MEMORY_PLAN_ITEMS): the plan holds its
 * linked size, which no constant here bounds. */
#define FM_PLAN_RESERVE_ITEMS(name, bytes)                                                 \
    x70_spare_memory_reserve_planned(FM_PLAN_PLACES_(name), (bytes),                       \
                                     fm_plan_##name##_alignment, fm_plan_##name##_view)

#endif
