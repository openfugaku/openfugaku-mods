/* The free-memory canary's checks (FM_Memory_guardFree). */
#ifndef FM_MEMORY_GUARD_H
#define FM_MEMORY_GUARD_H

/* Reads every guarded word now and logs the result; for a diagnostic
 * snapshot. Does nothing while the memory service guards nothing. */
void FM_MemoryGuard_check(void);

#endif
