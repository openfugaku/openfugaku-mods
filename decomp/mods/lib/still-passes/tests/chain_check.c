#include <assert.h>
#include <string.h>

#include "fm_still_fixture.h"

enum { WIDTH = FM_STILL_TEST_WIDTH, HEIGHT = FM_STILL_TEST_HEIGHT, ROW = FM_STILL_TEST_ROW_BYTES };

static const int setting = 3;
static const int development = 17;
static const int film = 42;
static const FM_StillShot capture = {
    .picture_id = UINTPTR_MAX, .origin = FM_STILL_CAPTURE, .output = FM_STILL_HEIF,
    .drive = FM_STILL_CONTINUOUS, .encoding = FM_STILL_ADOBE_RGB, .output_space = FM_STILL_SRGB,
    .film = &film, .development = &development, .settings = &setting,
};
static const FM_StillDescription desc = {WIDTH, HEIGHT, {2, 1, 4, 5}, 3277, {0, 0, WIDTH, HEIGHT}};
/* Only rows 1..5 and columns 0..5 are read after the chain. */
static const FM_StillDescription cropped = {WIDTH, HEIGHT, {2, 1, 4, 5}, 3277, {0, 1, 6, 5}};

static bool always(void *self, const FM_StillShot *shot)
{
    (void)self;
    (void)shot;
    return true;
}

static bool record_active(void *self, const FM_StillShot *shot)
{
    (void)shot;
    ++*(unsigned *)self;
    return false;
}

static void register_pass(FM_StillChain *chain, uint32_t owner, uint32_t key,
                          const FM_StillPass *pass)
{
    assert(FM_StillTestAdd(chain, owner, key, pass) == FM_STILL_REGISTERED);
}

static void check_inactive_and_registry(void)
{
    unsigned active_calls = 0;
    FM_StillPass inactive = {.self = &active_calls, .active = record_active};
    FM_StillPass hidden = {.active = always};
    FM_StillPass other = {.active = always};
    FM_StillPass invalid = {0};
    FM_StillStage invalid_stage = {.kind = FM_STILL_ORDERED, .accepts_native_packing = true};
    FM_StillPass bad_ordered = {.active = always, .stages = &invalid_stage, .stage_count = 1};
    FM_StillScratchSpec invalid_scratch = {
        .bytes = 4, .alignment = 3, .first = {FM_STILL_GATHER, 0}, .last = {FM_STILL_SETTLE, 0},
    };
    FM_StillPass bad_scratch = {.active = always, .scratch = &invalid_scratch, .scratch_count = 1};
    FM_StillChain *chain = FM_StillTestStart((FM_StillTestOptions){.band_rows = 1, .capacity = 2});
    assert(!FM_StillOffersRawConversion(chain));

    assert(FM_StillRegister(chain, 1, 30, &invalid) == FM_STILL_INVALID);
    assert(FM_StillRegister(chain, 0, 30, &other) == FM_STILL_INVALID);
    assert(FM_StillRegister(chain, 1, 30, &bad_ordered) == FM_STILL_INVALID);
    assert(FM_StillRegister(chain, 1, 30, &bad_scratch) == FM_STILL_INVALID);
    register_pass(chain, 2, 30, &inactive);
    register_pass(chain, FM_STILL_TEST_HIDDEN_OWNER, 20, &hidden);
    assert(FM_StillRegister(chain, 1, 10, &inactive) == FM_STILL_DUPLICATE);
    assert(FM_StillRegister(chain, 1, 20, &other) == FM_STILL_KEY_TAKEN);
    assert(FM_StillRegister(chain, 1, 10, &other) == FM_STILL_FULL);
    assert(chain->refusals == 7);

    FM_StillShot conversion = capture;
    conversion.origin = FM_STILL_RAW_CONVERSION;
    FM_StillReceipt receipt = {0};
    assert(FM_StillTestOffer(&receipt, &conversion, &desc) == FM_STILL_UNCHANGED);
    assert(!active_calls && !FM_StillTestObserve().opened_views);
    assert(FM_StillRegister(chain, 1, 10, &other) == FM_STILL_REGISTRATION_CLOSED);
    assert(chain->refusals == 8);
}

typedef struct {
    char events[32];
    size_t length;
    bool layout_ready;
} Look;

typedef struct {
    Look *look;
    char id;
} Effect;

static void trace(const Effect *effect, char event)
{
    Look *look = effect->look;
    assert(look->length + 2 < sizeof(look->events));
    look->events[look->length++] = effect->id;
    look->events[look->length++] = event;
    look->events[look->length] = 0;
}

static bool active(void *opaque, const FM_StillShot *shot)
{
    Effect *effect = opaque;
    assert(shot->picture_id == UINTPTR_MAX && shot->output == FM_STILL_HEIF);
    assert(shot->drive == FM_STILL_CONTINUOUS && shot->encoding == FM_STILL_ADOBE_RGB);
    assert(shot->output_space == FM_STILL_SRGB && shot->settings == &setting);
    assert(shot->film == &film && shot->development == &development);
    trace(effect, 'a');
    return effect->id != 'I';
}

static void cleanup(void *opaque, void *state, FM_StillOutcome outcome)
{
    Effect *effect = opaque;
    (void)state;
    trace(effect, outcome == FM_STILL_COMPLETED ? 'c' : outcome == FM_STILL_DECLINED ? 'd' : 's');
}

static void add(void *self, const void *state, const FM_StillWriteView *view, FM_StillScratch scratch)
{
    (void)self;
    (void)state;
    (void)scratch;
    assert(view->rect.width == WIDTH && view->rect.x == 0 && view->stride >= ROW);
    for (uint32_t row = 0; row < view->rect.height; ++row)
        view->pixels[view->stride * row + view->packing.y0] += setting;
}

static const FM_StillStage add_stage = {
    .kind = FM_STILL_ROW_LOCAL, .accepts_native_packing = true, .run.rows = add,
};

static void check_all_idle(void)
{
    Look look = {0};
    Effect hidden = {&look, 'H'}, inactive = {&look, 'I'};
    FM_StillPass hidden_pass = {.self = &hidden, .active = active, .stages = &add_stage, .stage_count = 1};
    FM_StillPass inactive_pass = {
        .self = &inactive, .active = active, .stages = &add_stage, .stage_count = 1, .cleanup = cleanup,
    };
    FM_StillChain *chain = FM_StillTestStart((FM_StillTestOptions){
        .band_rows = 1, .native_packing = true, .raw_conversion = true,
    });
    register_pass(chain, FM_STILL_TEST_HIDDEN_OWNER, 1, &hidden_pass);
    register_pass(chain, 1, 2, &inactive_pass);
    assert(FM_StillOffersRawConversion(chain));

    FM_StillShot conversion = capture;
    conversion.origin = FM_STILL_RAW_CONVERSION;
    FM_StillReceipt receipt = {0};
    assert(FM_StillTestOffer(&receipt, &conversion, &desc) == FM_STILL_UNCHANGED);
    assert(FM_StillTestOffer(&receipt, &conversion, &desc) == FM_STILL_UNCHANGED);
    assert(strcmp(look.events, "Ia") == 0);
    assert(!FM_StillTestObserve().opened_views);
}

typedef struct {
    uint32_t count, settle_calls;
    FM_StillRect saved;
} Analysis;

typedef struct {
    uint32_t first, sum;
} GatherBand;

static bool prepare_analysis(void *opaque, const FM_StillShot *shot, const FM_StillDescription *description,
                             void *state, size_t *scratch_bytes)
{
    Effect *effect = opaque;
    assert(shot->settings == &setting);
    trace(effect, 'p');
    Analysis *analysis = state;
    assert(analysis->count == 0 && analysis->settle_calls == 0);
    assert(description->saved_scale_q12 == 3277 && description->saved.width == 4);
    analysis->saved = description->saved;
    scratch_bytes[0] = sizeof(GatherBand);
    effect->look->layout_ready = true;
    return true;
}

static void gather_band(void *self, const void *state, const FM_StillReadView *view, FM_StillScratch scratch)
{
    (void)self;
    const Analysis *analysis = state;
    assert(analysis->saved.x == 2 && analysis->saved.y == 1);
    assert(view->packing.y0 == 0 && view->rect.width == WIDTH && view->stride >= ROW);
    assert(scratch.count == 3 && scratch.slots[0] && !scratch.slots[1] && !scratch.slots[2]);
    assert((uintptr_t)scratch.slots[0] % 32 == 0);
    GatherBand *band = scratch.slots[0];
    *band = (GatherBand){.first = view->rect.y};
    for (uint32_t n = 0; n < view->rect.height; ++n) {
        uint8_t value = view->pixels[n * view->stride];
        assert(value == 13 + (band->first + n) * ROW);
        band->sum += value;
    }
}

static void merge_band(void *self, void *state, const FM_StillRect *rect, FM_StillScratch scratch)
{
    (void)self;
    Analysis *analysis = state;
    const GatherBand *band = scratch.slots[0];
    uint32_t *total = scratch.slots[1];
    assert(total && !scratch.slots[2]);
    assert(rect->y == analysis->count && band->first == rect->y);
    if (!rect->y)
        *total = 0;
    *total += band->sum;
    analysis->count += rect->height;
}

static FM_StillSettle settle(void *opaque, void *state, const FM_StillReadView *view, FM_StillScratch scratch)
{
    Effect *effect = opaque;
    trace(effect, 't');
    Analysis *analysis = state;
    assert(analysis->count == HEIGHT && !scratch.slots[0]);
    assert(*(const uint32_t *)scratch.slots[1] == (13 + 13 + (HEIGHT - 1) * ROW) * HEIGHT / 2);
    assert(view->rect.y == 0 && view->rect.height == HEIGHT && view->rect.width == WIDTH);
    assert(view->pixels[(HEIGHT - 1) * view->stride] == 13 + (HEIGHT - 1) * ROW);
    *(uint32_t *)scratch.slots[2] = 5;
    return analysis->settle_calls++ ? FM_STILL_APPLY : FM_STILL_AGAIN;
}

static void neighborhood(void *self, const void *state, const FM_StillReadView *original,
                         const FM_StillWriteView *output, FM_StillScratch scratch)
{
    (void)self;
    (void)state;
    const GatherBand *band = scratch.slots[0];
    assert(band && band->first == output->rect.y && !scratch.slots[1]);
    uint32_t expected_first = output->rect.y ? output->rect.y - 1 : 0;
    uint32_t expected_end = output->rect.y + output->rect.height;
    expected_end += expected_end < HEIGHT;
    assert(original->rect.y == expected_first);
    assert(original->rect.y + original->rect.height == expected_end);
    assert(original->packing.y0 == 0 && output->packing.y0 == 0);
    for (uint32_t n = 0; n < output->rect.height; ++n) {
        uint32_t y = n + output->rect.y;
        uint32_t neighbor = y ? y - 1 : y + 1;
        output->pixels[n * output->stride] =
            original->pixels[(neighbor - original->rect.y) * original->stride];
    }
}

static void crop_rows(void *self, const void *state, const FM_StillWriteView *view, FM_StillScratch scratch)
{
    (void)self;
    const Analysis *analysis = state;
    assert(!scratch.slots[0] && !scratch.slots[1] && *(const uint32_t *)scratch.slots[2] == 5);
    assert(view->packing.y0 == 0);
    for (uint32_t n = 0; n < view->rect.height; ++n) {
        uint32_t y = view->rect.y + n;
        if (y >= analysis->saved.y && y < analysis->saved.y + analysis->saved.height)
            view->pixels[n * view->stride + 2 * analysis->saved.x] += *(const uint32_t *)scratch.slots[2];
    }
}

static const FM_StillScratchSpec analysis_scratch[] = {
    {0, 32, {FM_STILL_GATHER, 0}, {FM_STILL_CHANGE, 0}, true},
    {sizeof(uint32_t), _Alignof(uint32_t), {FM_STILL_GATHER, 0}, {FM_STILL_SETTLE, 0}, false},
    {sizeof(uint32_t), _Alignof(uint32_t), {FM_STILL_SETTLE, 0}, {FM_STILL_CHANGE, 1}, false},
};
static const FM_StillStage analysis_stages[] = {
    {.kind = FM_STILL_BAND, .margin = 1, .run.band = neighborhood},
    {.kind = FM_STILL_ROW_LOCAL, .run.rows = crop_rows},
};

static bool prepare_ordered(void *opaque, const FM_StillShot *shot, const FM_StillDescription *description,
                            void *state, size_t *scratch_bytes)
{
    Effect *effect = opaque;
    (void)shot;
    (void)description;
    (void)state;
    (void)scratch_bytes;
    trace(effect, 'p');
    return effect->look->layout_ready;
}

static void ordered(void *opaque, const void *state, const FM_StillWriteView *view, FM_StillScratch scratch)
{
    Effect *effect = opaque;
    (void)state;
    (void)scratch;
    trace(effect, 'o');
    assert(view->rect.height == HEIGHT && view->rect.y == 0 && view->packing.y0 == 0);
    view->pixels[0] *= 2;
}

typedef struct { bool initial_retry, empty_retry; } Sequential;

static FM_StillProgress sequential(void *self, void *state, const FM_StillWriteView *view,
                                   FM_StillScratch scratch)
{
    (void)self;
    (void)scratch;
    Sequential *seq = state;
    uint32_t done = view->rect.y;
    uint32_t frontier = done + view->rect.height;
    if (frontier < HEIGHT)
        return (FM_StillProgress){FM_STILL_WAIT, done};

    if (!seq->initial_retry) {
        seq->initial_retry = true;
        return (FM_StillProgress){FM_STILL_RETRY, done};
    }
    if (done == HEIGHT) {
        assert(!view->pixels);
        if (!seq->empty_retry) {
            seq->empty_retry = true;
            return (FM_StillProgress){FM_STILL_RETRY, done};
        }
        return (FM_StillProgress){FM_STILL_DONE, done};
    }
    uint32_t count = done == 0 ? 1 : view->rect.height;
    for (uint32_t n = 0; n < count; ++n)
        ++view->pixels[n * view->stride];
    return (FM_StillProgress){FM_STILL_PROGRESS, done + count};
}

static void check_split(FM_StillTestOptions options)
{
    Look look = {0};
    Effect first = {&look, 'A'}, second = {&look, 'B'}, third = {&look, 'C'}, fourth = {&look, 'D'};
    const FM_StillStage ordered_stage = {.kind = FM_STILL_ORDERED, .run.rows = ordered};
    const FM_StillStage sequential_stage = {.kind = FM_STILL_SEQUENTIAL, .run.sequential = sequential};
    FM_StillPass a = {.self = &first, .active = active, .stages = &add_stage, .stage_count = 1, .cleanup = cleanup};
    FM_StillPass b = {
        .self = &second, .state_bytes = sizeof(Analysis), .state_alignment = _Alignof(Analysis),
        .active = active, .prepare = prepare_analysis, .gather = gather_band, .merge = merge_band, .settle = settle,
        .scratch = analysis_scratch, .scratch_count = 3, .stages = analysis_stages, .stage_count = 2,
        .cleanup = cleanup,
    };
    FM_StillPass c = {
        .self = &third, .active = active, .prepare = prepare_ordered,
        .stages = &ordered_stage, .stage_count = 1, .cleanup = cleanup,
    };
    FM_StillPass d = {
        .self = &fourth, .state_bytes = sizeof(Sequential), .state_alignment = _Alignof(Sequential),
        .active = active, .stages = &sequential_stage, .stage_count = 1, .cleanup = cleanup,
    };

    FM_StillChain *chain = FM_StillTestStart(options);
    register_pass(chain, 1, 30, &c);
    register_pass(chain, 1, 20, &b);
    register_pass(chain, 2, 40, &d);
    register_pass(chain, 1, 10, &a);

    uint8_t expected[FM_STILL_TEST_BYTES];
    FM_StillTestRead(expected);
    for (size_t row = 0; row < HEIGHT; ++row) {
        size_t original = row ? row - 1 : row + 1;
        unsigned value = 13 + original * ROW;
        expected[row * ROW] = (row ? value : value * 2) + 1;
        if (row >= desc.saved.y && row < desc.saved.y + desc.saved.height)
            expected[row * ROW + 2 * desc.saved.x] += 5;
    }

    FM_StillReceipt receipt = {0};
    assert(FM_StillTestOffer(&receipt, &capture, &desc) == FM_STILL_APPLIED);
    FM_StillTestStats stats = FM_StillTestObserve();
    assert(!stats.live_leases && !stats.stopped_leases && stats.writes);
    assert((stats.native_views > 0) == options.native_packing);
    assert(strcmp(look.events, "AaBaCaDaAcBpBtBtBcCpCoCcDc") == 0);
    assert(FM_StillTestOffer(&receipt, &capture, &desc) == FM_STILL_APPLIED);
    assert(FM_StillTestObserve().opened_views == stats.opened_views);

    uint8_t actual[FM_STILL_TEST_BYTES];
    FM_StillTestRead(actual);
    assert(memcmp(actual, expected, sizeof(actual)) == 0);
}

static bool decline(void *opaque, const FM_StillShot *shot, const FM_StillDescription *description,
                    void *state, size_t *scratch_bytes)
{
    (void)shot;
    (void)description;
    (void)state;
    (void)scratch_bytes;
    trace(opaque, 'p');
    return false;
}

static FM_StillSettle skip(void *opaque, void *state, const FM_StillReadView *view, FM_StillScratch scratch)
{
    (void)state;
    (void)view;
    (void)scratch;
    trace(opaque, 't');
    return FM_STILL_SKIP;
}

static void check_declines_and_stop(bool stop)
{
    Look look = {0};
    Effect a = {&look, 'A'}, b = {&look, 'B'}, c = {&look, 'C'}, d = {&look, 'D'};
    FM_StillScratchSpec slot = {stop ? 8u : 64u, 8, {FM_STILL_CHANGE, 0}, {FM_STILL_CHANGE, 0}, false};
    FM_StillPass passes[] = {
        {.self = &a, .active = active, .prepare = decline, .cleanup = cleanup},
        {.self = &b, .active = active, .settle = skip, .stages = &add_stage, .stage_count = 1, .cleanup = cleanup},
        {.self = &c, .active = active, .stages = &add_stage, .stage_count = 1, .cleanup = cleanup,
         .scratch = &slot, .scratch_count = 1},
        {.self = &d, .active = active, .stages = &add_stage, .stage_count = 1, .cleanup = cleanup},
    };
    FM_StillChain *chain = FM_StillTestStart((FM_StillTestOptions){
        .band_rows = 2, .scratch_ceiling = 8, .stop_after_writes = stop ? 1 : 0,
    });
    for (size_t i = 0; i < sizeof(passes) / sizeof(passes[0]); ++i)
        register_pass(chain, 1, (uint32_t)i, &passes[i]);

    FM_StillReceipt receipt = {0};
    FM_StillResult want = stop ? FM_STILL_WITHHELD : FM_STILL_APPLIED;
    assert(FM_StillTestOffer(&receipt, &capture, &desc) == want);
    FM_StillTestStats stats = FM_StillTestObserve();
    assert(!stats.live_leases && stats.stopped_leases == (size_t)stop);
    assert(stats.writes == (stop ? 1u : 4u));
    assert(strcmp(look.events, stop ? "AaBaCaDaApAdBtBdCs" : "AaBaCaDaApAdBtBdCdDc") == 0);
    assert(FM_StillTestOffer(&receipt, &capture, &desc) == want);
    assert(FM_StillTestObserve().writes == stats.writes);
}

#ifdef FM_STILL_TEST_EXR2
static void check_native_raster(bool stop)
{
    Look look = {0};
    Effect effect = {&look, 'A'};
    FM_StillStage stages[] = {add_stage, {.kind = FM_STILL_SEQUENTIAL, .run.sequential = sequential}};
    FM_StillScratchSpec slot = {8, 8, {FM_STILL_CHANGE, 0}, {FM_STILL_CHANGE, 1}, false};
    FM_StillPass pass = {
        .self = &effect, .active = active, .cleanup = cleanup,
        .state_bytes = sizeof(Sequential), .state_alignment = _Alignof(Sequential),
        .scratch = &slot, .scratch_count = 1, .stages = stages, .stage_count = 2,
    };
    FM_StillTestStart((FM_StillTestOptions){.band_rows = HEIGHT, .stop_after_writes = stop});
    assert(FM_StillTestRaster(&pass, &capture, &desc) == (stop ? FM_STILL_WITHHELD : FM_STILL_APPLIED));
    FM_StillTestStats stats = FM_StillTestObserve();
    assert(!stats.live_leases && stats.stopped_leases == (size_t)stop);
    assert(stats.writes == (stop ? 1u : 2u));
    assert(strcmp(look.events, stop ? "AaAs" : "AaAc") == 0);

    uint8_t actual[FM_STILL_TEST_BYTES];
    FM_StillTestRead(actual);
    for (size_t row = 0; row < HEIGHT; ++row)
        assert(actual[row * ROW] == 10 + row * ROW + setting + !stop);
}
#endif

/* Adds one to every byte of its view; records the views' rows. */
static void increment(void *self, const void *state, const FM_StillWriteView *view, FM_StillScratch scratch)
{
    uint32_t *seen = self;
    (void)state;
    (void)scratch;
    for (uint32_t row = 0; row < view->rect.height; ++row) {
        for (uint32_t i = 0; i < 2 * view->rect.width; ++i)
            ++view->pixels[row * view->stride + i];
        seen[view->rect.y + row] += view->rect.x + 1;
    }
}

/* A per_pixel stage walks only kept: absolute rows, columns from kept.x; a plain row-local stage the raster. */
static void check_per_pixel(bool per_pixel, bool raster)
{
    uint32_t seen[HEIGHT] = {0};
    FM_StillStage stage = {.kind = FM_STILL_ROW_LOCAL, .per_pixel = per_pixel, .run.rows = increment};
    FM_StillPass pass = {.self = seen, .active = always, .stages = &stage, .stage_count = 1};
    uint8_t before[FM_STILL_TEST_BYTES], after[FM_STILL_TEST_BYTES];
    FM_StillChain *chain = FM_StillTestStart((FM_StillTestOptions){.band_rows = 2, .workers = 2});
    FM_StillTestRead(before);
    FM_StillReceipt receipt = {0};
#ifdef FM_STILL_TEST_EXR2
    if (raster)
        assert(FM_StillTestRaster(&pass, &capture, &cropped) == FM_STILL_APPLIED);
    else
#endif
    {
        (void)raster;
        register_pass(chain, 1, 1, &pass);
        assert(FM_StillTestOffer(&receipt, &capture, &cropped) == FM_STILL_APPLIED);
    }
    FM_StillTestRead(after);
    for (uint32_t row = 0; row < HEIGHT; ++row) {
        bool walked = !per_pixel || (row >= 1 && row < 6);
        assert(seen[row] == (walked ? 1u : 0u));
        for (uint32_t i = 0; i < ROW; ++i)
            assert(after[row * ROW + i] == (uint8_t)(before[row * ROW + i] + (walked && (!per_pixel || i < 12))));
    }
}

int main(void)
{
    check_inactive_and_registry();
    check_all_idle();
    check_split((FM_StillTestOptions){.band_rows = HEIGHT, .workers = 1});
    check_split((FM_StillTestOptions){.band_rows = 2, .workers = 1, .reverse_bands = true, .native_packing = true});
    check_split((FM_StillTestOptions){.band_rows = 1, .workers = 2, .reverse_bands = true, .native_packing = true});
    check_split((FM_StillTestOptions){.band_rows = 3, .workers = 2});
    check_declines_and_stop(false);
    check_declines_and_stop(true);
    check_per_pixel(true, false);
    check_per_pixel(false, false);
#ifdef FM_STILL_TEST_EXR2
    check_per_pixel(true, true);
    check_per_pixel(false, true);
    check_native_raster(false);
    check_native_raster(true);
#endif
    return 0;
}
