/* A job that runs past its deadline and completes afterwards, on a provider
 * whose hang path keeps the stock lock: TIMEOUT at the deadline, its late
 * completion cleared, its block withheld, one event with the lock kept. */
#include <assert.h>
#include <stdio.h>

#include "fm_dsp_jobs.h"
#include "fm_dsp_jobs_host.h"
#include "programs.h"
#include "support.h"
#include "target/fm_dsp_jobs_provider.h"

static unsigned int changes;
static struct FM_DspJobsHostTrace at_change;

static void changed(void)
{
    ++changes;
    at_change = FM_DspJobsHost_trace();
}
FM_ON(FM_DspJobsChanged, changed);

int main(void)
{
    struct FM_DspJobsHostBody body = {
        .available = true,
        .dsp_writes_memory = true,
        .cleans_caches_at_start = true,
        .may_block = true,
        .longest_deadline_ms = 1000,
        .region_alignment = 64,
        .physical = test_physical,
        .physical_base = TEST_PHYSICAL_BASE,
        .physical_bytes = TEST_PHYSICAL_BYTES,
    };
    struct FM_MemoryBlock block;
    struct FM_DspJobsRegion region;
    uint32_t output_word = 7;
    struct FM_DspJobsOutput output = {&output_word, sizeof output_word};
    struct FM_DspJob job = {
        .program = FM_DSP_PROGRAM(slow),
        .outputs = &output,
        .output_count = 1,
        .regions = &region,
        .region_count = 1,
        .deadline_ms = 10,
    };
    struct FM_DspJobsProviderJob direct = {&job, 0};
    struct FM_DspJobsReport report;
    struct FM_DspJobsHostTrace trace;

    Test_powerOn();
    FM_DspJobsHost_powerOn(&body);
    TestMemory_lendFrom(TEST_CACHED);
    block = FM_Memory_reserveSession(TEST_STREAM_BYTES, 64, FM_MEMORY_DEVICE);
    region = (struct FM_DspJobsRegion){block.address, TEST_STREAM_BYTES, FM_DspJobsAccess_DSP_READS_WRITES, block};

    FM_DspJobsHost_setFaults(&(struct FM_DspJobsHostFaults){.keeps_lock_after_hang = true});
    assert(FM_DspJobs_run(&job, &report) == FM_DspJobsStatus_TIMEOUT);
    assert(report.elapsed_ms == 10 && !report.outputs_read && output_word == 7 && report.regions_withheld == 1);
    assert(!FM_Memory_holds(block, block.address, block.bytes));
    assert(!test_cache_count);

    trace = FM_DspJobsHost_trace();
    assert(trace.lost && trace.lock_taken && trace.slot_is_stock && trace.core_idle);
    assert(!trace.completion_armed && !trace.completion_signal);
    assert(changes == 1 && at_change.lock_taken && !at_change.completion_signal);

    /* With the lock kept, the provider's latch still answers first. */
    report = (struct FM_DspJobsReport){0};
    assert(FM_DspJobs_providerRun(&direct, &report) == FM_DspJobsStatus_UNAVAILABLE);
    assert(report.detail == FM_DspJobsReason_LOST && FM_DspJobsHost_trace().lock_polls == trace.lock_polls);
    assert(FM_DspJobs_run(&job, &report) == FM_DspJobsStatus_UNAVAILABLE && changes == 1);
    puts("OK: dsp-jobs after a job past its deadline");
    return 0;
}
