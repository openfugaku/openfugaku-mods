#ifndef FM_EXR2_FRAMING_H
#define FM_EXR2_FRAMING_H

/* The framing's drawings for the parts that hook a body's grid callers. */
#include <stdbool.h>

struct FM_StockDisplayFraming;

/* What a body's own grid is drawn with: its solid stock bitmap, and whether stock shows a guide on
 * this screen now. */
struct FM_Exr2FramingGrid {
    unsigned int fill;
    int shown;
};

/* In place of one of stock's three grid bodies; 0 when stock has to draw its own. */
int FM_Exr2Framing_grid(const struct FM_Exr2FramingGrid *grid, int portrait, int wide,
                        unsigned short first, unsigned short second);
/* On a screen without information, which has no grid: what is outside the picture only. */
void FM_Exr2Framing_clean(const struct FM_Exr2FramingGrid *grid, int portrait, int wide);
/* Behind a Q or Fn picker over live view, with the values it previews. */
void FM_Exr2Framing_picker(const struct FM_Exr2FramingGrid *grid);
/* Over the picture shown after a shot. */
void FM_Exr2Framing_review(const struct FM_Exr2FramingGrid *grid, int wide);
/* Whether the JPEG leaves out part of that picture: at a proportion stock's display knows
 * nothing of. Stock lays the review out for its own (3:2, 16:9 and 1:1). */
bool FM_Exr2Framing_crops(const struct FM_StockDisplayFraming *framing);
/* Stock's review information on the rear screen and in the viewfinder, over that drawing. */
void FM_Exr2Framing_reviewCompact(short first, unsigned short second);
void FM_Exr2Framing_reviewWide(short first, unsigned short second);

#endif
