/* Every camera without a DSP provider: no body here has the located facts a
 * provider needs, so DSP jobs are unavailable and a job touches nothing. A
 * feature keeps its path without the DSP and builds from one source. */
#include "fm_event.h"
#include "fm_memory.h"
#include "../include/target/fm_dsp_jobs_provider.h"

struct FM_DspJobsProviderLimits FM_DspJobs_providerLimits(void)
{
    return (struct FM_DspJobsProviderLimits){0};
}

int FM_DspJobs_providerMayBlock(void)
{
    return 0;
}

int FM_DspJobs_providerRuns(const struct FM_DspProgram *program)
{
    (void)program;
    return 0;
}

int FM_DspJobs_providerAddress(const struct FM_DspJobsRegion *region, uint64_t physical, uint64_t *address)
{
    (void)region;
    (void)physical;
    (void)address;
    return 0;
}

enum FM_DspJobsStatus FM_DspJobs_providerRun(const struct FM_DspJobsProviderJob *job, struct FM_DspJobsReport *report)
{
    (void)job;
    report->detail = FM_DspJobsReason_NO_DSP;
    return FM_DspJobsStatus_UNAVAILABLE;
}
