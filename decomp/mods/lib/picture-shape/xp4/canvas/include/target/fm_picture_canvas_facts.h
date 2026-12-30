/* X-Processor 4: the encoder keeps the developed picture's size, and a still pass has the time to fit the picture
 * inside a border on it. */
#ifndef FM_PICTURE_CANVAS_FACTS_H
#define FM_PICTURE_CANVAS_FACTS_H

#include "fm_still_passes.h"

#define FM_PICTURE_CANVAS_GROWS 0
#define FM_PICTURE_CANVAS_INSETS 0
#define FM_PICTURE_CANVAS_FITS 1
#define FM_PICTURE_CANVAS_SCALES 0

struct FM_PictureFit {
    unsigned int border;        /* thousandths of the picture's width, the least on every side */
    unsigned int luma;          /* of the neutral border */
};
extern const FM_StillPass FM_PictureShape_fitPass;

/* The last picture: 0 fitted, 1 no room for the border, 2 begun and not finished. */
extern volatile unsigned int FM_PictureShape_fitStatus;

#endif
