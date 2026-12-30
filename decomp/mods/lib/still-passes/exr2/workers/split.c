/* A split sequential stage's two walks (fm_still_rows.h): walk 1, the rows
 * above the split, in a core-1 job of rows.c's worker.
 *
 * Core 1 makes each call of its walk in one interrupt-masked section that
 * ends with the call's rows clean in memory and counted, so a call it began
 * is finished within a call's time. It invalidates each plane row just before
 * the first call that can read it. CPU0 waits while core 1 counts rows; a job
 * core 1 never claimed is canceled and CPU0 runs walk 1 too, from `below`; one
 * that stops counting is abandoned and the still withheld.
 *
 * Whichever walk finishes first notes how far the other has got: CPU0 reads
 * core 1's row count, core 1 the rows CPU0 publishes after each call. Their
 * ratio is the cores' speeds on this shot, answered as core 1's share of the
 * rows (FM_StillSplitJob.share) for the provider's next split. */
#include <stdbool.h>
#include "x70mod.h"
#include "../../include/fm_still_plane_rows.h"
#include "fm_core_jobs.h"
#include "x70_core1_caches.h"
#include "fm_core1_hand_back.h"

#include "../include/fm_still_exr2.h"
#include "../../include/fm_still_rows.h"

extern struct FM_CoreJob x70_still_fused_core1;

#define SPLIT_PROGRESS_TICKS 10u
#define SHARE_UNSEEN 0xffffffffu

struct split_job {
    unsigned int nonce;
    const struct FM_StillSplitJob *job;
    unsigned char *base;
    unsigned int pitch, bytes;
};
static struct FM_StillSplitJob active_split;
X70_SHARED static volatile unsigned int split_rows, cpu0_rows, cpu0_rows_seen;
X70_SHARED static volatile int split_answer;

static unsigned int mask_interrupts(void)
{
    unsigned int cpsr;
    __asm__ volatile("mrs %0, cpsr\n\tcpsid if" : "=r"(cpsr) :: "memory");
    return cpsr;
}

static bool masked(void)
{
    unsigned int cpsr;
    __asm__ volatile("mrs %0, cpsr" : "=r"(cpsr) :: "memory");
    return (cpsr & 0xc0u) == 0xc0u;
}

static void restore_interrupts(unsigned int cpsr)
{
    __asm__ volatile("msr cpsr_c, %0" :: "r"(cpsr) : "memory");
}

static unsigned int core1_split(unsigned int payload, unsigned char length)
{
    const struct split_job *request = (const struct split_job *)payload;
    const struct FM_StillSplitJob *job;
    unsigned int done = 0, ready = 0, i;
    int answer = 0;
    if (length != sizeof(*request) || !FM_CoreJobs_claim(&x70_still_fused_core1, request->nonce))
        return 0;
    /* The job, the walks, their scratch and `below`: this core's copies are from an earlier shot. */
    FM_Core1Caches_drop();
    job = request->job;
    while (!answer) {
        unsigned int reach = done + 2u * job->margin < job->split ? done + 2u * job->margin : job->split;
        unsigned int first = done, cpsr;
        for (; ready < reach; ++ready)
            FM_Caches_transferEnclosing(request->base + ready * request->pitch, request->bytes, FM_CACHES_INVALIDATE,
                                        FM_CACHES_NONE);   /* stock plane rows */
        cpsr = mask_interrupts();
        if (!masked() || !FM_CoreJobs_stillLive(&x70_still_fused_core1, request->nonce)) {
            restore_interrupts(cpsr);
            answer = -1;
            break;
        }
        answer = job->step(job->context, 1, &done);
        if (done > first)
            FM_Caches_transferEnclosing(request->base + first * request->pitch,
                                        (done - 1 - first) * request->pitch + request->bytes, FM_CACHES_CLEAN,
                                        FM_CACHES_NONE);
        split_rows = done;
        __asm__ volatile("dsb" ::: "memory");
        restore_interrupts(cpsr);
    }
    if (answer > 0)
        cpu0_rows_seen = cpu0_rows;
    split_answer = answer;
    for (i = 0; i < 2; ++i)
        FM_Caches_transfer(job->owned[i].storage, job->owned[i].bytes, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
    FM_Core1Caches_finish(&x70_still_fused_core1, request->nonce);
    return 0;
}
FM_CORE1_DISPATCH(core1_split);  /* the split job's step: picture.c step */

/* 1 core 1 finished walk 1, 0 it never ran it, -1 abandoned. */
static int join_split(unsigned int nonce)
{
    for (;;) {
        unsigned int rows = split_rows;
        if (FM_CoreJobs_wait(&x70_still_fused_core1, nonce, SPLIT_PROGRESS_TICKS))
            return 1;
        if (x70_still_fused_core1.started != nonce || split_rows == rows)
            return FM_CoreJobs_joinWithin(&x70_still_fused_core1, nonce, 0);
    }
}

/* Walk 0 publishes its rows past the split after each call, for core 1 to note when it finishes. */
static int walk(const struct FM_StillSplitJob *job, unsigned int index)
{
    unsigned int done = 0;
    int answer;
    while (!(answer = job->step(job->context, index, &done)))
        if (!index)
            cpu0_rows = done - job->split;
    return answer;
}

/* Core 1's share of the rows, 256ths, at the speeds both walks just ran: the rows one walk had written when
 * the other finished, against the other's whole walk. core1_seen: core 1's rows when CPU0 finished. */
static unsigned int measured_share(const struct FM_StillSplitJob *job, unsigned int core1_seen)
{
    unsigned int cpu0_all = job->height - job->split, cpu0_seen = cpu0_rows_seen, share;
    if (core1_seen < job->split)
        share = 256u * core1_seen / (core1_seen + cpu0_all);
    else if (cpu0_seen != SHARE_UNSEEN)
        share = 256u * job->split / (job->split + cpu0_seen);
    else
        return 0;
    return share ? share : 1u;
}

unsigned int FM_StillRunSplitStage(unsigned char *base, unsigned int pitch, unsigned int row_bytes,
                                   struct FM_StillSplitJob *job, unsigned int *core1_rows)
{
    unsigned int nonce = 0, status, core1_seen;
    struct split_job request = {0, &active_split, base, pitch, row_bytes};
    int answer = 0, cpu0;
    /* Publish the job, its state and `below`, and drop CPU0's lines of the plane rows core 1 may write. */
    active_split = *job;
    split_rows = 0;
    cpu0_rows = 0;
    cpu0_rows_seen = SHARE_UNSEEN;
    split_answer = 0;
    job->share = 0;
    FM_Core1Caches_drop();
    FM_StillPlaneRows_transfer(base, job->height, pitch, FM_CACHES_CLEAN_INVALIDATE);
    if (!FM_StillExr2RowsBusy())
        nonce = FM_CoreJobs_submit(&x70_still_fused_core1, core1_split, &request, sizeof request);
    cpu0 = walk(job, 0);
    core1_seen = split_rows;
    if (nonce)
        answer = join_split(nonce);
    *core1_rows = split_rows;
    if (answer > 0 && split_answer > 0) {
        status = 0;
        job->share = cpu0 > 0 ? measured_share(job, core1_seen) : 0;
    } else if (answer < 0 || split_rows) {
        /* Abandoned, or stopped after writing rows: their originals are gone. */
        return 3;
    } else {
        status = nonce ? 2 : 1;
        if (cpu0 > 0)
            cpu0 = walk(job, 1);
    }
    /* CPU0 read rows above the split that core 1 has since written. */
    FM_StillPlaneRows_transfer(base, job->height, pitch, FM_CACHES_CLEAN_INVALIDATE);
    return cpu0 < 0 ? 3 : status;
}
