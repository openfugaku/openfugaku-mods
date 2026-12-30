/* The matte's steps: the in-place picture equals the same one from an untouched copy whatever the batches are, every
 * sample is the bilinear one within a level, the border is solid and nothing outside the window changes. */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../inset.c"
#undef ONE
#include "../bilinear.c"

/* The matte of `source` in `out` row by row, reading only the untouched copy. */
static void reference(uint8_t *source, uint8_t *out, size_t pitch, const struct FM_MatteInset *inset, uint8_t luma,
                      uint8_t *scratch)
{
    const struct FM_crop_rect *from = &inset->picture, *window = &inset->window, *to = &inset->photo;
    uint32_t border = luma * 0x101u | NEUTRAL << 16 | NEUTRAL << 24;
    int16_t *y = luma_line(inset, scratch), *c = chroma_line(inset, scratch);
    for (uint32_t row = 0; row < window->height; ++row) {
        fill(pair_of(out, pitch, *window, row), window->width / 2u, border);
        uint32_t line = window->top + row - to->top;
        if (window->top + row < to->top || line >= to->height)
            continue;
        uint32_t at = source_q16(line, to->height, from->height);
        uint32_t s0 = at >> 16, s1 = s0 + 1u < from->height ? s0 + 1u : s0;
        matte_blend_rows(pair_of(source, pitch, *from, s0), pair_of(source, pitch, *from, s1), y, c,
                         ((at & 0xffffu) + 128u) >> 8, from->width / 2u);
        y[from->width] = y[from->width - 1u];
        c[from->width] = c[from->width - 2u];
        c[from->width + 1u] = c[from->width - 1u];
        matte_scale_row((const struct matte_column *)scratch, y, c, pair_of(out, pitch, *to, line), to->width / 2u);
    }
}

/* Component `k` of 0 Y, 1 Cb, 2 Cr at a sample position, both clamped to the raster. */
static double sample(const uint8_t *image, size_t stride, uint32_t width, uint32_t height, unsigned k, int32_t x, int32_t y)
{
    int32_t last = (int32_t)(k ? width / 2u : width) - 1;
    x = x < 0 ? 0 : x > last ? last : x;
    y = y < 0 ? 0 : y > (int32_t)height - 1 ? (int32_t)height - 1 : y;
    const uint8_t *row = image + (size_t)y * stride;
    return k ? row[4 * x + 1 + (int32_t)k] : row[4 * (x / 2) + (x & 1)];
}

static double bilinear(const uint8_t *image, size_t stride, uint32_t width, uint32_t height, unsigned k, double x, double y)
{
    double fx = x - floor(x), fy = y - floor(y);
    int32_t ix = (int32_t)floor(x), iy = (int32_t)floor(y);
#define AT(dx, dy) sample(image, stride, width, height, k, ix + dx, iy + dy)
    return (AT(0, 0) * (1 - fx) + AT(1, 0) * fx) * (1 - fy) + (AT(0, 1) * (1 - fx) + AT(1, 1) * fx) * fy;
#undef AT
}

/* Luma sample n is centred at n + 1/2 pixels and a pair's chroma at the middle of its two pixels. */
static void check_samples(uint8_t *before, uint8_t *after, size_t pitch, const struct FM_MatteInset *inset)
{
    const struct FM_crop_rect *from = &inset->picture, *to = &inset->photo;
    const uint8_t *picture = (const uint8_t *)pair_of(before, pitch, *from, 0);
    double sx = (double)from->width / to->width, sy = (double)from->height / to->height;
    for (uint32_t row = 0; row < to->height; row += 1u + to->height / 97u) {
        const uint8_t *line = (const uint8_t *)pair_of(after, pitch, *to, row);
        double y = (row + 0.5) * sy - 0.5;
        for (uint32_t k = 0; k < 3; ++k)
            for (uint32_t x = 0; x < (k ? to->width / 2u : to->width); ++x) {
                double want = bilinear(picture, pitch, from->width, from->height, k, (x + 0.5) * sx - 0.5, y);
                assert(fabs(sample(line, pitch, to->width, 1, k, (int32_t)x, 0) - want) <= 1.0);
            }
    }
}

enum { MARGIN = 6 };    /* pixels and rows of the plane around the picture */

static bool inside(struct FM_crop_rect rect, uint32_t x, uint32_t y)
{
    return x - rect.left < rect.width && y - rect.top < rect.height;
}

static void check(struct FM_crop_layout layout, uint8_t luma)
{
    static const uint32_t batches[] = {1, 7, 8, 64, 0xffffffffu};
    uint32_t width = layout.picture.left + layout.picture.width + MARGIN;
    uint32_t height = layout.picture.top + layout.picture.height + MARGIN, x, y;
    size_t pitch = 2u * width, size = pitch * height;
    uint8_t *image = malloc(size), *copy = malloc(size), *expected = malloc(size);
    struct FM_MatteInset inset;
    assert(FM_Matte_insetPlan(layout, &FM_Matte_bilinear, &inset));
    assert(FM_Matte_insetSteps(&inset) == layout.window.height);
    size_t bytes = FM_Matte_insetScratch(&inset);
    uint8_t *scratch = malloc(bytes + 8u);
    memset(scratch, 0xa5, bytes + 8u);
    FM_Matte_insetBegin(image, pitch, &inset, scratch);
    uint32_t in = layout.picture.width, out = layout.photo.width;
    for (x = 0; x < out; ++x) {     /* the stepped positions are the divided ones */
        const struct matte_column *column = (const struct matte_column *)scratch + x / 2u;
        uint32_t at = source_q16(x, out, in);
        assert((x & 1u ? column->luma1 : column->luma0) == (at >> 16) * 2u);
        assert((x & 1u ? column->luma1_weights : column->luma0_weights) == weights(at));
        at = source_q16(x / 2u, out / 2u, in / 2u);
        assert(column->chroma == (at >> 16) * 4u && column->chroma_weights == weights(at));
    }
    for (size_t at = 0; at < size; ++at)
        copy[at] = (uint8_t)((at * 747796405u) >> 19);
    memcpy(expected, copy, size);
    reference(copy, expected, pitch, &inset, luma, scratch);
    check_samples(copy, expected, pitch, &inset);
    for (y = 0; y < height; ++y)
        for (x = 0; x < width; ++x) {
            const uint8_t *pair = expected + y * pitch + 4u * (x / 2u);
            if (!inside(layout.window, x, y))
                assert(!memcmp(pair, copy + y * pitch + 4u * (x / 2u), 4));
            else if (!inside(layout.photo, x, y))
                assert(pair[x & 1u] == luma && pair[2] == NEUTRAL && pair[3] == NEUTRAL);
        }
    for (unsigned int k = 0; k < sizeof batches / sizeof *batches; ++k) {
        memcpy(image, copy, size);
        uint32_t steps = layout.window.height;
        for (uint32_t step = 0; step < steps; step += batches[k] < steps ? batches[k] : steps)
            FM_Matte_insetRows(image, pitch, &inset, luma, scratch, step, batches[k]);
        assert(!memcmp(image, expected, size));
    }
    for (x = 0; x < 8u; ++x)
        assert(scratch[bytes + x] == 0xa5);
    free(image), free(copy), free(expected), free(scratch);
}

/* One color stays that color, every value of it. */
static void check_flat(void)
{
    enum { WIDTH = 64, HEIGHT = 44 };
    static uint32_t image[HEIGHT][WIDTH / 2];
    static uint64_t scratch[512];
    struct FM_crop_layout layout = {{0, 0, WIDTH, HEIGHT}, {0, 0, WIDTH, HEIGHT}, {8, 6, 46, 31}, HEIGHT};
    for (uint32_t value = 0; value < 256u; ++value) {
        uint32_t color = value * 0x101u | (value ^ 0x55u) << 16 | (value ^ 0xaau) << 24;
        fill(&image[0][0], WIDTH / 2 * HEIGHT, color);
        assert(FM_Matte_inset((uint8_t *)image, sizeof image, sizeof image[0], layout, &FM_Matte_bilinear, 255, scratch, sizeof scratch));
        for (uint32_t y = 0; y < layout.photo.height; ++y)
            for (uint32_t x = 0; x < layout.photo.width / 2u; ++x)
                assert(image[layout.photo.top + y][layout.photo.left / 2u + x] == color);
    }
}

int main(void)
{
    /* The whole picture in its own canvas (X-Processor 4): landscape, portrait, odd heights and odd pair counts. */
    static const struct FM_crop_rect whole[][2] = {
        {{0, 0, 6240, 4160}, {560, 374, 5118, 3412}}, {{0, 0, 640, 427}, {28, 19, 582, 388}},
        {{0, 0, 320, 480}, {32, 48, 256, 384}},       {{8, 4, 96, 96}, {20, 16, 72, 72}},
        {{0, 0, 200, 33}, {36, 6, 128, 21}},          {{4, 2, 130, 97}, {16, 12, 104, 78}}};
    unsigned int i;
    for (i = 0; i < sizeof whole / sizeof *whole; ++i)
        check((struct FM_crop_layout){whole[i][0], whole[i][0], whole[i][1], whole[i][0].height}, i & 1u ? 0 : 255);
    /* A narrower canvas than the picture (X-Processor 5), the photograph anywhere in it, the same size, one pair. */
    static const struct FM_crop_layout crops[] = {
        {{10, 5, 620, 413}, {28, 9, 584, 405}, {46, 27, 548, 365}, 405},
        {{0, 0, 300, 200}, {40, 30, 220, 140}, {40, 30, 150, 100}, 140},
        {{0, 0, 300, 200}, {40, 30, 220, 140}, {110, 70, 150, 100}, 140},
        {{0, 0, 300, 200}, {0, 0, 300, 200}, {0, 0, 300, 200}, 200},
        {{0, 0, 64, 40}, {2, 2, 60, 36}, {30, 20, 2, 1}, 36}};
    for (i = 0; i < sizeof crops / sizeof *crops; ++i)
        check(crops[i], i & 1u ? 255 : 0);
    check_flat();
    puts("matte inset batches: ok");
    return 0;
}
