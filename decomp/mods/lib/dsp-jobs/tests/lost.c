/* A job that completes but whose slot cannot be put back: LOST, with its
 * outputs read and the cached block it wrote taken back, one event, and no
 * later job. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "fm_dsp_jobs.h"
#include "fm_dsp_jobs_host.h"
#include "programs.h"
#include "support.h"

static unsigned int changes;

static void changed(void)
{
    ++changes;
}
FM_ON(FM_DspJobsChanged, changed);

int main(void)
{
    static const uint32_t bytes = TEST_STREAM_BYTES;
    struct FM_DspJobsHostBody body = {
        .available = true,
        .dsp_writes_memory = true,
        .may_block = true,
        .longest_deadline_ms = 1000,
        .region_alignment = 64,
        .physical = test_physical,
        .physical_base = TEST_PHYSICAL_BASE,
        .physical_bytes = TEST_PHYSICAL_BYTES,
    };
    struct FM_MemoryBlock block;
    struct FM_DspJobsRegion regions[2];
    uint32_t sum = 0;
    struct FM_DspJobsOutput output = {&sum, sizeof sum};
    struct FM_DspJob job = {
        .program = FM_DSP_PROGRAM(stream),
        .parameters = &bytes,
        .parameter_count = 1,
        .outputs = &output,
        .output_count = 1,
        .regions = regions,
        .region_count = 2,
        .deadline_ms = 100,
    };
    struct FM_DspJobsReport report;
    struct FM_DspJobsHostTrace trace;
    void *from = Test_at(TEST_CACHED + 0x80000u);

    Test_powerOn();
    FM_DspJobsHost_powerOn(&body);
    TestMemory_lendFrom(TEST_CACHED);
    block = FM_Memory_reserveSession(TEST_STREAM_BYTES, 64, FM_MEMORY_DEVICE);
    regions[0] = (struct FM_DspJobsRegion){.storage = from, .bytes = TEST_STREAM_BYTES,
                                           .access = FM_DspJobsAccess_DSP_READS};
    regions[1] = (struct FM_DspJobsRegion){block.address, TEST_STREAM_BYTES, FM_DspJobsAccess_DSP_WRITES, block};
    Test_fill(from, TEST_STREAM_BYTES, 1);

    FM_DspJobsHost_setFaults(&(struct FM_DspJobsHostFaults){.restore_fails = true});
    assert(FM_DspJobs_run(&job, &report) == FM_DspJobsStatus_LOST);
    assert(report.outputs_read == 1 && sum == TEST_STREAM_BYTES && !report.regions_withheld);
    assert(Test_filled(block.address, TEST_STREAM_BYTES, 0xfe));
    assert(TestCaches_calls(FM_CACHES_INVALIDATE, block.address, TEST_STREAM_BYTES) == 1);
    assert(FM_Memory_holds(block, block.address, block.bytes));

    trace = FM_DspJobsHost_trace();
    assert(!trace.slot_is_stock && trace.lost && !trace.lock_taken);
    assert(!trace.completion_armed && !trace.completion_signal);
    assert(changes == 1 && FM_DspJobs_state().lost && FM_DspJobs_state().revision == 1);

    FM_DspJobsHost_setFaults(0);
    assert(FM_DspJobs_run(&job, &report) == FM_DspJobsStatus_UNAVAILABLE);
    assert(report.detail == FM_DspJobsReason_LOST && FM_DspJobsHost_trace().jobs == trace.jobs);
    assert(changes == 1);
    puts("OK: dsp-jobs after a failed restore");
    return 0;
}
