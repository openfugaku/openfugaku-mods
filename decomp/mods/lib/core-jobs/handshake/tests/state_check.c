#include "fm_core_job_state.h"
#include <assert.h>

static struct FM_CoreJob job = {.nonce = ~0u};

static unsigned int ticks(void)
{
    assert(job.abandoned == job.nonce && job.abandons == 0 && !job.stalled);
    return 42;
}

int main(void)
{
    struct FM_CoreJob *volatile owner = 0;
    unsigned int payload = 0;
    assert(!FM_JobState_canSubmit(&job, 3, 8));
    assert(!FM_JobState_canSubmit(&job, 9, 8));
    assert(FM_JobState_canSubmit(&job, 4, 8));
    FM_JobState_submit(&job, &owner, &payload);
    assert(payload == 1 && job.live == 1 && owner == &job);
    assert(!FM_JobState_canSubmit(&job, 4, 8));
    job.live = 0;
    assert(!FM_JobState_needsQuarantine(&job, payload));
    FM_JobState_claim(&job, payload);
    assert(!FM_JobState_stillLive(&job, payload) && job.canceled == payload);
    assert(FM_JobState_detach(&owner) == &job && !owner && job.outstanding);
    job.outstanding = 0;
    FM_JobState_submit(&job, &owner, &payload);
    FM_JobState_claim(&job, payload);
    assert(FM_JobState_stillLive(&job, payload));
    job.live = 0;
    assert(FM_JobState_needsQuarantine(&job, payload));
    FM_JobState_abandon(&job, payload, ticks);
    job.stalled = 1;
    FM_JobState_finish(&job, payload);
    assert(job.done == payload && job.abandoned == payload && job.abandoned_at == 42);
    assert(!FM_JobState_needsQuarantine(&job, payload));
    assert(!FM_JobState_canSubmit(&job, 4, 8));
}
