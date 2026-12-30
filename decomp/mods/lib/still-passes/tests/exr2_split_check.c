/* EXR II's split sequential stage (exr2/picture.c) on planes whose rows do not
 * start a cache line. RAW+JPEG on the X-E2S hands the passes a plane 16 bytes
 * into a line with 96 bytes of padding a row (pitch 9888, 9792 pixel bytes);
 * the split used to need a row on a line of its own, so every split stage
 * (SMOOTH SKIN, GRAIN EFFECT AUTO) ran on CPU0 alone there.
 *
 * Over plane offsets, widths, paddings and margins, and three orders of the
 * two walks' calls, checked: a split is taken exactly when a row near the
 * middle shares no cache line with the previous row's pixels; no line holds
 * bytes written by both walks; nothing outside the pixels is written; each
 * walk has its own scratch; and the plane equals a reference computed from
 * the original rows, as one walk leaves it. The search starts at the pass's
 * share of the height (half until a split measured the cores' speeds), and
 * a measured share is kept within 96..192 of 256 for the next split. */
#define _POSIX_C_SOURCE 200112L
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../exr2/picture.h"

enum { HEIGHT = 40, MAX_ROW = 2 * 96, LINE = FM_STILL_EXR2_LINE, FILL = 0xee };
enum { ORDER_WALK0_FIRST, ORDER_WALK1_FIRST, ORDER_ALTERNATE, ORDERS };

static uint8_t *storage, *writer; /* writer, per byte: bit 0 walk 0 (CPU0), bit 1 walk 1 (core 1) */
static size_t storage_bytes;
static uint32_t width, row_bytes, margin;
static uint8_t original[HEIGHT * MAX_ROW];
static uint32_t split_at, report;
static int split_order;
static bool split_called;
static void *walk_scratch[2];

/* Each row becomes the sum of its original and the originals of the margin rows below it (fewer at the
 * bottom). A walk writes top to bottom, so in its own rows the ones below are still original; walk 1's last
 * rows read walk 0's first rows from `below`, since walk 0 may already have changed them. At most margin
 * rows a call. */
static FM_StillProgress sum_below(void *self, void *state, const FM_StillWriteView *view, FM_StillScratch scratch)
{
    (void)self;
    (void)state;
    if (!view->rect.height)
        return (FM_StillProgress){FM_STILL_DONE, view->rect.y};
    assert(scratch.count == 1 && scratch.slots[0]);
    assert(!walk_scratch[view->worker] || walk_scratch[view->worker] == scratch.slots[0]);
    walk_scratch[view->worker] = scratch.slots[0];
    uint32_t end = view->rect.y + view->rect.height;
    uint32_t rows = view->rect.height < margin ? view->rect.height : margin;
    for (uint32_t r = 0; r < rows; ++r) {
        uint32_t y = view->rect.y + r;
        uint8_t *row = view->pixels + r * view->stride;
        for (uint32_t k = 1; k <= margin && y + k < HEIGHT; ++k) {
            const uint8_t *next;
            if (y + k < end) {
                next = row + k * view->stride;
            } else {
                /* Past this walk: the next walk's original rows. The plane's end has none. */
                assert(view->below && y + k - end < view->below_rows);
                next = view->below + (y + k - end) * row_bytes;
            }
            for (uint32_t i = 0; i < row_bytes; ++i)
                row[i] = (uint8_t)(row[i] + next[i]);
        }
        for (uint32_t i = 0; i < row_bytes; ++i)
            writer[&row[i] - storage] |= (uint8_t)(1u << view->worker);
    }
    return (FM_StillProgress){FM_STILL_PROGRESS, view->rect.y + rows};
}

static void *acquire(void *context, size_t bytes, size_t alignment)
{
    (void)context;
    void *memory;
    return posix_memalign(&memory, alignment < sizeof(void *) ? sizeof(void *) : alignment, bytes ? bytes : 1) ?
        NULL : memory;
}

static void release(void *context, void *memory, FM_StillOutcome outcome)
{
    (void)context;
    (void)outcome;
    free(memory);
}

static bool finish(void *context, bool completed)
{
    (void)context;
    return completed;
}

static bool run_rows(void *context, const FM_StillRowWork *work)
{
    (void)context;
    (void)work;
    return false;
}

static int whole_walk(const struct FM_StillSplitJob *job, unsigned int index)
{
    unsigned int done;
    int answer;
    while (!(answer = job->step(job->context, index, &done)))
        ;
    return answer;
}

/* Both walks to the end in split_order. Walk 0's first call has already run (fm_still_rows.h). */
static bool run_split(void *context, struct FM_StillSplitJob *job)
{
    (void)context;
    split_called = true;
    split_at = job->split;
    assert(job->margin == margin && job->height == HEIGHT && job->below_bytes == margin * row_bytes);
    int answers[2] = {0, 0};
    switch (split_order) {
    case ORDER_WALK0_FIRST:
        answers[0] = whole_walk(job, 0);
        answers[1] = whole_walk(job, 1);
        break;
    case ORDER_WALK1_FIRST:
        answers[1] = whole_walk(job, 1);
        answers[0] = whole_walk(job, 0);
        break;
    default:
        while (!answers[0] || !answers[1]) {
            unsigned int done;
            for (unsigned int w = 0; w < 2; ++w)
                if (!answers[w])
                    answers[w] = job->step(job->context, w, &done);
        }
        break;
    }
    job->share = report;
    return answers[0] > 0 && answers[1] > 0;
}

static bool active(void *self, const FM_StillShot *shot)
{
    (void)self;
    (void)shot;
    return true;
}

static const FM_StillScratchSpec slot = {16, 32, {FM_STILL_CHANGE, 0}, {FM_STILL_CHANGE, 0}, true};

/* The first row from share/256 of the height (at most 31 on) with margin rows on each side whose pixels share
 * no line with the previous row's, from the plane's byte addresses alone; 0 when none. */
static uint32_t expected_split(size_t offset, size_t stride, uint32_t share)
{
    for (uint32_t row = HEIGHT * share / 256u; row < HEIGHT * share / 256u + 32u; ++row) {
        if (!row || row < margin || row + margin > HEIGHT)
            continue;
        size_t last_above = offset + (row - 1) * stride + row_bytes - 1, first = offset + row * stride;
        if (last_above / LINE != first / LINE)
            return row;
    }
    return 0;
}

static void reference(uint8_t *out)
{
    for (uint32_t y = 0; y < HEIGHT; ++y)
        for (uint32_t i = 0; i < row_bytes; ++i) {
            uint8_t value = original[y * row_bytes + i];
            for (uint32_t k = 1; k <= margin && y + k < HEIGHT; ++k)
                value = (uint8_t)(value + original[(y + k) * row_bytes + i]);
            out[y * row_bytes + i] = value;
        }
}

/* Runs the pass on a fresh plane `offset` bytes into a line, rows `stride` apart, and checks it. share: the
 * pass's share the picture holds (0: none, the middle); measured: what the runner answers. */
static void run(size_t offset, size_t stride, bool two_cores, int order, uint32_t share, uint32_t measured)
{
    static const FM_StillExr2Ops one_walk = {.acquire = acquire, .release = release, .finish = finish,
                                              .run_rows = run_rows};
    static const FM_StillExr2Ops two_walks = {.acquire = acquire, .release = release, .finish = finish,
                                               .run_rows = run_rows, .run_split = run_split};
    const FM_StillStage stage = {.kind = FM_STILL_SEQUENTIAL, .margin = margin, .run.sequential = sum_below};
    const FM_StillPass pass = {
        .scratch = &slot, .scratch_count = 1, .stages = &stage, .stage_count = 1, .active = active,
    };
    storage_bytes = offset + HEIGHT * stride + LINE;
    assert(!posix_memalign((void **)&storage, LINE, storage_bytes));
    writer = calloc(storage_bytes, 1);
    assert(writer);
    memset(storage, FILL, storage_bytes);
    uint8_t *pixels = storage + offset;
    for (uint32_t y = 0; y < HEIGHT; ++y)
        memcpy(pixels + y * stride, original + y * row_bytes, row_bytes);
    FM_StillExr2Picture picture = {
        .ops = two_cores ? &two_walks : &one_walk, .pixels = pixels, .stride = stride,
        .width = width, .height = HEIGHT,
    };
    if (share)
        picture.shares[2].pass = &pass, picture.shares[2].share = share;
    report = measured;
    FM_StillDescription description = {width, HEIGHT, {0, 0, width, HEIGHT}, 4096, {0, 0, width, HEIGHT}};
    split_called = false;
    split_at = 0;
    split_order = order;
    walk_scratch[0] = walk_scratch[1] = NULL;
    assert(FM_StillRunExr2Raster(&picture, &pass, &(FM_StillShot){0}, &description) == FM_STILL_APPLIED);

    uint32_t expected = two_cores ? expected_split(offset, stride, share ? share : 128u) : 0;
    assert(split_called == (expected != 0));
    assert(split_at == expected);
    /* The answer is kept for the pass, within 96..192; no answer leaves what was there. */
    uint32_t kept = split_called && measured ? (measured < 96u ? 96u : measured > 192u ? 192u : measured) : share;
    uint32_t found = 0;
    for (size_t i = 0; i < sizeof picture.shares / sizeof *picture.shares; ++i)
        if (picture.shares[i].pass == &pass)
            found = picture.shares[i].share;
    assert(found == kept);
    if (split_called)
        assert(walk_scratch[0] && walk_scratch[1] && walk_scratch[0] != walk_scratch[1]);

    uint8_t want[HEIGHT * MAX_ROW];
    reference(want);
    for (uint32_t y = 0; y < HEIGHT; ++y) {
        assert(!memcmp(pixels + y * stride, want + y * row_bytes, row_bytes));
        /* Rows below the split are walk 0's, above it walk 1's. */
        uint8_t owner = split_called && y < split_at ? 2u : 1u;
        for (uint32_t i = 0; i < row_bytes; ++i)
            assert(writer[offset + y * stride + i] == owner);
    }
    for (size_t line = 0; line < storage_bytes; line += LINE) {
        uint8_t walks = 0;
        for (size_t i = line; i < line + LINE && i < storage_bytes; ++i)
            walks |= writer[i];
        assert(walks != 3u);
    }
    for (size_t i = 0; i < storage_bytes; ++i)
        if (i < offset || (i - offset) % stride >= row_bytes || i - offset >= HEIGHT * stride)
            assert(storage[i] == FILL && !writer[i]);
    free(writer);
    free(storage);
}

int main(void)
{
    static const uint32_t widths[] = {48, 64, 80, 96};
    static const uint32_t paddings[] = {0, 8, 16, 24, 32, 96};
    static const size_t offsets[] = {0, 8, 16, 24};
    static const uint32_t margins[] = {1, 2, 4};
    unsigned int splits = 0, single = 0;
    for (size_t w = 0; w < sizeof widths / sizeof *widths; ++w)
        for (size_t m = 0; m < sizeof margins / sizeof *margins; ++m) {
            width = widths[w];
            row_bytes = 2u * width;
            margin = margins[m];
            for (size_t i = 0; i < HEIGHT * row_bytes; ++i)
                original[i] = (uint8_t)(i * 7u + i / row_bytes + w * 13u + m);
            for (size_t p = 0; p < sizeof paddings / sizeof *paddings; ++p)
                for (size_t o = 0; o < sizeof offsets / sizeof *offsets; ++o) {
                    size_t stride = row_bytes + paddings[p];
                    static const uint32_t shares[][2] = {{0, 0}, {0, 150}, {96, 40}, {160, 0}, {192, 250}};
                    run(offsets[o], stride, false, ORDER_WALK0_FIRST, 0, 0);
                    for (int order = 0; order < ORDERS; ++order)
                        for (size_t s = 0; s < sizeof shares / sizeof *shares; ++s)
                            run(offsets[o], stride, true, order, shares[s][0], shares[s][1]);
                    if (expected_split(offsets[o], stride, 128u))
                        ++splits;
                    else
                        ++single;
                }
        }

    /* The X-E2S planes at their own pitches, in miniature: the width fixes nothing about lines but pitch
     * minus pixel bytes does. JPEG: rows start lines and fill the pitch. RAW+JPEG: 16 bytes into a line,
     * 96 bytes of padding. Both split at the middle row. */
    width = 64;
    row_bytes = 128;
    margin = 4;
    assert(expected_split(0, row_bytes, 128u) == HEIGHT / 2);
    assert(expected_split(16, row_bytes + 96, 128u) == HEIGHT / 2);
    /* 16 bytes into a line with no padding: every row's first line holds the previous row's last pixels. */
    assert(!expected_split(16, row_bytes, 128u));
    assert(splits && single);
    printf("exr2 split: %u geometries split, %u on one core, all equal to one walk\n", splits, single);
    return 0;
}
