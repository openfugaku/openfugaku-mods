#ifndef FM_CODE_CACHE_H
#define FM_CODE_CACHE_H

/* Producer: owned Normal cacheable memory, no concurrent writers/executors.
 * Clean code/data to PoC and synchronize local execution before publishing a
 * pointer with release ordering. External writes must already be complete and
 * CPU data-cache ownership reacquired (this is not a DMA completion primitive). */
void FM_Caches_syncCode(__UINTPTR_TYPE__ start, __UINTPTR_TYPE__ bytes);
/* EL1 receiver: call from resident code after an acquire of the publication.
 * Invalidate instructions across its inner-shareable domain and synchronize
 * this core. Task migration must stay within that domain and involve a context
 * synchronization event. Shared data still requires coherent Normal mappings;
 * atomics and this helper cannot repair noncoherent data or alias mappings. */
void FM_Caches_acquireCode(void);

#endif
