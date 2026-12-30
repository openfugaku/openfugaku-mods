#ifndef FM_PICTURE_CANVAS_H
#define FM_PICTURE_CANVAS_H

#include <stdbool.h>
/* FM_PICTURE_CANVAS_GROWS: 1 where a still can be saved on a canvas larger than the photograph,
 *   within FM_PICTURE_CANVAS_LIMITS (struct matte_limits).
 * FM_PICTURE_CANVAS_INSETS: 1 where the still is fitted inside the border a feature selects in
 *   FM_CaptureFormatsQuery.
 * FM_PICTURE_CANVAS_FITS: 1 where a still pass can scale the still inside a border on a canvas of its own size:
 *   FM_PictureShape_fitPass, whose settings are a struct FM_PictureFit.
 * FM_PICTURE_CANVAS_SCALES: 1 where a still is scaled down inside its own memory and its file is cut to the window
 *   that the photograph and its border fill: FM_PictureShape_scaledPass. */
#include <target/fm_picture_canvas_facts.h>

#if FM_PICTURE_CANVAS_GROWS
#include "matte.h"

struct FM_PictureCanvas {
    struct matte_geometry geometry; /* the photograph's place in it */
    struct matte_rgb color;
};
/* The canvas for a photograph of this size, as it is about to be encoded; false saves the
 * photograph itself. Runs on the capture's task. */
typedef bool (*FM_PictureCanvasPlan)(unsigned int width, unsigned int height, struct FM_PictureCanvas *canvas);

/* One owner, set while the camera starts. */
void FM_PictureShape_setCanvas(FM_PictureCanvasPlan plan);

/* Stock's IMAGE SIZE now: 0 L, 1 M, 2 S. */
unsigned int FM_PictureShape_imageSize(void);
#endif

#if FM_PICTURE_CANVAS_SCALES
/* The shape of the saved file, which decides what the border's percentage is of. */
enum FM_PictureBorderRatio {
    FM_PICTURE_BORDER_EQUAL,        /* the same number of pixels on all four sides: a share of the longer one */
    FM_PICTURE_BORDER_AS_PHOTO,     /* the photograph's own proportions: a share of each side */
    FM_PICTURE_BORDER_FIXED,        /* width : height; the narrowest border is a share of the longer side */
};
struct FM_PictureBorder {
    unsigned int percent;           /* 1 to 25, of the photograph as it appears inside the border */
    enum FM_PictureBorderRatio ratio;
    unsigned int width, height;     /* 1 to 1024 each, for FM_PICTURE_BORDER_FIXED */
    unsigned int luma;              /* of the neutral border */
    /* Around the photograph, which keeps every pixel, in a file of up to FM_PICTURE_CANVAS_AROUND_WIDTH x _HEIGHT. A border
     * that needs more, and a photograph that is no single shot or whose canvas gets no memory, is scaled down all the same. */
    bool around;
};
/* The border the next photograph gets, false for none. Runs on the capture's task when the file's header is written,
 * before the picture is drawn: the answer holds for that whole photograph. */
typedef bool (*FM_PictureBorderAsked)(struct FM_PictureBorder *border);

/* One owner, set while the camera starts. It also enrolls the pass that draws, with the latch that finds the photograph
 * whose header was written with a border. */
void FM_PictureShape_setBorder(FM_PictureBorderAsked asked);
extern const FM_StillPass FM_PictureShape_scaledPass;
const void *FM_PictureShape_scaledShot(const FM_StillShot *shot);
#endif

#endif
