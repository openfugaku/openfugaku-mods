#ifndef FM_CORE_JOB_STATE_H
#define FM_CORE_JOB_STATE_H

struct FM_CoreJob {
    /* Shared with core 1: place the state in X70_SHARED (uncached) storage. */
    volatile unsigned int live, started, done, canceled, stalled;
    volatile unsigned int outstanding;  /* nonce whose worker slot is not yet freed, or 0 */
    unsigned int nonce;         /* CPU0's last nonce */
    /* CPU0's record of the last abandoned job (0: none in quarantine), the
     * tick it was abandoned at, and counts for logs and tests. */
    unsigned int abandoned, abandoned_at, abandons, releases;
    /* Core 1's step count in a job that runs to completion
     * (FM_CoreJobs_step), read by FM_CoreJobs_joinMoving. */
    volatile unsigned int progress;
};

/* The provider serializes slot selection, supplies publication barriers and
 * releases the stock slot before clearing outstanding. Zero cancels a job. */
static inline int FM_JobState_canSubmit(const struct FM_CoreJob *job, unsigned int bytes,
                                        unsigned int capacity)
{
    return !job->outstanding && bytes <= capacity && bytes >= sizeof(unsigned int);
}

static inline void FM_JobState_submit(struct FM_CoreJob *job, struct FM_CoreJob *volatile *owner,
                                     unsigned int *payload)
{
    if (!++job->nonce)
        ++job->nonce;
    *payload = job->nonce;
    *owner = job;
    job->outstanding = job->nonce;
    job->live = job->nonce;
}

static inline struct FM_CoreJob *FM_JobState_detach(struct FM_CoreJob *volatile *owner)
{
    struct FM_CoreJob *job = *owner;
    *owner = 0;
    return job;
}

static inline void FM_JobState_claim(struct FM_CoreJob *job, unsigned int nonce)
{
    job->started = nonce;
}

static inline int FM_JobState_stillLive(struct FM_CoreJob *job, unsigned int nonce)
{
    if (job->live == nonce)
        return 1;
    job->canceled = nonce;
    return 0;
}

static inline void FM_JobState_finish(struct FM_CoreJob *job, unsigned int nonce)
{
    job->done = nonce;
}

static inline int FM_JobState_needsQuarantine(const struct FM_CoreJob *job, unsigned int nonce)
{
    return job->done != nonce && job->started == nonce && !job->stalled;
}

static inline void FM_JobState_abandon(struct FM_CoreJob *job, unsigned int nonce,
                                       unsigned int (*ticks)(void))
{
    job->abandoned = nonce;
    job->abandoned_at = ticks();
    ++job->abandons;
}

#endif
