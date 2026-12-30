#ifndef FM_SD_CARD_STORE_JOB_STATUS_H
#define FM_SD_CARD_STORE_JOB_STATUS_H

#include "fm_cardio.h"
#include "fm_tasks.h"
#include "x70_lifetime.h"

static void pause_job(FM_TaskId task)
{
    (void)FM_Tasks_park(task, 1);
}

static int job_status(struct FM_CardioJob *job, FM_TaskId task)
{
    unsigned int attempts = 0;
    while (job->state == FM_CARDIO_BUSY) {
        /* Complete the callback chain on this caller task before sleeping. */
        (void)FM_Cardio_busy();
        if (job->state != FM_CARDIO_BUSY) break;
        if (x70_lifetime_stopping() || ++attempts > 20000u) {
            FM_Cardio_abandon(job);
            return -1;
        }
        pause_job(task);
    }
    if (job->state != FM_CARDIO_DONE) return -1;
    return job->status;
}

#endif
