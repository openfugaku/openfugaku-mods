/* dsp-jobs over the host provider: each refusal touches nothing; BUSY polls
 * the lock once; a job hands its regions over and back; and a hang latches
 * the loss of the DSP, withholds what the DSP writes and leaves no
 * completion behind. A loss lasts the session, so the hang comes last;
 * slow.c and lost.c run the other losses in their own processes. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "fm_dsp_jobs.h"
#include "fm_dsp_jobs_host.h"
#include "programs.h"
#include "support.h"
#include "target/fm_dsp_jobs_provider.h"

static struct FM_DspJobsHostBody body;
static struct FM_DspJobsHostTrace before;
static unsigned int caches_before;

static void powerOn(void)
{
    Test_powerOn();
    body = (struct FM_DspJobsHostBody){
        .available = true,
        .dsp_writes_memory = true,
        .may_block = true,
        .longest_deadline_ms = 1000,
        .region_alignment = 64,
        .physical = test_physical,
        .physical_base = TEST_PHYSICAL_BASE,
        .physical_bytes = TEST_PHYSICAL_BYTES,
    };
    FM_DspJobsHost_powerOn(&body);
}

static void mark(void)
{
    before = FM_DspJobsHost_trace();
    caches_before = test_cache_count;
}

/* Since mark: no lock poll, no RAM read, no touch, no cache maintenance. */
static void untouched(void)
{
    struct FM_DspJobsHostTrace now = FM_DspJobsHost_trace();
    assert(now.ram_reads == before.ram_reads && now.lock_polls == before.lock_polls);
    assert(now.touches == before.touches && now.jobs == before.jobs && now.slot_is_stock);
    assert(test_cache_count == caches_before);
}

/* After a job: the slot is stock's, the lock free, the core idle and no
 * completion armed or pending. */
static void settled(void)
{
    struct FM_DspJobsHostTrace now = FM_DspJobsHost_trace();
    assert(now.slot_is_stock && !now.lock_taken && now.core_idle);
    assert(!now.completion_armed && !now.completion_signal);
}

static void answers(const struct FM_DspJob *job, enum FM_DspJobsStatus status, uint32_t detail, int index)
{
    struct FM_DspJobsReport report;
    mark();
    FM_DspJobs_run(job, &report);
    if (report.status != status || report.detail != detail || report.index != index)
        fprintf(stderr, "expected status %d detail %u index %d, got %d %u %d\n", (int)status, (unsigned int)detail,
                index, (int)report.status, (unsigned int)report.detail, report.index);
    assert(report.status == status && report.detail == detail && report.index == index);
    assert(!report.outputs_read && !report.regions_withheld && !report.elapsed_ms);
    if (status != FM_DspJobsStatus_BUSY && status != FM_DspJobsStatus_UNAVAILABLE) untouched();
}

static void refused(const struct FM_DspJob *job, enum FM_DspJobsRule rule, int index)
{
    answers(job, FM_DspJobsStatus_REFUSED, rule, index);
}

/* vadd */
static uint32_t a[TEST_VADD_WORDS], b[TEST_VADD_WORDS], sum[TEST_VADD_WORDS];
static const uint32_t words = TEST_VADD_WORDS;
static struct FM_DspJobsInput vadd_inputs[2];
static struct FM_DspJobsOutput vadd_outputs[1];

static struct FM_DspJob vaddJob(void)
{
    int i;
    for (i = 0; i < TEST_VADD_WORDS; ++i) {
        a[i] = 0x01010101u * (uint32_t)i;
        b[i] = 0x10000000u + (uint32_t)i;
    }
    memset(sum, 0, sizeof sum);
    vadd_inputs[0] = (struct FM_DspJobsInput){a, sizeof a};
    vadd_inputs[1] = (struct FM_DspJobsInput){b, sizeof b};
    vadd_outputs[0] = (struct FM_DspJobsOutput){sum, sizeof sum};
    return (struct FM_DspJob){
        .program = FM_DSP_PROGRAM(vadd),
        .parameters = &words,
        .parameter_count = 1,
        .inputs = vadd_inputs,
        .input_count = 2,
        .outputs = vadd_outputs,
        .output_count = 1,
        .deadline_ms = 100,
    };
}

static int vaddDone(void)
{
    int i;
    for (i = 0; i < TEST_VADD_WORDS; ++i)
        if (sum[i] != a[i] + b[i]) return 0;
    return 1;
}

/* stream: a stock-like region the DSP reads and a device block it writes. */
static const uint32_t stream_bytes = TEST_STREAM_BYTES;
static struct FM_DspJobsRegion stream_regions[2];
static struct FM_DspJobsOutput stream_outputs[1];
static uint32_t stream_sum;
static struct FM_MemoryBlock written;

static struct FM_DspJob streamJob(void *from, struct FM_MemoryBlock to)
{
    stream_regions[0] = (struct FM_DspJobsRegion){.storage = from, .bytes = TEST_STREAM_BYTES,
                                                  .access = FM_DspJobsAccess_DSP_READS};
    stream_regions[1] = (struct FM_DspJobsRegion){to.address, TEST_STREAM_BYTES, FM_DspJobsAccess_DSP_WRITES, to};
    stream_sum = 0;
    stream_outputs[0] = (struct FM_DspJobsOutput){&stream_sum, sizeof stream_sum};
    return (struct FM_DspJob){
        .program = FM_DSP_PROGRAM(stream),
        .parameters = &stream_bytes,
        .parameter_count = 1,
        .outputs = stream_outputs,
        .output_count = 1,
        .regions = stream_regions,
        .region_count = 2,
        .deadline_ms = 100,
    };
}

static struct FM_MemoryBlock deviceBlock(uint32_t arena)
{
    struct FM_MemoryBlock block;
    TestMemory_lendFrom(arena);
    block = FM_Memory_reserveSession(TEST_STREAM_BYTES, 64, FM_MEMORY_DEVICE);
    assert(block.address && FM_Memory_holds(block, block.address, block.bytes));
    return block;
}

static void state(void)
{
    struct FM_DspJobsState now = FM_DspJobs_state();
    assert(now.available && !now.lost && now.dsp_writes_memory && !now.revision);
    assert(now.longest_deadline_ms == 1000 && now.region_alignment == 64);
    body.longest_deadline_ms = 5000;
    assert(FM_DspJobs_state().longest_deadline_ms == FM_DSP_JOBS_LONGEST_DEADLINE_MS);
    body.longest_deadline_ms = 1000;
}

static void declaration(void)
{
    struct FM_DspJob job = vaddJob(), wrong;
    struct FM_DspProgram malformed = FM_DspProgram_vadd;
    struct FM_DspJobsInput inputs[2];
    struct FM_DspJobsRegion wide[9];
    int i;

    answers(0, FM_DspJobsStatus_REFUSED, FM_DspJobsRule_JOB, -1);
    wrong = job, wrong.program = 0;
    refused(&wrong, FM_DspJobsRule_JOB, -1);
    malformed.input_bytes = 0;
    wrong = job, wrong.program = &malformed;
    refused(&wrong, FM_DspJobsRule_JOB, -1);

    wrong = job, wrong.parameter_count = 0;
    refused(&wrong, FM_DspJobsRule_PARAMETERS, -1);
    wrong = job, wrong.parameters = 0;
    refused(&wrong, FM_DspJobsRule_PARAMETERS, -1);

    wrong = job, wrong.input_count = 1;
    refused(&wrong, FM_DspJobsRule_INPUT, -1);
    wrong = job, wrong.inputs = 0;
    refused(&wrong, FM_DspJobsRule_INPUT, -1);
    memcpy(inputs, vadd_inputs, sizeof inputs);
    wrong = job, wrong.inputs = inputs;
    inputs[1].bytes = 4 * TEST_VADD_WORDS + 1;
    refused(&wrong, FM_DspJobsRule_INPUT, 1);
    inputs[1].bytes = 0;
    refused(&wrong, FM_DspJobsRule_INPUT, 1);
    inputs[1] = vadd_inputs[1], inputs[0].data = 0;
    refused(&wrong, FM_DspJobsRule_INPUT, 0);

    wrong = job, wrong.output_count = 2;
    refused(&wrong, FM_DspJobsRule_OUTPUT, -1);
    vadd_outputs[0].bytes = 4 * TEST_VADD_WORDS + 4;
    refused(&job, FM_DspJobsRule_OUTPUT, 0);
    vadd_outputs[0].bytes = sizeof sum;

    wrong = job, wrong.region_count = 1, wrong.regions = stream_regions;
    refused(&wrong, FM_DspJobsRule_REGION, -1);
    for (i = 0; i < 9; ++i)
        wide[i] = (struct FM_DspJobsRegion){.storage = Test_at(TEST_CACHED + 0x80000u + 0x100u * (uint32_t)i),
                                            .bytes = 0x100u, .access = FM_DspJobsAccess_DSP_READS};
    wrong = (struct FM_DspJob){.program = FM_DSP_PROGRAM(wide), .regions = wide, .region_count = 9,
                               .deadline_ms = 10};
    refused(&wrong, FM_DspJobsRule_REGION, -1);

    wrong = job, wrong.deadline_ms = 0;
    refused(&wrong, FM_DspJobsRule_DEADLINE, -1);
    wrong = job, wrong.deadline_ms = 1001;
    refused(&wrong, FM_DspJobsRule_DEADLINE, -1);
    body.longest_deadline_ms = 5000;
    wrong = job, wrong.deadline_ms = FM_DSP_JOBS_LONGEST_DEADLINE_MS + 1;
    refused(&wrong, FM_DspJobsRule_DEADLINE, -1);
    body.longest_deadline_ms = 1000;
}

/* Each region rule, against a stream job that would otherwise run. */
static void regions(void)
{
    void *from = Test_at(TEST_CACHED + 0x80000u);
    struct FM_DspJob job = streamJob(from, written);
    struct FM_MemoryBlock other;

    stream_regions[1].access = FM_DspJobsAccess_DSP_READS;
    refused(&job, FM_DspJobsRule_REGION, 1);
    stream_regions[1].access = FM_DspJobsAccess_DSP_WRITES;
    stream_regions[0].storage = 0;
    refused(&job, FM_DspJobsRule_REGION, 0);
    stream_regions[0].storage = (void *)(UINTPTR_MAX - 0x7fu);
    refused(&job, FM_DspJobsRule_REGION, 0);
    stream_regions[0].storage = from;
    stream_regions[0].bytes = 0;
    refused(&job, FM_DspJobsRule_REGION, 0);
    stream_regions[0].bytes = TEST_STREAM_BYTES;

    stream_regions[0].storage = (uint8_t *)from + 4;
    refused(&job, FM_DspJobsRule_ALIGNMENT, 0);
    stream_regions[0].storage = from;
    stream_regions[1].bytes = TEST_STREAM_BYTES - 4;
    refused(&job, FM_DspJobsRule_ALIGNMENT, 1);
    stream_regions[1].bytes = TEST_STREAM_BYTES;

    stream_regions[0].storage = (uint8_t *)written.address + 64;
    refused(&job, FM_DspJobsRule_OVERLAP, 1);
    stream_regions[0].storage = (uint8_t *)written.address - 64;
    refused(&job, FM_DspJobsRule_OVERLAP, 1);
    stream_regions[0].storage = from;

    body.dsp_writes_memory = false;
    assert(!FM_DspJobs_state().dsp_writes_memory);
    refused(&job, FM_DspJobsRule_WRITES, 1);
    body.dsp_writes_memory = true;

    stream_regions[0].storage = Test_at(TEST_UNREADABLE);
    refused(&job, FM_DspJobsRule_MAPPING_UNKNOWN, 0);
    stream_regions[0].storage = Test_at(TEST_UNMAPPED);
    refused(&job, FM_DspJobsRule_UNMAPPED, 0);
    stream_regions[0].storage = Test_at(TEST_UNMAPPED - 0x80u);
    refused(&job, FM_DspJobsRule_UNMAPPED, 0);
    stream_regions[0].storage = Test_at(TEST_DEVICE);
    refused(&job, FM_DspJobsRule_DEVICE_MEMORY, 0);
    stream_regions[0].storage = Test_at(TEST_SPLIT + TEST_SECTION - 0x80u);
    refused(&job, FM_DspJobsRule_NOT_CONTIGUOUS, 0);
    /* Physically contiguous, but cached on one side only. */
    stream_regions[0].storage = Test_at(TEST_CACHED - 0x80u);
    refused(&job, FM_DspJobsRule_NOT_CONTIGUOUS, 0);
    stream_regions[0].storage = Test_at(TEST_NO_ACCESS);
    refused(&job, FM_DspJobsRule_NOT_READABLE, 0);
    stream_regions[0].storage = Test_at(TEST_READ_ONLY);
    stream_regions[1].storage = Test_at(TEST_READ_ONLY + 0x1000u);
    refused(&job, FM_DspJobsRule_NOT_WRITABLE, 1);
    stream_regions[1].storage = written.address;

    body.identity_only = true;
    stream_regions[0].storage = Test_at(TEST_ELSEWHERE);
    refused(&job, FM_DspJobsRule_ADDRESS, 0);
    body.identity_only = false;
    stream_regions[0].storage = from;

    /* The DSP writes only into a held device block. */
    stream_regions[1].block = (struct FM_MemoryBlock){0};
    refused(&job, FM_DspJobsRule_NOT_HELD, 1);
    other = FM_Memory_reserveSession(TEST_STREAM_BYTES, 64, FM_MEMORY_PRIVATE);
    stream_regions[1] = (struct FM_DspJobsRegion){other.address, other.bytes, FM_DspJobsAccess_DSP_WRITES, other};
    refused(&job, FM_DspJobsRule_NOT_HELD, 1);
    other = FM_Memory_reserveLease(TEST_STREAM_BYTES, 64, FM_MEMORY_DEVICE);
    assert(other.address);
    stream_regions[1] = (struct FM_DspJobsRegion){other.address, other.bytes, FM_DspJobsAccess_DSP_WRITES, other};
    refused(&job, FM_DspJobsRule_NOT_HELD, 1);
    other = deviceBlock(TEST_UNCACHED);
    stream_regions[1] = (struct FM_DspJobsRegion){(uint8_t *)other.address + 64, TEST_STREAM_BYTES,
                                                  FM_DspJobsAccess_DSP_WRITES, other};
    refused(&job, FM_DspJobsRule_NOT_HELD, 1);
    FM_Memory_release(other);
    stream_regions[1] = (struct FM_DspJobsRegion){other.address, other.bytes, FM_DspJobsAccess_DSP_WRITES, other};
    refused(&job, FM_DspJobsRule_NOT_HELD, 1);
}

static void unavailable(void)
{
    struct FM_DspJob job = vaddJob();
    struct FM_DspJobsHostTrace now;

    job.program = FM_DSP_PROGRAM(none);
    answers(&job, FM_DspJobsStatus_UNAVAILABLE, FM_DspJobsReason_NO_IMAGE, -1);
    untouched();
    job.program = FM_DSP_PROGRAM(foreign);
    answers(&job, FM_DspJobsStatus_UNAVAILABLE, FM_DspJobsReason_NO_IMAGE, -1);
    untouched();
    job.program = FM_DSP_PROGRAM(oversized);
    answers(&job, FM_DspJobsStatus_UNAVAILABLE, FM_DspJobsReason_NO_IMAGE, -1);
    untouched();

    job = vaddJob();
    body.available = false;
    assert(!FM_DspJobs_state().available);
    answers(&job, FM_DspJobsStatus_UNAVAILABLE, FM_DspJobsReason_NO_DSP, -1);
    untouched();
    body.available = true;

    body.may_block = false;
    answers(&job, FM_DspJobsStatus_CONTEXT, 0, -1);
    body.may_block = true;

    /* Stock's slot no longer matches its backup: RAM reads only. */
    FM_DspJobsHost_setFaults(&(struct FM_DspJobsHostFaults){.stock_changed = true});
    answers(&job, FM_DspJobsStatus_UNAVAILABLE, FM_DspJobsReason_STOCK_CHANGED, -1);
    now = FM_DspJobsHost_trace();
    assert(now.ram_reads == before.ram_reads + 1 && now.lock_polls == before.lock_polls);
    assert(now.touches == before.touches && now.jobs == before.jobs);
    assert(FM_DspJobs_state().available);

    /* A stock DSP user holds the lock: one poll. */
    FM_DspJobsHost_setFaults(&(struct FM_DspJobsHostFaults){.lock_held = true});
    answers(&job, FM_DspJobsStatus_BUSY, 0, -1);
    now = FM_DspJobsHost_trace();
    assert(now.lock_polls == before.lock_polls + 1 && now.touches == before.touches && now.jobs == before.jobs);
    assert(test_cache_count == caches_before && !vaddDone());
    FM_DspJobsHost_setFaults(0);
}

static void jobs(void)
{
    struct FM_DspJob job = vaddJob();
    struct FM_DspJobsReport report;
    struct FM_DspJobsHostTrace now;

    assert(FM_DspJobs_run(&job, &report) == FM_DspJobsStatus_OK);
    assert(report.status == FM_DspJobsStatus_OK && report.outputs_read == 1 && report.elapsed_ms == 1);
    assert(report.index == -1 && !report.regions_withheld && vaddDone());
    settled();
    assert(FM_DspJobsHost_trace().jobs == 1);
    assert(FM_DspJobs_run(&job, 0) == FM_DspJobsStatus_OK);

    job = vaddJob();
    job.program = FM_DSP_PROGRAM(vaddError);
    assert(FM_DspJobs_run(&job, &report) == FM_DspJobsStatus_ENDED_WITH_ERROR);
    assert(report.outputs_read == 1 && vaddDone());
    settled();

    job = vaddJob();
    FM_DspJobsHost_setFaults(&(struct FM_DspJobsHostFaults){.start_fails = true});
    mark();
    assert(FM_DspJobs_run(&job, &report) == FM_DspJobsStatus_START_FAILED);
    assert(report.detail >> 16 == 1u && !report.outputs_read && !vaddDone());
    now = FM_DspJobsHost_trace();
    assert(now.jobs == before.jobs && now.lock_polls == before.lock_polls + 1);
    settled();
    FM_DspJobsHost_setFaults(0);
    assert(FM_DspJobs_state().available);
}

/* The DSP sees the CPU's last stores, the region it wrote reads back right,
 * the words around it hold, and each region reaches it at its physical
 * address; the caches hand each cached region over and back. */
static void handover(void)
{
    void *from = Test_at(TEST_CACHED + 0x80000u), *elsewhere = Test_at(TEST_ELSEWHERE + 0x1000u);
    struct FM_MemoryBlock cached = deviceBlock(TEST_CACHED);
    struct FM_DspJob job;
    struct FM_DspJobsReport report;
    uint32_t i, expected = 0;
    uint8_t *source = Test_cpu(from), *target;

    for (i = 0; i < TEST_STREAM_BYTES; ++i) {
        source[i] = (uint8_t)(i * 7u);
        expected += source[i];
    }
    Test_fill((uint8_t *)written.address - 64, 64, 0xa5);
    Test_fill((uint8_t *)written.address + TEST_STREAM_BYTES, 64, 0xa5);

    job = streamJob(from, written);
    mark();
    assert(FM_DspJobs_run(&job, &report) == FM_DspJobsStatus_OK);
    assert(report.outputs_read == 1 && stream_sum == expected && report.elapsed_ms == 2);
    target = Test_cpu(written.address);
    for (i = 0; i < TEST_STREAM_BYTES; ++i) assert(target[i] == (uint8_t)~source[i]);
    assert(Test_filled((uint8_t *)written.address - 64, 64, 0xa5));
    assert(Test_filled((uint8_t *)written.address + TEST_STREAM_BYTES, 64, 0xa5));
    assert(test_stream_addresses[0] == (uintptr_t)from && test_stream_addresses[1] == (uintptr_t)written.address);
    /* Before the start the cached region it reads; the Non-cacheable block not at all. */
    assert(test_cache_count == caches_before + 1);
    assert(TestCaches_calls(FM_CACHES_CLEAN_INVALIDATE, from, TEST_STREAM_BYTES) == 1);
    settled();

    /* A cached block the DSP writes is taken back after the end; a region at
     * another physical address reaches the DSP there. */
    Test_cpu(elsewhere)[0] = 0x42;
    job = streamJob(elsewhere, cached);
    mark();
    assert(FM_DspJobs_run(&job, &report) == FM_DspJobsStatus_OK);
    assert(test_stream_addresses[0] == TEST_ELSEWHERE_PHYSICAL + 0x1000u);
    assert(Test_cpu(cached.address)[0] == (uint8_t)~0x42);
    assert(test_cache_count == caches_before + 3);
    assert(TestCaches_calls(FM_CACHES_CLEAN_INVALIDATE, elsewhere, TEST_STREAM_BYTES) == 1);
    assert(TestCaches_calls(FM_CACHES_CLEAN_INVALIDATE, cached.address, TEST_STREAM_BYTES) == 1);
    assert(test_cache_calls[test_cache_count - 1].kind == FM_CACHES_INVALIDATE);
    assert(test_cache_calls[test_cache_count - 1].storage == cached.address);

    /* A provider whose start cleans every cache: no region pass before it. */
    body.cleans_caches_at_start = true;
    mark();
    assert(FM_DspJobs_run(&job, &report) == FM_DspJobsStatus_OK);
    assert(test_cache_count == caches_before + 1);
    assert(test_cache_calls[caches_before].kind == FM_CACHES_INVALIDATE);
    body.cleans_caches_at_start = false;
    FM_Memory_release(cached);
}

/* The hang. */
static unsigned int changes, nested_polls;
static enum FM_DspJobsStatus nested;
static struct FM_DspJobsReport nested_report;
static struct FM_DspJobsHostTrace at_change;
static struct FM_DspJobsState state_at_change;

static void changed(void)
{
    struct FM_DspJob job = vaddJob();
    ++changes;
    at_change = FM_DspJobsHost_trace();
    state_at_change = FM_DspJobs_state();
    nested = FM_DspJobs_run(&job, &nested_report);
    nested_polls = FM_DspJobsHost_trace().lock_polls - at_change.lock_polls;
}
FM_ON(FM_DspJobsChanged, changed);

static void hang(void)
{
    struct FM_MemoryBlock cached = deviceBlock(TEST_CACHED), uncached = deviceBlock(TEST_UNCACHED), later;
    struct FM_DspJobsRegion regions[2] = {
        {cached.address, TEST_STREAM_BYTES, FM_DspJobsAccess_DSP_READS_WRITES, cached},
        {uncached.address, TEST_STREAM_BYTES, FM_DspJobsAccess_DSP_WRITES, uncached},
    };
    uint32_t untouched_output = 0x12345678u;
    struct FM_DspJobsOutput output = {&untouched_output, sizeof untouched_output};
    struct FM_DspJob job = {
        .program = FM_DSP_PROGRAM(spin),
        .outputs = &output,
        .output_count = 1,
        .regions = regions,
        .region_count = 2,
        .deadline_ms = 300,
    }, vadd = vaddJob();
    struct FM_DspJobsReport report;
    struct FM_DspJobsProviderJob direct = {&vadd, 0};
    struct FM_DspJobsState now;
    unsigned int invalidations;

    mark();
    assert(FM_DspJobs_run(&job, &report) == FM_DspJobsStatus_TIMEOUT);
    assert(report.elapsed_ms == 300 && !report.outputs_read && untouched_output == 0x12345678u);
    assert(report.regions_withheld == 2);
    /* No completion survives, although one arrived after the wait. */
    settled();
    assert(FM_DspJobsHost_trace().lost);
    /* Nothing is invalidated after a hang: the regions are no longer the caller's. */
    invalidations = TestCaches_calls(FM_CACHES_INVALIDATE, cached.address, TEST_STREAM_BYTES);
    assert(!invalidations && test_cache_count == caches_before + 1);

    /* Withheld: no longer held, released for nothing, never lent again. */
    assert(!FM_Memory_holds(cached, cached.address, cached.bytes));
    assert(!FM_Memory_holds(uncached, uncached.address, uncached.bytes));
    FM_Memory_release(uncached);
    assert(FM_Memory_withhold(uncached));
    later = deviceBlock(TEST_UNCACHED);
    assert((uintptr_t)later.address >= (uintptr_t)uncached.address + uncached.bytes);

    /* One event, after the lock was settled and the job cleared; a
     * subscriber's job is refused without a poll. */
    assert(changes == 1);
    assert(!at_change.lock_taken && !at_change.completion_armed && !at_change.completion_signal);
    assert(state_at_change.lost && !state_at_change.available && state_at_change.revision == 1);
    assert(nested == FM_DspJobsStatus_UNAVAILABLE && nested_report.detail == FM_DspJobsReason_LOST);
    assert(!nested_polls);

    now = FM_DspJobs_state();
    assert(now.lost && !now.available && now.revision == 1);
    answers(&vadd, FM_DspJobsStatus_UNAVAILABLE, FM_DspJobsReason_LOST, -1);
    untouched();
    assert(changes == 1);

    /* The provider's own latch refuses a caller the shared code let through. */
    mark();
    memset(&report, 0, sizeof report);
    assert(FM_DspJobs_providerRun(&direct, &report) == FM_DspJobsStatus_UNAVAILABLE);
    assert(report.detail == FM_DspJobsReason_LOST);
    untouched();
}

int main(void)
{
    powerOn();
    written = deviceBlock(TEST_UNCACHED);
    state();
    declaration();
    regions();
    unavailable();
    jobs();
    handover();
    assert(!changes && !FM_DspJobs_state().revision);
    hang();
    puts("OK: dsp-jobs contract over the host provider");
    return 0;
}
