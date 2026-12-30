/* The four-tap picture on several processors (../include/fm_matte_lanes.h). The plan, the places of the rows and the border are
 * fm_matte_inset.h's and the filter's weights ../four_taps.c's; the order and the pixel loops are this file's.
 *
 * The source is cut into bands of BAND rows. Each band is two jobs:
 *   across   its rows are resampled to the photo's width, into a buffer;
 *   down     the photo rows whose place lies in the band are made from its buffer and the edges of its neighbours', and
 *            written to the picture, with the border beside them.
 * Bands are numbered outward from the split, where the photo row lies that keeps its place, first down to the picture's end
 * and then up from the split. A photo row is written between its place and the split, so its memory belongs to bands from
 * its own back to the split. Down is
 * therefore given out only when every band up to its outer neighbour is across: no job writes a source row that is
 * still to be read, and no lane needs a copy of the picture. The border above and below the photo comes last.
 *
 * The pixels are worked on two at a time in one register, as in ../four_taps.c: there a pair's two colors, here one sample
 * of two rows, so that both have the same weights. */
#include "../four_taps.h"
#include "fm_matte_lanes.h"
#include "lanes_layout.h"
#include <string.h>

enum {
    BUFFERS = 12,                       /* bands held; six are enough to always go on */
    BANDS = FM_MATTE_FOUR_TAPS_SIDE / BAND,
    PAIRS = BAND / 2, KINDS = 3,        /* luma, Cb, Cr */
    FILL_ROWS = 16,
    DOWN_COLUMNS = 192,                 /* of a band's buffer at a time: they and the rows written stay in the L1 */
    LOOKS = 40000,                      /* a waiting lane's before its first rest: longer than a job, shorter than a tick */
};
_Static_assert(ENTRIES > 2 * TILE, "a tile's samples have an end mark");

/* Samples to make: where the first of the four source samples is, and the weights' place, both in bytes from the
 * struct `lane`; 0 ends the list. The result of row pair k goes to out[k]. */
struct list { uint32_t entry[ENTRIES], out[PAIRS][ENTRIES]; };

/* One lane's work memory. A word of `samples` is one sample of an even row and, above it, of the row below. */
struct lane {
    uint32_t unused[16];                /* no place is 0 */
    int32_t weights[MATTE_PHASES][MATTE_TAPS];
    uint32_t samples[KINDS][PAIRS][SPAN];
    struct list list[KINDS];
};
_Static_assert(sizeof(struct lane) < 65536, "a place in a lane is 16 bits");

enum kind { NOTHING, ACROSS, DOWN, FILL };
struct work { enum kind kind; uint32_t at; };

struct FM_MatteLanes {
    struct FM_MatteInset inset;
    uint8_t *pixels;
    size_t pitch;
    uint32_t step;                      /* source pixels per photo pixel across, 16.16 */
    uint8_t luma;
    union matte_weights weights[MATTE_PHASES];
    void (*written)(void *start, unsigned int bytes);
    void (*rest)(void);
    struct lane *lane[FM_MATTE_LANES];
    uint32_t *buffer[BUFFERS];
    uint32_t bands, first_band;         /* the split's */
    uint32_t tile;                      /* photo pairs a lane resamples at a time */
    uint32_t fills, given;              /* jobs of border rows; all jobs given to crews */
    /* Under the lock. */
    uint32_t lock, changes;
    uint32_t next_across, across, next_down, next_fill;     /* across: this many, from the split outward, are complete */
    uint32_t used;                      /* a bit per buffer */
    struct work doing[FM_MATTE_LANES];  /* each lane's job, from when it is given out until it is noted as finished */
    uint8_t complete[BANDS + 1], holds[BANDS], waiting[BANDS];  /* by band: its buffer, and the downs that still read it */
};

/* ---- The pixel loops: arch/arm32/lanes_loops.S, or their models. ---- */

/* Rows a and b, `pairs` pairs from the pointers on, as samples of two rows. cr lies PAIRS x SPAN words behind cb. */
void FM_matteUnpack(const uint32_t *a, const uint32_t *b, uint32_t *luma, uint32_t *cb, uint32_t pairs);
void FM_matteAcross(uint32_t *entry, const void *lane);
/* The three lists' results for `pairs` pairs into the band's rows of a buffer's columns. */
void FM_matteColumns(const struct list *lists, uint32_t *column, uint32_t pairs);
/* One photo row from four words of each column. */
void FM_matteDown(const uint32_t *column, uint32_t *out, const int32_t *weights, uint32_t pairs);

#if !defined(__arm__)
static uint32_t weighed(const uint32_t *tap, uint32_t shift, const int32_t *w)
{
    uint32_t sum = MATTE_NARROW_OFFSET;
    for (unsigned int i = 0; i < MATTE_TAPS; ++i)
        sum += (tap[i] >> shift & MATTE_HALVES) * (uint32_t)w[i];
    return matte_narrow(sum);
}

void FM_matteUnpack(const uint32_t *a, const uint32_t *b, uint32_t *luma, uint32_t *cb, uint32_t pairs)
{
    for (uint32_t i = 0; i < pairs; ++i) {
        luma[2 * i] = (a[i] & 255) | (b[i] & 255) << 16;
        luma[2 * i + 1] = (a[i] >> 8 & 255) | (b[i] >> 8 & 255) << 16;
        cb[i] = (a[i] >> 16 & 255) | (b[i] >> 16 & 255) << 16;
        cb[PAIRS * SPAN + i] = a[i] >> 24 | b[i] >> 24 << 16;
    }
}

void FM_matteAcross(uint32_t *entry, const void *lane)
{
    for (; *entry; ++entry) {
        const uint32_t *tap = (const uint32_t *)(const void *)((const uint8_t *)lane + (*entry & 0xffff));
        const int32_t *w = (const int32_t *)(const void *)((const uint8_t *)lane + (*entry >> 16));
        for (unsigned int k = 0; k < PAIRS; ++k)
            entry[ENTRIES * (k + 1)] = weighed(tap + k * SPAN, 0, w);
    }
}

void FM_matteColumns(const struct list *lists, uint32_t *column, uint32_t pairs)
{
    for (uint32_t i = 0; i < pairs; ++i, column += COLUMN)
        for (unsigned int k = 0; k < PAIRS; ++k) {
            uint32_t luma = lists[0].out[k][2 * i] | lists[0].out[k][2 * i + 1] << 8;
            uint32_t color = lists[1].out[k][i] | lists[2].out[k][i] << 8;
            column[2 * k + 1] = (luma & 0xffff) | color << 16;
            column[2 * k + 2] = luma >> 16 | (color & 0xffff0000);
        }
}

void FM_matteDown(const uint32_t *column, uint32_t *out, const int32_t *weights, uint32_t pairs)
{
    for (; pairs; --pairs, column += COLUMN)
        *out++ = weighed(column, 0, weights) | weighed(column, 8, weights) << 8;
}
#endif

/* ---- The work memory. ---- */

static size_t aligned(size_t bytes)
{
    return (bytes + FM_MATTE_LANES_ALIGN - 1) & ~(size_t)(FM_MATTE_LANES_ALIGN - 1);
}

static size_t buffer_bytes(const struct FM_crop_layout *layout)
{
    return aligned(layout->photo.width / 2 * COLUMN * 4);
}

size_t FM_MatteLanes_bytes(const struct FM_crop_layout *layout)
{
    struct FM_MatteInset inset;
    if (!layout || !FM_Matte_insetPlan(*layout, &FM_Matte_fourTaps, &inset))
        return 0;
    return aligned(sizeof(struct FM_MatteLanes)) + FM_MATTE_LANES * aligned(sizeof(struct lane)) + BUFFERS * buffer_bytes(layout);
}

static uint32_t smaller_of(uint32_t a, uint32_t b)
{
    return a < b ? a : b;
}

struct FM_MatteLanes *FM_MatteLanes_open(void *pixels, size_t pitch, const struct FM_crop_layout *layout, uint8_t luma,
                                         void *work, size_t work_bytes, void (*written)(void *start, unsigned int bytes),
                                         void (*rest)(void))
{
    size_t needed = FM_MatteLanes_bytes(layout);
    struct FM_MatteLanes *l = work;
    struct FM_MatteInset inset;
    if (!work || !needed || needed > work_bytes || (uintptr_t)work & (FM_MATTE_LANES_ALIGN - 1) ||
        !FM_Matte_insetPlan(*layout, &FM_Matte_fourTaps, &inset) || !FM_Matte_insetFits(&inset, pixels, pitch))
        return NULL;
    l->inset = inset;
    l->pixels = pixels;
    l->pitch = pitch;
    l->step = matte_column_step(&inset);
    l->luma = luma;
    FM_MatteFourTaps_weights(&inset, l->weights);
    uint8_t *next = (uint8_t *)work + aligned(sizeof *l);
    for (unsigned int k = 0; k < FM_MATTE_LANES; ++k, next += aligned(sizeof(struct lane))) {
        l->lane[k] = (struct lane *)(void *)next;
        l->doing[k].kind = NOTHING;
        for (unsigned int phase = 0; phase < MATTE_PHASES; ++phase)
            for (unsigned int i = 0; i < MATTE_TAPS; ++i)
                l->lane[k]->weights[phase][i] = l->weights[phase].each[i];
    }
    for (unsigned int k = 0; k < BUFFERS; ++k, next += buffer_bytes(layout))
        l->buffer[k] = (uint32_t *)(void *)next;
    l->written = written;
    l->rest = rest;
    l->bands = (inset.picture.height + BAND - 1) / BAND;
    l->first_band = smaller_of(inset.photo.top - inset.picture.top + inset.down, inset.picture.height - 1) / BAND;
    /* The luma samples under a tile: its steps, the filter's other three, and what whole pairs of both kinds add. */
    l->tile = smaller_of(TILE, ((SPAN - 12) << 15) / l->step);
    l->fills = (inset.window.height - inset.photo.height + FILL_ROWS - 1) / FILL_ROWS;
    l->given = l->lock = l->changes = l->next_across = l->across = l->next_down = l->next_fill = l->used = 0;
    memset(l->complete, 0, sizeof l->complete);
    for (uint32_t band = 0; band < l->bands; ++band)
        l->waiting[band] = (uint8_t)(1 + (band > 0) + (band + 1 < l->bands));
    return l;
}

/* ---- Who does what next. ---- */

/* Bands in the order of their across jobs: the one above the split's, the split's and those below it, then upward. */
static uint32_t across_band(const struct FM_MatteLanes *l, uint32_t order)
{
    uint32_t above = l->first_band ? 1 : 0, down = l->bands - l->first_band + above;
    return order < down ? l->first_band - above + order : l->bands - 1 - order;
}

static uint32_t across_order(const struct FM_MatteLanes *l, uint32_t band)
{
    uint32_t above = l->first_band ? 1 : 0;
    return band + above >= l->first_band ? band + above - l->first_band : l->bands - 1 - band;
}

/* And of their down jobs: the split's and those below it, then upward. */
static uint32_t down_band(const struct FM_MatteLanes *l, uint32_t order)
{
    uint32_t down = l->bands - l->first_band;
    return order < down ? l->first_band + order : l->bands - 1 - order;
}

static bool can_go_down(const struct FM_MatteLanes *l, uint32_t band)
{
    return across_order(l, band) < l->across && (!band || across_order(l, band - 1) < l->across) &&
           (band + 1 == l->bands || across_order(l, band + 1) < l->across);
}

/* Between two looks at what a lane waits for; false when the crew is stopped. A wait longer than a job means that another
 * lane is held off its core: this one then sleeps between its looks, so as not to hold off anyone itself. */
static bool wait_on(const struct FM_MatteLanes *l, const struct FM_RowLane *lane, uint32_t *looks)
{
    if (*looks < LOOKS)
        ++*looks;
    else if (l->rest)
        l->rest();
    return FM_RowLane_live(lane);
}

static bool lock(struct FM_MatteLanes *l, const struct FM_RowLane *lane)
{
    uint32_t looks = 0;
    while (__atomic_exchange_n(&l->lock, 1, __ATOMIC_ACQUIRE))
        if (!wait_on(l, lane, &looks))
            return false;
    return true;
}

static void unlock(struct FM_MatteLanes *l)
{
    __atomic_store_n(&l->lock, 0, __ATOMIC_RELEASE);
}

/* A down first: it frees a buffer. */
static struct work choose(struct FM_MatteLanes *l)
{
    if (l->next_down < l->bands && can_go_down(l, down_band(l, l->next_down)))
        return (struct work){DOWN, down_band(l, l->next_down++)};
    if (l->next_across < l->bands && l->used != (1u << BUFFERS) - 1) {
        uint32_t band = across_band(l, l->next_across++), free = 0;
        while (l->used >> free & 1)
            ++free;
        l->used |= 1u << free;
        l->holds[band] = (uint8_t)free;
        return (struct work){ACROSS, band};
    }
    if (l->across == l->bands && l->next_fill < l->fills)
        return (struct work){FILL, l->next_fill++};
    return (struct work){NOTHING, 0};
}

/* The next job. When none can start yet, another lane is at one that this waits for; NOTHING when the crew is stopped. */
static struct work take(struct FM_MatteLanes *l, const struct FM_RowLane *lane)
{
    uint32_t looks = 0;
    for (;;) {
        if (!lock(l, lane))
            return (struct work){NOTHING, 0};
        struct work work = choose(l);
        l->doing[lane->index] = work;
        uint32_t changes = l->changes;
        unlock(l);
        if (work.kind != NOTHING)
            return work;
        while (__atomic_load_n(&l->changes, __ATOMIC_ACQUIRE) == changes)
            if (!wait_on(l, lane, &looks))
                return work;
    }
}

static void note(struct FM_MatteLanes *l, struct work work)
{
    if (work.kind == ACROSS) {
        l->complete[across_order(l, work.at)] = 1;
        while (l->complete[l->across])              /* complete[bands] stays 0 */
            ++l->across;
    } else if (work.kind == DOWN) {
        uint32_t end = smaller_of(work.at + 2, l->bands);
        for (uint32_t band = work.at ? work.at - 1 : 0; band < end; ++band)
            if (!--l->waiting[band])
                l->used &= ~(1u << l->holds[band]);
    }
}

static void finished(struct FM_MatteLanes *l, struct work work, const struct FM_RowLane *lane)
{
    if (!lock(l, lane))
        return;
    note(l, work);
    l->doing[lane->index].kind = NOTHING;
    __atomic_store_n(&l->changes, l->changes + 1, __ATOMIC_RELEASE);
    unlock(l);
}

/* ---- The jobs. ---- */

/* `count` samples `step` apart from `at` on, in samples of the source line as ../four_taps.c lays it out: one sample before
 * the row, then the row. Sample `base` of it is the first word of samples[kind]. */
static void make_list(struct lane *w, unsigned int kind, uint32_t at, uint32_t step, uint32_t base, uint32_t count)
{
    uint32_t *entry = w->list[kind].entry;
    uint32_t samples = (uint32_t)((uint8_t *)w->samples[kind][0] - (uint8_t *)w) - 4 * base;
    uint32_t weights = (uint32_t)((uint8_t *)w->weights - (uint8_t *)w);
    for (; count; --count, at += step)
        *entry++ = (samples + (at >> 16) * 4) | (weights + (at >> 10 & (MATTE_PHASES - 1)) * 16) << 16;
    *entry = 0;
}

static void repeat_ends(uint32_t *samples, uint32_t count, bool start, bool end)
{
    if (start)
        samples[0] = samples[1];
    if (end)
        samples[count + 1] = samples[count + 2] = samples[count];
}

static void across(const struct FM_MatteLanes *l, struct lane *w, uint32_t band)
{
    const struct FM_crop_rect *from = &l->inset.picture;
    const uint8_t *source = l->pixels + from->top * l->pitch + 2 * from->left;
    const uint32_t step = l->step, source_pairs = from->width / 2, pairs = l->inset.photo.width / 2;
    const uint8_t *rows[BAND];
    uint32_t *column = l->buffer[l->holds[band]];
    for (uint32_t i = 0; i < BAND; ++i)             /* past the picture's end its last row again */
        rows[i] = source + smaller_of(band * BAND + i, from->height - 1) * l->pitch;
    for (uint32_t x = 0, count; x < pairs; x += count, column += count * COLUMN) {
        count = smaller_of(l->tile, pairs - x);
        const uint32_t luma = matte_center(2 * x, step), color = matte_center(x, step);
        /* The source pairs under the tile. Sample n of a line is the row's sample n - 1. */
        const uint32_t luma_first = luma >> 16, color_first = color >> 16;
        uint32_t first = smaller_of(luma_first ? (luma_first - 1) / 2 : 0, color_first ? color_first - 1 : 0);
        const uint32_t luma_last = (luma + (2 * count - 1) * step) >> 16, color_last = (color + (count - 1) * step) >> 16;
        uint32_t end = luma_last / 2 + 2;           /* of sample luma_last + 3's pair */
        if (end < color_last + 3)
            end = color_last + 3;
        end = smaller_of(end, source_pairs);
        for (unsigned int k = 0; k < PAIRS; ++k) {
            uint32_t *y = w->samples[0][k], *cb = w->samples[1][k], *cr = w->samples[2][k], n = end - first;
            FM_matteUnpack((const uint32_t *)(const void *)rows[2 * k] + first,
                           (const uint32_t *)(const void *)rows[2 * k + 1] + first, y + 1, cb + 1, n);
            repeat_ends(y, 2 * n, !first, end == source_pairs);
            repeat_ends(cb, n, !first, end == source_pairs);
            repeat_ends(cr, n, !first, end == source_pairs);
        }
        make_list(w, 0, luma, step, 2 * first, 2 * count);
        make_list(w, 1, color, step, first, count);
        make_list(w, 2, color, step, first, count);
        for (unsigned int kind = 0; kind < KINDS; ++kind)
            FM_matteAcross(w->list[kind].entry, w);
        FM_matteColumns(w->list, column, count);
    }
}

/* The first photo row whose place is source row y or below it. */
static uint32_t photo_row(const struct FM_MatteInset *inset, uint32_t y)
{
    const uint32_t height = inset->photo.height;
    uint32_t j = smaller_of(y * height / inset->picture.height, height);
    while (j && FM_Matte_insetSource(inset, j - 1) >> 16 >= y)
        --j;
    while (j < height && FM_Matte_insetSource(inset, j) >> 16 < y)
        ++j;
    return j;
}

/* `rows` rows of the border, `width` pixels wide. */
static void border(const struct FM_MatteLanes *l, uint32_t left, uint32_t top, uint32_t width, uint32_t rows)
{
    FM_Matte_insetFill(l->pixels, l->pitch, (struct FM_crop_rect){left, top, width, rows}, l->luma);
}

static void down(const struct FM_MatteLanes *l, const struct lane *w, uint32_t band)
{
    const struct FM_crop_rect *window = &l->inset.window, *photo = &l->inset.photo;
    const uint32_t from = photo_row(&l->inset, band * BAND), end = photo_row(&l->inset, (band + 1) * BAND);
    const uint32_t pairs = photo->width / 2, right = photo->left + photo->width;
    uint32_t place[BAND];               /* a photo row is at least a source row high */
    uint32_t *column = l->buffer[l->holds[band]];
    /* The picture's first and last row repeat beyond it: the last band's rows already do. */
    const uint32_t *above = band ? l->buffer[l->holds[band - 1]] + BAND : column + 1;
    const uint32_t *below = band + 1 < l->bands ? l->buffer[l->holds[band + 1]] + 1 : column + BAND;
    const uint32_t second = band + 1 < l->bands ? 1 : 0;
    if (from == end)
        return;
    for (uint32_t j = from; j < end; ++j)
        place[j - from] = FM_Matte_insetSource(&l->inset, j);
    border(l, window->left, photo->top + from, photo->left - window->left, end - from);
    border(l, right, photo->top + from, window->left + window->width - right, end - from);
    for (uint32_t x = 0, count; x < pairs; x += count) {
        count = smaller_of(DOWN_COLUMNS, pairs - x);
        for (uint32_t i = x * COLUMN; i < (x + count) * COLUMN; i += COLUMN) {
            column[i] = above[i];
            column[i + BAND + 1] = below[i];
            column[i + BAND + 2] = below[i + second];
        }
        for (uint32_t j = from; j < end; ++j) {
            const uint32_t at = place[j - from];
            uint32_t *row = (uint32_t *)(void *)(l->pixels + (photo->top + j) * l->pitch) + photo->left / 2;
            FM_matteDown(column + x * COLUMN + ((at >> 16) - band * BAND), row + x,
                         w->weights[at >> 10 & (MATTE_PHASES - 1)], count);
        }
    }
    for (uint32_t j = from; l->written && j < end; ++j)
        l->written(l->pixels + (photo->top + j) * l->pitch + 2 * window->left, 2 * window->width);
}

static void fill_rows(const struct FM_MatteLanes *l, uint32_t part)
{
    const struct FM_crop_rect *window = &l->inset.window, *photo = &l->inset.photo;
    uint32_t above = photo->top - window->top, all = window->height - photo->height;
    for (uint32_t i = part * FILL_ROWS; i < smaller_of((part + 1) * FILL_ROWS, all); ++i) {
        const uint32_t y = window->top + i + (i < above ? 0 : photo->height);
        border(l, window->left, y, window->width, 1);
        if (l->written)
            l->written(l->pixels + y * l->pitch + 2 * window->left, 2 * window->width);
    }
}

static void do_work(const struct FM_MatteLanes *l, struct lane *w, struct work work)
{
    if (work.kind == ACROSS)
        across(l, w, work.at);
    else if (work.kind == DOWN)
        down(l, w, work.at);
    else
        fill_rows(l, work.at);
}

/* A row of the crew is one job, whichever is next. */
static void do_jobs(const void *job, unsigned int first, unsigned int last, const struct FM_RowLane *lane)
{
    struct FM_MatteLanes *l = *(struct FM_MatteLanes *const *)job;
    for (; first < last; ++first) {
        struct work work = take(l, lane);
        if (work.kind == NOTHING)
            return;
        do_work(l, l->lane[lane->index], work);
        finished(l, work, lane);
    }
}

unsigned int FM_MatteLanes_left(const struct FM_MatteLanes *l)
{
    return 2 * l->bands + l->fills - l->given;
}

bool FM_MatteLanes_run(struct FM_MatteLanes *l, const struct FM_RowCrew *crew, unsigned int jobs)
{
    jobs = smaller_of(jobs, FM_MatteLanes_left(l));
    l->given += jobs;
    return !jobs || crew->run(crew, do_jobs, &l, sizeof l, jobs);
}

/* ---- After a crew that did not finish. ---- */

bool FM_MatteLanes_recover(struct FM_MatteLanes *l)
{
    if (__atomic_load_n(&l->lock, __ATOMIC_ACQUIRE))
        return false;
    uint32_t left = 2 * l->bands - l->next_across - l->next_down + l->fills - l->next_fill;
    for (unsigned int k = 0; k < FM_MATTE_LANES; ++k)
        left += l->doing[k].kind != NOTHING;
    l->given = 2 * l->bands + l->fills - left;
    return true;
}

/* A job that was given out and not noted is done again from its start, however far its lane came. What it reads is still
 * there: source rows are written over only by jobs that wait for the note, and the buffers it reads are held until it. */
bool FM_MatteLanes_alone(struct FM_MatteLanes *l, unsigned int jobs)
{
    for (jobs = smaller_of(jobs, FM_MatteLanes_left(l)); jobs; --jobs) {
        struct work work = {NOTHING, 0};
        for (unsigned int k = 0; k < FM_MATTE_LANES && work.kind == NOTHING; ++k) {
            work = l->doing[k];
            l->doing[k].kind = NOTHING;
        }
        if (work.kind == NOTHING)
            work = choose(l);
        if (work.kind == NOTHING)
            return false;
        do_work(l, l->lane[0], work);
        note(l, work);
        ++l->given;
    }
    return true;
}
