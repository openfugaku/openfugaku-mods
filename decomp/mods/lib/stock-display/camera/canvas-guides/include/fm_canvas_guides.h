#ifndef FM_CANVAS_GUIDES_H
#define FM_CANVAS_GUIDES_H

#include "x70_frame.h"

/* Draw one of the added guides (FM_STOCK_DISPLAY_GUIDE_GOLDEN_RATIO and after) over `frame`.
 * `fill` is the body's solid stock bitmap; `first` and `second` are the offsets stock gives the
 * drawer this one stands in for. `wide` canvases have square pixels. */
void FM_CanvasGuides_draw(int guide, const struct x70_frame_rectangle *frame, int portrait, int wide,
                          unsigned int fill, unsigned short first, unsigned short second);

#endif
