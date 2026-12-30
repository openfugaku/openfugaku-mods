#ifndef FOCAL_PICTURE_FRAMES_H
#define FOCAL_PICTURE_FRAMES_H

/* Focal frames on a display with no surface of Focal's own: the screen is
 * kept as horizontal strips, each a picture stock's display holds and
 * composes (fm_stock_display_image.h). A frame takes what the layer tree
 * changed since the last one, paints only the strips that touches with the
 * software drawer through one buffer of a strip's size, and puts those
 * strips on the screen after stock's composing under way has finished, so
 * that its next one shows them together. A strip's picture is created when
 * the strip is first shown and from then on takes new pixels in place, and
 * the pictures stay above every item stock creates on their layer while
 * they exist. Hidden, stock's display holds nothing of Focal's.
 *
 * The caller owns the layer tree, the batch and the paint buffer, and calls
 * everything here on stock's display task. */

#include <stdint.h>
#include "focal_layer_tree.h"
#include "focal_picture_strips.h"
#include "focal_software_rows.h"

struct Focal_PictureFramesStats {
    uint32_t frames;         /* draws that painted a strip */
    uint32_t rectangles;     /* damage rectangles of the last draw */
    uint32_t translucent;    /* strips painted over a transparent ground so far */
    /* The last draw that painted, in the caller's clock counts. */
    uint32_t paint_time, put_time;
    /* The wait for stock's composing before the last change of pictures,
     * and the longest such wait. */
    uint32_t settle_time, longest_settle;
    /* Stock's pictures so far: created, destroyed, and given new pixels in
     * place. */
    uint32_t created, destroyed, updated;
};

struct Focal_PictureFrames {
    struct Focal_PictureStrips strips;
    const struct Focal_LayerGL *batch;
    const struct x70_glyphs *glyphs;
    const struct x70_vector_atlases *vectors;
    Focal_VectorPixels vector_pixels;
    /* Optional: a free-running count for the statistics' times. */
    uint32_t (*clock)(void);
    uint8_t layer;
    /* Nonzero: a strip that changes gets a new picture and its old one is
     * destroyed, as before pictures could be updated in place. For a
     * display where the update misbehaves, and for comparing the two. */
    uint8_t replace;
    /* Which of stock's displays the canvas and the pictures are for
     * (FM_StockDisplay_imageOutput at Focal_PictureFrames_init). */
    uint32_t output;
    struct Focal_PictureFramesStats stats;
    /* Pictures made for the display before the last follow, still on
     * stock's screen (stock shows them on the new display meanwhile, see
     * fm_stock_display_image.h). A strip's first put replaces the one it
     * was given; those no strip took go once a draw has put every strip. */
    void *retired[FOCAL_PICTURE_STRIPS_MAX];
    uint8_t retired_count;
};

/* Frames for the canvas stock's display is drawing, hidden, painting
 * through `pixels`: room for `pixel_capacity` pixels, 16-byte aligned and
 * below 4 GiB as stock's pictures require. The strip height is
 * `wanted_rows` or what the buffer holds if that is less. `layer` is the
 * stock display layer of the pictures (0 is on top). 0, or -1 when no strip
 * height fits the buffer and the strip limit. */
int Focal_PictureFrames_init(struct Focal_PictureFrames *frames, uint32_t *pixels,
                             uint32_t pixel_capacity, int wanted_rows, int layer);

/* Nonzero when stock has changed to another display (rear screen,
 * viewfinder) than the one these frames were made for: their pictures are
 * placed for the old display and their canvas may no longer be the
 * screen's. Focal_PictureFrames_draw paints nothing while this holds. */
int Focal_PictureFrames_displayChanged(const struct Focal_PictureFrames *frames);

/* Make the frames again for the display stock draws now: the canvas, the
 * strips and the paint buffer are set up as by Focal_PictureFrames_init,
 * and frames that were shown are shown again, so the next draw paints the
 * whole screen. The pictures made for the old display stay on stock's
 * screen until that draw replaces them, each new strip's picture created
 * before the old one of the same index is destroyed, and the old pictures
 * no new strip takes are destroyed once every strip is put: so the page is
 * never missing from the screen during the change. Hidden, the frames hold
 * no picture. The layer, the replace mode, the clock and the statistics are
 * kept. Returns 1 when the canvas has another size than before: the caller
 * then lays the page out and builds the batch again for
 * Focal_PictureFrames_width and Focal_PictureFrames_height before the next
 * draw, and gives the tree's root that frame. 0 when the size is the same,
 * -1 when no strip height fits the buffer on the new canvas: every picture
 * is then destroyed and the frames hold nothing and stay hidden. */
int Focal_PictureFrames_follow(struct Focal_PictureFrames *frames, uint32_t *pixels,
                               uint32_t pixel_capacity, int wanted_rows);

/* The canvas, for the layout and Focal_LayerGL_build. */
int Focal_PictureFrames_width(const struct Focal_PictureFrames *frames);
int Focal_PictureFrames_height(const struct Focal_PictureFrames *frames);

/* A frame. `batch` was built from `tree` as it is now. Takes the tree's
 * damage (Focal_LayerTree_damage) and records the tree as drawn; while
 * shown, paints the damaged strips and puts them on the screen. Return 0
 * when the screen shows the frame (or the frames are hidden), or how many
 * strips wait: stock was still composing (nothing was changed), a strip
 * could not be painted (it shows its old picture) or stock refused it (it
 * shows nothing). The next draw tries them again. */
int Focal_PictureFrames_draw(struct Focal_PictureFrames *frames, struct Focal_LayerTree *tree,
                             const struct Focal_LayerGL *batch, const struct x70_glyphs *glyphs,
                             const struct x70_vector_atlases *vectors,
                             Focal_VectorPixels vector_pixels);

/* Show: the next draw paints the whole screen. Hide: every picture is
 * destroyed, those of an earlier display too, so stock's display is as it
 * was without Focal. */
void Focal_PictureFrames_show(struct Focal_PictureFrames *frames);
void Focal_PictureFrames_hide(struct Focal_PictureFrames *frames);
int Focal_PictureFrames_shown(const struct Focal_PictureFrames *frames);
/* Paint the whole screen with the next draw (glyphs or artwork arrived, or
 * the batch changed in a way the tree does not report). */
void Focal_PictureFrames_invalidate(struct Focal_PictureFrames *frames);
/* Strips the next draw paints even if the tree does not change. */
int Focal_PictureFrames_pending(const struct Focal_PictureFrames *frames);

/* The one place a painted strip reaches the screen: put `pixels`
 * (frames->strips.width by rows, stock's pixel order) at row first_row in
 * place of `picture`, the strip's picture so far or 0, and return the
 * picture showing them, or 0 when stock refuses, with `picture` gone.
 * put_update.c gives `picture` the pixels in place and returns it; a strip
 * with no picture yet, frames->replace, and a picture stock will not
 * update go to Focal_PictureFrames_replace (put_replace.c), which creates
 * a picture and destroys the old one. */
void *Focal_PictureFrames_put(const struct Focal_PictureFrames *frames, void *picture,
                              const uint32_t *pixels, int first_row, int rows);
void *Focal_PictureFrames_replace(const struct Focal_PictureFrames *frames, void *picture,
                                  const uint32_t *pixels, int first_row, int rows);

#endif
