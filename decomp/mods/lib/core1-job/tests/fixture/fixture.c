/* lib/core1-job harness entry points: a job that claims, writes its private
 * output and finishes; submission through the library and through stock. */
#include "x70mod.h"
#include "fm_core_jobs.h"

void cpu_submit_async(unsigned int core, unsigned int value1, unsigned int value2,
                      const void *source, unsigned char length);

#define ENTRY __attribute__((section(".text.x70mod_runtime")))   /* kept: called by the harness */

X70_SHARED struct FM_CoreJob fixture_core1;
X70_SHARED volatile unsigned int fixture_output;

ENTRY unsigned int fixture_job(unsigned int payload, unsigned char length)
{
    const unsigned int *words = (const unsigned int *)payload;
    if (length != 8 || !FM_CoreJobs_claim(&fixture_core1, words[0]))
        return 0;
    fixture_output = words[1];
    FM_CoreJobs_finish(&fixture_core1, words[0]);
    return 0;
}

ENTRY unsigned int fixture_submit(unsigned int value)
{
    unsigned int payload[2] = {0, value};
    return FM_CoreJobs_submit(&fixture_core1, fixture_job, payload, sizeof payload);
}

ENTRY int fixture_still_live(unsigned int nonce)
{
    return FM_CoreJobs_stillLive(&fixture_core1, nonce);
}

ENTRY int fixture_join(unsigned int nonce)
{
    return FM_CoreJobs_join(&fixture_core1, nonce);
}

ENTRY void fixture_stock_submit(unsigned int nonce, unsigned int value)
{
    unsigned int payload[2] = {nonce, value};
    cpu_submit_async(1, 6, (unsigned int)fixture_job, payload, sizeof payload);
}

ENTRY void fixture_cancel_quarantine(unsigned int nonce)
{
    FM_CoreJobs_cancelQuarantine(&fixture_core1, nonce);
}

ENTRY int fixture_join_within(unsigned int nonce, unsigned int ticks)
{
    return FM_CoreJobs_joinWithin(&fixture_core1, nonce, ticks);
}

/* A job that runs to completion in `steps` steps, counting each. */
ENTRY unsigned int fixture_steps_job(unsigned int payload, unsigned char length)
{
    const unsigned int *words = (const unsigned int *)payload;
    unsigned int step;
    if (length != 8 || !FM_CoreJobs_claim(&fixture_core1, words[0]))
        return 0;
    for (step = 0; step < words[1]; ++step)
        FM_CoreJobs_step(&fixture_core1, words[0]);
    fixture_output = words[1];
    FM_CoreJobs_finish(&fixture_core1, words[0]);
    return 0;
}

/* Core 1 claims the job: 1 when it is still live. */
ENTRY int fixture_claim(unsigned int nonce)
{
    return FM_CoreJobs_claim(&fixture_core1, nonce);
}

ENTRY int fixture_join_moving(unsigned int nonce, unsigned int ticks)
{
    return FM_CoreJobs_joinMoving(&fixture_core1, nonce, ticks);
}

ENTRY int fixture_quarantined(void)
{
    return FM_CoreJobs_quarantined(&fixture_core1);
}

ENTRY int fixture_wedged(unsigned int ticks)
{
    return FM_CoreJobs_wedged(&fixture_core1, ticks);
}
