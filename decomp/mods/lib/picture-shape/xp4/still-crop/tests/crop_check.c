/* Host check for the X-T3 still crop: the shared encoder window (lib/capture-crop fm_aspect_bounds.h) and
 * the descriptor rewrite (crop.c) for every preset at every stock 3:2 size and for the 320x240
 * preview. */
#include "still_crop.h"
#include "fm_aspect_bounds.h"
#include <assert.h>
#include <stdio.h>

static const struct FM_PictureAspect ratios[] = {
    {17, 6}, {65, 24}, {47, 20}, {7, 3}, {16, 9}, {4, 3}, {5, 4}, {7, 6}, {1, 1},
};
static const unsigned int sizes[][2] = {{6240, 4160}, {4416, 2944}, {3120, 2080}, {4992, 3328}};

static int window_of(struct FM_PictureAspect ratio, unsigned int width, unsigned int height, struct FM_crop_rect *b)
{
    return FM_aspect_encoder_window(b, ratio.width, ratio.height, width, height);
}

static void check_window(struct FM_PictureAspect ratio, unsigned int width, unsigned int height)
{
    struct FM_crop_rect b;
    long long error;
    assert(window_of(ratio, width, height, &b));
    assert(b.width % 16 == 0 && b.height % 8 == 0 && b.left % 8 == 0);
    assert(b.left + b.width <= width && b.top + b.height <= height);
    assert(b.width == width || b.height == height);
    /* Centered to within the alignment of the origin. */
    assert(width - b.width - 2 * b.left < 16 && height - b.height - 2 * b.top < 4);
    /* Within one alignment step of the exact proportion on the shortened side. */
    error = (long long)b.width * ratio.height - (long long)b.height * ratio.width;
    if (error < 0) error = -error;
    assert(error <= (long long)(b.width == width ? 8 * ratio.width : 16 * ratio.height));
}

static void check_descriptor(struct FM_PictureAspect ratio, unsigned int width, unsigned int height)
{
    struct aspect_encoder_window window = {width + 32, 0, 0, width, height}, again;
    struct FM_crop_rect b;
    assert(window_of(ratio, width, height, &b));
    FM_StillRect source;
    assert(aspect_crop_source(0, 0, width, height, ratio, &source));
    /* The chain's constraints: even left and width, inside the plane. */
    assert(source.x == b.left && source.y == b.top && source.width == b.width && source.height == b.height);
    assert(!((source.x | source.width) & 1u) && source.width && source.height &&
           source.x < width && source.y < height && source.width <= width - source.x &&
           source.height <= height - source.y);
    assert(!aspect_crop_source(8, 0, width, height, ratio, &source));
    assert(!aspect_crop_source(0, 8, width, height, ratio, &source));
    assert(aspect_crop_window(&window, ratio));
    assert(window.pitch == width + 32);
    assert(window.x == b.left && window.y == b.top && window.width == b.width && window.height == b.height);
    assert(window.x == source.x && window.y == source.y && window.width == source.width &&
           window.height == source.height);
    /* A second call over the same descriptor sees the offset window and passes. */
    again = window;
    assert(!aspect_crop_window(&again, ratio));
    assert(again.x == window.x && again.y == window.y && again.width == window.width &&
           again.height == window.height);
}

static void check_passes(struct aspect_encoder_window window, struct FM_PictureAspect ratio)
{
    struct aspect_encoder_window before = window;
    assert(!aspect_crop_window(&window, ratio));
    assert(window.pitch == before.pitch && window.x == before.x && window.y == before.y &&
           window.width == before.width && window.height == before.height);
}

int main(void)
{
    unsigned int r, s;
    struct FM_crop_rect b;
    struct aspect_encoder_window window;
    for (r = 0; r < sizeof ratios / sizeof ratios[0]; ++r)
        for (s = 0; s < sizeof sizes / sizeof sizes[0]; ++s) {
            check_window(ratios[r], sizes[s][0], sizes[s][1]);
            check_descriptor(ratios[r], sizes[s][0], sizes[s][1]);
        }
    /* Known windows on the L photo. */
    assert(window_of((struct FM_PictureAspect){65, 24}, 6240, 4160, &b));
    assert(b.left == 0 && b.top == 928 && b.width == 6240 && b.height == 2304);
    assert(window_of((struct FM_PictureAspect){17, 6}, 6240, 4160, &b));
    assert(b.left == 0 && b.top == 980 && b.width == 6240 && b.height == 2200);
    assert(window_of((struct FM_PictureAspect){1, 1}, 6240, 4160, &b));
    assert(b.left == 1040 && b.top == 0 && b.width == 4160 && b.height == 4160);
    assert(window_of((struct FM_PictureAspect){4, 3}, 3120, 2080, &b));
    assert(b.left == 176 && b.top == 0 && b.width == 2768 && b.height == 2080);
    window = (struct aspect_encoder_window){6240, 0, 0, 6240, 4160};
    assert(aspect_crop_window(&window, (struct FM_PictureAspect){47, 20}));
    assert(window.pitch == 6240 && window.x == 0 && window.y == 752 && window.width == 6240 &&
           window.height == 2656);
    for (s = 0; s < sizeof sizes / sizeof sizes[0]; ++s) {
        FM_StillRect source;
        assert(!aspect_crop_source(0, 0, sizes[s][0], sizes[s][1], (struct FM_PictureAspect){3, 2}, &source));
        assert(!aspect_crop_source(0, 0, sizes[s][0], sizes[s][1], (struct FM_PictureAspect){6, 4}, &source));
    }
    /* 3:2 (also unreduced), an invalid ratio, other sizes and offset windows stay stock. */
    for (s = 0; s < sizeof sizes / sizeof sizes[0]; ++s) {
        assert(!window_of((struct FM_PictureAspect){3, 2}, sizes[s][0], sizes[s][1], &b));
        check_passes((struct aspect_encoder_window){sizes[s][0], 0, 0, sizes[s][0], sizes[s][1]},
                     (struct FM_PictureAspect){6, 4});
        check_passes((struct aspect_encoder_window){sizes[s][0], 0, 0, sizes[s][0], sizes[s][1]},
                     (struct FM_PictureAspect){0, 1});
        check_passes((struct aspect_encoder_window){sizes[s][0], 8, 0, sizes[s][0], sizes[s][1]},
                     (struct FM_PictureAspect){65, 24});
        check_passes((struct aspect_encoder_window){sizes[s][0], 0, 8, sizes[s][0], sizes[s][1]},
                     (struct FM_PictureAspect){65, 24});
    }
    check_passes((struct aspect_encoder_window){160, 0, 0, 160, 120}, (struct FM_PictureAspect){65, 24});
    check_passes((struct aspect_encoder_window){640, 0, 0, 640, 480}, (struct FM_PictureAspect){65, 24});
    check_passes((struct aspect_encoder_window){6000, 0, 0, 6000, 4000}, (struct FM_PictureAspect){65, 24});
    check_passes((struct aspect_encoder_window){6240, 0, 0, 6240, 3512}, (struct FM_PictureAspect){65, 24});
    assert(!aspect_crop_window(0, (struct FM_PictureAspect){65, 24}));
    /* The preview: the ratio's full-width crop of the 3:2 picture in rows 15..222 of the 320x240
     * frame for ratios wider than 3:2; narrower ones (the last four) keep the stock frame. */
    for (r = 0; r < sizeof ratios / sizeof ratios[0]; ++r) {
        int wide = ratios[r].width * 2 > ratios[r].height * 3;
        window = (struct aspect_encoder_window){320, 0, 0, 320, 240};
        assert(!aspect_crop_window(&window, ratios[r]));
        assert(aspect_crop_preview(&window, ratios[r]) == wide);
        if (wide) {
            assert(window.pitch == 320 && window.x == 0 && window.width == 320 && window.height % 8 == 0);
            assert(window.y >= 15 && window.y + window.height <= 223);
            assert(!aspect_crop_preview(&window, ratios[r]));
        } else {
            assert(window.pitch == 320 && window.x == 0 && window.y == 0 && window.width == 320 && window.height == 240);
        }
    }
    window = (struct aspect_encoder_window){320, 0, 0, 320, 240};
    assert(aspect_crop_preview(&window, (struct FM_PictureAspect){65, 24}));
    assert(window.x == 0 && window.y == 59 && window.width == 320 && window.height == 120);
    window = (struct aspect_encoder_window){320, 0, 0, 320, 240};
    assert(aspect_crop_preview(&window, (struct FM_PictureAspect){16, 9}));
    assert(window.x == 0 && window.width == 320 && window.height == 184);
    window = (struct aspect_encoder_window){320, 0, 0, 320, 240};
    assert(!aspect_crop_preview(&window, (struct FM_PictureAspect){1, 1}));
    assert(!aspect_crop_preview(&window, (struct FM_PictureAspect){4, 3}));
    assert(window.x == 0 && window.y == 0 && window.width == 320 && window.height == 240);
    window = (struct aspect_encoder_window){320, 0, 0, 320, 240};
    assert(!aspect_crop_preview(&window, (struct FM_PictureAspect){6, 4}));
    assert(!aspect_crop_preview(&window, (struct FM_PictureAspect){0, 1}));
    assert(window.x == 0 && window.y == 0 && window.width == 320 && window.height == 240);
    window = (struct aspect_encoder_window){320, 0, 0, 160, 120};
    assert(!aspect_crop_preview(&window, (struct FM_PictureAspect){65, 24}));
    window = (struct aspect_encoder_window){160, 0, 0, 160, 120};
    assert(!aspect_crop_preview(&window, (struct FM_PictureAspect){65, 24}));
    window = (struct aspect_encoder_window){640, 0, 0, 320, 240};
    assert(!aspect_crop_preview(&window, (struct FM_PictureAspect){65, 24}));
    window = (struct aspect_encoder_window){320, 0, 8, 320, 240};
    assert(!aspect_crop_preview(&window, (struct FM_PictureAspect){65, 24}));
    assert(!aspect_crop_preview(0, (struct FM_PictureAspect){65, 24}));
    /* Exif pixel dimensions follow the window for stock sizes only. */
    for (r = 0; r < sizeof ratios / sizeof ratios[0]; ++r)
        for (s = 0; s < sizeof sizes / sizeof sizes[0]; ++s) {
            unsigned int width = sizes[s][0], height = sizes[s][1];
            assert(window_of(ratios[r], width, height, &b));
            assert(aspect_crop_dimensions(&width, &height, ratios[r]));
            assert(width == b.width && height == b.height);
            assert(!aspect_crop_dimensions(&width, &height, ratios[r]));   /* a crop is never a stock size */
        }
    {
        unsigned int width = 6240, height = 4160;
        assert(!aspect_crop_dimensions(&width, &height, (struct FM_PictureAspect){3, 2}));
        assert(width == 6240 && height == 4160);
        width = 6000; height = 4000;
        assert(!aspect_crop_dimensions(&width, &height, (struct FM_PictureAspect){65, 24}));
        assert(width == 6000 && height == 4000);
        width = 6240; height = 4160;
        assert(aspect_crop_dimensions(&width, &height, (struct FM_PictureAspect){65, 24}));
        assert(width == 6240 && height == 2304);
    }
    /* The RAF hint takes the reduced ratio only over the stock 3:2 pair. */
    {
        unsigned short hint[2] = {2, 3};
        assert(aspect_crop_hint(hint, (struct FM_PictureAspect){65, 24}) && hint[0] == 24 && hint[1] == 65);
        assert(!aspect_crop_hint(hint, (struct FM_PictureAspect){17, 6}) && hint[0] == 24 && hint[1] == 65);
        hint[0] = 2; hint[1] = 3;
        assert(aspect_crop_hint(hint, (struct FM_PictureAspect){7, 3}) && hint[0] == 3 && hint[1] == 7);
        hint[0] = 2; hint[1] = 3;
        assert(!aspect_crop_hint(hint, (struct FM_PictureAspect){6, 4}) && hint[0] == 2 && hint[1] == 3);
        assert(!aspect_crop_hint(hint, (struct FM_PictureAspect){0, 4}) && hint[0] == 2 && hint[1] == 3);
        hint[0] = 9; hint[1] = 16;
        assert(!aspect_crop_hint(hint, (struct FM_PictureAspect){65, 24}) && hint[0] == 9 && hint[1] == 16);
        assert(!aspect_crop_hint(0, (struct FM_PictureAspect){65, 24}));
    }
    puts("crop: ok");
    return 0;
}
