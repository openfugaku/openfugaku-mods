#include "x70_glyphs.h"

/* The host fixture uses font glyphs for every code point. */
int x70_glyphs_artwork(unsigned int code, unsigned int size,
                      struct x70_glyph_bitmap **glyph)
{
    (void)code;
    (void)size;
    (void)glyph;
    return 0;
}
