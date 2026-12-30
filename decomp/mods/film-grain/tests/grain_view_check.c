/* GRAIN EFFECT on a cropped picture gives the same bytes whether the pass gets the plane in rows or in tiles, and they
 * are the grain of the window on its own: its first pixel is the grain's first, wherever the crop lies. The engine is
 * the EXR II bodies' store, composed by the host adapter (tools/film_grain/host.c). On a MATTE canvas the pass gets the
 * photograph's inset as its plane (FM_StillComposedInset): the photograph has the grain it has without a border, at the
 * same size and place, and the border keeps its color. */
#include "host.c"
#include "../grain_view.h"
#include <assert.h>
#include <string.h>

enum { WIDTH = 1200, HEIGHT = 300, PITCH = 2416 };

void FM_GrainTile_run(const struct x70_grain_run *run, unsigned char *pixels, unsigned int count, unsigned int stride,
                      unsigned int first, unsigned int left, unsigned int span, unsigned int lane)
{
    /* FM_GrainStore_tile's walk of one rectangle, with a host pointer for the plane. */
    const unsigned int groups = run->width / 2u, regions = (groups + REGION_GROUPS - 1u) / REGION_GROUPS;
    const unsigned int begin = left / 2u, end = begin + span / 2u;
    struct store_lane *state = &grain_store_buffer->lanes[lane & 1u];
    unsigned int y, at, next;
    for (y = first; y < first + count; ++y, pixels += stride) {
        band_views(state, grain_store_buffer, layout_seed, y / REGION, regions);
        for (at = begin; at < end; at = next) {
            const unsigned int j = at / REGION_GROUPS, start = j * REGION_GROUPS;
            next = start + REGION_GROUPS < end ? start + REGION_GROUPS : end;
            compose_region(state, grain_store_buffer, j, y % REGION);
            apply_pairs((unsigned int *)(pixels + (at - begin) * 4u), next - at, state->line + (at - start),
                        X70_GRAIN_PATH_CACHED);
        }
    }
}
void x70_grain_rows(const struct x70_grain_run *run, unsigned char *rows, unsigned int count, unsigned int stride,
                    unsigned int first, unsigned int lane)
{
    FM_GrainTile_run(run, rows, count, stride, first, 0, run->width, lane);
}

static _Alignas(32) unsigned char original[HEIGHT * PITCH], expected[HEIGHT * PITCH], plane[HEIGHT * PITCH];

/* The plane in views of `rows` by `columns`, as exr2/stock.c hands them: core 1's from the top, whole rows after. */
static void draw(const struct x70_grain_run *run, FM_StillRect saved, unsigned int rows, unsigned int columns,
                 unsigned int core1_rows)
{
    memcpy(plane, original, sizeof plane);
    for (unsigned int y = 0; y < HEIGHT; y += rows)
        for (unsigned int x = 0, width; x < WIDTH; x += width) {
            const unsigned int left = WIDTH - x, height = HEIGHT - y < rows ? HEIGHT - y : rows;
            width = y >= core1_rows ? WIDTH : left < columns ? left : columns;
            const FM_StillWriteView view = {.pixels = plane + y * PITCH + 2u * x, .stride = PITCH,
                                            .rect = {x, y, width, height}, .worker = y < core1_rows};
            grain_view(run, saved, &view);
        }
}

static void check(FM_StillRect saved, unsigned int size, unsigned int pair)
{
    struct x70_grain_run run = {.width = saved.width, .height = saved.height, .pitch = PITCH, .strength = 58,
                                .size = size, .seed = 0x5eed, .pair = pair};
    unsigned int tile_rows, tile_width;
    unsigned char *window = expected + saved.y * PITCH + 2u * saved.x;
    x70_grain_release();
    memcpy(expected, original, sizeof expected);
    host_apply(window, PITCH, saved.width, 0, saved.height, run.strength, size, run.seed, 64, 0, 0, pair);
    assert(FM_GrainTile_size(&tile_rows, &tile_width));
    assert(memcmp(expected, original, sizeof expected));
    draw(&run, saved, 2, WIDTH, HEIGHT);                  /* whole rows */
    assert(!memcmp(plane, expected, sizeof plane));
    draw(&run, saved, HEIGHT, WIDTH, 0);                  /* CPU0 alone */
    assert(!memcmp(plane, expected, sizeof plane));
    draw(&run, saved, tile_rows, tile_width, HEIGHT);     /* tiles */
    assert(!memcmp(plane, expected, sizeof plane));
    draw(&run, saved, tile_rows, tile_width, HEIGHT / 2); /* tiles, then CPU0's rows */
    assert(!memcmp(plane, expected, sizeof plane));
}

/* A photograph of width x height at left, top of a canvas: the canvas's pitch, the photograph's own width. */
static void check_matte(unsigned int width, unsigned int height, unsigned int left, unsigned int top, unsigned int size,
                        unsigned int pair)
{
    const FM_StillRect photo = {0, 0, width, height};
    const struct x70_grain_run run = {.width = width, .height = height, .pitch = PITCH, .strength = 58, .size = size,
                                      .seed = 0x5eed, .pair = pair};
    const unsigned int row_bytes = 2u * width;
    unsigned int tile_rows, tile_width;
    x70_grain_release();
    /* Without a border: the photograph alone, its rows end to end. */
    for (unsigned int y = 0; y < height; ++y)
        memcpy(expected + y * row_bytes, original + y * PITCH, row_bytes);
    host_apply(expected, row_bytes, width, 0, height, run.strength, size, run.seed, 64, 0, 0, pair);
    assert(FM_GrainTile_size(&tile_rows, &tile_width));
    for (unsigned int tiles = 0; tiles < 2; ++tiles) {
        const unsigned int rows = tiles ? tile_rows : 2, columns = tiles ? tile_width : width;
        unsigned int changed = 0;
        memset(plane, 0x80, sizeof plane);
        for (unsigned int y = 0; y < height; ++y)
            memcpy(plane + (top + y) * PITCH + 2u * left, original + y * PITCH, row_bytes);
        for (unsigned int y = 0; y < height; y += rows)
            for (unsigned int x = 0; x < width; x += columns) {
                const FM_StillWriteView view = {
                    .pixels = plane + (top + y) * PITCH + 2u * (left + x), .stride = PITCH, .worker = tiles,
                    .rect = {x, y, width - x < columns ? width - x : columns, height - y < rows ? height - y : rows},
                };
                grain_view(&run, photo, &view);
            }
        for (unsigned int y = 0; y < HEIGHT; ++y)
            for (unsigned int byte = 0; byte < PITCH; ++byte) {
                const bool in = y - top < height && byte - 2u * left < row_bytes;
                const unsigned int at = (y - top) * row_bytes + byte - 2u * left;
                assert(plane[y * PITCH + byte] == (in ? expected[at] : 0x80));
                changed += in && expected[at] != original[(y - top) * PITCH + byte - 2u * left];
            }
        assert(changed);
    }
}

int main(void)
{
    /* The whole picture; 1:1, on a tile's edge and off it; 16:9; DIGITAL CROP, from an odd row. */
    static const FM_StillRect crops[] = {
        {0, 0, WIDTH, HEIGHT}, {256, 0, 640, HEIGHT}, {200, 0, 800, HEIGHT}, {0, 38, WIDTH, 224}, {150, 45, 898, 211},
    };
    for (size_t i = 0; i < sizeof original; ++i)
        original[i] = (unsigned char)(i * 13u + i / 97u);
    for (size_t i = 0; i < sizeof crops / sizeof *crops; ++i) {
        check(crops[i], X70_GRAIN_SIZE_SMALL, 0);
        check(crops[i], X70_GRAIN_SIZE_MEDIUM, 0);
        check(crops[i], X70_GRAIN_SIZE_MEDIUM, 37);      /* ACROS's own grain beside LARGE */
    }
    /* Insets start on 16 bytes: a wide border, 8 PX, and a photograph set off-center from an odd row. */
    static const struct { unsigned int width, height, left, top; } mattes[] = {
        {1040, 220, 80, 40}, {1184, 284, 8, 8}, {640, 211, 312, 45},
    };
    for (size_t i = 0; i < sizeof mattes / sizeof *mattes; ++i) {
        check_matte(mattes[i].width, mattes[i].height, mattes[i].left, mattes[i].top, X70_GRAIN_SIZE_SMALL, 0);
        check_matte(mattes[i].width, mattes[i].height, mattes[i].left, mattes[i].top, X70_GRAIN_SIZE_MEDIUM, 0);
        check_matte(mattes[i].width, mattes[i].height, mattes[i].left, mattes[i].top, X70_GRAIN_SIZE_MEDIUM, 37);
    }
    return 0;
}
