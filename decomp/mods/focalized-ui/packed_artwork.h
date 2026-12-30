#ifndef FOCALIZED_PACKED_ARTWORK_H
#define FOCALIZED_PACKED_ARTWORK_H

#include "x70_vectors.h"

/* x70_vectors_stock_draw_with for cells of which some may be packed. Packed
 * artwork draws in its own paints. */
int Focalized_drawVectorsWithPacked(const struct x70_vector *entries, unsigned int count,
                                    unsigned int page, x70_vectors_stock_prepare_fn prepare);

#endif
