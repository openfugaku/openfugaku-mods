#ifndef FRAMING_GUIDES_H
#define FRAMING_GUIDES_H
/* FRAMING GUIDELINE geometry for displays that are drawn a row at a time
 * (X-Processor 5 run-length OSD rows, lib/osd-rle). Integer arithmetic only.
 * Ported from Fuji Xcape's X-T5 framing guides, which ran on an
 * X-T5 4.31 OSD plane. */
#include "framing_guides_drawing.h" /* the guide values */
#include "osd_rle.h"

enum {
    FRAMING_GUIDES_SEGMENTS = 6,
    FRAMING_GUIDES_ARCS = 12,
    FRAMING_GUIDES_EYES = 4,
    /* Most spans one row can hold before merging. */
    FRAMING_GUIDES_ROW_SPANS = 4 + 4 + FRAMING_GUIDES_SEGMENTS + FRAMING_GUIDES_ARCS + FRAMING_GUIDES_EYES,
};

struct framing_guides_segment { int x0, y0, x1, y1; };      /* y0 < y1 */
struct framing_guides_arc { int cx, cy, r, sx, sy; };       /* quarter: signs of x - cx, y - cy */

/* A planned guide. The caller owns it; framing_guides_plan fills it. */
struct framing_guides_plan {
    int left, top, right, bottom, thickness;
    unsigned int verticals, horizontals, segments, arcs, dots;
    int vertical[2], horizontal[2], dot_radius;
    struct framing_guides_segment segment[FRAMING_GUIDES_SEGMENTS];
    struct framing_guides_arc arc[FRAMING_GUIDES_ARCS];
    int dot_x[FRAMING_GUIDES_EYES], dot_y[FRAMING_GUIDES_EYES];
};

/* The largest 3:2 rectangle centered in a width x height frame. */
void framing_guides_area(unsigned int width, unsigned int height, int *left, int *top, int *area_width,
                         int *area_height);

/* Plans guide over the picture (left, top, width, height) with lines thickness pixels wide.
 * Returns 0 for a value that draws no guide. */
int framing_guides_plan(struct framing_guides_plan *plan, int guide, int left, int top, int width, int height,
                        int thickness);

/* The guide's spans on row y, sorted and merged, in color. spans holds at least
 * FRAMING_GUIDES_ROW_SPANS entries. Returns how many it wrote. */
unsigned int framing_guides_row(const struct framing_guides_plan *plan, int y, unsigned int color,
                                struct osd_rle_span *spans);
#endif
