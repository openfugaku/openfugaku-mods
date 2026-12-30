#ifndef FM_XPP_GRAPHICS_LEASE_H
#define FM_XPP_GRAPHICS_LEASE_H

/* Return the epoch sampled by the allocator with the successful lease.
 * Reading the epoch separately can misidentify the pool across a reset. */
void *FM_XppGraphics_reserveLease(unsigned int bytes, unsigned int alignment,
                                  unsigned int converting_raw, unsigned int *lease_epoch);

/* Zero when the guards admitted this owned lease and stock's void release
 * returned. The original pool must still be live; equal base/size words do
 * not prove it survived a reset. Refusal retains ownership: keep the handle
 * and never reuse it or retry after an unqualified pool lifetime change. */
int FM_XppGraphics_releaseLease(void *storage);

/* Leave a free extent of at least headroom bytes at the instant of admission.
 * Later stock allocations may use that extent. */
void *FM_XppGraphics_reserveWithHeadroom(unsigned int bytes, unsigned int alignment,
                                         unsigned int headroom);

/* Leave at least spare bytes free at the instant of admission, counted over
 * all free extents of 16 KiB or more: room for many small allocations that
 * need not be contiguous. Later stock allocations may use it. */
void *FM_XppGraphics_reserveWithSpare(unsigned int bytes, unsigned int alignment,
                                      unsigned int spare);

/* Release the scanout lease after the display acknowledges stock's first
 * PLAY buffer. The caller holds the lease until that boundary. */
int FM_XppGraphics_releaseScanout(void *storage, unsigned int epoch);

/* Storage of a Focal page that may also be open in PLAY (a page that owns the
 * playback screen): the same guards as the general reserve and release, and
 * PLAY admitted as well. The general calls refuse PLAY because stock's own
 * playback screens draw from this pool; a caller of these keeps stock parked
 * on its single-frame screen while it holds a lease there. */
void *FM_XppGraphics_reservePage(unsigned int bytes, unsigned int alignment);
void *FM_XppGraphics_reservePageHigh(unsigned int bytes, unsigned int alignment);
int FM_XppGraphics_releasePage(void *storage);

/* Stock's graphics pool reset count as the mod observed it. A replacement pool
 * can reuse a retired lease's addresses, so a consumer records the epoch with
 * each lease and, when it differs at release, forgets the handle without
 * releasing it (the memory belongs to the retired pool). The owner of the
 * graphics_pool_reset observer (xpp-gl) calls FM_XppGraphics_poolWasReset on
 * every reset. */
unsigned int FM_XppGraphics_poolEpoch(void);
void FM_XppGraphics_poolWasReset(void);

/* A task on another core brackets each short write into leased pool memory.
 * writeBegin returns 0 once the pool of that epoch was reset: do not write
 * and do not call writeEnd. FM_XppGraphics_poolWasReset returns to stock's
 * reset only after every open bracket has closed, so stock never reuses the
 * memory under a running write. The wait is bounded; a writer that was
 * preempted inside its bracket for longer is counted in
 * FM_XppGraphics_resetOverruns. Keep a bracket to one bounded copy. */
extern unsigned int FM_XppGraphics_writers, FM_XppGraphics_resetOverruns;
/* Writer and reset each publish their own word, then read the other's, with
 * a full barrier between: at least one of them sees the other. */
static inline int FM_XppGraphics_writeBegin(unsigned int epoch)
{
    __atomic_fetch_add(&FM_XppGraphics_writers, 1u, __ATOMIC_SEQ_CST);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    if (FM_XppGraphics_poolEpoch() == epoch) return 1;
    __atomic_fetch_sub(&FM_XppGraphics_writers, 1u, __ATOMIC_SEQ_CST);
    return 0;
}
static inline void FM_XppGraphics_writeEnd(void)
{
    __atomic_fetch_sub(&FM_XppGraphics_writers, 1u, __ATOMIC_SEQ_CST);
}

#endif
