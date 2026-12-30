/* A photo's border by the resize engine (../engine.c) with the camera stood in for: an engine that reads and writes memory, and a
 * cache that holds every line until it is cleaned or dropped, and gives changed ones back when it likes. The picture must be
 * the one a single pass would have made, whatever the engine does with any of the passes. */
#define FM_SCALED_CANVAS_HOST_TEST 1
#include "../engine.c"
#include "fm_matte_frame.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { OWN = 1000, LINE = 64, BUS = 0x20000000, AHEAD = 1 << 16 };
/* What the cores see, what they saw when the line came in, and what lies in memory. The picture, a gap, the slot. */
static uint8_t *cached, *loaded, *memory, *before;
static size_t arena, slot_at;
static struct { bool lent, never_back; unsigned int reserves; } pool;
static struct { unsigned int pass, at, lanes; enum { FINE, NEVER, STANDS_NOT, ERROR, SHORT, REFUSE, TAKEN, STARTED } what; bool held, running, centered; struct resz_pass p; } fake;
volatile uint32_t resz_fake_registers[0x120 / 4];

static uint8_t *device(uint32_t address, size_t bytes)
{
    assert(address >= BUS && address - BUS + bytes <= arena);
    return memory + (address - BUS);
}
uint32_t RESZ_address(const volatile void *at)
{
    const size_t offset = (size_t)((const volatile uint8_t *)at - cached);
    assert(offset <= arena);
    return BUS + (uint32_t)offset;
}
static void line(size_t at, bool drop)
{
    if (memcmp(cached + at, loaded + at, LINE))
        memcpy(memory + at, cached + at, LINE);
    if (drop)
        memcpy(cached + at, memory + at, LINE);
    memcpy(loaded + at, cached + at, LINE);
}
int (FM_Caches_transferEnclosing)(const void *storage, unsigned int bytes, enum FM_CachesKind kind, enum FM_CachesFlags flags)
{
    const size_t from = (size_t)((const uint8_t *)storage - cached), end = from + bytes;
    assert(kind == FM_CACHES_CLEAN_INVALIDATE && flags == FM_CACHES_NONE && end <= arena);
    for (size_t at = from / LINE * LINE; at < end; at += LINE)
        line(at, true);
    return 1;
}
struct FM_MemoryBlock FM_Memory_reserveLease(unsigned int bytes, unsigned int alignment, enum FM_MemoryShare share)
{
    assert(!pool.lent && share == FM_MEMORY_OTHER_CORE && bytes == SLOT_BYTES && alignment == LINE);
    pool.lent = true;
    ++pool.reserves;
    return (struct FM_MemoryBlock){cached + slot_at, bytes, FM_MEMORY_CACHED};
}
void FM_Memory_release(struct FM_MemoryBlock block)
{
    assert(pool.lent && block.address == cached + slot_at && !fake.running);     /* never under a pass that may still write */
    pool.lent = false;
}
bool FM_PictureShape_lanesOpen(const struct FM_crop_layout *layout) { (void)layout; return fake.lanes; }

/* ---- The engine ---- */

static double place_at(double count, double made, double step, double j, bool centered)
{
    return centered ? (count - 1) / 2 + (j - (made - 1) / 2) * step : j * step;
}
/* Byte of pixel x's luma in a packed row. Chroma is taken from the nearest pair, across. */
#define LUMA(x) (4 * ((x) / 2) + ((x) & 1))
static uint8_t *weigh(const uint8_t *from, size_t pitch, unsigned int rows, unsigned int width, double y, double step_x, unsigned int made,
                      bool centered, uint8_t *out, uint8_t *to)
{
    const int y0 = (int)floor(y), last = (int)rows - 1;
    const double fy = y - y0;
    const uint8_t *a = from + (y0 < 0 ? 0 : y0 > last ? last : y0) * pitch, *b = from + (y0 + 1 < 0 ? 0 : y0 + 1 > last ? last : y0 + 1) * pitch;
    for (unsigned int x = 0; x < made; ++x) {
        double px = place_at(width, made, step_x, x, centered);
        const int x0 = (int)floor(px), x1 = x0 + 1 < (int)width ? x0 + 1 : x0;
        const double fx = px - x0;
        const unsigned int l0 = LUMA((unsigned int)x0), l1 = LUMA((unsigned int)x1), color = 4 * ((unsigned int)x0 / 2) + 2 + (x & 1);
        out[LUMA(x)] = (uint8_t)((a[l0] * (1 - fx) + a[l1] * fx) * (1 - fy) + (b[l0] * (1 - fx) + b[l1] * fx) * fy + .5);
        out[4 * (x / 2) + 2 + (x & 1)] = (uint8_t)(a[color] * (1 - fy) + b[color] * fy + .5);
    }
    if (to)
        memcpy(to, out, 2 * made);
    return out;
}
static void work(const struct resz_pass *p, unsigned int rows)
{
    static uint8_t out[16384];
    const unsigned int fours = (p->source_height + 3) / 4 * 4;
    const uint8_t *from = device(p->source, (fours - 1) * 2 * p->source_pitch + 2 * p->source_width);
    uint8_t *to = device(p->target, (p->target_height - 1) * 2 * p->target_pitch + 2 * p->target_width);
    const double sy = floor((p->source_height - 1) * 4096. / (p->target_height - 1)) / 4096, sx = floor((p->source_width - 1) * 4096. / (p->target_width - 1)) / 4096;
    for (unsigned int j = 0; j < rows; ++j)
        weigh(from, 2 * p->source_pitch, fours, p->source_width, place_at(p->source_height, p->target_height, sy, j, fake.centered), sx,
              p->target_width, fake.centered, out, to + j * 2 * p->target_pitch);
}
int RESZ_ask(uint32_t semaphore, uint32_t limit)
{
    assert(semaphore == RESZ_SEMAPHORE && !fake.held && limit < 10000);
    if (fake.what == TAKEN && fake.pass >= fake.at)
        return -50;
    return 0;
}
int RESZ_yield(uint32_t semaphore) { return semaphore != RESZ_SEMAPHORE; }
int RESZ_take(void) { assert(!fake.held); fake.held = true; return 0; }
int RESZ_start(struct resz_pass *p)
{
    assert(fake.held && !fake.running);
    assert(!((p->source | p->target) & 15) && !(p->source_pitch & 7) && !(p->target_pitch & 7) && !(p->target_width & 7) && !(p->target_height & 3));
    if (fake.what == REFUSE && fake.pass == fake.at)
        return -30;
    fake.p = *p;
    fake.running = true;
    resz_fake_registers[0x10C / 4] = 0;
    if (fake.what == STARTED && fake.pass == fake.at) {     /* an error, and it runs all the same */
        work(&fake.p, fake.p.target_height / 2);
        return -31;
    }
    return 0;
}
int RESZ_wait(uint32_t flags, uint32_t *seen, uint32_t limit)
{
    assert(flags == RESZ_FLAG);
    if (!limit || !fake.running)
        return -50;
    const bool ours = fake.pass == fake.at;
    if (ours && (fake.what == NEVER || fake.what == STANDS_NOT)) {
        work(&fake.p, fake.p.target_height / 2);
        if (fake.what == NEVER && limit == LATE_WAIT)
            resz_fake_registers[0x10C / 4] = RESZ_IDLE;
        return -50;
    }
    work(&fake.p, ours && fake.what == SHORT ? 4 : fake.p.target_height);
    for (unsigned int k = 0; k < 4000; ++k)                 /* the cache gives back changed lines when it likes */
        line((size_t)rand() % (arena / LINE) * LINE, false);
    *seen = flags;
    fake.p.ended();
    return 0;
}
int RESZ_end(void)
{
    const bool wrong = fake.what == ERROR && fake.pass == fake.at;
    assert(fake.running && (resz_fake_registers[0x10C / 4] == RESZ_IDLE || fake.what != NEVER || fake.pass != fake.at));
    fake.running = false;
    ++fake.pass;
    return wrong ? -255 : 0;
}
int RESZ_give(void)
{
    if (fake.what == STARTED && fake.running)
        return -14;
    assert(fake.held && !fake.running);
    fake.held = false;
    return 0;
}
uint32_t RESZ_task(void) { return 7; }
int RESZ_notify(uint32_t task, uint32_t flags) { assert(task == 7 && flags == RESZ_FLAG); return 0; }
void RESZ_sleep(uint32_t ticks)
{
    assert(ticks == 1);
    if (fake.what == STARTED)
        resz_fake_registers[0x10C / 4] = RESZ_IDLE;
}
uint32_t RESZ_microseconds(void) { static uint32_t now; return now += 11; }

/* ---- A photo ---- */

static double most_off;
/* The rows of the box that one pass over the untouched picture would make, on the plan's raster. */
static void compare(const struct FM_crop_layout *l, size_t pitch, uint8_t luma, unsigned int from, unsigned int end, bool strict)
{
    static uint8_t out[16384];
    const struct FM_MatteBands *b = &plan.bands;
    const double sx = floor((b->source_width - 1) * 4096. / (b->box.width - 1)) / 4096;
    /* One band alone has no raster to join, so it may lie where the engine puts it. */
    const double first = b->count == 1 && fake.centered ? ((l->picture.height - 1) * 4096. - (double)b->step * (b->box.height - 1)) / 2 : b->first;
    const double room = strict ? 255 * 2 * (b->error + 40) / 4096. + 3 : 256;
    for (unsigned int y = 0; y < l->picture.height; ++y) {
        const uint8_t *row = memory + y * pitch, *old = before + y * pitch;
        const bool in = y >= l->window.top && y < l->window.top + l->window.height;
        if (memcmp(row, old, 2 * l->window.left * in) || memcmp(row + 2 * l->picture.width, old + 2 * l->picture.width, pitch - 2 * l->picture.width) ||
            (!in && memcmp(row, old, pitch))) {
            printf("row %u changed outside the window\n", y);
            exit(1);
        }
        if (!in)
            continue;
        const bool drawn = y >= l->photo.top && y < l->photo.top + l->photo.height;
        for (unsigned int x = l->window.left; x < l->window.left + l->window.width; ++x) {
            const bool pixel = drawn && x >= l->photo.left && x < l->photo.left + l->photo.width;
            if (!pixel && (row[LUMA(x)] != luma || row[LUMA(x) + 2] != 128)) {
                printf("no border at %u, %u: %u %u\n", x, y, row[LUMA(x)], row[LUMA(x) + 2]);
                exit(1);
            }
        }
        const unsigned int j = y - b->box.top;
        if (!drawn || j < from || j >= end)
            continue;
        weigh(before + 2 * b->source_left, pitch, l->picture.height, b->source_width, (first + (double)j * b->step) / 4096, sx,
              b->box.width, fake.centered, out, 0);
        for (unsigned int x = l->photo.left; x < l->photo.left + l->photo.width; ++x) {
            const double off = abs(row[LUMA(x)] - out[LUMA(x - b->box.left)]);
            if (off > room) {
                printf("fault %d at pass %u: row %u column %u: %u, one pass gives %u\n", fake.what, fake.at, y, x, row[LUMA(x)], out[LUMA(x - b->box.left)]);
                exit(1);
            }
            if (strict && off > most_off)
                most_off = off;
        }
    }
}

static enum engine_step draw(const struct FM_crop_layout *l, size_t pitch, uint8_t luma)
{
    enum engine_step step;
    memcpy(memory, before, arena);
    memcpy(cached, before, arena);
    memcpy(loaded, before, arena);
    for (size_t k = 0; k < slot_at / LINE; k += 7) {        /* an effect before ours has just changed these, and memory lacks them */
        memset(memory + k * LINE, 0x11, LINE);
        memset(loaded + k * LINE, 0x11, LINE);
    }
    fake.pass = 0;
    if (!FM_PictureShape_engineOpen(l))
        return ENGINE_LANES;
    unsigned int calls = 0;
    do
        step = FM_PictureShape_engineDraw(cached, pitch, l, luma);
    while (step == ENGINE_MORE && ++calls < 100000);
    FM_PictureShape_engineClose();
    for (size_t at = 0; at < arena; at += LINE)             /* the chain's last clean */
        line(at, false);
    return step;
}

/* A border around the photo: the picture beside a canvas in place of the slot, every pass going wrong once in every way. Whatever the
 * engine does, the canvas is the photo, pixel for pixel, inside a clean border, and the picture is not touched. */
static void check_around(unsigned int width, unsigned int height, unsigned int percent, bool as_photo, size_t pitch)
{
    struct FM_crop_layout l;
    assert(FM_MatteFrame_around(width, height, percent, as_photo, 0, 0, &l));
    const size_t canvas_pitch = (2 * l.window.width + 63) / 64 * 64, bytes = canvas_pitch * l.window.height;
    const unsigned int passes = (height + AROUND_ROWS - 1) / AROUND_ROWS;
    slot_at = (pitch * height + AHEAD) / 4096 * 4096;
    arena = slot_at + (bytes + 4095) / 4096 * 4096;
    uint8_t **all[] = {&cached, &loaded, &memory, &before};
    for (int i = 0; i < 4; ++i)
        assert(!posix_memalign((void **)all[i], 4096, arena));
    for (size_t i = 0; i < arena; ++i)
        before[i] = (uint8_t)(rand() >> 7);
    for (int what = FINE; what <= STARTED; ++what)
        for (unsigned int at = 0; at < (what == FINE ? 1 : passes); ++at) {
            memcpy(memory, before, arena); memcpy(cached, before, arena); memcpy(loaded, before, arena);
            for (size_t k = slot_at / LINE; k < arena / LINE; k += 5)   /* what the canvas' last user left in the cache */
                memset(cached + k * LINE, 0x33, LINE);
            memset(&state, 0, sizeof state);
            fake.pass = 0; fake.what = what; fake.at = at; fake.held = fake.running = fake.centered = false;
            FM_PictureShape_aroundOpen();
            enum around_step step;
            unsigned int calls = 0;
            do
                step = FM_PictureShape_aroundDraw(cached, pitch, &l, 255, cached + slot_at, canvas_pitch, bytes);
            while (step == AROUND_MORE && ++calls < 10000);
            for (size_t k = 0; k < arena; k += LINE)
                line(k, false);
            assert(step == AROUND_DONE && FM_PictureShape_aroundStuck() == (what == STANDS_NOT) && state.photos == (what == FINE));
            assert(FM_PictureShape_engineUsable() == (what == FINE || what == TAKEN) && fake.held == (what == STANDS_NOT));
            assert(!memcmp(memory, before, pitch * height));
            for (unsigned int y = 0; y < l.window.height; ++y) {
                const uint8_t *row = memory + slot_at + y * canvas_pitch;
                const bool in = y >= l.photo.top && y < l.photo.top + height;
                for (unsigned int x = 0; x < l.window.width; x += 2)
                    if (!in || x < l.photo.left || x >= l.photo.left + width) {
                        if (row[2 * x] != 255 || row[2 * x + 1] != 255 || row[2 * x + 2] != 128 || row[2 * x + 3] != 128) {
                            printf("around, fault %d at %u: no border at %u, %u\n", what, at, x, y);
                            exit(1);
                        }
                    }
                if (in && memcmp(row + 2 * l.photo.left, before + (y - l.photo.top) * pitch, 2 * width)) {
                    printf("around, fault %d at %u: another photo in row %u\n", what, at, y);
                    exit(1);
                }
            }
        }
    /* What does not fit is refused, with nothing written. */
    memset(&state, 0, sizeof state);
    fake.what = FINE;
    const struct { size_t from, canvas, pitch, bytes; } wrong[] = {
        {0, 16, canvas_pitch, bytes}, {0, 0, canvas_pitch + 16, bytes}, {0, 0, canvas_pitch - 64, bytes}, {0, 0, canvas_pitch, bytes - 1}, {2, 0, canvas_pitch, bytes}};
    memcpy(memory, before, arena); memcpy(cached, before, arena); memcpy(loaded, before, arena);
    for (unsigned int k = 0; k < sizeof wrong / sizeof *wrong; ++k) {
        FM_PictureShape_aroundOpen();
        assert(FM_PictureShape_aroundDraw(cached + wrong[k].from, pitch, &l, 255, cached + slot_at + wrong[k].canvas, wrong[k].pitch, wrong[k].bytes) == AROUND_REFUSED);
    }
    assert(!memcmp(cached, before, arena) && !memcmp(memory, before, arena));
    printf("around %u x %u: file %u x %u, faults at each of %u passes: fine\n", width, height, l.window.width, l.window.height, passes);
    for (int i = 0; i < 4; ++i)
        free(*all[i]);
}

/* The photos scaled, or "around". Of the scaled ones all, or: the end and the first of the photos, the first and the last way a pass goes wrong. */
int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "around")) {
        check_around(6240, 4160, 5, true, 13312);     /* the pitch of a photo with fast Clarity */
        check_around(3120, 2080, 1, true, 6240);
        return 0;
    }
    const int way = argc > 4 ? atoi(argv[3]) : NEVER, last_way = argc > 4 ? atoi(argv[4]) : STARTED;
    assert(way >= NEVER && last_way <= STARTED);
    static const struct { unsigned int width, height, percent, ratio_width, ratio_height, stride; } photos[] = {
        {6240, 4160, 5, 0, 0, 13312}, {6240, 4160, 25, 0, 0, 12480}, {6240, 4160, 10, 1, 1, 12480}, {4416, 2944, 3, 0, 0, 8832},
        {3120, 2080, 5, 0, 0, 6240}, {3120, 2080, 12, 16, 9, 6240},
        {6240, 4160, 5, OWN, OWN, 12480}, {3120, 2080, 5, OWN, OWN, 6240}, {2944, 2944, 2, OWN, OWN, 5888},
    };
    const unsigned int count = argc > 1 ? (unsigned int)atoi(argv[1]) : 9;
    for (unsigned int k = argc > 2 ? (unsigned int)atoi(argv[2]) : 0; k < count; ++k) {
        struct FM_crop_layout l;
        const size_t pitch = photos[k].stride;
        slot_at = (pitch * photos[k].height + AHEAD) / 4096 * 4096;
        arena = slot_at + SLOT_BYTES;
        uint8_t **all[] = {&cached, &loaded, &memory, &before};
        for (int i = 0; i < 4; ++i)
            assert(!posix_memalign((void **)all[i], 4096, arena));
        for (size_t i = 0; i < arena; ++i)
            before[i] = (uint8_t)(rand() >> 7);
        assert(photos[k].ratio_width == OWN ? FM_MatteFrame_scaled(photos[k].width, photos[k].height, photos[k].percent, &l)
                                            : FM_MatteFrame_plan(photos[k].width, photos[k].height, photos[k].percent, photos[k].ratio_width, photos[k].ratio_height, &l));
        for (int centered = 0; centered < 2; ++centered) {
            memset(&state, 0, sizeof state);
            fake.what = FINE; fake.centered = centered; fake.lanes = 1;
            most_off = 0;
            assert(draw(&l, pitch, 255) == ENGINE_DONE && state.photos == 1 && !state.cores && !fake.held);
            compare(&l, pitch, 255, 0, plan.bands.box.height, true);
            printf("%u x %u %u %%: %u bands, %u passes, error %u/4096, most %.0f of 255 on noise\n", photos[k].width, photos[k].height, photos[k].percent,
                   state.bands, state.passes, state.error, most_off);
        }
        /* Every pass goes wrong once in every way. */
        const unsigned int passes = 2 * plan.bands.count;
        for (int what = way; k >= 3 && k != 6 && what <= last_way; ++what)
            for (unsigned int at = 0; at < passes; ++at)
                for (unsigned int lanes = 0; lanes < 2; ++lanes) {
                    if (lanes && at > 1)
                        continue;
                    memset(&state, 0, sizeof state);
                    fake.what = what; fake.at = at; fake.lanes = lanes; fake.held = fake.running = false;
                    pool.lent = false;
                    const enum engine_step step = draw(&l, pitch, 0);
                    const bool early = !at;          /* before the first copy: the picture is as it was */
                    const enum engine_step expected = what == STANDS_NOT ? ENGINE_FAILED : early && lanes ? ENGINE_LANES : ENGINE_DONE;
                    if (step != expected || state.cores != 1 || state.photos || (what != TAKEN) != (state.off != 0) || state.off != (what == TAKEN ? 0 : state.why) ||
                        pool.lent != (what == STANDS_NOT) || fake.held != (what == STANDS_NOT) || waiting) {
                        printf("fault %d at pass %u: step %d, why %u off %u cores %u\n", what, at, step, state.why, state.off, state.cores);
                        return 1;
                    }
                    if (step == ENGINE_LANES)
                        for (size_t i = 0; i < pitch * photos[k].height; ++i)
                            assert(memory[i] == before[i]);
                    if (step == ENGINE_DONE)
                        compare(&l, pitch, 0, early ? 0 : photo.first, early ? 0 : photo.end, true);
                    if (what != TAKEN) {
                        assert(draw(&l, pitch, 0) == ENGINE_LANES && state.why == ENGINE_OFF);    /* and never again */
                    }
                }
        printf("faults at each of %u passes: %s\n", passes, k >= 3 && k != 6 ? "fine" : "not run");
        for (int i = 0; i < 4; ++i)
            free(*all[i]);
    }
    return 0;
}
