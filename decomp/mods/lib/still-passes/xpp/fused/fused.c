/* One traversal for the passes of a still (X-Processor Pro, one core).
 *
 * The chain in leased/chain.c gives each pass its own walk over the plane: 48 MB in and out of a 512 KB
 * cache for every pass and once more for every analysis. Here a band of rows goes through all
 * passes in order before the next band is loaded. Each pass keeps its own frontier: it can only
 * read rows that the pass before it has finished, and a sequential stage can hold rows back.
 *
 * CLARITY, HALATION and MIST FILTER analyse the whole picture as the passes before them left it.
 * Their analysis takes the finished rows of the current traversal (FM_StillPass.observe), and
 * their own change starts the next one. So the plane is written once, plus once for each of
 * these three that is on; the result has the bytes of the separate walks. */
#include "../include/fm_still_fused.h"

#if defined(__arm__) && !defined(__SOFTFP__)
#pragma GCC target("general-regs-only")
#endif

enum { STATE_BYTES = 64, STAGES = 2 };
typedef enum { UNPREPARED, ANALYSING, CHANGING, FINISHED } LanePhase;

typedef struct {
    const FM_StillPass *pass;
    void *slots[FM_STILL_MAX_SCRATCH];
    uint32_t observed, done[STAGES];
    uint8_t phase, stage_closed;
    bool prepared, changed;
    uint8_t state[STATE_BYTES] __attribute__((aligned(8)));
} Lane;

/* The still chain's gate admits one run at a time; its tasks' stacks are too small for this. */
static Lane lanes[FM_STILL_XPP_FUSED_PASSES];
static struct {
    const FM_StillXppStock *stock;
    FM_StillXppFusedCost *cost;
    uint32_t width, height, cpu_rows, cleaned;
} run;

static bool fits(const FM_StillPass *pass)
{
    if (pass->gather || pass->state_bytes > STATE_BYTES || pass->state_alignment > 8 || pass->stage_count > STAGES)
        return false;
    for (size_t i = 0; i < pass->stage_count; ++i)
        if (pass->stages[i].kind == FM_STILL_BAND)
            return false;
    for (size_t i = 0; i < pass->scratch_count; ++i)
        if (pass->scratch[i].per_band || pass->scratch[i].alignment > 64)
            return false;
    return true;
}

static size_t slot_bytes(const FM_StillPass *pass, size_t slot)
{
    return (pass->scratch[slot].bytes + 63u) & ~(size_t)63u;
}

size_t FM_StillXppFusedScratch(const FM_StillXppFusedPass *passes, size_t count)
{
    size_t bytes = 64;
    if (count > FM_STILL_XPP_FUSED_PASSES)
        return 0;
    for (size_t i = 0; i < count; ++i) {
        if (!passes[i].wanted)
            continue;
        if (!fits(passes[i].pass))
            return 0;
        for (size_t slot = 0; slot < passes[i].pass->scratch_count; ++slot)
            bytes += slot_bytes(passes[i].pass, slot);
    }
    return bytes;
}

static uint8_t *row_at(uint32_t y)
{
    return run.stock->plane->base + y * run.stock->plane->stride;
}

static FM_StillReadView finished_rows(uint32_t end)
{
    return (FM_StillReadView){row_at(0), run.stock->plane->stride, {0, 0, run.width, end}, {0, 1, 2, 3}};
}

static FM_StillWriteView writable(uint32_t first, uint32_t end)
{
    return (FM_StillWriteView){
        .pixels = first < end ? row_at(first) : NULL, .stride = run.stock->plane->stride,
        .rect = {0, first, run.width, end - first}, .packing = {0, 1, 2, 3},
    };
}

/* Before rows [first, ...) change. A pass that waited for the ones before it to finish starts at the
 * last band, over rows that this traversal has already sent to memory: they have to go again. */
static void touch(uint32_t first)
{
    if (first < run.cleaned)
        run.cleaned = first;
}

static bool pause_point(void)
{
    return run.stock->check_slice() == 0;
}

static unsigned int kib(uint32_t rows)
{
    return (rows * run.width * 2u + 1023u) >> 10;
}

/* Sequential stage: FM_StillSequentialFn's protocol against the rows [done, input). */
static bool sequential(Lane *lane, unsigned int index, uint32_t input)
{
    const FM_StillPass *pass = lane->pass;
    const FM_StillScratch scratch = {lane->slots, pass->scratch_count};
    while (!(lane->stage_closed >> index & 1u)) {
        uint32_t done = lane->done[index];
        /* An empty view only closes a finished stage or lets it retry at the end. */
        if (done == input && input < run.height)
            return true;
        if (!pause_point())
            return false;
        FM_StillWriteView view = writable(done, input);
        touch(done);
        FM_StillProgress step = pass->stages[index].run.sequential(pass->self, lane->state, &view, scratch);
        switch (step.action) {
        case FM_STILL_PROGRESS:
            if (step.done <= done || step.done > input)
                return false;
            lane->done[index] = step.done;
            run.cost->written_kib += kib(step.done - done);
            break;
        case FM_STILL_RETRY:
            if (step.done != done)
                return false;
            break;
        case FM_STILL_WAIT:
            return step.done == done && input < run.height;
        case FM_STILL_DONE:
            if (step.done != run.height || input != run.height)
                return false;
            lane->done[index] = run.height;
            lane->stage_closed |= 1u << index;
            break;
        default:
            return false;
        }
        lane->changed = true;
    }
    return true;
}

/* Take the lane's stages as far as the rows [0, input) allow; *output gets its finished rows. */
static bool change(Lane *lane, uint32_t input, uint32_t *output)
{
    const FM_StillPass *pass = lane->pass;
    const FM_StillScratch scratch = {lane->slots, pass->scratch_count};
    for (unsigned int i = 0; i < pass->stage_count; ++i) {
        const FM_StillStage *stage = &pass->stages[i];
        if (stage->kind == FM_STILL_SEQUENTIAL) {
            if (!sequential(lane, i, input))
                return false;
        } else if (lane->done[i] < input && (stage->kind == FM_STILL_ROW_LOCAL || input == run.height)) {
            if (!pause_point())
                return false;
            FM_StillWriteView view = writable(lane->done[i], input);
            touch(lane->done[i]);
            stage->run.rows(pass->self, lane->state, &view, scratch);
            run.cost->written_kib += kib(input - lane->done[i]);
            lane->done[i] = input;
            lane->changed = true;
        }
        input = lane->done[i];
    }
    if (input == run.height)
        lane->phase = FINISHED;
    *output = input;
    return true;
}

static void finish(Lane *lane, FM_StillOutcome outcome)
{
    lane->phase = FINISHED;
    if (lane->prepared && lane->pass->cleanup)
        lane->pass->cleanup(lane->pass->self, lane->state, outcome);
    lane->prepared = false;
}

static bool settle(Lane *lane, bool *apply)
{
    const FM_StillPass *pass = lane->pass;
    const FM_StillScratch scratch = {lane->slots, pass->scratch_count};
    const FM_StillReadView view = finished_rows(run.height);
    for (;;) {
        if (!pause_point())
            return false;
        FM_StillSettle result = pass->settle(pass->self, lane->state, &view, scratch);
        if (result == FM_STILL_AGAIN)
            continue;
        *apply = result == FM_STILL_APPLY;
        return result == FM_STILL_APPLY || result == FM_STILL_SKIP;
    }
}

static bool prepare(Lane *lane, const FM_StillShot *shot, const FM_StillDescription *description,
                    const void *settings)
{
    const FM_StillPass *pass = lane->pass;
    FM_StillShot own = *shot;
    size_t bytes[FM_STILL_MAX_SCRATCH];
    own.settings = settings;
    for (size_t i = 0; i < pass->scratch_count; ++i)
        bytes[i] = pass->scratch[i].bytes;
    lane->prepared = true;
    if (pass->prepare && !pass->prepare(pass->self, &own, description, lane->state, bytes))
        return false;
    for (size_t i = 0; i < pass->scratch_count; ++i) {
        if (bytes[i] > pass->scratch[i].bytes)
            return false;
        if (!bytes[i])
            lane->slots[i] = NULL;
    }
    return true;
}

/* Bring a lane into the traversal when its turn has come: after the passes before it have settled. */
static bool enter(Lane *lane, bool preceding_finished, const FM_StillShot *shot,
                  const FM_StillDescription *description, const void *settings)
{
    if (lane->phase != UNPREPARED || (lane->pass->prepare_after_preceding && !preceding_finished))
        return true;
    if (!prepare(lane, shot, description, settings)) {
        finish(lane, FM_STILL_DECLINED);
        return true;
    }
    if (!lane->pass->settle || lane->pass->settle_without_pixels) {
        bool apply = true;
        if (lane->pass->settle && !settle(lane, &apply))
            return false;
        if (!apply)
            finish(lane, FM_STILL_DECLINED);
        else
            lane->phase = CHANGING;
    } else {
        lane->phase = ANALYSING;
    }
    return true;
}

/* Feed finished rows to the analysis; at the last one, settle. The change, or after a refusal
 * the later passes, starts with the next traversal, band by band. */
static bool analyse(Lane *lane, uint32_t input)
{
    const FM_StillPass *pass = lane->pass;
    if (pass->observe && lane->observed < input) {
        if (!pause_point())
            return false;
        const FM_StillScratch scratch = {lane->slots, pass->scratch_count};
        const FM_StillReadView view = finished_rows(input);
        pass->observe(pass->self, lane->state, &view, run.height, scratch);
        run.cost->read_kib += kib(input - lane->observed);
        lane->observed = input;
    }
    if (input < run.height)
        return true;
    bool apply;
    if (!settle(lane, &apply))
        return false;
    if (apply)
        lane->phase = CHANGING;
    else
        finish(lane, FM_STILL_DECLINED);
    return true;
}

/* Rows the current traversal has finished go back to memory after their last writer. */
static void publish(uint32_t end)
{
    if (end > run.cleaned) {
        run.stock->maintain(run.stock->plane, run.cleaned, end, 0);
        run.cleaned = end;
    }
}

static bool band(size_t count, uint32_t input, const FM_StillXppFusedPass *passes, const FM_StillShot *shot,
                 const FM_StillDescription *description, bool *held, bool *wrote)
{
    bool preceding_finished = true;
    for (size_t i = 0; i < count && input; ++i) {
        Lane *lane = &lanes[i];
        if (!lane->pass || (lane->phase == FINISHED && !lane->prepared))
            continue;
        if (!enter(lane, preceding_finished, shot, description, passes[i].settings))
            return false;
        if (lane->phase == UNPREPARED) {
            *held = true;
            break;
        }
        if (lane->phase == ANALYSING) {
            if (!analyse(lane, input))
                return false;
            *held = true;
            break;
        }
        if (lane->phase == CHANGING) {
            *wrote = true;
            if (!change(lane, input, &input))
                return false;
        }
        if (lane->phase == FINISHED && lane->prepared)
            finish(lane, FM_STILL_COMPLETED);
        if (lane->phase != FINISHED)
            preceding_finished = false;
    }
    if (*wrote)
        publish(input);
    return true;
}

FM_StillResult FM_StillXppRunFused(const FM_StillXppStock *stock, const FM_StillXppFusedPass *passes, size_t count,
                                  unsigned char *scratch, const FM_StillShot *latched, unsigned int *taking,
                                  FM_StillXppFusedCost *cost)
{
    const struct xpp_still_plane *plane = stock->plane;
    FM_StillShot shot = *latched;
    shot.picture_id = (uintptr_t)plane->base;
    const FM_StillDescription description = {
        .width = plane->width, .height = plane->height,
        .saved = {0, 0, plane->width, plane->height}, .saved_scale_q12 = 4096,
        .kept = {0, 0, plane->width, plane->height},
    };
    run.stock = stock;
    run.cost = cost;
    run.width = plane->width;
    run.height = plane->height;
    run.cpu_rows = 0;
    *cost = (FM_StillXppFusedCost){0};
    *taking = 0;

    for (size_t i = 0; i < count; ++i) {
        Lane *lane = &lanes[i];
        FM_StillShot own = shot;
        own.settings = passes[i].settings;
        *lane = (Lane){0};
        if (!passes[i].wanted || !passes[i].pass->active(passes[i].pass->self, &own))
            continue;
        lane->pass = passes[i].pass;
        for (size_t slot = 0; slot < lane->pass->scratch_count; ++slot) {
            lane->slots[slot] = scratch;
            scratch += slot_bytes(lane->pass, slot);
        }
    }

    bool completed = true, held = true;
    while (completed && held) {
        bool wrote = false;
        held = false;
        run.cleaned = 0;
        bool any = false;
        for (size_t i = 0; i < count; ++i)
            any |= lanes[i].pass && !(lanes[i].phase == FINISHED && !lanes[i].prepared);
        if (!any)
            break;
        ++cost->traversals;
        for (uint32_t end = 0; completed && end < run.height;) {
            uint32_t rows = stock->strip_rows ? stock->strip_rows : 16;
            uint32_t first = end;
            end = run.height - end < rows ? run.height : end + rows;
            if (run.cpu_rows < end) {
                stock->maintain(plane, first, end, 1);
                run.cpu_rows = end;
            }
            held = false;
            completed = band(count, end, passes, &shot, &description, &held, &wrote);
        }
        cost->writing += wrote;
    }

    bool changed = false;
    for (size_t i = 0; i < count; ++i) {
        if (!lanes[i].pass)
            continue;
        if (lanes[i].prepared)
            finish(&lanes[i], FM_STILL_STOPPED);
        if (lanes[i].changed) {
            *taking |= 1u << i;
            changed = true;
        }
    }
    if (!completed)
        return FM_STILL_WITHHELD;
    return changed ? FM_STILL_APPLIED : FM_STILL_UNCHANGED;
}
