#ifndef FOCALIZED_Q_VALUE_H
#define FOCALIZED_Q_VALUE_H

/* A setting value as its Q tile draws it: one or two stock artwork pieces
 * side by side, centered. Q draws values with it, and so does the
 * setting-change banner. The record itself and the body's artwork lookup are
 * shared with the Q menu's data (focal_q_menu.h). */

#include "clay.h"
#include "focal_q_menu.h"

struct Focalized_QValueProps {
    unsigned int setting, key;
    /* Two prepared pieces. The Q strip passes null to look up each key. */
    const struct Focalized_QArtwork *art;
    Clay_Color color;
    unsigned int index;
    unsigned int max_width; /* a text value's room in its tile, or 0 outside the grid */
    unsigned int text_size;
    /* Which piece to draw: 0 both, 1 the first only, 2 the second only. Q
     * keeps a label piece still and moves only the piece that changes. */
    unsigned char piece;
    /* The art's size in percent (0: 100), for a tile larger than Q's own. */
    unsigned short scale;
};
/* A tile's room for a text number beside its label piece (132 px tile, a
 * stock badge about 50 px and the 8 px gap). */
enum { FOCALIZED_Q_NUMBER_WIDTH = 72 };
/* A text number's drawn width in its number style; 0 for other pieces. */
unsigned int Focalized_qNumberWidth(const struct Focalized_QArtwork *art);
void Focalized_QValue(struct Focalized_QValueProps props);
#define FOCALIZED_Q_VALUE(...) \
    Focalized_QValue((struct Focalized_QValueProps){__VA_ARGS__})

#endif
