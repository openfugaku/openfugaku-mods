/* Separate process for the failed-restore LOST latch test on dsp-jobs/xp4. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "fake_hw.h"
#include "fm_dsp_jobs.h"
#include "fm_dsp_jobs_xp4.h"
#include "support.h"
#include "x70_checksum.h"

static uint8_t owned_code[32];
static uint32_t out_bytes[1] = {4u};
static uint32_t out_addrs[1] = {0x0080u};
static struct FM_DspJobsXp4CopyRun copy_runs[1] = {{0u, 0u, 0x1000u}};
static struct FM_DspJobsXp4CodeRun code_runs[1] = {{0x1000u, owned_code, sizeof owned_code}};

static unsigned int changes;
static void onChanged(void) { ++changes; }
FM_ON(FM_DspJobsChanged, onChanged);

static void onGo(struct FakeHw *hw)
{
    uint32_t v = 0xCAFEBABEu;
    memcpy(hw->idm + out_addrs[0], &v, 4u);
}

int main(void)
{
    uint8_t buf[FM_DSP_JOBS_XP4_SLOT_BYTES];
    struct FM_DspJobsXp4Image img;
    struct FM_DspProgram prog;
    uint32_t out_word = 0;
    struct FM_DspJobsOutput out = {&out_word, sizeof out_word};
    struct FM_DspJob job;
    struct FM_DspJobsReport report;

    Test_powerOn();
    FakeHw_reset();
    memset(owned_code, 0x5Au, sizeof owned_code);
    memset(buf, 0, sizeof buf);
    memcpy(buf, fake_hw.donor, 0x1000u);
    memcpy(buf + 0x1000u, owned_code, sizeof owned_code);

    memset(&img, 0, sizeof img);
    img.image_bytes = FM_DSP_JOBS_XP4_DONOR_BYTES;
    img.donor_crc32 = x70_crc32(fake_hw.donor, FM_DSP_JOBS_XP4_DONOR_BYTES);
    img.composed_crc32 = x70_crc32(buf, img.image_bytes);
    img.output_addrs = out_addrs;
    img.copy_runs = copy_runs;
    img.copy_run_count = 1;
    img.code_runs = code_runs;
    img.code_run_count = 1;

    prog = (struct FM_DspProgram){
        .format = FM_DSP_JOBS_XP4_FORMAT,
        .output_count = 1,
        .output_bytes = out_bytes,
        .image = &img,
    };
    job = (struct FM_DspJob){.program = &prog, .outputs = &out, .output_count = 1, .deadline_ms = 50};

    fake_hw.on_go = onGo;
    fake_hw.corrupt_restore_always = true;
    fake_hw.task_flags = 0x20u;
    assert(FM_DspJobs_run(&job, &report) == FM_DspJobsStatus_LOST);
    assert(report.outputs_read == 1 && out_word == 0xCAFEBABEu);
    assert(!fake_hw.sem_held && !fake_hw.irq_registered);
    assert((fake_hw.task_flags & 0x10u) == 0u && (fake_hw.task_flags & 0x20u) == 0x20u);
    assert(changes == 1 && FM_DspJobs_state().lost && !FM_DspJobs_state().available);

    FakeHw_clearTrace();
    assert(FM_DspJobs_run(&job, &report) == FM_DspJobsStatus_UNAVAILABLE);
    assert(report.detail == FM_DspJobsReason_LOST && fake_hw.touches == 0 && fake_hw.sem_polls == 0);
    puts("OK: dsp-jobs/xp4 failed restore latch");
    return 0;
}
