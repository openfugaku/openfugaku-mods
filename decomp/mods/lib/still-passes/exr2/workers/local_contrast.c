/* EXR II CLARITY worker: preserve the established CPU0/core-1 analysis split
 * and the core-1 row bands used by the X70 developed-plane provider. */
#include "fm_camera_state.h"
#include "../include/fm_still_exr2.h"
#include "../../include/fm_still_clarity.h"
#include "x70mod.h"
#include "x70_clarity.h"
#include "../../include/fm_still_plane_rows.h"
#include "x70_core1_caches.h"
#include "fm_core_jobs.h"
#include "fm_core1_hand_back.h"
#include "x70_effect_arena.h"
#include "../include/x70_still_passes.h"
#include "fm_look_order.h"
#include <target/fm_picture_metadata_port.h>

#define LINE 32u
#define ANALYSIS_TICKS 11u

X70_SHARED unsigned int clarity_shots, clarity_last_status, clarity_last_width, clarity_last_value;
X70_SHARED unsigned int clarity_last_core1_bands, clarity_last_shift, clarity_last_zoom;
X70_SHARED struct FM_CoreJob clarity_analysis_core1;

/* Core 1's output: whole lines (FM_CROSS_CORE), so sizeof covers exactly the lines it cleans. */
struct clarity_core1_means {
    unsigned int sums[X70_CLARITY_MAX_COLUMNS];
    unsigned int chroma[2 * (X70_CLARITY_MAX_COLUMNS + 1)];
    unsigned short terms[256];
    unsigned short means[(X70_CLARITY_MAX_ROWS + 1) / 2 * X70_CLARITY_MAX_COLUMNS];
} __attribute__((aligned(LINE)));

struct clarity_memory {
    struct x70_clarity_shot shot __attribute__((aligned(LINE)));
    struct x70_clarity_scratch scratch __attribute__((aligned(LINE)));
    struct clarity_core1_means core1 __attribute__((aligned(LINE)));
};

struct clarity_means_job {
    unsigned int nonce;
    const unsigned char *data;
    unsigned int width, height, stride, shift, first, end;
    struct clarity_core1_means *out;
};

static unsigned int means_job(unsigned int payload, unsigned char length);

_Static_assert(sizeof(struct clarity_memory) <= X70_EFFECT_CLARITY_BYTES,
               "the EXR II arena holds the CLARITY work");

typedef struct {
    FM_StillRect crop;
    unsigned int zoom;   /* x70_clarity_picture_zoom of the plane at the saved scale */
    int value;
} ClarityShot;

typedef int (*ValueFn)(FM_StillOrigin);
static ValueFn value_for_origin;
static int last_latched_value;
#if FM_PICTURE_METADATA_NATIVE
static int submitted_conversion_value;
#endif

static int analyze(struct clarity_memory *memory, const unsigned char *data, unsigned int width,
                   unsigned int height, unsigned int stride, unsigned int zoom, int value)
{
    struct x70_clarity_shot *shot = &memory->shot;
    struct clarity_core1_means *core1 = &memory->core1;
    unsigned int split, nonce = 0, columns, t;

    if (((uintptr_t)data & 3u) || (stride & 3u) || stride < width * 2u ||
        x70_clarity_geometry(width, height, shot))
        return -22;
    shot->zoom = zoom;
    for (t = 0; t < 256; ++t)
        memory->scratch.terms[t] = 0;
    columns = shot->columns;
    split = shot->rows - shot->rows / 2;
    if (!FM_CoreJobs_quarantined(&clarity_analysis_core1) && split < shot->rows) {
        FM_Caches_transfer(core1, sizeof(*core1), FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
        struct clarity_means_job job = {0, data, width, height, stride, shot->shift, split, shot->rows, core1};
        nonce = FM_CoreJobs_submit(&clarity_analysis_core1, means_job, &job, sizeof job);
    }

    x70_clarity_means(data, width, height, stride, shot->shift, 0, nonce ? split : shot->rows,
                      shot->base, memory->scratch.sums, memory->scratch.chroma, memory->scratch.terms);
    if (x70_clarity_table(value, shot))
        return -22;
    if (nonce) {
        unsigned short *means = shot->base + split * columns;
        unsigned int i, count = (shot->rows - split) * columns;
        if (FM_CoreJobs_joinWithin(&clarity_analysis_core1, nonce, ANALYSIS_TICKS) == 1) {
            FM_Caches_transfer(core1, sizeof(*core1), FM_CACHES_INVALIDATE, FM_CACHES_NONE);
            for (i = 0; i < count; ++i)
                means[i] = core1->means[i];
            for (i = 0; i < 256; ++i)
                memory->scratch.terms[i] = (unsigned short)(memory->scratch.terms[i] + core1->terms[i]);
        } else {
            x70_clarity_means(data, width, height, stride, shot->shift, split, shot->rows, means,
                              memory->scratch.sums, memory->scratch.chroma, memory->scratch.terms);
            if (clarity_analysis_core1.stalled)
                x70_effect_arena_quarantine(X70_EFFECT_CLARITY, core1, sizeof(*core1),
                                             &clarity_analysis_core1);
        }
    }
    x70_clarity_base(data, stride, shot, &memory->scratch);
    x70_clarity_gray(value, shot);
    return 0;
}

static unsigned int means_job(unsigned int payload, unsigned char length)
{
    const struct clarity_means_job *job = (const struct clarity_means_job *)payload;
    unsigned int cell, columns, cy, y, y1, step, i;
    if (length != sizeof(*job) || !FM_CoreJobs_claim(&clarity_analysis_core1, job->nonce))
        return 0;
    FM_Core1Caches_drop();
    cell = 1u << job->shift;
    columns = (job->width + cell - 1) >> job->shift;
    step = job->shift == 5 ? 4 : 1;
    for (i = 0; i < 256; ++i)
        job->out->terms[i] = 0;
    for (cy = job->first; cy < job->end; ++cy) {
        for (y = cy << job->shift, y1 = y + cell < job->height ? y + cell : job->height;
             y < y1; y += step)
            FM_Caches_transferEnclosing(job->data + y * job->stride, job->width * 2, FM_CACHES_INVALIDATE,
                                        FM_CACHES_NONE);   /* stock plane rows */
        if (cy + 1 == job->end)
            FM_Caches_transferEnclosing(job->data + (job->height - 1) * job->stride, job->width * 2,
                                        FM_CACHES_INVALIDATE, FM_CACHES_NONE);
        x70_clarity_means(job->data, job->width, job->height, job->stride, job->shift, cy, cy + 1,
                          job->out->means + (cy - job->first) * columns, job->out->sums,
                          job->out->chroma, job->out->terms);
    }
    FM_Caches_transfer(job->out, sizeof(*job->out), FM_CACHES_CLEAN, FM_CACHES_NONE);
    FM_Core1Caches_finish(&clarity_analysis_core1, job->nonce);
    return 0;
}

const void *FM_StillClaritySubmitted(void)
{
#if FM_PICTURE_METADATA_NATIVE
    submitted_conversion_value = value_for_origin ? value_for_origin(FM_STILL_RAW_CONVERSION) : 0;
    return &submitted_conversion_value;
#else
    return NULL;
#endif
}

int FM_StillClarityWanted(void)
{
    return 1;
}

const void *FM_StillClarityLatch(const FM_StillShot *shot)
{
    static int value;
#if FM_PICTURE_METADATA_NATIVE
    /* This provider assigns conversion origin only to the claimed request. */
    if (shot->origin == FM_STILL_RAW_CONVERSION)
        value = submitted_conversion_value;
    else
#endif
        value = value_for_origin ? value_for_origin(shot->origin) : 0;
    last_latched_value = value;
    return value ? &value : NULL;
}

static bool active(void *self, const FM_StillShot *shot)
{
    (void)self;
    int value = shot->settings ? *(const int *)shot->settings : 0;
    return value != 0 && value >= X70_CLARITY_MIN && value <= X70_CLARITY_MAX;
}

static bool prepare(void *self, const FM_StillShot *shot, const FM_StillDescription *description,
                    void *state, size_t *scratch_bytes)
{
    (void)self;
    (void)scratch_bytes;
    ClarityShot *run = state;
    run->crop = description->saved;
    run->zoom = x70_clarity_picture_zoom(description->width, description->height, description->saved_scale_q12);
    run->value = shot->settings ? *(const int *)shot->settings : 0;
    ++clarity_shots;
    clarity_last_width = run->crop.width;
    clarity_last_value = (unsigned int)run->value;
    clarity_last_zoom = description->saved_scale_q12;
    clarity_last_status = 7;
    return true;
}

static FM_StillSettle settle(void *self, void *state, const FM_StillReadView *view,
                             FM_StillScratch scratch)
{
    (void)self;
    const ClarityShot *run = state;
    struct clarity_memory *memory = scratch.slots[0];
    const uint8_t *data = view->pixels + run->crop.y * view->stride + run->crop.x * 2u;
    FM_Core1Caches_drop();
    FM_StillPlaneRows_transfer(data - run->crop.x * 2u, run->crop.height, (unsigned int)view->stride,
                               FM_CACHES_CLEAN_INVALIDATE);
    if (analyze(memory, data, run->crop.width, run->crop.height, (unsigned int)view->stride, run->zoom, run->value)) {
        clarity_last_status = 5;
        return FM_STILL_SKIP;
    }
    clarity_last_shift = memory->shot.shift;
    return FM_STILL_APPLY;
}

static void rows(void *self, const void *state, const FM_StillWriteView *view, FM_StillScratch scratch)
{
    (void)self;
    const ClarityShot *run = state;
    const struct clarity_memory *memory = scratch.slots[0];
    uint32_t first = view->rect.y, last = first + view->rect.height;
    if (first < run->crop.y)
        first = run->crop.y;
    if (last > run->crop.y + run->crop.height)
        last = run->crop.y + run->crop.height;
    if (first < last)
        x70_clarity_rows(&memory->shot,
            view->pixels + (first - view->rect.y) * view->stride + run->crop.x * 2u,
            last - first, (unsigned int)view->stride, first - run->crop.y);
}

static void run_finished(const struct FM_StillRunFinished *run)
{
    struct x70_still_fused by;
    if (run->encoded_again) {
        if (last_latched_value)
            clarity_last_status = 6;
    } else if (FM_StillExr2Traversal(FM_LOOK_LOCAL_CONTRAST, &by)) {
        clarity_last_core1_bands = by.core1_rows;
        clarity_last_status = by.status == 0 ? 0 : by.status == 1 ? 3 : 4;
    }
}
FM_ON(FM_StillRunFinished, run_finished);

static const FM_StillScratchSpec working[] = {
    {sizeof(struct clarity_memory), LINE, {FM_STILL_SETTLE, 0}, {FM_STILL_CHANGE, 0}, false},
};
static const FM_StillStage stages[] = {
    {.kind = FM_STILL_ROW_LOCAL, .run.rows = rows},
};
const FM_StillPass FM_StillClarityPass = {
    .active = active,
    .prepare = prepare,
    .settle = settle,
    .state_bytes = sizeof(ClarityShot),
    .state_alignment = __alignof__(ClarityShot),
    .scratch = working,
    .scratch_count = 1,
    .stages = stages,
    .stage_count = 1,
};

void FM_StillClarityUse(uint32_t owner, FM_StillClarityValue value)
{
    (void)owner;
    value_for_origin = value;
}

void FM_StillClarityChanged(void)
{
}

int FM_StillClarityExifValue(int current, int raw)
{
    return FM_CameraState_mode() == FM_CAMERA_STATE_REC ? current : raw;
}
