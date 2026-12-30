/* The combined run gives the bytes of the separate walks, for every subset of passes that change rows
 * alone, analyse the picture first, hold rows back, refuse, or need the passes before them finished. */
#include <assert.h>
#include <stdlib.h>
#include <string.h>

#include "fm_still_fused.h"

enum { WIDTH = 24, STRIDE = 2 * WIDTH + 12, ROWS = 91, PASSES = 7, ARENA = 4096 };

int fm_feature_hidden(unsigned int key) { (void)key; return 0; }

static _Alignas(64) unsigned char pixels[ROWS * STRIDE], scratch[ARENA], arena[ARENA];
static unsigned int height, checks, stop_at, prepared, cleaned_up, cleaned_rows[ROWS], stopped_cleanups;
static bool readable[ROWS], dirty[ROWS], stopped, after_all;

static int check_slice(void) { return stopped = ++checks == stop_at; }
static void maintain(const struct xpp_still_plane *plane, unsigned int first, unsigned int end, int invalidate)
{
    (void)plane;
    assert(first < end && end <= height);
    assert(!stopped);       /* stock can have unmapped the plane */
    for (; first < end; ++first) {
        if (invalidate) {
            assert(!readable[first]);   /* a second invalidate would drop our own writes */
            readable[first] = true;
        } else {
            ++cleaned_rows[first];
            dirty[first] = false;
        }
    }
}

typedef struct { unsigned int gain; bool analyses, refuses, after; unsigned int lag; } Kind;
typedef struct { uint32_t sum, rows, applied; bool open; } State;

static bool active(void *self, const FM_StillShot *shot) { (void)self; return shot->settings != NULL; }
static bool prepare(void *self, const FM_StillShot *shot, const FM_StillDescription *d, void *state, size_t *bytes)
{
    const Kind *kind = self;
    assert(*(const unsigned int *)shot->settings == kind->gain && d->height == height && bytes);
    ((State *)state)->open = true;
    ++prepared;
    if (kind->after)
        after_all = prepared == cleaned_up + 1;
    return kind->gain != 99;
}
static void cleanup(void *self, void *state, FM_StillOutcome outcome)
{
    (void)self;
    assert(((State *)state)->open);
    ((State *)state)->open = false;
    ++cleaned_up;
    stopped_cleanups += outcome == FM_STILL_STOPPED;
}
static void observe(void *self, void *state, const FM_StillReadView *view, uint32_t rows, FM_StillScratch slots)
{
    (void)self;
    State *run = state;
    unsigned int *histogram = slots.slots[0];
    if (!run->rows)
        memset(histogram, 0, 64);
    assert(rows == height && view->rect.y == 0 && view->rect.height > run->rows && view->pixels == pixels);
    /* A coarser pace than the bands, as cells are. */
    while (run->rows < view->rect.height) {
        uint32_t end = run->rows + 10 < rows ? run->rows + 10 : rows;
        if (end > view->rect.height)
            break;
        for (; run->rows < end; ++run->rows)
            for (unsigned int x = 0; x < 2 * WIDTH; ++x) {
                uint8_t value = view->pixels[run->rows * view->stride + x];
                run->sum = run->sum * 31u + value;
                ++histogram[value & 15u];
            }
    }
}
static FM_StillSettle settle(void *self, void *state, const FM_StillReadView *view, FM_StillScratch slots)
{
    const Kind *kind = self;
    State *run = state;
    if (kind->analyses) {
        assert(run->rows == height && view->rect.height == height);
        run->sum += ((unsigned int *)slots.slots[0])[3] + view->pixels[(height - 1) * view->stride];
    }
    if (kind->refuses)
        return FM_STILL_SKIP;
    return ++run->applied < 3 ? FM_STILL_AGAIN : FM_STILL_APPLY;
}
static void change(const Kind *kind, const State *run, uint8_t *row, uint32_t y)
{
    assert(readable[y]);
    dirty[y] = true;
    for (unsigned int x = 0; x < 2 * WIDTH; ++x)
        row[x] = (uint8_t)(row[x] * (kind->gain | 1u) + y + run->sum + x);
}
static void rows(void *self, const void *state, const FM_StillWriteView *view, FM_StillScratch slots)
{
    (void)slots;
    for (uint32_t y = 0; y < view->rect.height; ++y)
        change(self, state, view->pixels + y * view->stride, view->rect.y + y);
}
/* Writes a row only when the ones below it, lag deep, have arrived, and reads them. */
static FM_StillProgress held(void *self, void *state, const FM_StillWriteView *view, FM_StillScratch slots)
{
    (void)slots;
    const Kind *kind = self;
    uint32_t y = view->rect.y, frontier = y + view->rect.height;
    if (!view->rect.height)
        return (FM_StillProgress){FM_STILL_DONE, frontier};
    if (frontier < height && frontier < y + 1 + kind->lag)
        return (FM_StillProgress){FM_STILL_WAIT, y};
    uint32_t below = y + kind->lag < height ? y + kind->lag : height - 1;
    uint8_t value = view->pixels[(below - y) * view->stride];
    change(kind, state, view->pixels, y);
    view->pixels[1] ^= value;
    return (FM_StillProgress){FM_STILL_PROGRESS, y + 1};
}

static const FM_StillScratchSpec slot[] = {{64, 64, {FM_STILL_SETTLE, 0}, {FM_STILL_CHANGE, 0}, false}};
static const FM_StillStage local[] = {{.kind = FM_STILL_ROW_LOCAL, .run.rows = rows}};
static const FM_StillStage two[] = {{.kind = FM_STILL_ROW_LOCAL, .run.rows = rows}, {.kind = FM_STILL_SEQUENTIAL, .run.sequential = held}};
static Kind kinds[PASSES] = {{.gain = 3}, {.gain = 5, .analyses = true}, {.gain = 7, .lag = 9}, {.gain = 9, .analyses = true, .refuses = true},
                             {.gain = 11, .analyses = true, .lag = 200}, {.gain = 13}, {.gain = 15, .after = true}};
#define COMMON(i) .self = &kinds[i], .state_bytes = sizeof(State), .state_alignment = _Alignof(State), \
                  .active = active, .prepare = prepare, .cleanup = cleanup
#define ANALYSIS .scratch = slot, .scratch_count = 1, .observe = observe, .settle = settle
static const FM_StillPass passes[PASSES] = {
    {COMMON(0), .stages = local, .stage_count = 1},
    {COMMON(1), ANALYSIS, .stages = local, .stage_count = 1},
    {COMMON(2), .stages = two, .stage_count = 2, .settle = settle, .settle_without_pixels = true},
    {COMMON(3), ANALYSIS, .stages = local, .stage_count = 1},
    {COMMON(4), ANALYSIS, .stages = two, .stage_count = 2},
    {COMMON(5), .stages = local, .stage_count = 1},
    {COMMON(6), .stages = two, .stage_count = 2, .prepare_after_preceding = true},
};

static void start(void)
{
    unsigned int x = 12345;
    for (size_t i = 0; i < sizeof pixels; ++i)
        pixels[i] = (uint8_t)((x = x * 1103515245u + 12345u) >> 16);
    memset(readable, 0, sizeof readable);
    memset(cleaned_rows, 0, sizeof cleaned_rows);
    memset(dirty, 0, sizeof dirty);
    stopped = false;
    checks = prepared = cleaned_up = stopped_cleanups = 0;
    after_all = true;
}

static struct xpp_still_plane plane;
static const FM_StillShot shot = {.origin = FM_STILL_CAPTURE, .output = FM_STILL_JPEG};
static FM_StillXppStock stock = {
    .plane = &plane, .arena = arena, .arena_bytes = ARENA, .check_slice = check_slice, .maintain = maintain,
};

static FM_StillResult separate(unsigned int mask)
{
    unsigned int walks = 0;
    volatile unsigned int permuted = 0;
    bool changed = false;
    for (unsigned int i = 0; i < PASSES; ++i) {
        FM_StillEntry entry = {.pass = &passes[i], .owner = 1, .order = i + 1};
        if (!(mask >> i & 1u))
            continue;
        FM_StillResult result = FM_StillXppRunStock(&stock, &entry, &kinds[i].gain, &shot,
                                                    true, &walks, &permuted);
        if (result == FM_STILL_WITHHELD)
            return result;
        changed |= result == FM_STILL_APPLIED;
    }
    return changed ? FM_STILL_APPLIED : FM_STILL_UNCHANGED;
}

static FM_StillResult combined(unsigned int mask, unsigned int *taking, FM_StillXppFusedCost *cost)
{
    FM_StillXppFusedPass list[PASSES];
    for (unsigned int i = 0; i < PASSES; ++i)
        list[i] = (FM_StillXppFusedPass){&passes[i], &kinds[i].gain, mask >> i & 1u};
    size_t bytes = FM_StillXppFusedScratch(list, PASSES);
    assert(bytes && bytes <= sizeof scratch);
    return FM_StillXppRunFused(&stock, list, PASSES, scratch, &shot, taking, cost);
}

int main(void)
{
    static unsigned char expected[sizeof pixels];
    static const unsigned int heights[] = {ROWS, 80, 16, 5};
    static const unsigned int strips[] = {0, 4};
    for (unsigned int h = 0; h < 4; ++h)
        for (unsigned int s = 0; s < 2; ++s)
            for (unsigned int mask = 0; mask < 1u << PASSES; ++mask) {
                height = heights[h];
                plane = (struct xpp_still_plane){pixels, WIDTH, height, STRIDE, XPP_ORDER_Y0Y1CBCR, 0};
                stock.strip_rows = strips[s];
                start();
                stop_at = 0;
                FM_StillResult want = separate(mask);
                memcpy(expected, pixels, sizeof pixels);

                unsigned int taking;
                FM_StillXppFusedCost cost;
                start();
                assert(combined(mask, &taking, &cost) == want);
                assert(!memcmp(expected, pixels, sizeof pixels));
                assert(taking == (mask & ~(1u << 3)) && prepared == cleaned_up && !stopped_cleanups && after_all);
                /* One written traversal, and one more for each analysing pass that has rows written before it. */
                unsigned int writes = (mask & 0x67u) != 0;
                assert(cost.writing <= writes + !!(mask & 2u) + !!(mask & 8u) + !!(mask & 16u) + 1);
                if (!(mask & 0x1au))
                    assert(cost.traversals == (mask != 0) && cost.writing == cost.traversals);
                for (unsigned int y = 0; y < height && taking; ++y)
                    assert(!dirty[y] && cleaned_rows[y] >= 1 && cleaned_rows[y] <= cost.writing + !!(mask & 64u));
                /* Stopped anywhere, every prepared pass is cleaned up once and the picture is withheld. */
                if (h == 1 && !s && checks > 2) {
                    stop_at = 1 + (mask * 7u) % (checks - 1u);
                    start();
                    assert(combined(mask, &taking, &cost) == FM_STILL_WITHHELD && prepared == cleaned_up);
                    stop_at = 0;
                }
            }
    return 0;
}
