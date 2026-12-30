#ifndef FOCAL_PICTURE_STRIPS_H
#define FOCAL_PICTURE_STRIPS_H

/* A screen kept as horizontal strips, for a display that holds pictures
 * instead of lending a frame buffer: the screen's rows are cut into strips
 * of one height, each shown by one picture the display keeps, and a change
 * repaints only the strips its damage touches, one after the other through
 * one paint buffer of a strip's size. This library decides which strips are
 * painted and keeps their pictures; painting and the display's pictures are
 * the host's. It owns no storage and names no camera. */

#include <stdint.h>
#include "fm_rect.h"

#define FOCAL_PICTURE_STRIPS_MAX 32

/* What the strips ask of their host. Every call is made inside
 * Focal_PictureStrips_present, Focal_PictureStrips_hide or
 * Focal_PictureStrips_init's caller's context: the one task that may touch
 * the display's pictures. */
struct Focal_PictureStripsHost {
    void *context;
    /* Paint rows [first_row, first_row + rows) of the frame into
     * `pixels`, width by rows, in the pixel format the pictures take.
     * 0, or a negative number: the strip keeps its picture and stays
     * damaged. */
    int (*paint)(void *context, uint32_t *pixels, int first_row, int rows);
    /* Put painted rows on the screen in place of `picture`, the strip's
     * picture so far (0: it has none). Return the picture that shows them
     * now, which may be `picture` itself when the display updates a picture
     * in place. On 0 the display refused: `picture` is gone as well, the
     * strip shows nothing and stays damaged. The pixels are free again when
     * this returns. */
    void *(*put)(void *context, void *picture, const uint32_t *pixels, int first_row, int rows);
    /* Take a picture off the screen and free it. */
    void (*drop)(void *context, void *picture);
    /* Optional: asked once before the puts of a present and the drops of a
     * hide, so that a host whose display composes beside it can wait until
     * the changes will be shown together. 0 when they would not be: a
     * present then changes nothing and keeps its damage; a hide drops its
     * pictures all the same. */
    int (*ready)(void *context);
};

struct Focal_PictureStripsStats {
    uint32_t presents;     /* calls that painted */
    uint32_t deferred;     /* calls put off because the host was not ready */
    uint32_t painted;      /* strips painted and put */
    uint32_t paint_failed; /* paints that returned an error */
    uint32_t refused;      /* puts the display refused */
    uint32_t dropped;      /* pictures taken off by hide or a new size */
    uint32_t last_strips;  /* bit per strip painted and put by the last call that had one */
};

struct Focal_PictureStrips {
    struct Focal_PictureStripsHost host;
    uint32_t *pixels;
    uint16_t width, height, strip_rows, count;
    uint32_t damaged; /* bit per strip to paint */
    uint8_t shown;
    void *pictures[FOCAL_PICTURE_STRIPS_MAX];
    struct Focal_PictureStripsStats stats;
};

/* The strip height that fits: `wanted_rows`, lowered to what `pixel_capacity`
 * pixels hold of a width-wide strip and raised to what keeps the screen
 * within FOCAL_PICTURE_STRIPS_MAX strips. 0 when no height does both. */
int Focal_PictureStrips_rows(int width, int height, int wanted_rows, uint32_t pixel_capacity);

/* Strips for a width by height screen, hidden, with no pictures, painting
 * through `pixels` (at least width * strip_rows of them; the host's put may
 * ask more of the buffer, such as an alignment). The last strip is shorter
 * when strip_rows does not divide the height. 0, or -1 for a size that
 * cannot be kept: no rows or columns, more than FOCAL_PICTURE_STRIPS_MAX
 * strips, or a host without paint, put and drop. */
int Focal_PictureStrips_init(struct Focal_PictureStrips *strips,
                             const struct Focal_PictureStripsHost *host, uint32_t *pixels,
                             int width, int height, int strip_rows);

/* The strips rows [top, bottom) touch, as a bit per strip; rows outside the
 * screen touch nothing. */
uint32_t Focal_PictureStrips_touched(const struct Focal_PictureStrips *strips, int top, int bottom);
/* The first row of strip `index` and how many rows it has. */
int Focal_PictureStrips_top(const struct Focal_PictureStrips *strips, int index);
int Focal_PictureStrips_height(const struct Focal_PictureStrips *strips, int index);

/* The frame changed inside `rectangle` (as Focal_LayerTree_damage reports):
 * its strips are painted by the next present. An empty rectangle changes
 * nothing. */
void Focal_PictureStrips_damage(struct Focal_PictureStrips *strips, struct FM_Rect rectangle);
void Focal_PictureStrips_damageAll(struct Focal_PictureStrips *strips);

/* While shown and the host is ready: paint every damaged strip and put it
 * on the screen, top to bottom. Return how many strips stay damaged because
 * the host was not ready, their paint failed or the display refused them
 * (they are tried again by the next call), 0 when the screen is whole.
 * Hidden, it does nothing and returns 0: damage waits for show. */
int Focal_PictureStrips_present(struct Focal_PictureStrips *strips);

/* Show: every strip is damaged, and the next present paints the screen.
 * Hide: every picture is dropped, so the display is as it was before the
 * first present. Both do nothing when already so. */
void Focal_PictureStrips_show(struct Focal_PictureStrips *strips);
void Focal_PictureStrips_hide(struct Focal_PictureStrips *strips);

/* Pictures the display holds for the strips now. */
int Focal_PictureStrips_pictures(const struct Focal_PictureStrips *strips);

#endif
