/* The paint set every Focal Q value is drawn with: stock's Q value templates
 * carry a bounds plate and a red outline that stock's own Q screen hides, and
 * their black paint is the ink. Q draws each value with the component's ink,
 * white, with the plate and outline hidden, so a tile shows the value and not
 * its template. */
#ifndef FOCAL_Q_PAINTS_H
#define FOCAL_Q_PAINTS_H

#include "x70_vectors.h"

static inline unsigned int Focalized_qValuePaintSet(void)
{
    static const struct x70_vector_paints paints = {
        .black = {255, 255, 255, 255},
        .white = {255, 255, 255, 0},
        .red = {0, 0, 0, 0},
    };
    int set = x70_vectors_paint_set(&paints);
    return set > 0 ? (unsigned int)set : 0;
}

#endif
