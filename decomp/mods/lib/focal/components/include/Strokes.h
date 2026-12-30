#ifndef FOCAL_STROKES_H
#define FOCAL_STROKES_H

/* Straight strokes of one color over an element's box, as many as a pass
 * reserves: guide lines, arcs drawn as chords and dots drawn as rings,
 * where a filled box cannot follow the shape. The list lives in the pass's
 * own memory, so a screen keeps nothing between passes. */

#include "clay.h"
#include <stdint.h>

/* Coordinates and widths are in 1/FOCAL_STROKE_SUBPIXEL pixels, relative to
 * the element's top-left. */
#define FOCAL_STROKE_SUBPIXEL 8

struct Focal_Stroke {
    short x0, y0, x1, y1;
    short width; /* across the line, centered on it */
};

struct Focal_StrokeList {
    void *custom;            /* the element's custom data: Focal_Strokes reads it */
    Clay_Color color;
    unsigned int count, capacity;
    struct Focal_Stroke stroke[];
};

/* Room for `capacity` strokes during this pass, or 0 (failing the pass)
 * when the pass has no memory for it. Fill `stroke` and `count`. */
struct Focal_StrokeList *Focal_StrokeList_reserve(unsigned int capacity);

/* Draw the list's strokes in an element `width` by `height` pixels, floating
 * at its parent's top-left in `z_index`. A list with no strokes declares
 * nothing. */
void Focal_Strokes(Clay_ElementId id, const struct Focal_StrokeList *list,
                   float width, float height, int z_index);

#endif
