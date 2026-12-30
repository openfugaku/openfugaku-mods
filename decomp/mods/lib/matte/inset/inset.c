#include "fm_matte_inset.h"

#define NEUTRAL 128u
#define ONE 65536u

static bool contains(struct FM_crop_rect outer, struct FM_crop_rect inner)
{
    return inner.width && inner.height && !((inner.left | inner.width) & 1) &&
           inner.width <= outer.width && inner.height <= outer.height &&
           inner.left >= outer.left && inner.left - outer.left <= outer.width - inner.width &&
           inner.top >= outer.top && inner.top - outer.top <= outer.height - inner.height;
}

/* Center-aligned source position of output sample `index` of `out` over `in` samples, Q16. */
static uint32_t source_q16(uint32_t index, uint32_t out, uint32_t in)
{
    uint64_t centre = ((uint64_t)(2u * index + 1u) * in * ONE) / (2u * out);
    return centre > ONE / 2u ? (uint32_t)(centre - ONE / 2u) : 0u;
}

uint32_t FM_Matte_insetSource(const struct FM_MatteInset *inset, unsigned int row)
{
    return source_q16(row, inset->photo.height, inset->picture.height);
}

bool FM_Matte_insetPlan(struct FM_crop_layout layout, const struct FM_MatteFilter *filter, struct FM_MatteInset *inset)
{
    struct FM_crop_rect bounds = {0, 0, 16384, 16384};
    if (!contains(bounds, layout.picture) || !contains(bounds, layout.window) ||
        !contains(layout.picture, layout.photo) || !contains(layout.window, layout.photo))
        return false;
    struct FM_MatteInset plan = {layout.picture, layout.window, layout.photo, filter, 0, 0};
    if (!filter->scratch(&plan))
        return false;
    /* The rows whose source position lies above them form a prefix: the source position grows by
     * picture.height / photo.height >= 1 a row, the output row by 1. They come first, from the last of them upward,
     * then the others downward. */
    uint32_t low = 0, high = layout.photo.height, down = layout.photo.top - layout.picture.top;
    while (low < high) {
        uint32_t row = (low + high) / 2u;
        if (FM_Matte_insetSource(&plan, row) < (down + row) * ONE)
            low = row + 1u;
        else
            high = row;
    }
    plan.up = plan.down = low;
    *inset = plan;
    return true;
}

bool FM_Matte_insetResume(struct FM_MatteInset *inset, unsigned int first, unsigned int end)
{
    if (first > inset->up || end < inset->down || end > inset->photo.height)
        return false;
    inset->up = first;
    inset->down = end;
    return true;
}

unsigned int FM_Matte_insetSteps(const struct FM_MatteInset *inset)
{
    return inset->window.height - (inset->down - inset->up);
}

size_t FM_Matte_insetScratch(const struct FM_MatteInset *inset)
{
    return inset->filter->scratch(inset);
}

bool FM_Matte_insetFits(const struct FM_MatteInset *inset, const void *pixels, size_t pitch)
{
    return pixels && !(((uintptr_t)pixels | pitch) & 3u) && pitch >= 2u * (inset->picture.left + inset->picture.width) &&
           pitch >= 2u * (inset->window.left + inset->window.width);
}

void FM_Matte_insetBegin(const uint8_t *pixels, size_t pitch, const struct FM_MatteInset *inset, void *scratch)
{
    inset->filter->begin(inset, pixels, pitch, scratch);
}

static uint32_t border_word(uint8_t luma)
{
    return luma * 0x101u | NEUTRAL << 16 | NEUTRAL << 24;
}

static uint32_t *fill(uint32_t *out, uint32_t pairs, uint32_t word)
{
    for (; pairs >= 8u; pairs -= 8u, out += 8) {
        out[0] = word, out[1] = word, out[2] = word, out[3] = word;
        out[4] = word, out[5] = word, out[6] = word, out[7] = word;
    }
    while (pairs--)
        *out++ = word;
    return out;
}

/* The first pair of `rect`'s row `row`. */
static uint32_t *pair_of(uint8_t *pixels, size_t pitch, struct FM_crop_rect rect, uint32_t row)
{
    return (uint32_t *)(void *)(pixels + (size_t)(rect.top + row) * pitch + 2u * rect.left);
}

void FM_Matte_insetFill(uint8_t *pixels, size_t pitch, struct FM_crop_rect rect, uint8_t luma)
{
    for (uint32_t row = 0; row < rect.height; ++row)
        fill(pair_of(pixels, pitch, rect, row), rect.width / 2u, border_word(luma));
}

static void photo_row(uint8_t *pixels, size_t pitch, const struct FM_MatteInset *inset, uint32_t border, void *scratch,
                      uint32_t row)
{
    const struct FM_crop_rect *to = &inset->photo, *window = &inset->window;
    inset->filter->read(inset, pixels, pitch, scratch, row);
    /* The source rows are read: the output row can be one of them. */
    uint32_t *out = pair_of(pixels, pitch, *window, to->top - window->top + row);
    out = fill(out, (to->left - window->left) / 2u, border);
    inset->filter->write(inset, scratch, row, out);
    fill(out + to->width / 2u, (window->left + window->width - to->left - to->width) / 2u, border);
}

void FM_Matte_insetRows(uint8_t *pixels, size_t pitch, const struct FM_MatteInset *inset, uint8_t luma,
                        void *scratch, unsigned int first, unsigned int count)
{
    const struct FM_crop_rect *window = &inset->window, *photo = &inset->photo;
    const uint32_t border = border_word(luma), steps = FM_Matte_insetSteps(inset);
    const uint32_t photo_rows = steps - (window->height - photo->height);
    if (first >= steps)
        return;
    uint32_t end = count < steps - first ? first + count : steps;
    for (uint32_t step = first; step < end; ++step) {
        if (step < photo_rows) {
            photo_row(pixels, pitch, inset, border, scratch,
                      step < inset->up ? inset->up - 1u - step : inset->down + (step - inset->up));
        } else {
            uint32_t row = step - photo_rows;
            if (row >= photo->top - window->top)
                row += photo->height;
            fill(pair_of(pixels, pitch, *window, row), window->width / 2u, border);
        }
    }
}

static uint32_t bottom(struct FM_crop_rect rect)
{
    return rect.top + rect.height;
}

bool FM_Matte_inset(uint8_t *pixels, size_t bytes, size_t pitch, struct FM_crop_layout layout,
                    const struct FM_MatteFilter *filter, uint8_t luma, void *scratch, size_t scratch_bytes)
{
    struct FM_MatteInset inset;
    uintptr_t p = (uintptr_t)pixels, s = (uintptr_t)scratch;
    if (!scratch || (s & 7u) || !FM_Matte_insetPlan(layout, filter, &inset) ||
        !FM_Matte_insetFits(&inset, pixels, pitch) || bytes / pitch < bottom(inset.picture) ||
        bytes / pitch < bottom(inset.window) || scratch_bytes < FM_Matte_insetScratch(&inset))
        return false;
    if (p <= s ? s - p < bytes : p - s < FM_Matte_insetScratch(&inset))
        return false;
    FM_Matte_insetBegin(pixels, pitch, &inset, scratch);
    FM_Matte_insetRows(pixels, pitch, &inset, luma, scratch, 0, FM_Matte_insetSteps(&inset));
    return true;
}
