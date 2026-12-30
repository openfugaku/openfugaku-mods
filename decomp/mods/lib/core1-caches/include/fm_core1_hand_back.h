/* Core 1's hand-back at a claimed job's end (decomp/mods/CROSS_CORE.md, the handoff table). */
#ifndef FM_CORE1_HAND_BACK_H
#define FM_CORE1_HAND_BACK_H
#include "fm_core_jobs.h"
#include "x70_core1_caches.h"

/* Core 1, a job that claimed with FM_Core1Caches_drop: write back and retire every line the job may have
 * dirtied in FujiMod's cached memory and the registered ranges, then publish done. After done, CPU0 may
 * release, return or reuse that memory, and no core-1 line may land in it later. The build refuses a claimed
 * job whose FM_CoreJobs_finish this does not precede (decomp/tools/mod_core1_code.py). Inline, so the check
 * reads the drop beside the finish. */
static inline void FM_Core1Caches_finish(struct FM_CoreJob *core1, unsigned int nonce)
{
    FM_Core1Caches_drop();
    FM_CoreJobs_finish(core1, nonce);
}
#endif
