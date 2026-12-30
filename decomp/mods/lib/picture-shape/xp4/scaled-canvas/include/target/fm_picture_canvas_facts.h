/* X-Processor 4 with a slot of the image pool to work in: the picture shrinks in its own memory, and the encoder reads the
 * border's window of it. Or the pool lends a canvas around the picture. */
#ifndef FM_PICTURE_CANVAS_FACTS_H
#define FM_PICTURE_CANVAS_FACTS_H

#include "fm_still_passes.h"

#define FM_PICTURE_CANVAS_GROWS 0
#define FM_PICTURE_CANVAS_INSETS 0
#define FM_PICTURE_CANVAS_FITS 0
#define FM_PICTURE_CANVAS_SCALES 1
/* The largest canvas. One bound for all: this 3:2 picture fills eleven of the pool's 6 MB slots, as many as lie behind Focal's
 * frame buffers in memory bank 0, and it keeps the encoder within a sixth of the sizes the camera uses itself. */
#define FM_PICTURE_CANVAS_AROUND_WIDTH 7200
#define FM_PICTURE_CANVAS_AROUND_HEIGHT 4800

#endif
