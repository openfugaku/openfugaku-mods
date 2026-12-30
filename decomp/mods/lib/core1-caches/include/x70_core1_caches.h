#ifndef X70_CORE1_CACHES_H
#define X70_CORE1_CACHES_H

/* Core 1, when it claims a job: retire this core's copies of everything
 * FujiMod keeps in cached memory, by line (clean+invalidate: its own dirty
 * lines of an earlier job reach memory), so the job reads what CPU0 wrote
 * since (tables, settings, arena slices, leases). The ranges: the mod region
 * from the end of .rodata to the end of .bss, the spill BSS of an image
 * build, and every range registered below.
 *
 * It replaces the whole-L1 walk these jobs used to run, which also wrote
 * back stock's dirty core-1 lines (lib/caches README "Whole-cache
 * walks"). Nothing here touches memory FujiMod does not own. The shot plane
 * is not FujiMod's: each job invalidates the rows it reads, band by band,
 * just before reading them. A core-1 job reads no other memory CPU0 writes
 * (the heap, a CPU0 stack, graphics-pool blocks nobody registered). */
void FM_Core1Caches_drop(void);

/* Owners of cached storage outside the mod region (lib/spare-memory's
 * cached leases, lib/effect-arena's arena) register it for as long as they
 * hold it: from the claim, before anyone writes it, to the release. Any core,
 * any task, not interrupt context. Register returns 0 when the table is
 * full: the owner then refuses the storage. */
#define X70_CORE1_CACHES_RANGES 24u
int x70_core1_caches_register(const void *storage, unsigned int bytes);
void x70_core1_caches_unregister(const void *storage);

#endif
