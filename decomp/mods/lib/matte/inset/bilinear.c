#include "fm_matte_inset.h"
#include "kernel.h"

#define ONE 65536u
#define WHOLE 32767u    /* the sum of two neighbours' weights */

_Static_assert(sizeof(struct matte_column) == 24, "kernel.S loads one column as six words");

#ifndef __arm__
void matte_blend_rows(const uint32_t *top, const uint32_t *bottom, int16_t *luma, int16_t *chroma, uint32_t f,
                      uint32_t pairs)
{
    const uint32_t halves = 0x00ff00ffu;
    for (uint32_t k = 0; k < pairs; ++k) {
        uint32_t a = top[k] & halves, b = top[k] >> 8 & halves;
        uint32_t even = MATTE_LINE_BIAS + (a << 8) + ((bottom[k] & halves) - a) * f;
        uint32_t odd = MATTE_LINE_BIAS + (b << 8) + ((bottom[k] >> 8 & halves) - b) * f;
        luma[2u * k] = (int16_t)even;
        luma[2u * k + 1u] = (int16_t)odd;
        chroma[2u * k] = (int16_t)(even >> 16);
        chroma[2u * k + 1u] = (int16_t)(odd >> 16);
    }
}

static uint32_t between(int32_t a, int32_t b, uint32_t weights)
{
    return ((uint32_t)(a * (int32_t)(weights & 0xffffu) + b * (int32_t)(weights >> 16)) + MATTE_ROUND) >> 23;
}

void matte_scale_row(const struct matte_column *columns, const int16_t *luma, const int16_t *chroma, uint32_t *out,
                     uint32_t pairs)
{
    for (uint32_t k = 0; k < pairs; ++k) {
        const struct matte_column *at = &columns[k];
        const int16_t *y0 = luma + at->luma0 / 2u, *y1 = luma + at->luma1 / 2u, *c = chroma + at->chroma / 2u;
        out[k] = between(y0[0], y0[1], at->luma0_weights) | between(y1[0], y1[1], at->luma1_weights) << 8 |
                 between(c[0], c[2], at->chroma_weights) << 16 | between(c[1], c[3], at->chroma_weights) << 24;
    }
}
#endif

/* The scratch memory: the columns, then the chroma line and the luma line, each with its last sample twice so that
 * every column has two neighbours. */
static int16_t *chroma_line(const struct FM_MatteInset *inset, void *scratch)
{
    return (int16_t *)((struct matte_column *)scratch + inset->photo.width / 2u);
}

static int16_t *luma_line(const struct FM_MatteInset *inset, void *scratch)
{
    return chroma_line(inset, scratch) + inset->picture.width + 2u;
}

static size_t scratch_bytes(const struct FM_MatteInset *inset)
{
    return inset->photo.width / 2u * sizeof(struct matte_column) + 2u * (inset->picture.width + 2u) * sizeof(int16_t);
}

/* FM_Matte_insetSource of samples 0, 1, 2 ... across, with one division for all of them. */
struct walk {
    uint32_t at, rest, step, step_rest, out;
};

static struct walk walk_start(uint32_t out, uint32_t in)
{
    uint32_t half = in * ONE, whole = 2u * out;     /* in <= 16384 */
    return (struct walk){half / whole, half % whole, 2u * half / whole, 2u * half % whole, whole};
}

static uint32_t walk_next(struct walk *walk)
{
    uint32_t at = walk->at;
    walk->at += walk->step;
    walk->rest += walk->step_rest;
    if (walk->rest >= walk->out) {
        walk->rest -= walk->out;
        ++walk->at;
    }
    return at > ONE / 2u ? at - ONE / 2u : 0u;
}

static uint32_t weights(uint32_t at)
{
    uint32_t second = (at & (ONE - 1u)) >> 1;
    return (WHOLE - second) | second << 16;
}

static void columns(const struct FM_MatteInset *inset, const uint8_t *pixels, size_t pitch, void *scratch)
{
    (void)pixels;
    (void)pitch;
    struct matte_column *column = scratch;
    struct walk luma = walk_start(inset->photo.width, inset->picture.width);
    struct walk chroma = walk_start(inset->photo.width / 2u, inset->picture.width / 2u);
    for (uint32_t k = 0; k < inset->photo.width / 2u; ++k, ++column) {
        uint32_t c = walk_next(&chroma), y0 = walk_next(&luma), y1 = walk_next(&luma);
        *column = (struct matte_column){(c >> 16) * 4u, weights(c), (y0 >> 16) * 2u, weights(y0),
                                        (y1 >> 16) * 2u, weights(y1)};
    }
}

static const uint32_t *source_row(const uint8_t *pixels, size_t pitch, const struct FM_crop_rect *picture, uint32_t row)
{
    return (const uint32_t *)(const void *)(pixels + (size_t)(picture->top + row) * pitch + 2u * picture->left);
}

static void blend(const struct FM_MatteInset *inset, const uint8_t *pixels, size_t pitch, void *scratch, unsigned int row)
{
    const struct FM_crop_rect *from = &inset->picture;
    uint32_t at = FM_Matte_insetSource(inset, row), above = at >> 16;
    uint32_t below = above + 1u < from->height ? above + 1u : above, width = from->width;
    int16_t *luma = luma_line(inset, scratch), *chroma = chroma_line(inset, scratch);
    matte_blend_rows(source_row(pixels, pitch, from, above), source_row(pixels, pitch, from, below), luma, chroma,
                     ((at & (ONE - 1u)) + 128u) >> 8, width / 2u);
    luma[width] = luma[width - 1u];
    chroma[width] = chroma[width - 2u];
    chroma[width + 1u] = chroma[width - 1u];
}

static void scale(const struct FM_MatteInset *inset, void *scratch, unsigned int row, uint32_t *out)
{
    (void)row;
    matte_scale_row(scratch, luma_line(inset, scratch), chroma_line(inset, scratch), out, inset->photo.width / 2u);
}

const struct FM_MatteFilter FM_Matte_bilinear = {scratch_bytes, columns, blend, scale};
