/* The shared integer CLARITY kernel on the XPP still worker. */
#ifndef __SOFTFP__
#pragma GCC target("general-regs-only")
#endif
#pragma GCC optimize("no-strict-aliasing")      /* lib.json "flags" (XPP builds apply only the fixed list) */
/* No memset/memcpy calls for zeroing loops: lib/libc is built with NEON allowed and its memset uses it. */
#pragma GCC optimize("no-tree-loop-distribute-patterns")
/* xpp_clarity_shift below can choose 64-pixel cells; row_pass needs the matching row body. */
#define X70_CLARITY_SHIFT_6 1
#include "xpp_clarity.h"
#include "../clarity.c"

/* Use the smallest cells that fit the still workspace. */
static int xpp_clarity_shift(unsigned int width, unsigned int height, unsigned int *shift)
{
    unsigned int s;
    if (!width || (width & 1) || width > X70_CLARITY_MAX_WIDTH || !height || height > X70_CLARITY_MAX_HEIGHT)
        return -22;
    for (s = 2; s <= 6; ++s) {
        unsigned int cell = 1u << s;
        if ((width + cell - 1) >> s <= X70_CLARITY_MAX_COLUMNS &&
            (height + cell - 1) >> s <= X70_CLARITY_MAX_ROWS) {
            *shift = s;
            return 0;
        }
    }
    return -22;
}

/* ---- x70_clarity_analyze in stages, for lib/still-passes/xpp's fused walk (clarity/xpp): the same cells and sums
 * in the same order, so the shot is the same bytes. begin fills the geometry; gather takes rows in increasing
 * contiguous ranges from 0 to height (every fourth row of each cell row is summed into scratch->sums, and a
 * cell row's means and tone terms are written when its last row has been given); x70_clarity_base then builds
 * B. ---- */
int xpp_clarity_analyze_begin(const unsigned char *data, unsigned int width, unsigned int height, unsigned int stride,
                              struct x70_clarity_shot *shot)
{
    unsigned int shift, cell;
    if (((unsigned int)(unsigned long)data & 3) || (stride & 3) || stride < width * 2 ||
        xpp_clarity_shift(width, height, &shift))
        return -22;
    cell = 1u << shift;
    shot->width = width;
    shot->height = height;
    shot->shift = shift;
    shot->columns = (width + cell - 1) >> shift;
    shot->rows = (height + cell - 1) >> shift;
    shot->zoom = x70_clarity_picture_zoom(width, height, 4096u);
    return 0;
}

void xpp_clarity_analyze_rows(const unsigned char *data, unsigned int stride, unsigned int first, unsigned int end,
                              struct x70_clarity_shot *shot, struct x70_clarity_scratch *scratch)
{
    unsigned int shift = shot->shift, cell = 1u << shift, width = shot->width, height = shot->height;
    unsigned int columns = shot->columns, y, cx;
    unsigned short *s = shot->base;
    for (y = first; y < end && y < height; ++y) {
        unsigned int cy = y >> shift, y0 = cy << shift, y1 = y0 + cell < height ? y0 + cell : height;
        if (!y)
            for (cx = 0; cx < 256; ++cx)
                scratch->terms[cx] = 0;
        if (y == y0)
            for (cx = 0; cx < columns; ++cx)
                scratch->sums[cx] = 0;
        if (!((y - y0) & 3)) {
            const unsigned int *row = (const unsigned int *)(data + y * stride);
            for (cx = 0; cx < columns; ++cx) {
                unsigned int f = cx << (shift - 1), last = f + (cell >> 1), sum = 0, k;
                if (last > width / 2)
                    last = width / 2;
                for (k = f; k + 2 < last; k += 4)
                    sum = luma_pair(luma_pair(sum, row[k]), row[k + 2]);
                if (k < last)
                    sum = luma_pair(sum, row[k]);
                scratch->sums[cx] += sum;
            }
        }
        if (y + 1 == y1) {
            unsigned int sampled = (y1 - y0 + 3) / 4;
            for (cx = 0; cx < columns; ++cx) {
                unsigned int x0 = cx << shift, x1 = x0 + cell < width ? x0 + cell : width;
                unsigned int n = sampled * 2 * (((x1 - x0) / 2 + 1) / 2);   /* every other pixel pair */
                s[cy * columns + cx] = (unsigned short)((scratch->sums[cx] * 256u + n / 2) / n);
            }
            /* The cell row's tone taps while its rows are recent (taps past the raster read its last row,
             * given with the last cell row). */
            x70_clarity_tone_count(data, width, height, stride, shift, cy, cy + 1, scratch->terms);
        }
    }
}
