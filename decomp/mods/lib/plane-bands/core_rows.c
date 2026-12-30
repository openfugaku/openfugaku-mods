#include "x70mod.h"
#include "fm_core_rows.h"
#include "x70_core1_caches.h"
#include "fm_core1_hand_back.h"
#include "fm_core_jobs.h"
#include "fm_caches.h"
#include <string.h>

#define TICK_MS 10u
#define JOIN_TICKS 100u  /* after the caller's rows, and between core 1's steps */
#define LEAVE_TICKS 200u

X70_SHARED struct FM_CoreJob FM_CoreRows_core1; /* for tests too */
X70_SHARED struct FM_CoreRowsReached FM_CoreRows_reached;
static struct { void *shared; const void *picture; unsigned int shared_bytes, picture_bytes; } memory;
static struct FM_CoreRowsCounts counts;

struct rows_job {
    unsigned int nonce;
    FM_RowWork work;
    void *shared;
    const void *picture;
    unsigned int shared_bytes, picture_bytes, rows;
    unsigned int job[FM_ROW_JOB_BYTES / 4u];
};

struct core1_lane {
    struct FM_RowLane lane; /* first */
    const struct rows_job *job;
    int canceled;
};

static int still_live(const struct FM_RowLane *lane)
{
    struct core1_lane *l = (struct core1_lane *)lane;
    ++FM_CoreRows_reached.steps;
    if (!l->canceled && !FM_CoreJobs_stillLive(&FM_CoreRows_core1, l->job->nonce))
        l->canceled = 1;
    return !l->canceled;
}
FM_CORE1_CODE(still_live);  /* core 1's FM_RowLane_live */

/* Core 1. Before the job it drops what it still holds of the memory, and after it everything again, so that no line of it
 * is written back later. */
static void help(const struct rows_job *job)
{
    struct core1_lane l = {{1u, still_live}, job, 0};
    if (!FM_CoreJobs_claim(&FM_CoreRows_core1, job->nonce))
        return;
    FM_CoreRows_reached = (struct FM_CoreRowsReached){job->nonce, job->work, 0};
    FM_Core1Caches_drop();
    FM_Caches_transfer(job->shared, job->shared_bytes, FM_CACHES_INVALIDATE, FM_CACHES_NONE);
    FM_Caches_transfer(job->picture, job->picture_bytes, FM_CACHES_INVALIDATE, FM_CACHES_NONE);
    job->work(job->job, 0, job->rows, &l.lane);
    if (l.canceled)
        FM_Caches_transfer(job->shared, job->shared_bytes, FM_CACHES_INVALIDATE, FM_CACHES_NONE);
    else {
        FM_Caches_transfer(job->shared, job->shared_bytes, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
        FM_Caches_transfer(job->picture, job->picture_bytes, FM_CACHES_INVALIDATE, FM_CACHES_NONE);
        FM_Core1Caches_finish(&FM_CoreRows_core1, job->nonce);
    }
}

unsigned int FM_CoreRows_job(unsigned int payload, unsigned char length)
{
    if (length == sizeof(struct rows_job))
        help((const struct rows_job *)payload);
    return 0;
}
FM_CORE1_DISPATCH(FM_CoreRows_job);  /* the FM_ROW_WORK given to FM_CoreRows_on/ahead */

/* Until core 1 has left the last job: just after it finished, or at its next step after a cancel. */
static void wait_for_slot(unsigned int ticks)
{
    unsigned int start = FM_CoreJobs_ticks();
    while (FM_CoreRows_core1.outstanding && FM_CoreJobs_ticks() - start < ticks) {}
}

/* The rows core 1 has, from give() until take_back(); its nonce is 0 when it has none. */
static struct rows_job given;

static void give(FM_RowWork work, const void *job, unsigned int bytes, unsigned int rows)
{
    given = (struct rows_job){0, work, memory.shared, memory.picture, memory.shared_bytes, memory.picture_bytes, rows, {0}};
    memcpy(given.job, job, bytes);
    if (rows) {
        FM_Caches_transfer(given.shared, given.shared_bytes, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
        wait_for_slot(FM_CORE1_SETTLE_TICKS);
        given.nonce = FM_CoreJobs_submit(&FM_CoreRows_core1, FM_CoreRows_job, &given, sizeof given);
    }
    if (!given.nonce)
        ++counts.alone;
}

/* Core 1 can take seconds longer than the caller for its rows: wait while it still steps
 * through them, and give up after JOIN_TICKS with no step. */
static int join(unsigned int nonce)
{
    unsigned int steps;
    do
        steps = FM_CoreRows_reached.steps;
    while (!FM_CoreJobs_wait(&FM_CoreRows_core1, nonce, JOIN_TICKS) && FM_CoreRows_reached.nonce == nonce &&
           FM_CoreRows_reached.steps != steps);
    return FM_CoreJobs_joinWithin(&FM_CoreRows_core1, nonce, 0u);
}

static int take_back(void)
{
    struct FM_RowLane lane = {0, 0};
    unsigned int nonce = given.nonce, start = FM_CoreJobs_ticks();
    int joined = join(nonce);
    given.nonce = 0;
    counts.waited += (FM_CoreJobs_ticks() - start) * TICK_MS;
    if (joined != 1 && FM_CoreRows_core1.started == nonce) { /* some of its rows are done, and doing them twice is wrong */
        wait_for_slot(LEAVE_TICKS);
        return 0;
    }
    FM_Caches_transfer(given.shared, given.shared_bytes, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
    if (joined)
        ++counts.helped;
    else {
        ++counts.alone;
        given.work(given.job, 0, given.rows, &lane);
    }
    return 1;
}

static int run(const struct FM_RowCrew *crew, FM_RowWork work, const void *job, unsigned int bytes, unsigned int rows)
{
    struct FM_RowLane lane = {0, 0};
    (void)crew;
    if (bytes > sizeof given.job)
        return 0;
    give(work, job, bytes, rows / 2u);
    work(job, given.nonce ? rows / 2u : 0, rows, &lane);
    return !given.nonce || take_back();
}

static int run_ahead(const struct FM_RowCrew *crew, FM_RowWork work, const void *job, unsigned int bytes, unsigned int rows)
{
    struct FM_RowLane lane = {0, 0};
    (void)crew;
    if (bytes > sizeof given.job)
        return 0;
    give(work, job, bytes, rows);
    if (!given.nonce)
        work(job, 0, rows, &lane);
    return 1;
}

int FM_CoreRows_finish(void)
{
    return !given.nonce || take_back();
}

static const struct FM_RowCrew *crew_on(const struct FM_RowCrew *crew, void *shared, unsigned int shared_bytes, const void *picture,
                                        unsigned int picture_bytes)
{
    memory.shared = shared;
    memory.shared_bytes = shared_bytes;
    memory.picture = picture;
    memory.picture_bytes = picture_bytes;
    return crew;
}

const struct FM_RowCrew *FM_CoreRows_on(void *shared, unsigned int shared_bytes, const void *picture, unsigned int picture_bytes)
{
    static const struct FM_RowCrew crew = {run};
    return crew_on(&crew, shared, shared_bytes, picture, picture_bytes);
}

const struct FM_RowCrew *FM_CoreRows_ahead(void *shared, unsigned int shared_bytes, const void *picture, unsigned int picture_bytes)
{
    static const struct FM_RowCrew crew = {run_ahead};
    return crew_on(&crew, shared, shared_bytes, picture, picture_bytes);
}

struct FM_CoreRowsCounts FM_CoreRows_takeCounts(void)
{
    struct FM_CoreRowsCounts taken = counts;
    counts = (struct FM_CoreRowsCounts){0, 0, 0};
    return taken;
}
