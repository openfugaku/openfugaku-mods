#include "target/fm_still_compile.h" /* before any function: the caller's register rules */
#include "include/fm_still_provider.h"

#define FM_STILL_CHAIN_MAX 32
#define FM_STILL_NO_BAND SIZE_MAX

static bool power_of_two(size_t value)
{
    return value && !(value & (value - 1));
}

static uint32_t step_number(FM_StillStep step)
{
    return step.phase == FM_STILL_CHANGE ? 2u + step.stage : (uint32_t)step.phase;
}

static bool valid_step(const FM_StillPass *pass, FM_StillStep step)
{
    switch (step.phase) {
    case FM_STILL_GATHER: return pass->gather && !step.stage;
    case FM_STILL_SETTLE: return pass->settle && !step.stage;
    case FM_STILL_CHANGE: return step.stage < pass->stage_count;
    }
    return false;
}

static bool valid_stage(const FM_StillStage *stage)
{
    if ((stage->margin && stage->kind != FM_STILL_BAND && stage->kind != FM_STILL_SEQUENTIAL) ||
        ((stage->accepts_native_packing || stage->per_pixel) && stage->kind != FM_STILL_ROW_LOCAL))
        return false;
    switch (stage->kind) {
    case FM_STILL_ROW_LOCAL:
    case FM_STILL_ORDERED: return stage->run.rows != NULL;
    case FM_STILL_BAND: return stage->run.band != NULL;
    case FM_STILL_SEQUENTIAL: return stage->run.sequential != NULL;
    }
    return false;
}

static bool valid_pass(const FM_StillProvider *provider, const FM_StillPass *pass)
{
    if (!pass || !pass->active || (pass->state_bytes && !power_of_two(pass->state_alignment)) ||
        pass->scratch_count > FM_STILL_MAX_SCRATCH || (pass->scratch_count && !pass->scratch) ||
        (pass->stage_count && !pass->stages) || (pass->merge && !pass->gather) ||
        (pass->observe && !pass->settle) ||
        (pass->gather && !provider->gather))
        return false;

    for (size_t i = 0; i < pass->stage_count; ++i)
        if (!valid_stage(&pass->stages[i]) ||
            (pass->stages[i].kind == FM_STILL_BAND && !provider->change_band))
            return false;

    for (size_t i = 0; i < pass->scratch_count; ++i) {
        const FM_StillScratchSpec *slot = &pass->scratch[i];
        if (!power_of_two(slot->alignment) || !valid_step(pass, slot->first) ||
            !valid_step(pass, slot->last) || step_number(slot->first) > step_number(slot->last))
            return false;
    }
    return true;
}

FM_StillRegistration FM_StillInsert(FM_StillChain *chain, FM_StillEntry incoming)
{
    FM_StillRegistration refusal = FM_STILL_REGISTERED;
    size_t position = 0;
    if (chain->sealed) {
        refusal = FM_STILL_REGISTRATION_CLOSED;
    } else if (!incoming.owner || !valid_pass(chain->provider, incoming.pass)) {
        refusal = FM_STILL_INVALID;
    } else {
        for (size_t i = 0; i < chain->count; ++i) {
            const FM_StillEntry *entry = &chain->entries[i];
            if (entry->pass == incoming.pass) {
                refusal = FM_STILL_DUPLICATE;
                break;
            }
            if (entry->order == incoming.order)
                refusal = FM_STILL_KEY_TAKEN;
            if (entry->order < incoming.order)
                ++position;
        }
    }
    if (refusal == FM_STILL_REGISTERED &&
        (chain->count >= chain->capacity || chain->count >= FM_STILL_CHAIN_MAX))
        refusal = FM_STILL_FULL;
    if (refusal != FM_STILL_REGISTERED) {
        if (chain->refusals < SIZE_MAX)
            ++chain->refusals;
        return refusal;
    }

    for (size_t i = chain->count; i > position; --i)
        chain->entries[i] = chain->entries[i - 1];
    chain->entries[position] = incoming;
    ++chain->count;
    return FM_STILL_REGISTERED;
}

FM_StillRegistration FM_StillRegister(FM_StillChain *chain, uint32_t owner, uint32_t order,
                                      const FM_StillPass *pass)
{
    return FM_StillInsert(chain, (FM_StillEntry){.pass = pass, .owner = owner, .order = order});
}

FM_StillRegistration FM_StillEnroll(FM_StillChain *chain, const FM_StillFeature *feature)
{
    return FM_StillInsert(chain, (FM_StillEntry){
        .pass = feature->pass, .owner = feature->owner, .order = feature->order, .feature = feature,
    });
}

bool FM_StillOffersRawConversion(const FM_StillChain *chain)
{
    return chain->provider->offers_raw_conversion;
}

typedef struct {
    const FM_StillProvider *provider;
    void *self;
    FM_StillRect raster;
    uint32_t band_rows;
    size_t bands;
    FM_StillRect kept; /* a per_pixel stage's raster */
} FM_StillPicture;

typedef struct FM_StillPassRun {
    const FM_StillPicture *picture;
    const FM_StillPass *pass;
    void *state;
    size_t bytes[FM_STILL_MAX_SCRATCH];
    void *lease;
} FM_StillPassRun;

static FM_StillScratch scratch_view(const FM_StillPassRun *run, FM_StillStep step,
                                    size_t band, bool private_only, void **slots)
{
    const FM_StillPicture *picture = run->picture;
    uint32_t point = step_number(step);
    for (size_t i = 0; i < run->pass->scratch_count; ++i) {
        const FM_StillScratchSpec *slot = &run->pass->scratch[i];
        slots[i] = NULL;
        if (!run->bytes[i] || point < step_number(slot->first) || point > step_number(slot->last))
            continue;
        if (slot->per_band ? band == FM_STILL_NO_BAND : private_only)
            continue;
        slots[i] = picture->provider->scratch_slot(picture->self, run->lease, i,
                                                    slot->per_band ? band : 0);
    }
    return (FM_StillScratch){slots, run->pass->scratch_count};
}

static FM_StillRect rows(const FM_StillPicture *picture, uint32_t first, uint32_t count)
{
    return (FM_StillRect){0, first, picture->raster.width, count};
}

static FM_StillRect band_rect(const FM_StillPicture *picture, size_t band)
{
    uint32_t first = (uint32_t)band * picture->band_rows;
    uint32_t left = picture->raster.height - first;
    return rows(picture, first, left < picture->band_rows ? left : picture->band_rows);
}

static bool checkpoint(const FM_StillPicture *picture)
{
    return !picture->provider->checkpoint || picture->provider->checkpoint(picture->self);
}

static bool gather_band(void *work, size_t band)
{
    const FM_StillPassRun *run = work;
    const FM_StillPicture *picture = run->picture;
    const FM_StillProvider *provider = picture->provider;
    FM_StillReadView view = {.rect = band_rect(picture, band)};
    if (!provider->open(picture->self, band, &view, NULL))
        return false;

    void *slots[FM_STILL_MAX_SCRATCH];
    FM_StillScratch scratch = scratch_view(run, (FM_StillStep){FM_STILL_GATHER, 0},
                                           band, true, slots);
    run->pass->gather(run->pass->self, run->state, &view, scratch);
    return provider->close(picture->self, band, NULL);
}

bool FM_StillGather(const FM_StillPassRun *run)
{
    const FM_StillPicture *picture = run->picture;
    const FM_StillProvider *provider = picture->provider;
    if (!provider->begin(picture->self, FM_STILL_READ, false))
        return false;
    bool completed = provider->walk(picture->self, picture->bands, gather_band, (void *)run);
    if (completed && run->pass->merge) {
        for (size_t band = 0; band < picture->bands; ++band) {
            if (!checkpoint(picture)) {
                completed = false;
                break;
            }
            void *slots[FM_STILL_MAX_SCRATCH];
            FM_StillScratch scratch = scratch_view(run, (FM_StillStep){FM_STILL_GATHER, 0},
                                                   band, false, slots);
            FM_StillRect rect = band_rect(picture, band);
            run->pass->merge(run->pass->self, run->state, &rect, scratch);
        }
    }
    return provider->end(picture->self, completed) && completed;
}

static bool observe(const FM_StillPassRun *run)
{
    const FM_StillPicture *picture = run->picture;
    const FM_StillProvider *provider = picture->provider;
    for (size_t band = 0; band < picture->bands; ++band) {
        FM_StillRect last = band_rect(picture, band);
        FM_StillReadView view = {.rect = rows(picture, 0, last.y + last.height)};
        if (!checkpoint(picture) || !provider->open(picture->self, 0, &view, NULL))
            return false;
        void *slots[FM_STILL_MAX_SCRATCH];
        FM_StillScratch scratch = scratch_view(run, (FM_StillStep){FM_STILL_SETTLE, 0},
                                               FM_STILL_NO_BAND, false, slots);
        run->pass->observe(run->pass->self, run->state, &view, picture->raster.height, scratch);
        if (!provider->close(picture->self, 0, NULL))
            return false;
    }
    return true;
}

static bool settle(const FM_StillPassRun *run, bool *apply)
{
    const FM_StillPicture *picture = run->picture;
    const FM_StillProvider *provider = picture->provider;
    if (!provider->begin(picture->self, FM_STILL_READ, false))
        return false;

    bool completed = false;
    if (run->pass->observe && !observe(run))
        return provider->end(picture->self, false) && false;
    while (checkpoint(picture)) {
        FM_StillReadView view = {.rect = picture->raster};
        if (!provider->open(picture->self, 0, &view, NULL))
            break;
        void *slots[FM_STILL_MAX_SCRATCH];
        FM_StillScratch scratch = scratch_view(run, (FM_StillStep){FM_STILL_SETTLE, 0},
                                               FM_STILL_NO_BAND, false, slots);
        FM_StillSettle result = run->pass->settle(run->pass->self, run->state, &view, scratch);
        if (!provider->close(picture->self, 0, NULL))
            break;
        if (result == FM_STILL_AGAIN)
            continue;
        completed = result == FM_STILL_APPLY || result == FM_STILL_SKIP;
        *apply = result == FM_STILL_APPLY;
        break;
    }
    return provider->end(picture->self, completed) && completed;
}

typedef struct FM_StillChange {
    const FM_StillPassRun *run;
    FM_StillStep step;
} FM_StillChange;

static bool change_rows(const FM_StillChange *work, size_t band, const FM_StillRect *rect)
{
    const FM_StillPassRun *run = work->run;
    const FM_StillPicture *picture = run->picture;
    const FM_StillProvider *provider = picture->provider;
    const FM_StillStage *stage = &run->pass->stages[work->step.stage];
    FM_StillWriteView output = {.rect = *rect};
    size_t view_band = band == FM_STILL_NO_BAND ? 0 : band;
    if (!provider->open(picture->self, view_band, NULL, &output))
        return false;

    void *slots[FM_STILL_MAX_SCRATCH];
    FM_StillScratch scratch = scratch_view(run, work->step, band, false, slots);
    stage->run.rows(run->pass->self, run->state, &output, scratch);
    return provider->close(picture->self, view_band, &output);
}

static bool change_row_band(void *work, size_t band)
{
    const FM_StillChange *change = work;
    const FM_StillPicture *picture = change->run->picture;
    FM_StillRect rect = band_rect(picture, band);
    if (change->run->pass->stages[change->step.stage].per_pixel) {
        const FM_StillRect *kept = &picture->kept;
        uint32_t first = rect.y > kept->y ? rect.y : kept->y;
        uint32_t end = rect.y + rect.height < kept->y + kept->height ? rect.y + rect.height : kept->y + kept->height;
        if (end <= first)
            return true;
        rect = (FM_StillRect){kept->x, first, kept->width, end - first};
    }
    return change_rows(change, band, &rect);
}

static bool change_original_band(void *work, size_t band)
{
    const FM_StillChange *change = work;
    const FM_StillPassRun *run = change->run;
    const FM_StillPicture *picture = run->picture;
    const FM_StillProvider *provider = picture->provider;
    const FM_StillStage *stage = &run->pass->stages[change->step.stage];
    FM_StillWriteView output = {.rect = band_rect(picture, band)};
    uint32_t end = output.rect.y + output.rect.height;
    uint32_t left = picture->raster.height - end;
    uint32_t first = output.rect.y > stage->margin ? output.rect.y - stage->margin : 0;
    end += left < stage->margin ? left : stage->margin;
    FM_StillReadView original = {.rect = rows(picture, first, end - first)};
    if (!provider->open(picture->self, band, &original, &output))
        return false;

    void *slots[FM_STILL_MAX_SCRATCH];
    FM_StillScratch scratch = scratch_view(run, change->step, band, false, slots);
    stage->run.band(run->pass->self, run->state, &original, &output, scratch);
    return provider->close(picture->self, band, &output);
}

bool FM_StillChangeBands(FM_StillChange *change)
{
    const FM_StillPicture *picture = change->run->picture;
    return picture->provider->walk(picture->self, picture->bands, change_original_band, change);
}

static bool uses_band_scratch(const FM_StillPassRun *run, FM_StillStep step)
{
    uint32_t point = step_number(step);
    for (size_t i = 0; i < run->pass->scratch_count; ++i) {
        const FM_StillScratchSpec *slot = &run->pass->scratch[i];
        if (run->bytes[i] && slot->per_band &&
            step_number(slot->first) <= point && point <= step_number(slot->last))
            return true;
    }
    return false;
}

static bool sequential(FM_StillChange *change)
{
    const FM_StillPassRun *run = change->run;
    const FM_StillPicture *picture = run->picture;
    const FM_StillProvider *provider = picture->provider;
    const FM_StillStage *stage = &run->pass->stages[change->step.stage];
    uint32_t height = picture->raster.height;
    uint32_t done = 0;
    uint32_t frontier = 0;
    bool more_rows = true;
    while (checkpoint(picture)) {
        if (more_rows) {
            uint32_t next = provider->next_frontier(picture->self, frontier, height);
            if (next <= frontier || next > height)
                return false;
            frontier = next;
        }
        FM_StillWriteView output = {.rect = rows(picture, done, frontier - done)};
        if (output.rect.height && !provider->open(picture->self, 0, NULL, &output))
            return false;

        void *slots[FM_STILL_MAX_SCRATCH];
        FM_StillScratch scratch = scratch_view(run, change->step, FM_STILL_NO_BAND, false, slots);
        FM_StillProgress progress = stage->run.sequential(run->pass->self, run->state, &output, scratch);
        bool valid;
        switch (progress.action) {
        case FM_STILL_PROGRESS:
            valid = progress.done > done && progress.done <= frontier;
            more_rows = progress.done == frontier && frontier < height;
            break;
        case FM_STILL_RETRY:
            valid = progress.done == done;
            more_rows = false;
            break;
        case FM_STILL_WAIT:
            valid = progress.done == done && frontier < height;
            more_rows = true;
            break;
        case FM_STILL_DONE:
            valid = frontier == height && progress.done == height;
            break;
        default:
            valid = false;
            break;
        }
        if (output.rect.height) {
            const FM_StillWriteView *published = NULL;
            if (valid && progress.done > done) {
                output.rect.height = progress.done - done;
                published = &output;
            }
            if (!provider->close(picture->self, 0, published))
                return false;
        }
        if (!valid || progress.action == FM_STILL_DONE)
            return valid;
        done = progress.done;
    }
    return false;
}

static bool change(const FM_StillPassRun *run, uint16_t index)
{
    const FM_StillPicture *picture = run->picture;
    const FM_StillProvider *provider = picture->provider;
    const FM_StillStage *stage = &run->pass->stages[index];
    FM_StillAccess access = stage->kind == FM_STILL_BAND ? FM_STILL_READ_ORIGINAL : FM_STILL_WRITE;
    if (!checkpoint(picture) || !provider->begin(picture->self, access, stage->accepts_native_packing))
        return false;

    FM_StillChange work = {run, {FM_STILL_CHANGE, index}};
    bool completed;
    switch (stage->kind) {
    case FM_STILL_SEQUENTIAL:
        completed = sequential(&work);
        break;
    case FM_STILL_ORDERED:
        completed = change_rows(&work, FM_STILL_NO_BAND, &picture->raster);
        break;
    case FM_STILL_BAND:
        completed = provider->change_band(&work);
        break;
    case FM_STILL_ROW_LOCAL:
        if (provider->run_rows && !uses_band_scratch(run, work.step)) {
            FM_StillRowWork rows = {
                .run = stage->run.rows, .self = run->pass->self, .state = run->state,
                .rect = stage->per_pixel ? picture->kept : picture->raster,
                .scratch_count = run->pass->scratch_count,
            };
            scratch_view(run, work.step, FM_STILL_NO_BAND, false, rows.slots);
            completed = provider->run_rows(picture->self, &rows);
            break;
        }
        /* fall through */
    default:
        completed = provider->walk(picture->self, picture->bands, change_row_band, &work);
        break;
    }
    return provider->end(picture->self, completed) && completed;
}

static FM_StillOutcome execute(FM_StillPassRun *run, bool *changed)
{
    const FM_StillPass *pass = run->pass;
    if (pass->gather && !run->picture->provider->gather(run))
        return FM_STILL_STOPPED;
    bool apply = true;
    if (pass->settle && !settle(run, &apply))
        return FM_STILL_STOPPED;
    if (!apply)
        return FM_STILL_DECLINED;
    for (uint16_t i = 0; i < pass->stage_count; ++i) {
        if (!change(run, i))
            return FM_STILL_STOPPED;
        *changed = true;
    }
    return FM_STILL_COMPLETED;
}

static FM_StillOutcome run_pass(const FM_StillPicture *picture, const FM_StillPass *pass,
                                const FM_StillShot *shot, const FM_StillDescription *description,
                                bool *changed)
{
    const FM_StillProvider *provider = picture->provider;
    FM_StillPassRun run = {.picture = picture, .pass = pass};
    if (pass->state_bytes) {
        uint8_t *state = provider->allocate_state(picture->self, pass->state_bytes, pass->state_alignment);
        if (!state)
            return FM_STILL_DECLINED;
        for (size_t i = 0; i < pass->state_bytes; ++i)
            state[i] = 0;
        run.state = state;
    }

    for (size_t i = 0; i < pass->scratch_count; ++i)
        run.bytes[i] = pass->scratch[i].bytes;
    bool prepared = !pass->prepare || pass->prepare(pass->self, shot, description, run.state, run.bytes);
    FM_StillOutcome outcome = FM_STILL_DECLINED;
    if (prepared) {
        bool uses_scratch = false;
        for (size_t i = 0; i < pass->scratch_count; ++i)
            uses_scratch |= run.bytes[i] != 0;
        if (uses_scratch)
            run.lease = provider->reserve_scratch(picture->self, pass->scratch, run.bytes,
                                                  pass->scratch_count, picture->bands);
        if (!uses_scratch || run.lease)
            outcome = execute(&run, changed);
    }

    if (run.lease)
        provider->release_scratch(picture->self, run.lease, outcome);
    if (pass->cleanup)
        pass->cleanup(pass->self, run.state, outcome);
    if (run.state)
        provider->release_state(picture->self, run.state);
    return outcome;
}

static bool make_picture(FM_StillPicture *picture, const FM_StillChain *chain,
                         const FM_StillDescription *description)
{
    uint32_t band = chain->provider->band_rows(chain->self, description);
    if (!band)
        return false;
    *picture = (FM_StillPicture){
        chain->provider, chain->self, {0, 0, description->width, description->height}, band,
        1u + (description->height - 1u) / band, description->kept,
    };
    return true;
}

static FM_StillResult offer(FM_StillChain *chain, const FM_StillShot *shot,
                            const FM_StillDescription *description)
{
    if (shot->origin == FM_STILL_RAW_CONVERSION && !FM_StillOffersRawConversion(chain))
        return FM_STILL_UNCHANGED;
    if (!FM_StillValidDescription(description))
        return FM_STILL_WITHHELD;

    /* Fix every feature's settings before the first question. */
    const void *settings[FM_STILL_CHAIN_MAX];
    uint32_t latched = 0;
    for (size_t i = 0; i < chain->count; ++i) {
        const FM_StillFeature *feature = chain->entries[i].feature;
        settings[i] = shot->settings;
        if (!FM_StillVisible(feature))
            continue;
        if (feature && feature->latch && !(settings[i] = feature->latch(shot)))
            continue;
        latched |= UINT32_C(1) << i;
    }
    FM_StillShot asked = *shot;
    uint32_t active = 0;
    for (size_t i = 0; i < chain->count; ++i) {
        const FM_StillPass *pass = chain->entries[i].pass;
        if (!(latched & (UINT32_C(1) << i)))
            continue;
        asked.settings = settings[i];
        if (pass->active(pass->self, &asked))
            active |= UINT32_C(1) << i;
    }
    if (!active)
        return FM_STILL_UNCHANGED;

    FM_StillPicture picture;
    if (!make_picture(&picture, chain, description))
        return FM_STILL_WITHHELD;

    bool changed = false;
    for (size_t i = 0; i < chain->count; ++i) {
        if (!(active & (UINT32_C(1) << i)))
            continue;
        asked.settings = settings[i];
        if (!checkpoint(&picture) ||
            run_pass(&picture, chain->entries[i].pass, &asked, description, &changed) == FM_STILL_STOPPED)
            return FM_STILL_WITHHELD;
    }
    return changed ? FM_STILL_APPLIED : FM_STILL_UNCHANGED;
}

FM_StillResult FM_StillOffer(FM_StillChain *chain, FM_StillReceipt *receipt,
                            const FM_StillShot *shot, const FM_StillDescription *description)
{
    if (receipt->result == FM_STILL_RUNNING)
        receipt->result = FM_STILL_WITHHELD;
    if (receipt->result != FM_STILL_UNOFFERED)
        return receipt->result;

    if (!chain->sealed)
        chain->sealed = true;
    receipt->result = FM_STILL_RUNNING;
    FM_StillResult result = offer(chain, shot, description);
    if (receipt->result == FM_STILL_RUNNING)
        receipt->result = result;
    return receipt->result;
}
