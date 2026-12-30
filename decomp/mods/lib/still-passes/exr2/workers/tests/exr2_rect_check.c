/* The rectangle a row-local stage walks on the EXR II bodies, through the real chain: exr2/picture.c, exr2/stock.c and
 * exr2/workers/rows.c. A pass is told where its pixels are twice, by the view's pointer and by its rect. They must name
 * the same plane pixels for bands and for tiles, for a rect that does not start at 0,0: a stage whose output depends on
 * the position (GRAIN EFFECT) otherwise draws it shifted. The plane's address is made up, as nothing between the offer
 * and the stage may read the plane; the stage maps it to the storage here. */
#include "../../stock.h"
#include "fm_look_order.h"
#include "fm_caches.h"
#include "x70_effect_arena.h"
#include "x70_plane_bands.h"
#include "x70_spare_memory.h"
#include <assert.h>
#include <string.h>

enum { WIDTH = 416, HEIGHT = 45, PITCH = 864, TILE_WIDTH = 128, TILE_ROWS = 8, CORE1_BANDS = 9 };
#define ADDRESS 0x10000010u              /* RAW+JPEG's plane starts 16 bytes into a line */
#define ALIAS 0x40000000u

static unsigned char storage[HEIGHT * PITCH], original[HEIGHT * PITCH];
static unsigned int visits[HEIGHT][WIDTH];
static unsigned int tile_views, traced;
static bool core1_free;
static unsigned char arena[X70_EFFECT_FUSED_BYTES];

void *x70_effect_arena_take(unsigned int owner, unsigned int offset, unsigned int bytes)
{
    (void)owner, (void)offset;
    assert(bytes <= sizeof arena);
    return arena;
}
void x70_effect_arena_quarantine(unsigned int owner, const void *at, unsigned int bytes, struct FM_CoreJob *core1)
{
    (void)owner, (void)at, (void)bytes, (void)core1;
    assert(0);
}
void x70_effect_arena_run_begins(void) {}
void x70_effect_arena_run_ended(int burst) { (void)burst; }
int FM_CoreJobs_quarantined(struct FM_CoreJob *c) { (void)c; return 0; }
void x70_spare_memory_release(void *at) { (void)at; assert(0); }
void *x70_spare_memory_reserve(unsigned int bytes, unsigned int alignment) { (void)bytes, (void)alignment; return NULL; }
void FM_Core1Caches_drop(void) {}
int (FM_Caches_transferEnclosing)(const void *start, unsigned int bytes, enum FM_CachesKind kind, enum FM_CachesFlags flags)
{
    (void)start, (void)bytes, (void)kind, (void)flags;
    return 1;
}
unsigned int FM_StillRunSplitStage(unsigned char *base, unsigned int pitch, unsigned int bytes, struct FM_StillSplitJob *job,
                                   unsigned int *core1_rows)
{
    (void)base, (void)pitch, (void)bytes, (void)job, (void)core1_rows;
    assert(0);
    return 1;
}
int film_still_pass(unsigned int *a, unsigned int *b, unsigned int *c, unsigned int *d)
{
    (void)a, (void)b, (void)c, (void)d;
    return 0;
}
int film_still_color_space(unsigned int *a) { (void)a; return 0; }
int film_still_working_codes(unsigned int *a) { (void)a; return 0; }

/* lib/plane-bands' division, in place: core 1's claims from the top (tiles where asked for), CPU0's bands and the odd
 * last row. Everything is relative to the plane it is handed. */
int x70_plane_bands_run(const struct x70_plane_bands *b, unsigned char *plane, unsigned int stride,
                        unsigned int row_bytes, unsigned int height, struct x70_plane_bands_result *result)
{
    const bool tiled = b->tile && b->tile_rows;
    const unsigned int step = tiled ? b->tile_rows : b->band_rows;
    unsigned int first = 0, at;
    if (!core1_free)
        return -1;                       /* CPU0 runs the plane alone */
    for (; first + step <= height && first < CORE1_BANDS * b->band_rows; first += step) {
        if (!tiled) {
            b->rows(b->context, plane + first * stride, step, stride, first, 1);
            continue;
        }
        for (at = 0; at < row_bytes; at += b->tile_bytes)
            b->tile(b->context, plane + first * stride + at, step, stride, first, at,
                    row_bytes - at < b->tile_bytes ? row_bytes - at : b->tile_bytes, 1);
    }
    if (first < height)
        b->rows(b->context, plane + first * stride, height - first, stride, first, 0);
    *result = (struct x70_plane_bands_result){.in_place = 1};
    return 0;
}

static void trace_rows(const struct FM_StillRowJob *job, unsigned char *first, unsigned int count, unsigned int stride,
                       unsigned int first_row, unsigned int lane)
{
    ++traced;
    assert(first == (unsigned char *)(uintptr_t)ADDRESS + first_row * PITCH + ((uintptr_t)first - ADDRESS) % PITCH);
    job->rows(job->context, first, count, stride, first_row, lane);
}

static unsigned char changed(unsigned char byte, unsigned int x, unsigned int y, unsigned int plane_byte)
{
    return (unsigned char)(byte * 3u + x * 5u + y * 11u + plane_byte);
}

static void draw(void *self, const void *state, const FM_StillWriteView *view, FM_StillScratch scratch)
{
    const FM_StillRect r = view->rect;
    const size_t offset = (uintptr_t)view->pixels - ADDRESS;
    (void)self, (void)state, (void)scratch;
    assert(view->stride == PITCH && r.x + r.width <= WIDTH && r.y + r.height <= HEIGHT);
    assert(offset / PITCH == r.y && offset % PITCH == 2u * r.x);
    tile_views += r.width <= TILE_WIDTH;
    for (uint32_t y = 0; y < r.height; ++y)
        for (uint32_t x = 0; x < r.width; ++x) {
            unsigned char *pixel = storage + offset + y * PITCH + 2u * x;
            pixel[0] = changed(pixel[0], r.x + x, r.y + y, 0);
            pixel[1] = changed(pixel[1], r.x + x, r.y + y, 1);
            ++visits[r.y + y][r.x + x];
        }
}

static bool always(void *self, const FM_StillShot *shot)
{
    (void)self, (void)shot;
    return true;
}
static FM_StillTile tile_wish(void *self, const void *state)
{
    (void)self, (void)state;
    return (FM_StillTile){TILE_ROWS, TILE_WIDTH};
}

static void check(FM_StillRect kept, bool per_pixel, bool tiles, bool workers, bool free, bool tracing)
{
    const FM_StillRect walked = per_pixel ? kept : (FM_StillRect){0, 0, WIDTH, HEIGHT};
    const FM_StillStage stage = {.kind = FM_STILL_ROW_LOCAL, .per_pixel = per_pixel, .run.rows = draw,
                                 .tile = tiles ? tile_wish : NULL};
    const FM_StillPass pass = {.active = always, .stages = &stage, .stage_count = 1};
    const FM_StillFeature feature = {.pass = &pass, .order = FM_LOOK_COLOR};
    const struct x70_still_plane plane = {
        .address = ADDRESS | ALIAS, .width = WIDTH, .height = HEIGHT, .pitch = PITCH,
        .window_x = kept.x, .window_y = kept.y, .window_width = kept.width, .window_height = kept.height,
        .saved_scale_q12 = 4096,
        .kept_x = kept.x, .kept_y = kept.y, .kept_width = kept.width, .kept_height = kept.height,
    };
    const FM_StillShot shot = {.picture_id = 1, .settings = &shot};
    const FM_StillExr2Offer offer = {&feature, &plane, &shot, workers, ALIAS};
    FM_StillExr2Done done;

    for (size_t i = 0; i < sizeof storage; ++i)
        storage[i] = original[i] = (unsigned char)(i * 7u + i / 251u);
    memset(visits, 0, sizeof visits);
    tile_views = traced = 0;
    core1_free = free;
    FM_StillProbeRows(tracing ? trace_rows : NULL);
    assert(FM_StillExr2Run(&offer, &done) && done.applied);
    assert((tile_views != 0) == (tiles && workers && free));
    assert((traced != 0) == (tracing && workers));
    for (uint32_t y = 0; y < HEIGHT; ++y)
        for (uint32_t x = 0; x < WIDTH; ++x) {
            const bool in = x >= walked.x && x - walked.x < walked.width && y >= walked.y && y - walked.y < walked.height;
            const size_t at = y * PITCH + 2u * x;
            assert(visits[y][x] == in);
            for (unsigned int byte = 0; byte < 2; ++byte)
                assert(storage[at + byte] == (in ? changed(original[at + byte], x, y, byte) : original[at + byte]));
        }
}

int main(void)
{
    /* Whole; a 1:1 crop's columns; a 16:9 crop's rows; both, from an odd row; the last rows and columns. */
    static const FM_StillRect rects[] = {
        {0, 0, WIDTH, HEIGHT}, {64, 0, 288, HEIGHT}, {0, 6, WIDTH, 33}, {32, 5, 342, 27}, {160, 20, 256, 25},
    };
    for (size_t i = 0; i < sizeof rects / sizeof *rects; ++i)
        for (unsigned int options = 0; options < 32; ++options)
            check(rects[i], options & 1, options & 2, options & 4, options & 8, options & 16);
    return 0;
}
