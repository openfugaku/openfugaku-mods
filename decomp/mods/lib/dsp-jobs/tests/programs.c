/* Host-format programs (programs.h). */
#include <assert.h>
#include <string.h>

#include "fm_dsp_jobs_host.h"
#include "programs.h"

uint64_t test_stream_addresses[2];

static uint32_t word(const uint8_t *at, int index)
{
    uint32_t value;
    memcpy(&value, at + 4 * index, 4);
    return value;
}

static enum FM_DspJobsHostEnd vadd(struct FM_DspJobsHostCore *core)
{
    int i, words = (int)core->parameters[0];
    assert(core->parameter_count == 1 && words <= TEST_VADD_WORDS);
    for (i = 0; i < words; ++i) {
        uint32_t sum = word(core->inputs[0], i) + word(core->inputs[1], i);
        memcpy(core->outputs[0] + 4 * i, &sum, 4);
    }
    core->elapsed_ms = 1;
    return FM_DspJobsHostEnd_COMPLETE;
}

static enum FM_DspJobsHostEnd vaddError(struct FM_DspJobsHostCore *core)
{
    vadd(core);
    return FM_DspJobsHostEnd_ERROR;
}

static enum FM_DspJobsHostEnd stream(struct FM_DspJobsHostCore *core)
{
    uint32_t bytes = core->parameters[0], sum = 0, i;
    const uint8_t *from = FM_DspJobsHost_memory(core->regions[0], bytes);
    uint8_t *to = FM_DspJobsHost_memory(core->regions[1], bytes);
    assert(core->region_count == 2 && from && to);
    test_stream_addresses[0] = core->regions[0];
    test_stream_addresses[1] = core->regions[1];
    for (i = 0; i < bytes; ++i) {
        sum += from[i];
        to[i] = (uint8_t)~from[i];
    }
    memcpy(core->outputs[0], &sum, 4);
    core->elapsed_ms = 2;
    return FM_DspJobsHostEnd_COMPLETE;
}

static enum FM_DspJobsHostEnd spin(struct FM_DspJobsHostCore *core)
{
    int i;
    for (i = 0; i < core->region_count; ++i) {
        uint8_t *at = FM_DspJobsHost_memory(core->regions[i], TEST_STREAM_BYTES);
        assert(at);
        memset(at, 0xee, TEST_STREAM_BYTES);
    }
    memset(core->outputs[0], 0xee, 4);
    core->late_completion = true;
    return FM_DspJobsHostEnd_NEVER;
}

static enum FM_DspJobsHostEnd slow(struct FM_DspJobsHostCore *core)
{
    uint8_t *at = FM_DspJobsHost_memory(core->regions[0], TEST_STREAM_BYTES);
    assert(at);
    memset(at, 0xdd, TEST_STREAM_BYTES);
    memset(core->outputs[0], 0xdd, 4);
    core->elapsed_ms = 50;
    return FM_DspJobsHostEnd_COMPLETE;
}

static const uint32_t vadd_bytes[] = {4 * TEST_VADD_WORDS, 4 * TEST_VADD_WORDS};
static const uint32_t word_bytes[] = {4};
static const enum FM_DspJobsAccess read_write[] = {FM_DspJobsAccess_DSP_READS, FM_DspJobsAccess_DSP_WRITES};
static const enum FM_DspJobsAccess both_write[] = {FM_DspJobsAccess_DSP_READS_WRITES, FM_DspJobsAccess_DSP_WRITES};
static const enum FM_DspJobsAccess writes[] = {FM_DspJobsAccess_DSP_READS_WRITES};
static const enum FM_DspJobsAccess nine_reads[] = {
    FM_DspJobsAccess_DSP_READS, FM_DspJobsAccess_DSP_READS, FM_DspJobsAccess_DSP_READS,
    FM_DspJobsAccess_DSP_READS, FM_DspJobsAccess_DSP_READS, FM_DspJobsAccess_DSP_READS,
    FM_DspJobsAccess_DSP_READS, FM_DspJobsAccess_DSP_READS, FM_DspJobsAccess_DSP_READS,
};
static const uint32_t oversized_bytes[] = {FM_DSP_JOBS_HOST_LOCAL_BYTES, 64};

static const struct FM_DspJobsHostImage vadd_image = {vadd};
static const struct FM_DspJobsHostImage vadd_error_image = {vaddError};
static const struct FM_DspJobsHostImage stream_image = {stream};
static const struct FM_DspJobsHostImage spin_image = {spin};
static const struct FM_DspJobsHostImage slow_image = {slow};

const struct FM_DspProgram FM_DspProgram_vadd = {FM_DSP_JOBS_HOST_FORMAT, 1, 2, vadd_bytes, 1, vadd_bytes, 0, 0,
                                                 &vadd_image};
const struct FM_DspProgram FM_DspProgram_vaddError = {FM_DSP_JOBS_HOST_FORMAT, 1, 2, vadd_bytes, 1, vadd_bytes, 0,
                                                      0, &vadd_error_image};
const struct FM_DspProgram FM_DspProgram_stream = {FM_DSP_JOBS_HOST_FORMAT, 1, 0, 0, 1, word_bytes, 2, read_write,
                                                   &stream_image};
const struct FM_DspProgram FM_DspProgram_spin = {FM_DSP_JOBS_HOST_FORMAT, 0, 0, 0, 1, word_bytes, 2, both_write,
                                                 &spin_image};
const struct FM_DspProgram FM_DspProgram_slow = {FM_DSP_JOBS_HOST_FORMAT, 0, 0, 0, 1, word_bytes, 1, writes,
                                                 &slow_image};
const struct FM_DspProgram FM_DspProgram_none = {0, 1, 2, vadd_bytes, 1, vadd_bytes, 0, 0, 0};
const struct FM_DspProgram FM_DspProgram_foreign = {0x5248544fu, 1, 2, vadd_bytes, 1, vadd_bytes, 0, 0,
                                                    &vadd_image};
const struct FM_DspProgram FM_DspProgram_oversized = {FM_DSP_JOBS_HOST_FORMAT, 1, 2, oversized_bytes, 1,
                                                      vadd_bytes, 0, 0, &vadd_image};
const struct FM_DspProgram FM_DspProgram_wide = {FM_DSP_JOBS_HOST_FORMAT, 0, 0, 0, 0, 0, 9, nine_reads,
                                                 &vadd_image};
