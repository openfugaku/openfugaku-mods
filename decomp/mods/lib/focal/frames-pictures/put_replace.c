/* A strip reaches the screen by replacing its picture: the first time,
 * when it has none, and as the fallback of put_update.c. The new picture is
 * created before the old one is destroyed: a composition stock runs in
 * between (picture_frames.c waits for the one its UI task asked for, but
 * stock has other occasions) then shows the strip old or new, never
 * missing. Stock holds one picture more than a screen for that moment; if
 * it has no room for it, the old picture goes first. */
#include "focal_picture_frames.h"
#include "fm_stock_display_image.h"

void *Focal_PictureFrames_replace(const struct Focal_PictureFrames *frames, void *picture,
                                  const uint32_t *pixels, int first_row, int rows)
{
    const struct FM_StockDisplayImagePlace place = {
        .left = 0, .top = (int16_t)first_row,
        .shown_width = frames->strips.width, .shown_height = (uint16_t)rows,
        .layer = frames->layer,
        /* A page covers stock's screen for as long as it is shown. */
        .on_top = 1,
    };
    const uint16_t width = frames->strips.width;
    void *shown = FM_StockDisplay_imageCreate(pixels, width, (uint16_t)rows, &place);
    FM_StockDisplay_imageDestroy(picture);
    if (!shown && picture)
        shown = FM_StockDisplay_imageCreate(pixels, width, (uint16_t)rows, &place);
    return shown;
}
