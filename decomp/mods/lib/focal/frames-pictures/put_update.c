/* A strip reaches the screen by giving its picture new pixels in place:
 * stock creates and destroys nothing, holds no second copy of the strip for
 * a moment, and the picture keeps its place in stock's drawing order. A
 * strip with no picture yet gets one from put_replace.c, as does every
 * strip while frames->replace is set; a picture stock will not update is
 * replaced the same way. */
#include "focal_picture_frames.h"
#include "fm_stock_display_image.h"

void *Focal_PictureFrames_put(const struct Focal_PictureFrames *frames, void *picture,
                              const uint32_t *pixels, int first_row, int rows)
{
    if (picture && !frames->replace &&
        !FM_StockDisplay_imageUpdate(picture, pixels, frames->strips.width, (uint16_t)rows))
        return picture;
    return Focal_PictureFrames_replace(frames, picture, pixels, first_row, rows);
}
