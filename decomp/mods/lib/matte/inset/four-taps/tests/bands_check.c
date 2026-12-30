/* Every layout the X-T4 can ask for, and every band of it: the rows of the box come once each; what a used row's filter reads is
 * inside the band and still the picture's own; the engine takes the common step from the band's sizes; and wherever the engine
 * begins (at the first pixel, or with both pictures centered on each other) a used row lies within `error` of the raster. */
#include "fm_matte_bands.h"
#include "fm_matte_frame.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static unsigned char written[8192], drawn[8192];

static void check(const struct FM_crop_layout *l, const struct FM_MatteBands *b, unsigned int rows)
{
    const long one = FM_MATTE_BAND_ONE;
    memset(written, 0, sizeof written);
    memset(drawn, 0, sizeof drawn);
    assert(!(b->box.left % 8) && !(b->box.width % 8) && !(b->box.height % 4) && b->box.left <= l->photo.left &&
           b->box.top <= l->photo.top && b->box.left + b->box.width >= l->photo.left + l->photo.width &&
           b->box.top + b->box.height >= l->photo.top + l->photo.height && b->box.left >= l->window.left &&
           b->box.top >= l->window.top && b->box.left + b->box.width <= l->window.left + l->window.width &&
           b->box.top + b->box.height <= l->window.top + l->window.height && b->box.width <= l->photo.width + 14);
    assert(b->source_left % 8 == 0 && b->source_width % 8 == 0 && b->source_left * 2 + b->source_width == l->picture.width);
    assert(b->count && b->count <= FM_MATTE_BANDS && b->error <= FM_MATTE_BAND_WORST);
    for (unsigned int i = 0; i < b->count; ++i) {
        const struct FM_MatteBand *band = &b->band[i];
        const long step = (long)(band->source_rows - 1) * one / (band->made - 1), left = (long)(band->source_rows - 1) * one - step * (band->made - 1);
        assert(band->made <= rows && band->made % 4 == 0 && band->rows && band->rows % 4 == 0 && band->skip + band->rows <= band->made);
        assert(step == (long)b->step && band->source + (band->source_rows + 3) / 4 * 4 <= l->picture.height);
        for (unsigned int k = band->skip; k < band->skip + band->rows; ++k) {
            const long row = (long)band->row + k - band->skip, place = b->first + row * step;
            const long from_first = band->source * one + k * step, centered = from_first + left / 2;
            if (b->count > 1) {
                assert(from_first - place <= (long)b->error && place - from_first <= (long)b->error);
                assert(centered - place <= (long)b->error + 1 && place - centered <= (long)b->error + 1);
            }
            for (long tap = centered / one - 1; tap <= centered / one + 2; ++tap) {
                const long end = band->source + band->source_rows;
                const long read = tap < 0 ? 0 : tap >= (long)l->picture.height ? (long)l->picture.height - 1 : tap;
                /* Beyond the band only at the photo's own ends, where the engine repeats its last row. */
                assert((read >= (long)band->source && read < end) || row < 2 || row >= (long)b->box.height - 2);
                if (read >= (long)band->source && read < end)
                    assert(!written[read]);
            }
            assert(!drawn[row]);
            drawn[row] = 1;
        }
        for (unsigned int k = 0; k < band->rows; ++k)
            written[b->box.top + band->row + k] = 1;
    }
    for (unsigned int row = 0; row < b->box.height; ++row)
        assert(drawn[row]);
}

int main(void)
{
    static const unsigned int sizes[][2] = {{6240, 4160}, {6240, 3512}, {4160, 4160}, {4416, 2944}, {4416, 2488}, {2944, 2944},
                                            {3120, 2080}, {3120, 1760}, {2080, 2080}, {4992, 3328}, {4160, 6240}};
    static const unsigned int ratios[][2] = {{0, 0} /* the photo's own */, {0, 0} /* an equal border */, {1, 1}, {4, 5}, {5, 4}, {16, 9}, {9, 16}, {3, 2}, {2, 3}, {65, 24}};
    unsigned int planned = 0, twice = 0, refused = 0, worst = 0, narrow = 0;
    for (unsigned int s = 0; s < sizeof sizes / sizeof *sizes; ++s)
        for (unsigned int r = 0; r < sizeof ratios / sizeof *ratios; ++r)
            for (unsigned int percent = 1; percent <= FM_MATTE_FRAME_MAX_PERCENT; ++percent) {
                struct FM_crop_layout l;
                struct FM_MatteBands b;
                if (!(r ? FM_MatteFrame_plan(sizes[s][0], sizes[s][1], percent, ratios[r][0], ratios[r][1], &l)
                        : FM_MatteFrame_scaled(sizes[s][0], sizes[s][1], percent, &l)))
                    continue;
                const unsigned int rows = 0x600000 / (2 * (l.photo.width + 14));
                if (FM_MatteBands_plan(&l, rows, &b)) {
                    check(&l, &b, rows);
                    ++planned;
                    worst = b.error > worst ? b.error : worst;
                } else if (!r) {
                    assert(percent < 3);        /* so narrow a border has no room for the bands; nothing else is left to the cores */
                    ++narrow;
                } else if (2 * l.photo.height <= sizes[s][1] + 8 || 2 * l.photo.width <= sizes[s][0] + 16)
                    ++twice;
                else
                    ++refused;
            }
    printf("%u layouts in bands, worst error %u/%u; left to the cores: %u half as large or less, %u narrow ones in the photo's proportions, %u others\n", planned, worst,
           FM_MATTE_BAND_ONE, twice, narrow, refused);
    return refused > planned / 20;
}
