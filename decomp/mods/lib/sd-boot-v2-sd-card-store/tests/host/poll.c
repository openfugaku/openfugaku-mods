/* Exercise the real synchronous wait with explicitly deferred completions. */
#include <assert.h>
#include <stdlib.h>
#include "../../job_status.h"

static struct FM_CardioJob job;
static const FM_TaskId task = 1;
static int polls, sleeps, abandoned, stopping, complete_after, failure;
int FM_Cardio_busy(void) {
    ++polls;
    if (polls == complete_after) {
        job.state = failure ? FM_CARDIO_FAILED : FM_CARDIO_DONE;
        job.status = 7;
    }
    return job.state == FM_CARDIO_BUSY;
}
int x70_lifetime_stopping(void) { return stopping; }
bool FM_Tasks_park(FM_TaskId parked, uint32_t milliseconds)
{
    assert(parked == task && milliseconds == 1);
    ++sleeps;
    return true;
}
void FM_Cardio_abandon(struct FM_CardioJob *abandoned_job)
{
    assert(abandoned_job == &job);
    abandoned_job->state = FM_CARDIO_FAILED;
    ++abandoned;
}
int main(int argc, char **argv) {
    int scenario = argc > 1 ? atoi(argv[1]) : 0;
    job.state = FM_CARDIO_BUSY;
    complete_after = scenario < 2 ? 3 : 0;
    failure = scenario == 1;
    stopping = scenario == 3;
    assert(job_status(&job, task) == (scenario == 0 ? 7 : -1));
    if (scenario < 2) assert(polls == 3 && sleeps == 2 && !abandoned);
    if (scenario == 2) assert(polls == 20001 && sleeps == 20000 && abandoned == 1);
    if (scenario == 3) assert(polls == 1 && !sleeps && abandoned == 1);
    return 0;
}
