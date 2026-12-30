#include "../grid.h"
#include <assert.h>
#include <stdio.h>

/* The AF grid at a stock 3:2 frame (13 x 9 points) cropped to each added ratio, and stock's own
 * 16:9 (13 x 7) and 1:1 (9 x 9) by the same rule. */
static void check_grid(void)
{
    static const struct { struct FM_PictureAspect ratio; unsigned int width, height; } expected[] = {
        {{17, 6}, 13, 5}, {{65, 24}, 13, 5}, {{47, 20}, 13, 5}, {{7, 3}, 13, 5}, {{16, 9}, 13, 7},
        {{4, 3}, 11, 9}, {{5, 4}, 11, 9}, {{7, 6}, 9, 9}, {{1, 1}, 9, 9},
    };
    unsigned int r, width, height;
    for (r = 0; r < sizeof expected / sizeof expected[0]; ++r) {
        int changed = expected[r].width != 13 || expected[r].height != 9;
        width = 13;
        height = 9;
        assert(crop_grid(&width, &height, expected[r].ratio) == changed);
        assert(width == expected[r].width && height == expected[r].height);
        /* Odd, so the grid stays centered, and never larger than stock's. */
        assert(width % 2 && height % 2 && width <= 13 && height <= 9);
    }
    /* 3:2 (also unreduced) and an invalid ratio keep stock's grid; a smaller grid is not grown. */
    width = 13;
    height = 9;
    assert(!crop_grid(&width, &height, (struct FM_PictureAspect){3, 2}));
    assert(!crop_grid(&width, &height, (struct FM_PictureAspect){6, 4}));
    assert(!crop_grid(&width, &height, (struct FM_PictureAspect){0, 1}));
    assert(width == 13 && height == 9);
    width = 13;
    height = 3;
    assert(!crop_grid(&width, &height, (struct FM_PictureAspect){65, 24}) || height == 1);
    width = 13;
    height = 0;
    assert(!crop_grid(&width, &height, (struct FM_PictureAspect){65, 24}));
}

int main(void)
{
    check_grid();
    puts("grid: ok");
    return 0;
}
