#ifndef FOCAL_ROW_CARD_H
#define FOCAL_ROW_CARD_H

/* The card a dial or choice strip row is drawn in (struct
 * Focal_RowCardStyle): the row's track, a recessed well filling it or under
 * a title line, the focus outline, the changed dot, and LEFT and RIGHT
 * chevrons. The control declares only what slides in the well.
 *
 *   float well_height;
 *   FOCAL_ROW_CARD(&card, well_height) { ...the scale or the choices... }
 *
 * Focused, a chevron sits at each end of the well, or of the title line when
 * there is one, dim at the end the value cannot go past. */

#include <stdint.h>

#include "clay.h"

struct Focal_RowCardProps {
    float width, height;
    /* A title line over the well; 0 or empty for none. */
    const char *name;
    /* The title line's right end (a dial's value); 0 for nothing. */
    void (*trailing)(const void *context);
    const void *trailing_context;
    uint8_t focused, changed;
    /* The value is at its first or last step: that end's chevron is dim. */
    uint8_t at_start, at_end;
};

/* Opens the card and its well; returns the well's height. What is declared
 * until close goes in the well. */
float Focal_RowCard_open(const struct Focal_RowCardProps *props);
void Focal_RowCard_close(const struct Focal_RowCardProps *props);

#define FOCAL_ROW_CARD(props, well_height) \
    for (int focal__row_card = ((well_height) = Focal_RowCard_open(props), 1); \
         focal__row_card; Focal_RowCard_close(props), focal__row_card = 0)

#endif
