#include <string.h>
#include "picture.h"

/* The whole raster is present before any pass runs. There is no band walk,
 * checkpoint, original-row staging, or partial publication to the encoder. */
static bool scratch_at(const FM_StillExr2Picture *picture, const FM_StillPass *pass,
                       uint8_t *memory, uint32_t point, bool per_band, size_t band, void **slots)
{
    bool private_slot = false;
    for (size_t i = 0; i < pass->scratch_count; ++i) {
        const FM_StillScratchSpec *spec = &pass->scratch[i];
        const FM_StillScratchSlot *slot = &picture->slots[i];
        slots[i] = NULL;
        if (memory && slot->bytes && (per_band || !spec->per_band) &&
            FM_StillScratchPoint(spec->first) <= point && point <= FM_StillScratchPoint(spec->last)) {
            slots[i] = memory + slot->offset + (spec->per_band ? band * slot->bytes : 0);
            private_slot |= spec->per_band;
        }
    }
    return private_slot;
}

/* ---- A split sequential stage: walk 0 rows split..height-1, walk 1 rows 0..split-1. ---- */

typedef struct {
    uint32_t first, last, done;
    void *slots[FM_STILL_MAX_SCRATCH];
} __attribute__((aligned(FM_STILL_EXR2_LINE))) Walk;
_Static_assert(sizeof(Walk) % FM_STILL_EXR2_LINE == 0, "a walk owns whole lines: walk 1's is core 1's (owned[0])");

typedef struct {
    Walk walks[2]; /* first: each on its own lines, walk 1's written only by its worker */
    const FM_StillPass *pass;
    const FM_StillStage *stage;
    FM_StillExr2Picture *picture;
    void *state;
    size_t scratch_count;
    const uint8_t *below;
    uint32_t below_rows;
} Split;

static int step(void *context, unsigned int index, unsigned int *done)
{
    Split *split = context;
    Walk *walk = &split->walks[index];
    FM_StillWriteView view = FM_StillExr2WriteView(split->picture,
        (FM_StillRect){0, walk->done, split->picture->width, walk->last - walk->done});
    view.worker = index;
    view.first = walk->first;
    if (index) {
        view.below = split->below;
        view.below_rows = split->below_rows;
    }
    FM_StillProgress progress = split->stage->run.sequential(split->pass->self, split->state, &view,
                                                             (FM_StillScratch){walk->slots, split->scratch_count});
    int answer = -1;
    switch (progress.action) {
    case FM_STILL_DONE:
        answer = progress.done == walk->last ? 1 : -1;
        break;
    case FM_STILL_PROGRESS:
        if (progress.done > walk->done && progress.done <= walk->last) {
            walk->done = progress.done;
            answer = 0;
        }
        break;
    case FM_STILL_RETRY:
        answer = progress.done == walk->done ? 0 : -1;
        break;
    default:
        break;
    }
    *done = walk->done;
    return answer;
}
#ifdef __arm__
#include "fm_mod_declarations.h"
FM_CORE1_CODE(step);  /* walk 1, in lib/still-passes/exr2/workers's core1_split */
FM_CORE1_DISPATCH(step);  /* a sequential still stage with a margin */
#elif !defined(FM_CROSS_CORE)
#define FM_CROSS_CORE __attribute__((aligned(FM_STILL_EXR2_LINE)))
#endif

/* Core 1 writes walk 1 (through the job's context) and cleans it whole:
 * line-owned storage, each walk on lines of its own (decomp/mods/CROSS_CORE.md). */
static Split split FM_CROSS_CORE;

/* Core 1's share of a pass's rows, 256ths: the split row is searched for
 * from share/256 of the height. A pass splits at the middle until one of
 * its splits has measured the cores' speeds (FM_StillSplitJob.share), then
 * where that measurement puts it, kept within SHARE_MIN..SHARE_MAX so one
 * slow shot cannot leave a core nearly idle the next time. */
#define SHARE_MIDDLE 128u
#define SHARE_MIN 96u
#define SHARE_MAX 192u

static uint32_t share_of(const FM_StillExr2Picture *picture, const FM_StillPass *pass)
{
    for (size_t i = 0; i < sizeof picture->shares / sizeof *picture->shares; ++i)
        if (picture->shares[i].pass == pass)
            return picture->shares[i].share;
    return SHARE_MIDDLE;
}

static void measured_share(FM_StillExr2Picture *picture, const FM_StillPass *pass, uint32_t share)
{
    const size_t count = sizeof picture->shares / sizeof *picture->shares;
    size_t i;
    if (!share)
        return;
    for (i = 0; i < count && picture->shares[i].pass != pass; ++i)
        ;
    if (i == count) {
        i = picture->next_share % count;
        picture->next_share = (uint32_t)(i + 1u);
        picture->shares[i].pass = pass;
    }
    picture->shares[i].share = share < SHARE_MIN ? SHARE_MIN : share > SHARE_MAX ? SHARE_MAX : share;
}

/* The split row: from share/256 of the height (no lower than margin rows
 * above the end), with margin rows below it, where no cache line holds
 * pixels of both walks. Each core writes back whole lines of its
 * rows, so the line holding the row's first byte may hold the previous row's
 * padding but not its last pixel. A row starting a line qualifies, and so
 * does every row of RAW+JPEG's plane (X-E2S: 16 bytes into a line, 96 bytes
 * of padding a row). A plane with no such row runs on one core. */
static uint32_t split_row(const FM_StillExr2Picture *picture, uint32_t margin, uint32_t share)
{
    const uintptr_t row_bytes = 2u * picture->width;
    uint32_t start = (uint32_t)(((uint64_t)picture->height * share) >> 8);
    if (start + margin > picture->height)
        start = picture->height > margin ? picture->height - margin : 0;
    for (uint32_t row = start; row < start + 32u; ++row) {
        if (!row || row < margin || row + margin > picture->height)
            continue;
        uintptr_t first = (uintptr_t)(picture->pixels + row * picture->stride);
        uintptr_t above_last = first - picture->stride + row_bytes - 1u;
        if (above_last / FM_STILL_EXR2_LINE < first / FM_STILL_EXR2_LINE)
            return row;
    }
    return 0;
}

static bool split_sequential(const FM_StillPass *pass, const FM_StillStage *stage, FM_StillExr2Picture *picture,
                             void *state, uint8_t *memory, uint32_t point, uint8_t *below, uint32_t split_at)
{
    uint32_t row_bytes = 2u * picture->width;
    split = (Split){
        .walks = {{.first = split_at, .last = picture->height, .done = split_at}, {.first = 0, .last = split_at}},
        .pass = pass, .stage = stage, .picture = picture, .state = state,
        .scratch_count = pass->scratch_count, .below = below, .below_rows = stage->margin,
    };
    for (size_t w = 0; w < 2; ++w)
        scratch_at(picture, pass, memory, point, true, w, split.walks[w].slots);
    for (uint32_t r = 0; r < stage->margin; ++r)
        memcpy(below + r * row_bytes, picture->pixels + (split_at + r) * picture->stride, row_bytes);
    unsigned int done;
    if (step(&split, 0, &done) < 0)
        return false;
    struct FM_StillSplitJob job = {
        step, &split, split_at, picture->height, stage->margin, below, stage->margin * row_bytes,
        {{&split.walks[1], sizeof split.walks[1]}, {NULL, 0}}, 0,
    };
    uint8_t *start = NULL, *end = NULL;
    for (size_t i = 0; i < pass->scratch_count; ++i) {
        uint8_t *slot = split.walks[1].slots[i];
        if (pass->scratch[i].per_band && slot) {
            start = !start || slot < start ? slot : start;
            end = slot + picture->slots[i].bytes > end ? slot + picture->slots[i].bytes : end;
        }
    }
    job.owned[1].storage = start;
    job.owned[1].bytes = (unsigned int)(end - start);
    bool completed = picture->ops->run_split(picture->context, &job);
    measured_share(picture, pass, job.share);
    return completed;
}

static bool sequential(const FM_StillPass *pass, const FM_StillStage *stage,
                       FM_StillExr2Picture *picture, void *state, FM_StillScratch scratch)
{
    uint32_t done = 0;
    for (;;) {
        FM_StillRect rest = {0, done, picture->width, picture->height - done};
        FM_StillWriteView view = FM_StillExr2WriteView(picture, rest);
        FM_StillProgress progress = stage->run.sequential(pass->self, state, &view, scratch);
        switch (progress.action) {
        case FM_STILL_DONE: return progress.done == picture->height;
        case FM_STILL_PROGRESS:
            if (progress.done <= done || progress.done > picture->height)
                return false;
            done = progress.done;
            break;
        case FM_STILL_RETRY:
            if (progress.done != done)
                return false;
            break;
        default: return false;
        }
    }
}

static FM_StillOutcome execute(FM_StillExr2Picture *picture, const FM_StillPass *pass,
                              void *state, uint8_t *memory, uint8_t *below, uint32_t split_at, bool *changed)
{
    FM_StillRect raster = {0, 0, picture->width, picture->height};
    if (pass->settle) {
        FM_StillReadView view = FM_StillExr2ReadView(picture, raster);
        void *slots[FM_STILL_MAX_SCRATCH];
        scratch_at(picture, pass, memory, FM_STILL_SETTLE, false, 0, slots);
        FM_StillScratch scratch = {slots, pass->scratch_count};
        FM_StillSettle result;
        do {
            result = pass->settle(pass->self, state, &view, scratch);
        } while (result == FM_STILL_AGAIN);
        if (result != FM_STILL_APPLY)
            return result == FM_STILL_SKIP ? FM_STILL_DECLINED : FM_STILL_STOPPED;
    }
    for (uint16_t i = 0; i < pass->stage_count; ++i) {
        const FM_StillStage *stage = &pass->stages[i];
        bool local = stage->kind == FM_STILL_ROW_LOCAL;
        FM_StillRowWork work = {.self = pass->self, .state = state, .scratch_count = pass->scratch_count,
                                .rect = local && stage->per_pixel ? picture->kept : raster};
        bool private_slot = scratch_at(picture, pass, memory, 2u + i,
                                       local || stage->kind == FM_STILL_SEQUENTIAL, 0, work.slots);
        bool completed;
        switch (stage->kind) {
        case FM_STILL_ROW_LOCAL:
        case FM_STILL_ORDERED:
            work.run = stage->run.rows;
            if (local && stage->tile)
                work.tile = stage->tile(pass->self, state);
            if (local && !private_slot) {
                completed = picture->ops->run_rows(picture->context, &work);
            } else {
                FM_StillWriteView view = FM_StillExr2WriteView(picture, work.rect);
                FM_StillApplyRows(&work, &view);
                completed = true;
            }
            break;
        case FM_STILL_SEQUENTIAL:
            if (below && stage->margin)
                completed = split_sequential(pass, stage, picture, state, memory, 2u + i, below, split_at);
            else
                completed = sequential(pass, stage, picture, state,
                                       (FM_StillScratch){work.slots, work.scratch_count});
            break;
        default:
            return FM_STILL_STOPPED;
        }
        if (!picture->ops->finish(picture->context, completed))
            return FM_STILL_STOPPED;
        *changed = true;
    }
    return FM_STILL_COMPLETED;
}

FM_StillResult FM_StillRunExr2Raster(FM_StillExr2Picture *picture, const FM_StillPass *pass,
                                   const FM_StillShot *shot, const FM_StillDescription *description)
{
    if (!FM_StillValidDescription(description) || pass->gather ||
        pass->scratch_count > FM_STILL_MAX_SCRATCH)
        return FM_STILL_WITHHELD;
    if (!pass->active(pass->self, shot))
        return FM_STILL_UNCHANGED;
    picture->kept = description->kept;

    void *state = NULL;
    if (pass->state_bytes) {
        state = FM_StillExr2State(picture, pass->state_bytes, pass->state_alignment);
        if (!state)
            return FM_STILL_UNCHANGED;
        memset(state, 0, pass->state_bytes);
    }

    size_t sizes[FM_STILL_MAX_SCRATCH] = {0};
    for (size_t i = 0; i < pass->scratch_count; ++i)
        sizes[i] = pass->scratch[i].bytes;
    FM_StillOutcome outcome = FM_STILL_DECLINED;
    bool changed = false;
    if (!pass->prepare || pass->prepare(pass->self, shot, description, state, sizes)) {
        bool needs_scratch = false;
        for (size_t i = 0; i < pass->scratch_count; ++i)
            needs_scratch |= sizes[i] != 0;
        /* Two walks of a split sequential stage when the provider has a worker for them and memory for
         * both, else one. */
        uint32_t margin = 0, split_at = 0;
        for (uint16_t i = 0; i < pass->stage_count; ++i)
            if (pass->stages[i].kind == FM_STILL_SEQUENTIAL && pass->stages[i].margin > margin)
                margin = pass->stages[i].margin;
        if (margin && picture->ops->run_split)
            split_at = split_row(picture, margin, share_of(picture, pass));
        uint8_t *below = NULL;
        void *memory = NULL;
        if (split_at)
            memory = FM_StillExr2ReserveScratch(picture, pass->scratch, sizes, pass->scratch_count, 2,
                                                (size_t)margin * 2u * picture->width, &below);
        if (!memory && needs_scratch)
            memory = FM_StillExr2ReserveScratch(picture, pass->scratch, sizes, pass->scratch_count, 1, 0, &below);
        if (!needs_scratch || memory)
            outcome = execute(picture, pass, state, memory, below, split_at, &changed);
        if (memory)
            picture->ops->release(picture->context, memory, outcome);
    }
    if (pass->cleanup)
        pass->cleanup(pass->self, state, outcome);
    return outcome == FM_STILL_STOPPED ? FM_STILL_WITHHELD : changed ? FM_STILL_APPLIED : FM_STILL_UNCHANGED;
}
