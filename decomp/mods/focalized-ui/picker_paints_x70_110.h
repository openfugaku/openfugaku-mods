#ifndef FOCALIZED_PICKER_PAINTS_X70_110_H
#define FOCALIZED_PICKER_PAINTS_X70_110_H

#include "x70_vectors.h"

/* A film simulation badge is a template: black is the ink (the film
 * shape and its letters), white is the tile plate, and red is the stroke
 * drawn against the ink. The strip draws its own background, so the plate
 * is hidden; the ink is white for the component's text tint, and the detail
 * takes the dark that contrasts with it. A component asks for this place
 * with the option's paint set, as Q's tile values ask for theirs. */
static inline unsigned int Focalized_filmBadgePaintSet(void)
{
    static const struct x70_vector_paints paints = {
        .black = {255, 255, 255, 255},
        .white = {0, 0, 0, 0},
        .red = {0, 0, 0, 255},
    };
    int set = x70_vectors_paint_set(&paints);
    return set > 0 ? (unsigned int)set : 0;
}

#endif
