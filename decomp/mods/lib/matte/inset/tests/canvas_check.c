/* Where a photograph goes inside a border on a canvas of its own size (../frame.c, FM_MatteFrame_canvas): at least the
 * requested border on every side, centered, in the picture's proportions; and no layout where there is no room. */
#include "fm_matte_frame.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

static void check(unsigned int width, unsigned int height, unsigned int border)
{
    struct FM_crop_rect canvas = {8, 3, width, height};
    struct FM_crop_layout layout;
    unsigned int edge = (width * border + 500u) / 1000u & ~1u;
    if (!FM_MatteFrame_canvas(canvas, border, &layout)) {
        assert(!edge || 2u * edge + 2u > width || 2u * edge + 2u > height);
        return;
    }
    struct FM_crop_rect photo = layout.photo;
    unsigned int left = photo.left - canvas.left, top = photo.top - canvas.top;
    unsigned int right = width - left - photo.width, bottom = height - top - photo.height;
    assert(layout.picture.left == canvas.left && layout.picture.top == canvas.top &&
           layout.picture.width == width && layout.picture.height == height);
    assert(layout.window.left == canvas.left && layout.window.top == canvas.top &&
           layout.window.width == width && layout.window.height == height && layout.output_height == height);
    assert(!((photo.left | photo.width) & 1u) && photo.width >= 2u && photo.height >= 2u);
    assert(left >= edge && right >= edge && top >= edge && bottom >= edge);
    assert(right - left <= 2u && bottom - top <= 1u);
    /* The proportions within one pixel pair and one row. */
    assert((uint64_t)photo.width * height <= (uint64_t)(photo.height + 1u) * width + 2u * height);
    assert((uint64_t)photo.height * width <= (uint64_t)(photo.width + 2u) * height + width);
}

int main(void)
{
    static const unsigned int sizes[][2] = {
        {6240, 4160}, {6240, 3512}, {4160, 4160}, {640, 427}, {320, 480}, {96, 96}, {200, 33}, {130, 97}, {8, 8}};
    static const unsigned int borders[] = {30, 60, 100};
    struct FM_crop_layout layout;
    for (unsigned int i = 0; i < sizeof sizes / sizeof *sizes; ++i)
        for (unsigned int k = 0; k < sizeof borders / sizeof *borders; ++k)
            check(sizes[i][0], sizes[i][1], borders[k]);
    assert(FM_MatteFrame_canvas((struct FM_crop_rect){0, 0, 6240, 4160}, 60, &layout));
    assert(layout.photo.width == 5118 && layout.photo.height == 3412 && layout.photo.top == 374);
    assert(!FM_MatteFrame_canvas((struct FM_crop_rect){0, 0, 4, 4}, 500, &layout));
    assert(!FM_MatteFrame_canvas((struct FM_crop_rect){0, 0, 641, 480}, 60, &layout));
    assert(!FM_MatteFrame_canvas((struct FM_crop_rect){0, 0, 640, 480}, 0, &layout));
    puts("matte canvas frame: ok");
    return 0;
}
