/* The provider every camera without a DSP provider selects: DSP jobs are
 * unavailable, whatever the job, and nothing is asked of memory, memory-map
 * or caches. */
#include <assert.h>
#include <stdio.h>

#include "fm_dsp_jobs.h"
#include "support.h"

static unsigned int changes;

static void changed(void)
{
    ++changes;
}
FM_ON(FM_DspJobsChanged, changed);

int main(void)
{
    struct FM_DspJobsRegion region = {.storage = Test_at(TEST_UNMAPPED), .bytes = 4,
                                      .access = FM_DspJobsAccess_DSP_WRITES};
    struct FM_DspJob job = {.regions = &region, .region_count = 1, .deadline_ms = 1};
    struct FM_DspJobsReport report;
    struct FM_DspJobsState state = FM_DspJobs_state();

    assert(!state.available && !state.lost && !state.dsp_writes_memory && !state.revision);
    assert(!state.longest_deadline_ms && state.region_alignment == 1);
    assert(FM_DspJobs_run(0, &report) == FM_DspJobsStatus_UNAVAILABLE);
    assert(report.detail == FM_DspJobsReason_NO_DSP && report.index == -1);
    assert(FM_DspJobs_run(&job, &report) == FM_DspJobsStatus_UNAVAILABLE);
    assert(report.detail == FM_DspJobsReason_NO_DSP && !test_cache_count);
    assert(!changes && !FM_DspJobs_state().lost);
    puts("OK: dsp-jobs on a camera without a DSP provider");
    return 0;
}
