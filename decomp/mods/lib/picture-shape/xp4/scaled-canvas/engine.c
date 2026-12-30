/* The scaled canvas by the camera's resize engine (engine.h, resz.h). A band of the picture's rows is scaled into a
 * slot of the image pool, and a second pass, one to one, brings it to its place in the picture (fm_matte_bands.h in
 * lib/matte/inset/four-taps says why the bands join and why no row is lost). The cores fill the border beside the
 * engine.
 *
 * One owner at a time: Clarity's passes, playback and the small pictures use the engine too, under semaphore 3. Each pass here
 * takes it, and gives it back at its end, so nobody waits for more than one pass, about 6 ms.
 *
 * The memory: a pass reads rows of the picture or of the slot and writes rows of the other one. place() looks at every address
 * and size directly before the start. Rows are cleaned out of the caches before the engine reads or writes them, and dropped
 * again before a core reads what it wrote. Each row the engine has to write has a mark in its last word, which must be gone.
 *
 * What happens when something goes wrong; `why` names it, and all but BUSY leave the engine alone until power-off:
 *   the engine is not to be had, or a pass is refused, or ends with an error, or leaves a row out:
 *                      in front of the first copy the picture is as it was. The four cores draw the photo, or the caller
 *                      alone if they are not to be had. Later the caller finishes the photo from the row that was reached;
 *                      a band that was scaled but not copied is copied by it.
 *   a pass does not end in 3 s: its transfers are switched off and the engine must report that it stands, within 0.1 s. Then
 *                      it cannot write any more, and the caller goes on as above.
 *   it does not stand: nobody may touch its memory. The slot is kept until power-off, the engine too (it is of no use to the
 *                      camera either), and the photo is stopped half drawn, as one whose picture the camera takes back. */
#include "engine.h"
#include "fm_caches.h"
#include "fm_matte_bands.h"
#include "fm_matte_frame.h"
#include "fm_memory.h"
#include "lanes.h"
#include "resz.h"

#ifndef __SOFTFP__
#pragma GCC target("general-regs-only")
#endif

enum {
    SLOT_BYTES = 6 << 20, ALIGNED = 16,
    FIRST_WAIT = 300, WAIT = 2000,              /* ms for the engine: in front of the first pass, and in the middle of a photo */
    PASS_WAIT = 1000, LATE_WAIT = 2000,         /* ms for the end of a pass that takes 6 */
    STOP_TICKS = 10,
    ALONE_ROWS = 16,                            /* a call, when the caller finishes a photo */
};
#define MARK 0xFF00FF00u                        /* Y0 0, Y1 255, Cb 0, Cr 255: no filter makes it of a photo */

enum engine_why {
    ENGINE_FINE, ENGINE_LAYOUT, ENGINE_PLACE, ENGINE_LEASE, ENGINE_BUSY, ENGINE_REFUSED, ENGINE_ERROR, ENGINE_LATE, ENGINE_ROWS,
    ENGINE_STUCK, ENGINE_OFF,
};

/* For a debugger or a test, since power-on; times in microseconds. */
struct engine_state {
    unsigned int photos;        /* drawn by the engine */
    unsigned int cores;         /* left to the cores, in whole or from some row on */
    unsigned int why;           /* the last of those: enum engine_why */
    unsigned int off;           /* what ended the engine's use until power-off */
    unsigned int passes, late;  /* all photos: passes that ended, and those that took more than a second */
    unsigned int engine_us;     /* the last photo's: from the start of each pass to its end */
    unsigned int wait_us;       /* for the engine to be free */
    unsigned int total_us;      /* from the first call to the last, the chain's rests included */
    unsigned int bands, error;  /* its plan: bands, and their distance from a common raster in 1/4096 source rows */
    unsigned int finished;      /* photos the caller finished after the engine had begun */
    unsigned int plan_us;       /* the last plan that was made */
} FM_PictureShape_engineState __attribute__((used));
#define state FM_PictureShape_engineState

/* One photo at a time: the chain runs on one task. */
static struct {
    struct FM_MemoryBlock slot;
    struct FM_crop_layout layout;
    uint8_t *pixels;
    size_t pitch, slot_pitch;
    unsigned int band;                  /* the next one */
    unsigned int first, end;            /* the box's rows that are in their place */
    unsigned int clean_first, clean_end;        /* the picture's rows that no cache holds a change of */
    unsigned int side_first, side_rows; /* rows of the box whose border at the sides is still to come */
    unsigned int since;
    struct FM_MatteInset rest;          /* what the caller draws of the photo, */
    unsigned int step;                  /* and its next step */
    bool alone;                         /* the caller finishes the photo */
    uint8_t luma;
    bool open, begun;
} photo;

/* A photo that keeps its size, on its canvas (matte_around_*). `photo` has the picture. */
static struct {
    uint8_t *canvas;
    uint32_t bytes;
    size_t pitch;
    struct FM_crop_rect window, inner;
    unsigned int row;                   /* rows of the photo that are copied */
    unsigned int border;                /* rows of the canvas whose border is drawn */
    bool started, cores, stuck;
} around;

/* The last layout's plan: the search takes a while, and a setting stays for many photos. */
static struct {
    struct FM_crop_layout layout;
    struct FM_MatteBands bands;
    bool known, fine;
} plan;

/* Whom the end of a pass is told; 0: nobody waits any more, and a flag would be taken for another pass's. */
static volatile uint32_t waiting;

RESZ_INTERRUPT static void pass_ended(void)
{
    const uint32_t task = waiting;
    if (task)
        (void)RESZ_notify(task, RESZ_FLAG);
}

/* ---- Rows and caches ---- */

/* Rows of the picture or the slot, without the padding behind the last one. */
static void drop_lines(const uint8_t *rows, size_t pitch, unsigned int count, unsigned int bytes)
{
    if (count)
        (void)FM_Caches_transferEnclosing(rows, (count - 1) * (unsigned int)pitch + bytes, FM_CACHES_CLEAN_INVALIDATE,
                                          FM_CACHES_NONE);
}

/* The picture's rows first .. end - 1, and all between them and those that were cleaned before. */
static void clean_picture(unsigned int first, unsigned int end)
{
    const unsigned int bytes = 2 * photo.layout.picture.width;
    if (photo.clean_first >= photo.clean_end)
        photo.clean_first = photo.clean_end = first;
    if (first < photo.clean_first) {
        drop_lines(photo.pixels + first * photo.pitch, photo.pitch, photo.clean_first - first, bytes);
        photo.clean_first = first;
    }
    if (end > photo.clean_end) {
        drop_lines(photo.pixels + photo.clean_end * photo.pitch, photo.pitch, end - photo.clean_end, bytes);
        photo.clean_end = end;
    }
}

/* The picture's rows that a band's two passes read and write. */
static void clean_for(const struct FM_MatteBand *band)
{
    const unsigned int top = plan.bands.box.top + band->row, source_end = band->source + (band->source_rows + 3) / 4 * 4;
    clean_picture(band->source < top ? band->source : top,
                  source_end > top + band->rows ? source_end : top + band->rows);
}

static volatile uint32_t *last_word(uint8_t *rows, size_t pitch, unsigned int row)
{
    return (volatile uint32_t *)(void *)(rows + row * pitch + 2 * plan.bands.box.width - 4);
}

static uint8_t *place_of(const struct FM_MatteBand *band)
{
    return photo.pixels + (plan.bands.box.top + band->row) * photo.pitch + 2 * plan.bands.box.left;
}

static void fill(struct FM_crop_rect rect)
{
    if (!rect.width || !rect.height)
        return;
    FM_Matte_insetFill(photo.pixels, photo.pitch, rect, photo.luma);
}

/* The border left and right of the box's rows, over the columns of the box that are not the photo's. */
static void fill_sides(unsigned int first, unsigned int rows)
{
    const struct FM_crop_rect window = photo.layout.window, inner = photo.layout.photo;
    const unsigned int top = plan.bands.box.top + first, right = inner.left + inner.width;
    uint8_t *row = photo.pixels + top * photo.pitch + 2 * window.left;
    if (!rows)
        return;
    drop_lines(row, photo.pitch, rows, 2 * window.width);       /* what the engine wrote; nobody has changed these lines since */
    fill((struct FM_crop_rect){window.left, top, inner.left - window.left, rows});
    fill((struct FM_crop_rect){right, top, window.left + window.width - right, rows});
    drop_lines(row, photo.pitch, rows, 2 * window.width);
}

static void fill_waiting_sides(void)
{
    fill_sides(photo.side_first, photo.side_rows);
    photo.side_rows = 0;
}

static void fill_ends(void)
{
    const struct FM_crop_rect window = photo.layout.window, inner = photo.layout.photo;
    const unsigned int below = inner.top + inner.height;
    const struct FM_crop_rect ends[2] = {{window.left, window.top, window.width, inner.top - window.top},
                                         {window.left, below, window.width, window.top + window.height - below}};
    for (unsigned int k = 0; k < 2; ++k) {
        uint8_t *row = photo.pixels + ends[k].top * photo.pitch + 2 * window.left;
        drop_lines(row, photo.pitch, ends[k].height, 2 * window.width);
        fill(ends[k]);
        drop_lines(row, photo.pitch, ends[k].height, 2 * window.width);
    }
}

/* ---- One pass ---- */

/* What a pass may touch. */
enum area { PICTURE, SLOT, CANVAS };

/* The whole of [at, at + rows) lies in that area. */
static bool inside(uint32_t at, size_t pitch, unsigned int rows, unsigned int width, enum area area)
{
    const uint32_t base = RESZ_address(area == SLOT ? photo.slot.address : area == CANVAS ? (void *)around.canvas : (void *)photo.pixels);
    const uint32_t bytes = area == SLOT ? SLOT_BYTES : area == CANVAS ? around.bytes : (uint32_t)photo.pitch * photo.layout.picture.height;
    const uint32_t length = (rows - 1) * (uint32_t)pitch + 2 * width;
    return rows && at >= base && at - base <= bytes && length <= bytes - (at - base);
}

/* What stock's start would hang on, and what must never be written. */
static bool place(const struct resz_pass *p, enum area from, enum area to)
{
    const uint32_t source_pitch = 2 * p->source_pitch, target_pitch = 2 * p->target_pitch;
    if (((p->source | p->target | source_pitch | target_pitch) & (ALIGNED - 1)) || (p->source_width & 7) ||
        (p->target_width & 7) ||
        (p->target_height & 3) || p->target_width < 8 || p->target_height < 4 || p->source_width < p->target_width ||
        p->source_height < p->target_height || p->source_width > p->source_pitch || p->target_width > p->target_pitch ||
        p->source_width - 1 >= 2 * (p->target_width - 1) || p->source_height - 1 >= 2 * (p->target_height - 1))
        return false;
    /* It reads whole fours of rows. */
    return inside(p->source, source_pitch, (p->source_height + 3) / 4 * 4, p->source_width, from) &&
           inside(p->target, target_pitch, p->target_height, p->target_width, to);
}

/* A pass that never told its end. True when it cannot write any more. */
static bool stop(void)
{
    waiting = 0;
    RESZ_REGISTER(0x100) &= ~(uint32_t)RESZ_TRANSFERS;
    RESZ_REGISTER(0x104) &= ~(uint32_t)RESZ_TRANSFERS;
    for (unsigned int k = 0; RESZ_REGISTER(0x10C) != RESZ_IDLE; ++k) {
        if (k == STOP_TICKS)
            return false;
        RESZ_sleep(1);
    }
    return true;
}

/* The engine is ours. The start of a pass, `beside` while it runs, and its end. */
static enum engine_why run_owned(struct resz_pass *p, void (*beside)(void))
{
    uint32_t seen = 0;
    (void)RESZ_wait(RESZ_FLAG, &seen, 0);       /* a flag left over from an earlier use */
    waiting = RESZ_task();
    p->ended = pass_ended;
    const unsigned int since = RESZ_microseconds();
    if (RESZ_start(p)) {
        waiting = 0;
        if (!RESZ_give())
            return ENGINE_REFUSED;
        /* Not given back: stock reports a trouble with the interrupt, but has started the engine all the same. */
        if (!stop())
            return ENGINE_STUCK;
        (void)RESZ_end();
        (void)RESZ_give();
        return ENGINE_ERROR;
    }
    if (beside)
        beside();
    bool ended = !RESZ_wait(RESZ_FLAG, &seen, PASS_WAIT);
    if (!ended) {
        ++state.late;
        ended = !RESZ_wait(RESZ_FLAG, &seen, LATE_WAIT);
    }
    state.engine_us += RESZ_microseconds() - since;
    if (!ended && !stop())
        return ENGINE_STUCK;
    waiting = 0;
    const bool fine = !RESZ_end();              /* it stands: this reads its errors and does not wait */
    const bool given = !RESZ_give();
    if (!ended) {
        (void)RESZ_wait(RESZ_FLAG, &seen, 0);
        return ENGINE_LATE;
    }
    ++state.passes;
    return fine && given ? ENGINE_FINE : ENGINE_ERROR;
}

static enum engine_why run(struct resz_pass *p, enum area from, enum area to, void (*beside)(void))
{
    const unsigned int since = RESZ_microseconds();
    /* Stock's take has no limit, so it is asked for with one first. Whoever comes in between holds it for one pass. */
    if (RESZ_ask(RESZ_SEMAPHORE, photo.begun || to == CANVAS ? WAIT : FIRST_WAIT)) {
        state.wait_us += RESZ_microseconds() - since;
        return ENGINE_BUSY;
    }
    (void)RESZ_yield(RESZ_SEMAPHORE);
    if (RESZ_take())
        return ENGINE_BUSY;
    state.wait_us += RESZ_microseconds() - since;
    if (!place(p, from, to)) {
        (void)RESZ_give();
        return ENGINE_PLACE;
    }
    return run_owned(p, beside);
}

/* ---- A band ---- */

static void beside_scaling(void)
{
    fill_waiting_sides();
    if (photo.band + 1 < plan.bands.count)
        clean_for(&plan.bands.band[photo.band + 1]);
}

static bool scaled(const struct FM_MatteBand *band)
{
    uint8_t *made = photo.slot.address;
    for (unsigned int row = band->skip; row < band->skip + band->rows; ++row) {
        drop_lines((const uint8_t *)last_word(made, photo.slot_pitch, row), 4, 1, 4);
        if (*last_word(made, photo.slot_pitch, row) == MARK)
            return false;
    }
    return true;
}

static enum engine_why scale(const struct FM_MatteBand *band)
{
    const struct FM_MatteBands *b = &plan.bands;
    uint8_t *made = photo.slot.address;
    struct resz_pass p = {
        .source = RESZ_address(photo.pixels + band->source * photo.pitch + 2 * b->source_left),
        .target = RESZ_address(made),
        .source_width = b->source_width, .source_height = band->source_rows, .target_width = b->box.width,
        .target_height = band->made, .source_pitch = (uint32_t)photo.pitch / 2, .target_pitch = (uint32_t)photo.slot_pitch / 2,
    };
    clean_for(band);
    for (unsigned int row = 0; row < band->made; ++row) {
        *last_word(made, photo.slot_pitch, row) = MARK;
        drop_lines((const uint8_t *)last_word(made, photo.slot_pitch, row), 4, 1, 4);
    }
    const enum engine_why why = run(&p, PICTURE, SLOT, beside_scaling);
    return why != ENGINE_FINE || scaled(band) ? why : ENGINE_ROWS;
}

/* Into rows of the picture that no band reads any more. */
static enum engine_why copy(const struct FM_MatteBand *band)
{
    uint8_t *made = (uint8_t *)photo.slot.address + band->skip * photo.slot_pitch, *rows = place_of(band);
    struct resz_pass p = {
        .source = RESZ_address(made), .target = RESZ_address(rows),
        .source_width = plan.bands.box.width, .source_height = band->rows, .target_width = plan.bands.box.width,
        .target_height = band->rows, .source_pitch = (uint32_t)photo.slot_pitch / 2, .target_pitch = (uint32_t)photo.pitch / 2,
    };
    if (!place(&p, SLOT, PICTURE))
        return ENGINE_PLACE;            /* before a mark is written */
    for (unsigned int row = 0; row < band->rows; ++row) {
        *last_word(rows, photo.pitch, row) = ~*last_word(made, photo.slot_pitch, row);
        drop_lines((const uint8_t *)last_word(rows, photo.pitch, row), 4, 1, 4);
    }
    const enum engine_why why = run(&p, SLOT, PICTURE, 0);
    if (why != ENGINE_FINE)
        return why;
    for (unsigned int row = 0; row < band->rows; ++row) {
        drop_lines((const uint8_t *)last_word(rows, photo.pitch, row), 4, 1, 4);
        if (*last_word(rows, photo.pitch, row) == ~*last_word(made, photo.slot_pitch, row))
            return ENGINE_ROWS;
    }
    return ENGINE_FINE;
}

/* The same by the caller. */
static void copy_alone(const struct FM_MatteBand *band)
{
    const unsigned int words = plan.bands.box.width / 2;
    uint8_t *made = (uint8_t *)photo.slot.address + band->skip * photo.slot_pitch, *rows = place_of(band);
    drop_lines(made, photo.slot_pitch, band->rows, 4 * words);
    drop_lines(rows, photo.pitch, band->rows, 4 * words);
    for (unsigned int row = 0; row < band->rows; ++row) {
        const uint32_t *from = (const uint32_t *)(const void *)(made + row * photo.slot_pitch);
        uint32_t *to = (uint32_t *)(void *)(rows + row * photo.pitch);
        for (unsigned int i = 0; i < words; ++i)
            to[i] = from[i];
    }
    drop_lines(rows, photo.pitch, band->rows, 4 * words);
}

static void in_place(const struct FM_MatteBand *band)
{
    if (!photo.begun) {
        photo.first = band->row;
        photo.end = band->row + band->rows;
    } else if (band->row < photo.first) {
        photo.first = band->row;
    } else {
        photo.end = band->row + band->rows;
    }
    photo.begun = true;
    photo.side_first = band->row;
    photo.side_rows = band->rows;
    ++photo.band;
}

/* ---- Without the engine ---- */

/* The slot is left to the engine for good. */
static enum engine_step stuck(void)
{
    photo.slot.address = NULL;
    photo.open = false;
    return ENGINE_FAILED;
}

static enum engine_step go_on_alone(enum engine_why why)
{
    struct FM_crop_layout layout = photo.layout;
    ++state.cores;
    state.why = why;
    if (why != ENGINE_BUSY)
        state.off = why;
    if (why == ENGINE_STUCK)
        return stuck();
    if (!photo.begun) {
        /* Nothing is drawn. The lanes take a slot of their own; without them the slot here is the caller's memory. */
        if (FM_PictureShape_lanesOpen(&layout)) {
            FM_PictureShape_engineClose();
            return ENGINE_LANES;
        }
    } else {
        /* The rest on the bands' raster: their box, from the part of the picture they use. */
        const struct FM_MatteBands *b = &plan.bands;
        const unsigned int out = b->first / FM_MATTE_BAND_ONE;
        layout.photo = b->box;
        if (b->box.top >= out && b->box.top + b->box.height <= layout.picture.height - out && b->box.left >= b->source_left &&
            b->box.left + b->box.width <= b->source_left + b->source_width) {
            layout.picture.top = out;
            layout.picture.height -= 2 * out;
            layout.picture.left = b->source_left;
            layout.picture.width = b->source_width;
        }
        ++state.finished;
    }
    drop_lines(photo.slot.address, SLOT_BYTES, 1, SLOT_BYTES);
    if (!FM_Matte_insetPlan(layout, &FM_Matte_fourTaps, &photo.rest) || FM_Matte_insetScratch(&photo.rest) > SLOT_BYTES ||
        !FM_Matte_insetFits(&photo.rest, photo.pixels, photo.pitch) ||
        (photo.begun && !FM_Matte_insetResume(&photo.rest, photo.first, photo.end)))
        return ENGINE_FAILED;
    FM_Matte_insetBegin(photo.pixels, photo.pitch, &photo.rest, photo.slot.address);
    photo.step = 0;
    photo.alone = true;
    return ENGINE_MORE;
}

static enum engine_step done(void)
{
    state.total_us = RESZ_microseconds() - photo.since;
    return ENGINE_DONE;
}

/* ---- A photo ---- */

static bool same(const struct FM_crop_rect *a, const struct FM_crop_rect *b)
{
    return a->left == b->left && a->top == b->top && a->width == b->width && a->height == b->height;
}

static bool planned(const struct FM_crop_layout *layout)
{
    if (!plan.known || !same(&plan.layout.picture, &layout->picture) || !same(&plan.layout.window, &layout->window) ||
        !same(&plan.layout.photo, &layout->photo)) {
        const unsigned int since = RESZ_microseconds();
        /* The slot's rows are the box's, which is at most 14 columns wider than the photo, in steps of 16 bytes. */
        plan.fine = FM_MatteBands_plan(layout, SLOT_BYTES / (2 * (layout->photo.width + 14)), &plan.bands);
        plan.layout = *layout;
        plan.known = true;
        state.plan_us = RESZ_microseconds() - since;
    }
    return plan.fine;
}

static bool refuse(enum engine_why why)
{
    ++state.cores;
    state.why = why;
    return false;
}

bool FM_PictureShape_engineOpen(const struct FM_crop_layout *layout)
{
    if (photo.open || state.off)
        return refuse(ENGINE_OFF);
    if (!planned(layout))
        return refuse(ENGINE_LAYOUT);
    photo.slot = FM_Memory_reserveLease(SLOT_BYTES, 64, FM_MEMORY_OTHER_CORE);
    if (!photo.slot.address)
        return refuse(ENGINE_LEASE);
    drop_lines(photo.slot.address, SLOT_BYTES, 1, SLOT_BYTES);          /* lines left by the slot's earlier users */
    photo.layout = *layout;
    photo.slot_pitch = 2 * plan.bands.box.width;
    photo.pixels = NULL;
    photo.alone = false;
    photo.band = photo.first = photo.end = photo.clean_first = photo.clean_end = photo.side_rows = 0;
    photo.begun = false;
    photo.open = true;
    return true;
}

void FM_PictureShape_engineClose(void)
{
    if (!photo.open)
        return;
    photo.open = false;
    /* Nothing of ours stays in a cache over a slot stock will use. */
    drop_lines(photo.slot.address, SLOT_BYTES, 1, SLOT_BYTES);
    FM_Memory_release(photo.slot);
    photo.slot.address = NULL;
}

static enum engine_step alone(void)
{
    FM_Matte_insetRows(photo.pixels, photo.pitch, &photo.rest, photo.luma, photo.slot.address, photo.step, ALONE_ROWS);
    photo.step += ALONE_ROWS;
    if (photo.step < FM_Matte_insetSteps(&photo.rest))
        return ENGINE_MORE;
    if (photo.begun) {                  /* the box's rows are all there, its edges and the engine's rows still without a border */
        fill_sides(0, plan.bands.box.height);
        fill_ends();
    }
    return done();
}

enum engine_step FM_PictureShape_engineDraw(void *pixels, size_t pitch, const struct FM_crop_layout *layout, uint8_t luma)
{
    if (!photo.open || !same(&layout->photo, &photo.layout.photo) || !same(&layout->window, &photo.layout.window))
        return ENGINE_FAILED;
    if (photo.alone)
        return alone();
    if (!photo.pixels) {
        photo.pixels = pixels;
        photo.pitch = pitch;
        photo.luma = luma;
        photo.since = RESZ_microseconds();
        state.engine_us = state.wait_us = state.total_us = 0;
        state.bands = plan.bands.count;
        state.error = plan.bands.error;
        /* What place() would refuse at any band leaves the engine usable for the next photo. */
        if ((((uintptr_t)pixels | pitch) & (ALIGNED - 1)) || pitch < 2 * layout->picture.width || pitch > 0x10000) {
            const enum engine_step step = go_on_alone(ENGINE_PLACE);
            state.off = 0;
            return step;
        }
    }
    const struct FM_MatteBand *band = &plan.bands.band[photo.band];
    enum engine_why why = scale(band);
    if (why == ENGINE_FINE) {
        why = copy(band);
        if (why != ENGINE_FINE && why != ENGINE_STUCK)
            copy_alone(band);           /* the engine stands, and the slot has the band */
        if (why != ENGINE_STUCK)
            in_place(band);
    }
    if (why != ENGINE_FINE)
        return go_on_alone(why);
    if (photo.band < plan.bands.count)
        return ENGINE_MORE;
    fill_waiting_sides();
    fill_ends();
    ++state.photos;
    return done();
}

/* ---- Around the photo ---- */

/* The engine's bands are of the size its copies in a scaled photo have; a core copies a few rows a call. */
enum { AROUND_ROWS = 512, AROUND_CORE_ROWS = 64, CANVAS_LINE = 64 };

bool FM_PictureShape_engineUsable(void) { return !state.off; }
bool FM_PictureShape_aroundStuck(void) { return around.stuck; }
void FM_PictureShape_aroundOpen(void) { around.started = around.stuck = false; }

/* The border of the canvas' rows up to `end`, whose part of the photo is there. Rows never share a cache line. */
static void border_up_to(unsigned int end)
{
    const struct FM_crop_rect in = around.inner;
    const unsigned int bytes = 2 * around.window.width, right = in.left + in.width, bottom = in.top + in.height;
    while (around.border < end) {
        const unsigned int first = around.border;
        unsigned int last = end;
        if (first < in.top)
            last = last < in.top ? last : in.top;
        else if (first < bottom)
            last = last < bottom ? last : bottom;
        uint8_t *rows = around.canvas + first * around.pitch;
        drop_lines(rows, around.pitch, last - first, bytes);
        if (first >= in.top && first < bottom) {
            FM_Matte_insetFill(around.canvas, around.pitch, (struct FM_crop_rect){0, first, in.left, last - first}, photo.luma);
            FM_Matte_insetFill(around.canvas, around.pitch, (struct FM_crop_rect){right, first, around.window.width - right, last - first},
                                photo.luma);
        } else {
            FM_Matte_insetFill(around.canvas, around.pitch, (struct FM_crop_rect){0, first, around.window.width, last - first}, photo.luma);
        }
        drop_lines(rows, around.pitch, last - first, bytes);
        around.border = last;
    }
}

static void beside_copy(void)
{
    border_up_to(around.inner.top + around.row);
}

static volatile uint32_t *canvas_word(unsigned int row)
{
    return (volatile uint32_t *)(void *)(around.canvas + (around.inner.top + row) * around.pitch + 2 * (around.inner.left + around.inner.width) - 4);
}

static const uint8_t *picture_row(unsigned int row)
{
    return photo.pixels + row * photo.pitch;
}

static uint32_t picture_word(unsigned int row)
{
    return *(const uint32_t *)(const void *)(picture_row(row) + 2 * around.inner.width - 4);
}

static enum engine_why copy_around(unsigned int rows)
{
    const struct FM_crop_rect in = around.inner;
    uint8_t *target = around.canvas + (in.top + around.row) * around.pitch;
    struct resz_pass p = {
        .source = RESZ_address(picture_row(around.row)), .target = RESZ_address(target + 2 * in.left),
        .source_width = in.width, .source_height = rows, .target_width = in.width, .target_height = rows,
        .source_pitch = (uint32_t)photo.pitch / 2, .target_pitch = (uint32_t)around.pitch / 2,
    };
    if (!place(&p, PICTURE, CANVAS))
        return ENGINE_PLACE;
    drop_lines(picture_row(around.row), photo.pitch, rows, 2 * in.width);
    drop_lines(target, around.pitch, rows, 2 * around.window.width);
    for (unsigned int row = around.row; row < around.row + rows; ++row) {
        *canvas_word(row) = ~picture_word(row);
        drop_lines((const uint8_t *)canvas_word(row), 4, 1, 4);
    }
    const enum engine_why why = run(&p, PICTURE, CANVAS, beside_copy);
    if (why != ENGINE_FINE)
        return why;
    for (unsigned int row = around.row; row < around.row + rows; ++row) {
        drop_lines((const uint8_t *)canvas_word(row), 4, 1, 4);
        if (*canvas_word(row) == ~picture_word(row))
            return ENGINE_ROWS;
    }
    return ENGINE_FINE;
}

/* The same by the caller, also under an engine that cannot be stopped: it writes the same pixels. */
static void copy_around_alone(unsigned int rows)
{
    const unsigned int words = around.inner.width / 2;
    uint8_t *target = around.canvas + (around.inner.top + around.row) * around.pitch;
    drop_lines(target, around.pitch, rows, 2 * around.window.width);
    for (unsigned int row = 0; row < rows; ++row) {
        const uint32_t *from = (const uint32_t *)(const void *)picture_row(around.row + row);
        uint32_t *to = (uint32_t *)(void *)(target + row * around.pitch + 2 * around.inner.left);
        for (unsigned int i = 0; i < words; ++i)
            to[i] = from[i];
    }
    drop_lines(target, around.pitch, rows, 2 * around.window.width);
}

static bool around_fits(const struct FM_crop_layout *l)
{
    const struct FM_crop_rect w = l->window, in = l->photo;
    return photo.pixels && around.canvas && !((uintptr_t)photo.pixels & 3) && !(photo.pitch & 3) && photo.pitch <= 0x10000 &&
           !((RESZ_address(around.canvas) | around.pitch) & (CANVAS_LINE - 1)) && around.pitch <= 0x10000 && !l->picture.left && !l->picture.top &&
           in.width && in.height && !(in.width & 7) && !(in.height & 3) && !(in.left & 7) && in.width == l->picture.width &&
           in.height == l->picture.height && photo.pitch >= 2 * in.width && !w.left && !w.top && !(w.width & 15) && !(w.height & 7) &&
           w.width <= FM_MATTE_FRAME_MAX_SIDE && w.height <= FM_MATTE_FRAME_MAX_SIDE && in.left < w.width &&
           in.width < w.width - in.left && in.top < w.height && in.height < w.height - in.top && 2 * w.width <= around.pitch &&
           around.pitch * w.height <= around.bytes;
}

enum around_step FM_PictureShape_aroundDraw(const void *pixels, size_t pitch, const struct FM_crop_layout *layout, uint8_t luma,
                                         void *canvas, size_t canvas_pitch, size_t canvas_bytes)
{
    if (photo.open)
        return AROUND_REFUSED;
    if (!around.started) {
        photo.pixels = (uint8_t *)(uintptr_t)pixels;            /* read only here */
        photo.pitch = pitch;
        photo.layout = *layout;
        photo.luma = luma;
        photo.since = RESZ_microseconds();
        photo.begun = false;
        around.canvas = canvas;
        around.pitch = canvas_pitch;
        around.bytes = (uint32_t)canvas_bytes;
        around.window = layout->window;
        around.inner = layout->photo;
        around.row = around.border = 0;
        around.cores = state.off;
        if (!around_fits(layout))
            return AROUND_REFUSED;
        around.started = true;
        state.engine_us = state.wait_us = state.total_us = state.bands = state.error = 0;
    }
    const unsigned int left = around.inner.height - around.row;
    unsigned int rows = around.cores ? AROUND_CORE_ROWS : AROUND_ROWS;
    rows = rows < left ? rows : left;
    if (!around.cores) {
        const enum engine_why why = copy_around(rows);
        if (why != ENGINE_FINE) {
            ++state.cores;
            state.why = why;
            if (why != ENGINE_BUSY && why != ENGINE_PLACE)
                state.off = why;
            around.stuck = why == ENGINE_STUCK;
            around.cores = true;
            return AROUND_MORE;                           /* this band again, by the caller */
        }
        ++state.bands;
    } else {
        copy_around_alone(rows);
    }
    around.row += rows;
    if (around.cores)
        beside_copy();
    if (around.row < around.inner.height)
        return AROUND_MORE;
    border_up_to(around.window.height);
    if (!around.cores)
        ++state.photos;
    state.total_us = RESZ_microseconds() - photo.since;
    around.started = false;
    return AROUND_DONE;
}
