/* Host stubs for exercising the production stock-indicator preparation. */
#include "x70_vectors.h"

#include <string.h>

int Focalized_x70SquareKey(unsigned int id) { (void)id; return 0; }
int x70_bitmap_fixed_colors(unsigned int id) { (void)id; return 0; }

/* Paint sets registered by value, as lib/vectors keeps them. */
static struct x70_vector_paints registered[8];
static unsigned int registered_count;
int x70_vectors_paint_set(const struct x70_vector_paints *paints)
{
    if (!paints) return 0;
    for (unsigned int i = 0; i < registered_count; ++i)
        if (!memcmp(&registered[i], paints, sizeof *paints)) return (int)i + 1;
    if (registered_count == 8) return -1;
    registered[registered_count] = *paints;
    return (int)++registered_count;
}
const struct x70_vector_paints *x70_vectors_paint_set_colors(unsigned int set)
{ return set >= 1 && set <= registered_count ? &registered[set - 1] : 0; }
