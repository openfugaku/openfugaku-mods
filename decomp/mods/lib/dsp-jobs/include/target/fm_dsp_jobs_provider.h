#ifndef FM_DSP_JOBS_PROVIDER_H
#define FM_DSP_JOBS_PROVIDER_H

#include <stdbool.h>
#include <stdint.h>

#include "../fm_dsp_jobs.h"

/* What the provider offers on this body, the same for the whole power-on
 * session. Any context; no register access. */
struct FM_DspJobsProviderLimits {
    bool available;                     /* the provider runs jobs on this body */
    bool dsp_writes_memory;             /* the DSP's transfers may write memory regions */
    bool cleans_caches_at_start;        /* the start cleans and invalidates every data cache,
                                           as stock's own submit does, so the shared code
                                           makes no region pass before it */
    uint32_t longest_deadline_ms;
    uint32_t region_alignment;          /* a power of two, at least the data-cache line */
};
struct FM_DspJobsProviderLimits FM_DspJobs_providerLimits(void);

/* 1 when the caller may block until a job ends: it runs in a task the
 * provider's completion can wake. No register access. */
int FM_DspJobs_providerMayBlock(void);

/* 1 when the provider runs program's image format. */
int FM_DspJobs_providerRuns(const struct FM_DspProgram *program);

/* The address the DSP uses for a region whose mapping the shared code
 * accepted: one physically contiguous run of Normal memory from physical,
 * where the region's first byte goes. 0 when the provider cannot give the
 * DSP this mapping. Touches nothing. */
int FM_DspJobs_providerAddress(const struct FM_DspJobsRegion *region, uint64_t physical, uint64_t *address);

/* A job the shared code checked, with the DSP address of each region. */
struct FM_DspJobsProviderJob {
    const struct FM_DspJob *job;
    const uint64_t *addresses;
};

/* Runs a checked job to its end, or to its deadline, and fills report's
 * detail, elapsed_ms and outputs_read. It returns OK, UNAVAILABLE, BUSY,
 * START_FAILED, ENDED_WITH_ERROR, TIMEOUT or LOST, and then:
 *
 * - has kept its own latch: once a job of this session timed out or could
 *   not be put back, it answers UNAVAILABLE (LOST) touching nothing, even to
 *   a caller that started before the shared code knew;
 * - has made only RAM reads when it answers UNAVAILABLE, and only one poll
 *   of the stock DSP lock when it answers BUSY;
 * - has read no output after TIMEOUT;
 * - has put back what it borrowed from stock and settled the stock lock;
 * - leaves no completion behind: the completion is disarmed and the calling
 *   task's completion signal is clear on every return, including a
 *   completion that arrives after the deadline. The calling task may be a
 *   stock task whose next wait takes any bit of a mask that includes the
 *   signal: a signal left set would end that wait early. */
enum FM_DspJobsStatus FM_DspJobs_providerRun(const struct FM_DspJobsProviderJob *job, struct FM_DspJobsReport *report);

#endif
