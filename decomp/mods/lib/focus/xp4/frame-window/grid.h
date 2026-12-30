/* The autofocus point grid cropped to a proportion, without firmware access (tests/grid_check.c). */
#ifndef FM_FOCUS_XP4_GRID_H
#define FM_FOCUS_XP4_GRID_H

#include "fm_picture_aspect.h"

/* The grid (width, height in points) at a stock 3:2 frame cropped to the added ratio: the
 * count of points that stay inside the crop, odd so the grid stays centered. 1 when it changed
 * the grid; 0 for 3:2 and a grid already as small. */
/* Stock's AF grid at 3:2 is 13 x 9 points (the X-T3's 117) in cells of height 1: 13.5 x 9. A
 * wider ratio keeps the width and takes the height 13.5 * h / w, a narrower one keeps the height
 * and takes the width 9 * w / h. The grid is the largest odd count not above the cells plus a
 * quarter, which keeps it centered on the middle point: 17:6 and 65:24 5 rows, 2.35:1 and 21:9 5,
 * 4:3 11 columns, 5:4 11, 7:6 9. Stock's own 16:9 (13 x 7) and 1:1 (9 x 9) follow the same rule. */
static inline int crop_grid(unsigned int *width, unsigned int *height, struct FM_PictureAspect ratio)
{
    unsigned int base = *height, eighths, count, *grid;
    if (!base || !ratio.width || !ratio.height || ratio.width * 2u == ratio.height * 3u) return 0;
    if (ratio.width * 2u > ratio.height * 3u) {
        eighths = 12 * base * ratio.height / ratio.width;
        grid = height;
    } else {
        eighths = 8 * base * ratio.width / ratio.height;
        grid = width;
    }
    count = (eighths + 2) / 8;
    if (!(count & 1)) --count;
    if (!count) count = 1;
    if (count >= *grid) return 0;
    *grid = count;
    return 1;
}

#endif
