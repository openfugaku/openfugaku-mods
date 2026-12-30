/* Host contract tests for dsp-jobs/xp4 over a fake XP4 register window.
 * Covers: refusal rules before any hardware access, UNAVAILABLE/CONTEXT/BUSY,
 * donor/composed CRC checks, exact stock register order, flag bit 0x10 cleared
 * on every exit path (while preserving other flag bits), START_FAILED stages,
 * restore retry, ENDED_WITH_ERROR, identity-address stream handover, TIMEOUT
 * with late completion, withholding, single FM_DspJobsChanged event, and the
 * post-timeout UNAVAILABLE latch. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "fake_hw.h"
#include "fm_dsp_jobs.h"
#include "fm_dsp_jobs_xp4.h"
#include "fm_dsp_jobs_xp4_hw.h"
#include "support.h"
#include "x70_checksum.h"
#include "target/fm_dsp_jobs_provider.h"

#define VADD_WORDS 16
#define STREAM_BYTES 256u

static uint8_t owned_code[64];
static uint32_t vadd_in_bytes[2] = {4u * VADD_WORDS, 4u * VADD_WORDS};
static uint32_t vadd_out_bytes[1] = {4u * VADD_WORDS};
static uint32_t vadd_in_addrs[2] = {0x2700u, 0x2800u};
static uint32_t vadd_out_addrs[1] = {0x0100u};
static uint8_t vadd_param_slots[1] = {2u};

static struct FM_DspJobsXp4CopyRun copy_runs[1] = {{0x0000u, 0x0000u, 0x1000u}};
static struct FM_DspJobsXp4CodeRun code_runs[1] = {{0x1000u, owned_code, sizeof owned_code}};

static struct FM_DspJobsXp4Image vadd_img;
static struct FM_DspProgram vadd_prog;

static uint32_t stream_out_bytes[1] = {4u};
static uint32_t stream_out_addrs[1] = {0x0080u};
static enum FM_DspJobsAccess stream_access[2] = {FM_DspJobsAccess_DSP_READS, FM_DspJobsAccess_DSP_WRITES};
static uint8_t stream_param_slots[1] = {2u};
static uint8_t stream_region_slots[2] = {3u, 4u};
static struct FM_DspJobsXp4Image stream_img;
static struct FM_DspProgram stream_prog;

static struct FM_MemoryBlock written_block;

static uint32_t computeComposedCrc(const struct FM_DspJobsXp4Image *img)
{
    uint8_t buf[FM_DSP_JOBS_XP4_SLOT_BYTES];
    uint32_t i;
    memset(buf, 0, sizeof buf);
    for (i = 0; i < img->copy_run_count; ++i) {
        memcpy(buf + img->copy_runs[i].slot_offset, fake_hw.donor + img->copy_runs[i].donor_offset,
               img->copy_runs[i].bytes);
    }
    for (i = 0; i < img->code_run_count; ++i) {
        memcpy(buf + img->code_runs[i].slot_offset, img->code_runs[i].bytes, img->code_runs[i].length);
    }
    return x70_crc32(buf, img->image_bytes);
}

static void initPrograms(void)
{
    uint32_t i;
    for (i = 0; i < sizeof owned_code; ++i) owned_code[i] = (uint8_t)(0xC0u + i);
    memset(&vadd_img, 0, sizeof vadd_img);
    vadd_img.image_bytes = FM_DSP_JOBS_XP4_DONOR_BYTES;
    vadd_img.donor_crc32 = x70_crc32(fake_hw.donor, FM_DSP_JOBS_XP4_DONOR_BYTES);
    vadd_img.mailbox_words[0] = 0x12340001u;
    vadd_img.parameter_slots = vadd_param_slots;
    vadd_img.input_addrs = vadd_in_addrs;
    vadd_img.output_addrs = vadd_out_addrs;
    vadd_img.copy_runs = copy_runs;
    vadd_img.copy_run_count = 1;
    vadd_img.code_runs = code_runs;
    vadd_img.code_run_count = 1;
    vadd_img.composed_crc32 = computeComposedCrc(&vadd_img);

    vadd_prog = (struct FM_DspProgram){
        .format = FM_DSP_JOBS_XP4_FORMAT,
        .parameter_count = 1,
        .input_count = 2,
        .input_bytes = vadd_in_bytes,
        .output_count = 1,
        .output_bytes = vadd_out_bytes,
        .region_count = 0,
        .region_access = 0,
        .image = &vadd_img,
    };

    stream_img = vadd_img;
    stream_img.uses_dma = 1;
    stream_img.parameter_slots = stream_param_slots;
    stream_img.region_slots = stream_region_slots;
    stream_img.input_addrs = 0;
    stream_img.output_addrs = stream_out_addrs;
    stream_prog = (struct FM_DspProgram){
        .format = FM_DSP_JOBS_XP4_FORMAT,
        .parameter_count = 1,
        .input_count = 0,
        .input_bytes = 0,
        .output_count = 1,
        .output_bytes = stream_out_bytes,
        .region_count = 2,
        .region_access = stream_access,
        .image = &stream_img,
    };
}

static void onVaddGo(struct FakeHw *hw)
{
    uint32_t words = hw->last_mailbox[2];
    uint32_t i;
    for (i = 0; i < words; ++i) {
        uint32_t a, b, s;
        memcpy(&a, hw->idm + vadd_in_addrs[0] + 4u * i, 4u);
        memcpy(&b, hw->idm + vadd_in_addrs[1] + 4u * i, 4u);
        s = a + b;
        memcpy(hw->idm + vadd_out_addrs[0] + 4u * i, &s, 4u);
    }
}

static uint32_t in_a[VADD_WORDS], in_b[VADD_WORDS], out_sum[VADD_WORDS], vadd_param = VADD_WORDS;
static struct FM_DspJobsInput vadd_inputs[2];
static struct FM_DspJobsOutput vadd_outputs[1];

static struct FM_DspJob makeVaddJob(void)
{
    uint32_t i;
    for (i = 0; i < VADD_WORDS; ++i) {
        in_a[i] = 0x01010101u * i;
        in_b[i] = 0x10000000u + i;
    }
    memset(out_sum, 0, sizeof out_sum);
    vadd_inputs[0] = (struct FM_DspJobsInput){in_a, sizeof in_a};
    vadd_inputs[1] = (struct FM_DspJobsInput){in_b, sizeof in_b};
    vadd_outputs[0] = (struct FM_DspJobsOutput){out_sum, sizeof out_sum};
    return (struct FM_DspJob){
        .program = &vadd_prog,
        .parameters = &vadd_param,
        .parameter_count = 1,
        .inputs = vadd_inputs,
        .input_count = 2,
        .outputs = vadd_outputs,
        .output_count = 1,
        .deadline_ms = 100,
    };
}

static void assertUntouched(uint32_t cache_before)
{
    assert(fake_hw.touches == 0);
    assert(fake_hw.sem_polls == 0);
    assert(fake_hw.cache_all_calls == 0);
    assert(fake_hw.cache_slot_calls == 0);
    assert(fake_hw.idm_reads == 0);
    assert(fake_hw.flag_clears == 0);
    assert(test_cache_count == cache_before);
    assert(FakeHw_slotMatchesBackup());
}

static void testStateAndRefusals(void)
{
    struct FM_DspJobsState st = FM_DspJobs_state();
    struct FM_DspJob job = makeVaddJob();
    struct FM_DspJobsReport report;
    struct FM_DspJobsRegion regs[2];
    struct FM_DspJobsOutput sout;
    uint32_t sparam = STREAM_BYTES, ssum = 0;
    uint32_t cb;

    assert(st.available && !st.lost && st.dsp_writes_memory && st.revision == 0);
    assert(st.longest_deadline_ms == FM_DSP_JOBS_LONGEST_DEADLINE_MS && st.region_alignment == 64u);

    /* Non-identity VA != PA is refused with ADDRESS before touching anything. */
    regs[0] = (struct FM_DspJobsRegion){.storage = Test_at(TEST_ELSEWHERE), .bytes = STREAM_BYTES,
                                        .access = FM_DspJobsAccess_DSP_READS};
    regs[1] = (struct FM_DspJobsRegion){written_block.address, STREAM_BYTES, FM_DspJobsAccess_DSP_WRITES,
                                        written_block};
    sout = (struct FM_DspJobsOutput){&ssum, sizeof ssum};
    job = (struct FM_DspJob){.program = &stream_prog, .parameters = &sparam, .parameter_count = 1,
                             .outputs = &sout, .output_count = 1, .regions = regs, .region_count = 2,
                             .deadline_ms = 50};
    FakeHw_clearTrace();
    cb = test_cache_count;
    assert(FM_DspJobs_run(&job, &report) == FM_DspJobsStatus_REFUSED);
    assert(report.detail == FM_DspJobsRule_ADDRESS && report.index == 0);
    assertUntouched(cb);

    /* Device memory, unmapped, misaligned, non-held write block all refused untouched. */
    regs[0].storage = Test_at(TEST_DEVICE);
    FakeHw_clearTrace();
    assert(FM_DspJobs_run(&job, &report) == FM_DspJobsStatus_REFUSED);
    assert(report.detail == FM_DspJobsRule_DEVICE_MEMORY && report.index == 0);
    assertUntouched(cb);

    regs[0].storage = Test_at(TEST_UNMAPPED);
    FakeHw_clearTrace();
    assert(FM_DspJobs_run(&job, &report) == FM_DspJobsStatus_REFUSED);
    assert(report.detail == FM_DspJobsRule_UNMAPPED && report.index == 0);
    assertUntouched(cb);

    regs[0].storage = Test_at(TEST_CACHED + 4u);
    FakeHw_clearTrace();
    assert(FM_DspJobs_run(&job, &report) == FM_DspJobsStatus_REFUSED);
    assert(report.detail == FM_DspJobsRule_ALIGNMENT && report.index == 0);
    assertUntouched(cb);

    regs[0].storage = Test_at(TEST_CACHED + 0x80000u);
    regs[1].block = (struct FM_MemoryBlock){0};
    FakeHw_clearTrace();
    assert(FM_DspJobs_run(&job, &report) == FM_DspJobsStatus_REFUSED);
    assert(report.detail == FM_DspJobsRule_NOT_HELD && report.index == 1);
    assertUntouched(cb);
}

static void testUnavailableContextBusy(void)
{
    struct FM_DspJob job = makeVaddJob();
    struct FM_DspJobsReport report;
    struct FM_DspProgram bad = vadd_prog;
    struct FM_DspJobsXp4Image bad_img = vadd_img;
    uint32_t cb = test_cache_count;

    /* CONTEXT: task id 0 touches nothing. */
    fake_hw.task_id = 0u;
    FakeHw_clearTrace();
    assert(FM_DspJobs_run(&job, &report) == FM_DspJobsStatus_CONTEXT);
    assertUntouched(cb);
    fake_hw.task_id = 0x12u;

    /* Foreign format and DMA-less region descriptor refused untouched. */
    bad.format = 0x9999u;
    job.program = &bad;
    FakeHw_clearTrace();
    assert(FM_DspJobs_run(&job, &report) == FM_DspJobsStatus_UNAVAILABLE);
    assert(report.detail == FM_DspJobsReason_NO_IMAGE);
    assertUntouched(cb);

    bad = stream_prog;
    bad_img = stream_img;
    bad_img.uses_dma = 0;
    bad.image = &bad_img;
    job.program = &bad;
    FakeHw_clearTrace();
    assert(FM_DspJobs_run(&job, &report) == FM_DspJobsStatus_UNAVAILABLE);
    assert(report.detail == FM_DspJobsReason_NO_IMAGE);
    assertUntouched(cb);

    /* Stock slot differs from backup: RAM reads only, zero lock polls. */
    job = makeVaddJob();
    fake_hw.slot[0] ^= 1u;
    FakeHw_clearTrace();
    assert(FM_DspJobs_run(&job, &report) == FM_DspJobsStatus_UNAVAILABLE);
    assert(report.detail == FM_DspJobsReason_STOCK_CHANGED);
    assert(fake_hw.touches == 0 && fake_hw.sem_polls == 0 && fake_hw.flag_clears == 0);
    fake_hw.slot[0] ^= 1u;

    /* Donor CRC mismatch: RAM reads only, zero lock polls. */
    vadd_img.donor_crc32 ^= 1u;
    FakeHw_clearTrace();
    assert(FM_DspJobs_run(&job, &report) == FM_DspJobsStatus_UNAVAILABLE);
    assert(report.detail == FM_DspJobsReason_STOCK_CHANGED);
    assert(fake_hw.touches == 0 && fake_hw.sem_polls == 0);
    vadd_img.donor_crc32 ^= 1u;

    /* BUSY: exactly one poll of stock semaphore, no touches. */
    fake_hw.sem_held = true;
    FakeHw_clearTrace();
    assert(FM_DspJobs_run(&job, &report) == FM_DspJobsStatus_BUSY);
    assert(fake_hw.sem_polls == 1 && fake_hw.touches == 0 && fake_hw.flag_clears == 0);
    fake_hw.sem_held = false;
}

static void testVaddOrderAndFlagClear(void)
{
    struct FM_DspJob job = makeVaddJob();
    struct FM_DspJobsReport report;
    uint32_t i;
    int idx_load, idx_cfg, idx_bank, idx_cache, idx_irq_reg, idx_mbox, idx_go;
    int idx_wait, idx_read, idx_irq_unreg, idx_flag_clr, idx_restore, idx_sem_give;

    fake_hw.on_go = onVaddGo;
    /* Pre-set unrelated task bit 0x20 and stale 0x10. */
    fake_hw.task_flags = 0x30u;
    FakeHw_clearTrace();
    assert(FM_DspJobs_run(&job, &report) == FM_DspJobsStatus_OK);
    assert(report.outputs_read == 1 && report.index == -1);
    for (i = 0; i < VADD_WORDS; ++i) assert(out_sum[i] == in_a[i] + in_b[i]);

    /* Bit 0x10 MUST be clear, unrelated bit 0x20 MUST be preserved. */
    assert((fake_hw.task_flags & 0x10u) == 0u);
    assert((fake_hw.task_flags & 0x20u) == 0x20u);
    assert(!fake_hw.sem_held && !fake_hw.irq_registered && fake_hw.drv_state[0] == 0u);
    assert(FakeHw_slotMatchesBackup());
    assert(fake_hw.cache_all_calls == 1);
    assert(fake_hw.last_cfg[0] == 0xCu && fake_hw.last_cfg[1] == 3u && fake_hw.last_cfg[2] == 0xCu);
    assert(fake_hw.last_wait_timeout == 100u);

    /* Verify exact ordering of stock load -> submit -> wait -> disarm/cancel ->
     * flag clear -> restore slot -> END2 sem_give. */
    idx_load = FakeHw_findOp(OP_PROG_LOAD, 0);
    idx_cfg = FakeHw_findOp(OP_CONFIG, idx_load);
    idx_bank = FakeHw_findOp(OP_BANK, idx_cfg);
    idx_cache = FakeHw_findOp(OP_CACHE_ALL, idx_bank);
    idx_irq_reg = FakeHw_findOp(OP_IRQ_REG, idx_cache);
    idx_mbox = FakeHw_findOp(OP_MAILBOX, idx_irq_reg);
    idx_go = FakeHw_findOpArg(OP_REG_WRITE, FM_DSP_JOBS_XP4_CTRL, 0x10001u, idx_mbox);
    idx_wait = FakeHw_findOp(OP_FLAG_WAIT, idx_go);
    idx_read = FakeHw_findOp(OP_IDM_READ, idx_wait);
    idx_irq_unreg = FakeHw_findOp(OP_IRQ_UNREG, idx_read);
    idx_flag_clr = FakeHw_findOp(OP_FLAG_CLR, idx_irq_unreg);
    idx_restore = FakeHw_findOp(OP_CACHE_SLOT, idx_flag_clr);
    idx_sem_give = FakeHw_findOp(OP_SEM_GIVE, idx_restore);
    assert(idx_load >= 0 && idx_cfg > idx_load && idx_bank > idx_cfg && idx_cache > idx_bank);
    assert(idx_irq_reg > idx_cache && idx_mbox > idx_irq_reg && idx_go > idx_mbox);
    assert(idx_wait > idx_go && idx_read > idx_wait && idx_irq_unreg > idx_read);
    assert(idx_flag_clr > idx_irq_unreg && idx_restore > idx_flag_clr && idx_sem_give > idx_restore);
}

static void testStartFailuresAndErrors(void)
{
    struct FM_DspJob job = makeVaddJob();
    struct FM_DspJobsReport report;

    /* Composed CRC mismatch: restores slot, releases lock, clears 0x10. */
    vadd_img.composed_crc32 ^= 0x1234u;
    fake_hw.task_flags = 0x10u;
    assert(FM_DspJobs_run(&job, &report) == FM_DspJobsStatus_UNAVAILABLE);
    assert(report.detail == FM_DspJobsReason_STOCK_CHANGED);
    assert(!fake_hw.sem_held && FakeHw_slotMatchesBackup() && (fake_hw.task_flags & 0x10u) == 0u);
    vadd_img.composed_crc32 ^= 0x1234u;

    /* LOAD power-domain failure. */
    fake_hw.fail_load_pd = -7;
    fake_hw.task_flags = 0x10u;
    assert(FM_DspJobs_run(&job, &report) == FM_DspJobsStatus_START_FAILED);
    assert((report.detail >> 16) == FM_DspJobsXp4StartStage_LOAD);
    assert(!fake_hw.sem_held && FakeHw_slotMatchesBackup() && (fake_hw.task_flags & 0x10u) == 0u);
    fake_hw.fail_load_pd = 0;

    /* CACHE poll timeout. */
    fake_hw.ccocr_stuck = true;
    fake_hw.task_flags = 0x10u;
    assert(FM_DspJobs_run(&job, &report) == FM_DspJobsStatus_START_FAILED);
    assert((report.detail >> 16) == FM_DspJobsXp4StartStage_CACHE);
    assert(!fake_hw.sem_held && FakeHw_slotMatchesBackup() && (fake_hw.task_flags & 0x10u) == 0u);
    fake_hw.ccocr_stuck = false;

    /* SUBMIT irq_register failure. */
    fake_hw.fail_irq_reg = -9;
    fake_hw.task_flags = 0x10u;
    assert(FM_DspJobs_run(&job, &report) == FM_DspJobsStatus_START_FAILED);
    assert((report.detail >> 16) == FM_DspJobsXp4StartStage_SUBMIT);
    assert(!fake_hw.sem_held && !fake_hw.irq_registered && FakeHw_slotMatchesBackup());
    assert((fake_hw.task_flags & 0x10u) == 0u);
    fake_hw.fail_irq_reg = 0;

    /* READY timeout: IRQ was registered, must be unregistered before flag clear. */
    fake_hw.reg_ctrl = 0u;
    fake_hw.ready_stuck = true;
    fake_hw.task_flags = 0x10u;
    FakeHw_clearTrace();
    assert(FM_DspJobs_run(&job, &report) == FM_DspJobsStatus_START_FAILED);
    assert((report.detail >> 16) == FM_DspJobsXp4StartStage_READY);
    assert(!fake_hw.sem_held && !fake_hw.irq_registered && FakeHw_slotMatchesBackup());
    assert((fake_hw.task_flags & 0x10u) == 0u);
    {
        int u = FakeHw_findOp(OP_IRQ_UNREG, 0);
        int c = FakeHw_findOp(OP_FLAG_CLR, u);
        assert(u >= 0 && c > u);
    }
    fake_hw.ready_stuck = false;
    fake_hw.reg_ctrl = 0x10000u;

    /* ENDED_WITH_ERROR: END2 power-domain error still yields outputs and usable DSP. */
    fake_hw.fail_end_pd = -3;
    assert(FM_DspJobs_run(&job, &report) == FM_DspJobsStatus_ENDED_WITH_ERROR);
    assert(report.outputs_read == 1 && !fake_hw.sem_held && FakeHw_slotMatchesBackup());
    fake_hw.fail_end_pd = 0;

    /* Restore fails once, succeeds on retry: still OK. */
    FakeHw_clearTrace();
    fake_hw.corrupt_restore_once = true;
    fake_hw.restore_corrupted_once = false;
    assert(FM_DspJobs_run(&job, &report) == FM_DspJobsStatus_OK);
    assert(fake_hw.restore_corrupted_once && FakeHw_slotMatchesBackup() && FM_DspJobs_state().available);
    fake_hw.corrupt_restore_once = false;
}

static void testStreamHandover(void)
{
    void *from = Test_at(TEST_CACHED + 0x80000u);
    struct FM_MemoryBlock cached;
    struct FM_DspJobsRegion regs[2];
    struct FM_DspJobsOutput out;
    struct FM_DspJob job;
    struct FM_DspJobsReport report;
    uint32_t param = STREAM_BYTES, sum = 0, cb;

    TestMemory_lendFrom(TEST_CACHED);
    cached = FM_Memory_reserveSession(STREAM_BYTES, 64, FM_MEMORY_DEVICE);
    assert(cached.address);
    regs[0] = (struct FM_DspJobsRegion){.storage = from, .bytes = STREAM_BYTES,
                                        .access = FM_DspJobsAccess_DSP_READS};
    regs[1] = (struct FM_DspJobsRegion){cached.address, STREAM_BYTES, FM_DspJobsAccess_DSP_WRITES, cached};
    out = (struct FM_DspJobsOutput){&sum, sizeof sum};
    job = (struct FM_DspJob){.program = &stream_prog, .parameters = &param, .parameter_count = 1,
                             .outputs = &out, .output_count = 1, .regions = regs, .region_count = 2,
                             .deadline_ms = 50};
    cb = test_cache_count;
    FakeHw_clearTrace();
    assert(FM_DspJobs_run(&job, &report) == FM_DspJobsStatus_OK);
    assert(fake_hw.last_mailbox[3] == (uint32_t)(uintptr_t)from);
    assert(fake_hw.last_mailbox[4] == (uint32_t)(uintptr_t)cached.address);
    /* cleans_caches_at_start=true skips pre-run region pass; only post-run INVALIDATE fires. */
    assert(test_cache_count == cb + 1);
    assert(test_cache_calls[cb].kind == FM_CACHES_INVALIDATE);
    assert(test_cache_calls[cb].storage == cached.address);
    assert(fake_hw.cache_all_calls == 1);
    FM_Memory_release(cached);
}

static unsigned int change_events;
static enum FM_DspJobsStatus nested_status;
static struct FM_DspJobsReport nested_report;
static bool sem_at_event;
static uint32_t flags_at_event;

static void onChanged(void)
{
    struct FM_DspJob vadd = makeVaddJob();
    ++change_events;
    sem_at_event = fake_hw.sem_held;
    flags_at_event = fake_hw.task_flags;
    nested_status = FM_DspJobs_run(&vadd, &nested_report);
}
FM_ON(FM_DspJobsChanged, onChanged);

static void testTimeoutLateCompletionAndLatch(void)
{
    struct FM_MemoryBlock blk;
    struct FM_DspJobsRegion regs[2];
    uint32_t out_word = 0xDEADBEEFu, param = STREAM_BYTES;
    struct FM_DspJobsOutput out = {&out_word, sizeof out_word};
    struct FM_DspJob job, vadd = makeVaddJob();
    struct FM_DspJobsReport report;
    int idx_cancel, idx_reset, idx_clr;

    TestMemory_lendFrom(TEST_UNCACHED);
    blk = FM_Memory_reserveSession(STREAM_BYTES, 64, FM_MEMORY_DEVICE);
    assert(blk.address);
    regs[0] = (struct FM_DspJobsRegion){.storage = Test_at(TEST_CACHED + 0x80000u), .bytes = STREAM_BYTES,
                                        .access = FM_DspJobsAccess_DSP_READS};
    regs[1] = (struct FM_DspJobsRegion){blk.address, STREAM_BYTES, FM_DspJobsAccess_DSP_WRITES, blk};
    job = (struct FM_DspJob){.program = &stream_prog, .parameters = &param, .parameter_count = 1,
                             .outputs = &out, .output_count = 1, .regions = regs, .region_count = 2,
                             .deadline_ms = 200};

    fake_hw.timeout_job = true;
    fake_hw.late_completion = true;
    fake_hw.stop_stuck = true;
    fake_hw.task_flags = 0x20u; /* unrelated bit must survive */
    FakeHw_clearTrace();
    assert(FM_DspJobs_run(&job, &report) == FM_DspJobsStatus_TIMEOUT);
    assert(report.outputs_read == 0 && out_word == 0xDEADBEEFu);
    assert(report.regions_withheld == 1 && !FM_Memory_holds(blk, blk.address, blk.bytes));
    assert(!fake_hw.irq_registered && fake_hw.drv_state[0] == 0u);
    assert(fake_hw.core_resets == 2 && FakeHw_slotMatchesBackup());
    assert((fake_hw.task_flags & 0x10u) == 0u);
    assert((fake_hw.task_flags & 0x20u) == 0x20u);
    assert(fake_hw.sem_held == (FM_DSP_JOBS_XP4_KEEP_LOCK_AFTER_HANG != 0));

    /* IRQ unregistered before flag clear; core reset asserted after cancel. */
    idx_cancel = FakeHw_findOp(OP_IRQ_UNREG, 0);
    idx_reset = FakeHw_findOp(OP_CORE_RESET, idx_cancel);
    idx_clr = FakeHw_findOp(OP_FLAG_CLR, idx_reset);
    assert(idx_cancel >= 0 && idx_reset > idx_cancel && idx_clr > idx_reset);

    /* One event after lock settled and bit 0x10 cleared; subscriber gets LOST. */
    assert(change_events == 1);
    assert(sem_at_event == (FM_DSP_JOBS_XP4_KEEP_LOCK_AFTER_HANG != 0));
    assert((flags_at_event & 0x10u) == 0u);
    assert(nested_status == FM_DspJobsStatus_UNAVAILABLE && nested_report.detail == FM_DspJobsReason_LOST);

    /* Later call returns UNAVAILABLE (LOST) with zero touches. */
    FakeHw_clearTrace();
    assert(FM_DspJobs_run(&vadd, &report) == FM_DspJobsStatus_UNAVAILABLE);
    assert(report.detail == FM_DspJobsReason_LOST);
    assert(fake_hw.touches == 0 && fake_hw.sem_polls == 0 && fake_hw.flag_clears == 0);
    assert(change_events == 1);
}

int main(void)
{
    Test_powerOn();
    FakeHw_reset();
    initPrograms();
    TestMemory_lendFrom(TEST_UNCACHED);
    written_block = FM_Memory_reserveSession(STREAM_BYTES, 64, FM_MEMORY_DEVICE);
    assert(written_block.address);

    testStateAndRefusals();
    testUnavailableContextBusy();
    testVaddOrderAndFlagClear();
    testStartFailuresAndErrors();
    testStreamHandover();
    assert(change_events == 0);
    testTimeoutLateCompletionAndLatch();

    puts("OK: dsp-jobs/xp4 contract and register order");
    return 0;
}
