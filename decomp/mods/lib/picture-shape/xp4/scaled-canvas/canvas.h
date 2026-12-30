#ifndef FM_SCALED_CANVAS_CANVAS_H
#define FM_SCALED_CANVAS_CANVAS_H

#include <stdbool.h>
#include <stdint.h>
#include "fm_still_source.h"

/* A border around the photo: memory for a picture larger than the developed one, lent by the camera's image pool from the
 * photo's header until its JPEG is encoded (canvas.c). */

struct canvas {
    uint8_t *pixels;
    uint32_t pitch, bytes;              /* rows begin on cache lines, so two rows never share one */
    uint32_t width, height;
};

/* A canvas for the photo whose developed picture is at `plane`. Its number, or 0 with nothing kept: larger than
 * FM_PICTURE_CANVAS_AROUND_WIDTH x _HEIGHT, not the stills' memory layout, or no run of free slots. */
uint32_t FM_PictureShape_canvasTake(uint32_t plane, uint32_t width, uint32_t height);

/* The photo's picture is there and the drawing begins: false when the canvas is not ours any more. */
bool FM_PictureShape_canvasBegin(uint32_t number);

/* The same question before every write into it. */
bool FM_PictureShape_canvasGet(uint32_t number, struct canvas *out);

/* The canvas is drawn. Everything the encoder is told is checked here, and it then reads the canvas in place of `source`; or
 * false with the encode untouched. `keep`: the resize engine could not be stopped, so the memory is never given back. */
bool FM_PictureShape_canvasSend(uint32_t number, const FM_StillSource *source, bool keep);

/* The photo's picture never came. Nothing once its drawing has begun, on whatever task. */
void FM_PictureShape_canvasForget(uint32_t number);

/* The photo, whose drawing had begun, goes without its canvas. Nothing when it is given back already. */
void FM_PictureShape_canvasDrop(uint32_t number, bool keep);

#endif
