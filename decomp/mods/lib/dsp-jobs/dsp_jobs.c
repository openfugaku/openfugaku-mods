/* The checks every DSP job passes before a provider touches anything, the
 * cache handoff of its regions, and the session's loss of the DSP. */
#include <stdint.h>

#include "fm_caches.h"
#include "fm_dsp_jobs.h"
#include "fm_memory.h"
#include "fm_memory_map.h"
#include "target/fm_dsp_jobs_provider.h"

FM_NOTICE_EVENT_DEFINE(FM_DspJobsChanged)

/* Only the loss of the DSP changes the state: the provider's limits are the
 * same for the whole session. */
static uint32_t revision;
static bool lost;

/* A region the shared code accepted: its mapping and its DSP address. */
struct Checked {
    struct FM_MemoryMapRun run;
    uint64_t address;
};

static uint32_t longest(const struct FM_DspJobsProviderLimits *limits)
{
    return limits->longest_deadline_ms < FM_DSP_JOBS_LONGEST_DEADLINE_MS ? limits->longest_deadline_ms
                                                                         : FM_DSP_JOBS_LONGEST_DEADLINE_MS;
}

static uint32_t alignment(const struct FM_DspJobsProviderLimits *limits)
{
    return limits->region_alignment ? limits->region_alignment : 1u;
}

struct FM_DspJobsState FM_DspJobs_state(void)
{
    struct FM_DspJobsProviderLimits limits = FM_DspJobs_providerLimits();
    return (struct FM_DspJobsState){
        .revision = revision,
        .available = limits.available && !lost,
        .lost = lost,
        .dsp_writes_memory = limits.dsp_writes_memory,
        .longest_deadline_ms = longest(&limits),
        .region_alignment = alignment(&limits),
    };
}

static enum FM_DspJobsStatus answer(struct FM_DspJobsReport *report, enum FM_DspJobsStatus status,
                                    uint32_t detail, int index)
{
    report->status = status;
    report->detail = detail;
    report->index = index;
    return status;
}

static int listed(const void *list, int count)
{
    return count >= 0 && (count == 0 || list);
}

static int declared(const struct FM_DspProgram *program)
{
    return listed(program->input_bytes, program->input_count) &&
           listed(program->output_bytes, program->output_count) &&
           listed(program->region_access, program->region_count) && program->parameter_count >= 0;
}

static int writes(enum FM_DspJobsAccess access)
{
    return (access & FM_DspJobsAccess_DSP_WRITES) != 0;
}

static int cached(const struct FM_MemoryMapRun *run)
{
    return run->inner_cached || run->outer_cached;
}

/* The job against its program's declaration and the deadline limit: an
 * FM_DspJobsRule and the index it names, or 0. */
static uint32_t declarationRule(const struct FM_DspJob *job, uint32_t limit, int *index)
{
    const struct FM_DspProgram *program = job->program;
    int i;
    *index = -1;
    if (job->parameter_count != program->parameter_count || !listed(job->parameters, job->parameter_count))
        return FM_DspJobsRule_PARAMETERS;
    if (job->input_count != program->input_count || !listed(job->inputs, job->input_count))
        return FM_DspJobsRule_INPUT;
    for (i = 0; i < job->input_count; ++i) {
        if (job->inputs[i].data && job->inputs[i].bytes && job->inputs[i].bytes <= program->input_bytes[i]) continue;
        *index = i;
        return FM_DspJobsRule_INPUT;
    }
    if (job->output_count != program->output_count || !listed(job->outputs, job->output_count))
        return FM_DspJobsRule_OUTPUT;
    for (i = 0; i < job->output_count; ++i) {
        if (job->outputs[i].data && job->outputs[i].bytes && job->outputs[i].bytes <= program->output_bytes[i])
            continue;
        *index = i;
        return FM_DspJobsRule_OUTPUT;
    }
    if (job->region_count != program->region_count || job->region_count > FM_DSP_JOBS_MOST_REGIONS ||
        !listed(job->regions, job->region_count))
        return FM_DspJobsRule_REGION;
    for (i = 0; i < job->region_count; ++i) {
        const struct FM_DspJobsRegion *region = &job->regions[i];
        uintptr_t start = (uintptr_t)region->storage;
        if (!start || !region->bytes || region->bytes - 1u > UINTPTR_MAX - start ||
            region->access != program->region_access[i]) {
            *index = i;
            return FM_DspJobsRule_REGION;
        }
    }
    if (!job->deadline_ms || job->deadline_ms > limit) return FM_DspJobsRule_DEADLINE;
    return 0;
}

/* One region's mapping as memory-map describes it now: an FM_DspJobsRule or 0. */
static uint32_t mappingRule(const struct FM_DspJobsRegion *region, struct FM_MemoryMapRun *run)
{
    struct FM_MemoryMapRun rest;
    if (!FM_MemoryMap_describe(region->storage, region->bytes, run)) return FM_DspJobsRule_MAPPING_UNKNOWN;
    if (!run->mapped) return FM_DspJobsRule_UNMAPPED;
    if (run->bytes < region->bytes) {
        if (!FM_MemoryMap_describe((const uint8_t *)region->storage + run->bytes, region->bytes - run->bytes, &rest))
            return FM_DspJobsRule_MAPPING_UNKNOWN;
        return rest.mapped ? FM_DspJobsRule_NOT_CONTIGUOUS : FM_DspJobsRule_UNMAPPED;
    }
    if (!run->normal) return FM_DspJobsRule_DEVICE_MEMORY;
    if (!run->readable) return FM_DspJobsRule_NOT_READABLE;
    if (writes(region->access) && !run->writable) return FM_DspJobsRule_NOT_WRITABLE;
    return 0;
}

/* Every region: its alignment, its overlap with the earlier ones, its
 * mapping, its DSP address and, when the DSP writes it, its block. An
 * FM_DspJobsRule and the region's index, or 0. */
static uint32_t regionRule(const struct FM_DspJob *job, const struct FM_DspJobsProviderLimits *limits,
                           struct Checked *checked, int *index)
{
    uint32_t mask = alignment(limits) - 1u, rule;
    int i, j;
    for (i = 0; i < job->region_count; ++i) {
        const struct FM_DspJobsRegion *region = &job->regions[i];
        uintptr_t start = (uintptr_t)region->storage;
        *index = i;
        if ((start & mask) || (region->bytes & mask)) return FM_DspJobsRule_ALIGNMENT;
        for (j = 0; j < i; ++j) {
            uintptr_t other = (uintptr_t)job->regions[j].storage;
            if (start - other < job->regions[j].bytes || other - start < region->bytes)
                return FM_DspJobsRule_OVERLAP;
        }
        if (writes(region->access) && !limits->dsp_writes_memory) return FM_DspJobsRule_WRITES;
        rule = mappingRule(region, &checked[i].run);
        if (rule) return rule;
        if (!FM_DspJobs_providerAddress(region, checked[i].run.physical, &checked[i].address))
            return FM_DspJobsRule_ADDRESS;
        if (writes(region->access) && !FM_Memory_holds(region->block, region->storage, region->bytes))
            return FM_DspJobsRule_NOT_HELD;
    }
    *index = -1;
    return 0;
}

/* Hands each cached region to the DSP (clean and invalidate) or takes back
 * each cached region it wrote (invalidate). */
static void handOver(const struct FM_DspJob *job, const struct Checked *checked, enum FM_CachesKind kind)
{
    int i;
    for (i = 0; i < job->region_count; ++i) {
        const struct FM_DspJobsRegion *region = &job->regions[i];
        if (!cached(&checked[i].run)) continue;
        if (kind == FM_CACHES_INVALIDATE && !writes(region->access)) continue;
        FM_Caches_transfer(region->storage, region->bytes, kind, FM_CACHES_NONE);
    }
}

/* After a hang the DSP may still be writing: every block it could write
 * stays out of memory's hands for the session. */
static int withhold(const struct FM_DspJob *job)
{
    int i, withheld = 0;
    for (i = 0; i < job->region_count; ++i)
        if (writes(job->regions[i].access) && FM_Memory_withhold(job->regions[i].block)) ++withheld;
    return withheld;
}

enum FM_DspJobsStatus FM_DspJobs_run(const struct FM_DspJob *job, struct FM_DspJobsReport *report)
{
    struct FM_DspJobsReport ignored;
    struct FM_DspJobsProviderLimits limits;
    struct Checked checked[FM_DSP_JOBS_MOST_REGIONS];
    uint64_t addresses[FM_DSP_JOBS_MOST_REGIONS];
    struct FM_DspJobsProviderJob provider;
    enum FM_DspJobsStatus status;
    uint32_t rule;
    int index, i;

    if (!report) report = &ignored;
    *report = (struct FM_DspJobsReport){.status = FM_DspJobsStatus_REFUSED, .index = -1};
    if (lost) return answer(report, FM_DspJobsStatus_UNAVAILABLE, FM_DspJobsReason_LOST, -1);
    limits = FM_DspJobs_providerLimits();
    if (!limits.available) return answer(report, FM_DspJobsStatus_UNAVAILABLE, FM_DspJobsReason_NO_DSP, -1);
    if (!FM_DspJobs_providerMayBlock()) return answer(report, FM_DspJobsStatus_CONTEXT, 0, -1);
    if (!job || !job->program || !declared(job->program))
        return answer(report, FM_DspJobsStatus_REFUSED, FM_DspJobsRule_JOB, -1);
    if (!job->program->format || !FM_DspJobs_providerRuns(job->program))
        return answer(report, FM_DspJobsStatus_UNAVAILABLE, FM_DspJobsReason_NO_IMAGE, -1);
    rule = declarationRule(job, longest(&limits), &index);
    if (!rule) rule = regionRule(job, &limits, checked, &index);
    if (rule) return answer(report, FM_DspJobsStatus_REFUSED, rule, index);

    for (i = 0; i < job->region_count; ++i) addresses[i] = checked[i].address;
    if (!limits.cleans_caches_at_start) handOver(job, checked, FM_CACHES_CLEAN_INVALIDATE);
    provider = (struct FM_DspJobsProviderJob){.job = job, .addresses = addresses};
    status = FM_DspJobs_providerRun(&provider, report);
    report->status = status;
    report->index = -1;

    if (status == FM_DspJobsStatus_TIMEOUT) {
        report->outputs_read = 0;
        report->regions_withheld = withhold(job);
    } else if (status == FM_DspJobsStatus_OK || status == FM_DspJobsStatus_ENDED_WITH_ERROR ||
               status == FM_DspJobsStatus_LOST) {
        handOver(job, checked, FM_CACHES_INVALIDATE);
    }
    if (status == FM_DspJobsStatus_TIMEOUT || status == FM_DspJobsStatus_LOST) {
        lost = true;
        ++revision;
        FM_DspJobsChanged_emit();
    }
    return status;
}
