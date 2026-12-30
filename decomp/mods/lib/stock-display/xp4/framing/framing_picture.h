/* Where the framed picture lies in the frame being painted, and the guides over it. */
#ifndef FM_XP4_FRAMING_PICTURE_H
#define FM_XP4_FRAMING_PICTURE_H
#include "../../include/fm_stock_display_framing.h"
#include "fm_crop_composition.h"

/* Inside a lib/osd-image frame: the framed picture in the live view, in frame pixels
 * (the whole live view for 3:2). 0 when the live view shows no framing: outside REC, with a menu
 * open, or at a native aspect other than 3:2. */
int FM_Xp4Framing_picture(const struct FM_StockDisplayFraming *framing, struct FM_crop_rect *picture);

/* The same answer for the rear screen, outside a frame: it only reads, so an interrupt may ask. */
int FM_Xp4Framing_pictureShown(const struct FM_StockDisplayFraming *framing);

void FM_Xp4Framing_guides(void);
/* Nonzero while the guides will draw over the whole frame. */
int FM_Xp4Framing_guidesFullFrame(void);

#endif
