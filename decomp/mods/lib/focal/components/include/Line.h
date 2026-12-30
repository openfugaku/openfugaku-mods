#ifndef FOCAL_LINE_H
#define FOCAL_LINE_H

/* A thin straight line, drawn inside its parent's box: the leader from a row
 * to the control it names, a connector between two elements, or any stroke
 * that is not horizontal or vertical (a filled box cannot turn). */

#include "clay.h"
#include <stdint.h>

#define FOCAL_LINE_POINTS 3

struct Focal_LinePoint {
    float x, y;
};

struct Focal_LineProps {
    Clay_Color color;
    float width;                                  /* the stroke's thickness */
    struct Focal_LinePoint points[FOCAL_LINE_POINTS];  /* parent-relative */
    unsigned char count;                          /* 2, or 3 for a bend */
    float box_width, box_height;                  /* the parent's size: the line's canvas */
};

/* Draw the line in the current parent's box: the element fills the parent, and
 * the points are pixels inside it. */
void Focal_Line(struct Focal_LineProps props);
#define FOCAL_LINE(name, ...) FOCAL_KEYED(name) Focal_Line((struct Focal_LineProps){__VA_ARGS__})

#endif
