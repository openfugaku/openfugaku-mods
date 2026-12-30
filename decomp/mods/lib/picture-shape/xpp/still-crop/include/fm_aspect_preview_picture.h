#ifndef FM_ASPECT_PREVIEW_PICTURE_H
#define FM_ASPECT_PREVIEW_PICTURE_H
#include "fm_still_crop_jpeg.h"
#include "fm_still_passes.h"

/* Both rectangles are in the stock 320x240 preview canvas. Project the
 * encoder's primary crop into the letterboxed capture preview. The playback
 * window instead fits the cropped primary aspect into the whole canvas. */
static inline int FM_AspectPreview_picture(unsigned int width, unsigned int height,
                                          const FM_StillRect *crop,
                                          struct FM_StillJpegRectangle *input,
                                          struct FM_StillJpegRectangle *output)
{
    unsigned int picture_height = 320 * height / width;
    unsigned int picture_top = (240 - picture_height) / 2;
    unsigned int left = 2 * ((crop->x * 320 + width) / (2 * width));
    unsigned int right = 2 * (((crop->x + crop->width) * 320 + width) / (2 * width));
    unsigned int aspect = (crop->width << 16) / crop->height;
    unsigned int viewport_width = 320, viewport_height = 240;

    /* Stock playback uses the realized primary JPEG dimensions, then rounds
     * a height-limited source width down to four pixels. See previews/packed.md. */
    if (aspect < 0x15555u)
        viewport_width = (240 * aspect >> 16) & ~3u;
    else
        viewport_height = (320u << 16) / aspect;

    if (right <= left || viewport_width < 4) return 0;
    *input = (struct FM_StillJpegRectangle){left, picture_top, right - left, picture_height};
    *output = (struct FM_StillJpegRectangle){(320 - viewport_width) / 2,
        (240 - viewport_height) / 2, viewport_width, viewport_height};
    return 1;
}

#endif
