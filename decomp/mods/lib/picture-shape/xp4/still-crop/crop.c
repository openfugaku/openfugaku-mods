/* The still crop for an added aspect ratio, without firmware access (host checked by
 * tests/crop_check.c). The capture stays a stock 3:2 one; only the JPEG encoder's read window and
 * the Exif pixel dimensions take the ratio's centered crop (FM_aspect_encoder_window). */
#include "still_crop.h"
#include "../../include/target/fm_picture_aspect_provider.h"
#include "fm_aspect_bounds.h"

/* The 3:2 L, M and S photos and the 1.25x SPORTS FINDER L (X-T3 size table 0x39514c8; the X-Pro3's
 * pixel table 0x1419138 lists the same four). */
static const unsigned short stock_sizes[][2] = {{6240, 4160}, {4416, 2944}, {3120, 2080}, {4992, 3328}};

static int stock_size(unsigned int width, unsigned int height)
{
    unsigned int i;
    for (i = 0; i < sizeof stock_sizes / sizeof stock_sizes[0]; ++i)
        if (width == stock_sizes[i][0] && height == stock_sizes[i][1]) return 1;
    return 0;
}

int aspect_crop_window(struct aspect_encoder_window *window, struct FM_PictureAspect ratio)
{
    struct FM_crop_rect bounds;
    if (!window || window->x || window->y || !stock_size(window->width, window->height) ||
        !FM_aspect_encoder_window(&bounds, ratio.width, ratio.height, window->width, window->height))
        return 0;
    window->x = bounds.left;
    window->y = bounds.top;
    window->width = bounds.width;
    window->height = bounds.height;
    return 1;
}

int aspect_crop_source(unsigned int x, unsigned int y, unsigned int width, unsigned int height,
                       struct FM_PictureAspect ratio, FM_StillRect *crop)
{
    struct aspect_encoder_window window = {0, x, y, width, height};
    if (!aspect_crop_window(&window, ratio)) return 0;
    *crop = (FM_StillRect){window.x, window.y, window.width, window.height};
    return 1;
}

/* The preview: the still job's second encode (after the 160x120 thumbnail, before the main
 * picture), from a frame that letterboxes the 3:2 picture (still_crop.h XP4_STILL_PREVIEW_*). X-T3:
 * 320x240 with the picture in rows 13..225 (emulator, 2026-11-12: Y 0 outside), as on the X-T20.
 * As there, the picture is taken as its centered 208 rows 15..222, since the encoder takes heights
 * in steps of 8 and FM_aspect_bounds aligns only the side it shortens. Only ratios wider
 * than that picture are cropped, keeping the full width: a preview narrower than the frame (4:3,
 * 5:4, 7:6, 1:1) showed as corrupt data in playback on the X-T3 until the main picture was decoded
 * (2026-11-12), so those keep the stock letterboxed 3:2 preview. */
enum { PREVIEW_WIDTH = XP4_STILL_PREVIEW_WIDTH, PREVIEW_HEIGHT = XP4_STILL_PREVIEW_HEIGHT,
       PREVIEW_TOP = XP4_STILL_PREVIEW_TOP, PREVIEW_PICTURE = XP4_STILL_PREVIEW_PICTURE };

int aspect_crop_preview(struct aspect_encoder_window *window, struct FM_PictureAspect ratio)
{
    struct FM_crop_rect bounds;
    if (!window || window->x || window->y || window->pitch != PREVIEW_WIDTH ||
        window->width != PREVIEW_WIDTH || window->height != PREVIEW_HEIGHT ||
        !ratio.width || !ratio.height || FM_PictureAspect_equal(ratio, 3, 2) ||
        !FM_aspect_bounds(&bounds, ratio.width, ratio.height, PREVIEW_WIDTH, PREVIEW_PICTURE, 16, 8) ||
        bounds.width != PREVIEW_WIDTH)
        return 0;
    window->y = PREVIEW_TOP + bounds.top;
    window->width = bounds.width;
    window->height = bounds.height;
    return 1;
}

int aspect_crop_dimensions(unsigned int *width, unsigned int *height, struct FM_PictureAspect ratio)
{
    struct FM_crop_rect bounds;
    if (!stock_size(*width, *height) || !FM_aspect_encoder_window(&bounds, ratio.width, ratio.height, *width, *height))
        return 0;
    *width = bounds.width;
    *height = bounds.height;
    return 1;
}

int aspect_crop_hint(unsigned short *hint, struct FM_PictureAspect ratio)
{
    if (!hint || hint[0] != 2 || hint[1] != 3 || !ratio.width || !ratio.height ||
        FM_PictureAspect_equal(ratio, 3, 2))
        return 0;
    hint[0] = ratio.height;
    hint[1] = ratio.width;
    return 1;
}
