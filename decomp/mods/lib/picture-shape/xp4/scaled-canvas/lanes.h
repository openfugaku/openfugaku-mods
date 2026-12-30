#ifndef FM_SCALED_CANVAS_LANES_H
#define FM_SCALED_CANVAS_LANES_H

#include "fm_matte_lanes.h"

/* A photo's border drawn on the X-T4's four cores: lib/matte/inset's lanes on threads that live for the photo. */

/* The block of memory and the threads. False when either is refused, with nothing kept: the caller alone has the photo. */
bool FM_PictureShape_lanesOpen(const struct FM_crop_layout *layout);

enum lanes_step { LANES_MORE, LANES_DONE, LANES_FAILED };
/* The next part of the drawing. The first call starts it; the whole picture has to be there. */
enum lanes_step FM_PictureShape_lanesDraw(void *pixels, size_t pitch, const struct FM_crop_layout *layout, uint8_t luma);

/* Ends the threads and gives the block back; nothing when none is open. */
void FM_PictureShape_lanesClose(void);

#endif
